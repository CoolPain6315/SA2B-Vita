/* sa2v_nce.c: NCE, the native chunk engine (design + rules: sa2v_nce.h, docs/NCE_20261121.md). Guest memory is only READ here; the vertex pass the
 * engine skips is replayed by sa2v_native_ninja2.c (sa2v_nce_vp_flush) whenever stock behaviour is needed. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_nce.h"
#include "sa2v_ncx.h"
#include "sa2v_rv2.h"

#include "../platform/sa2v_tp.h"

typedef uint8_t u8;
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline int32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return v; }

int sa2v_nce_lm[8], sa2v_nce_walk;
int sa2v_nce_cup, sa2v_nce_pass, sa2v_nce_probe, sa2v_nce_mode, sa2v_nce_val, sa2v_nce_blocks = 8, sa2v_nce_prob = 3, sa2v_nce_leaf, sa2v_nce_chain, sa2v_nce_l730;
#if !defined(__arm__) && !defined(__vita__)
uint64_t sa2v_nce_hostt[2 * NCE_NT];
#endif
nce_ctx *sa2v_nce_top;

/* the front end (runtime/d3d9/sa2v_d3d9.c): weak so unit builds without it link */
int  sa2v_d3d9_nce_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) __attribute__((weak));
extern uint32_t sa2v_d3d9_nce_fe_draws __attribute__((weak));
extern uint32_t sa2v_d3d9_nce_dlo_pend __attribute__((weak));
__attribute__((weak)) int sa2v_cpu_sections;   /* run.cfg cpu_sections=1 (sa2v_cpu_sections.c holds the strong one): wall time in engaged 0x42D500 calls is summed */
uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
int  sa2v_d3d9_nce_clean(uint32_t last_draws) __attribute__((weak));
void sa2v_d3d9_nce_vs_snap(float out[31][4]) __attribute__((weak));
void sa2v_d3d9_nce_samp_snap(uint32_t out[34]) __attribute__((weak));
int  sa2v_d3d9_nce_samp_eq(const uint32_t in[34]) __attribute__((weak));
void sa2v_d3d9_nce_rs_snap(const uint16_t *idx, unsigned n, uint32_t *out) __attribute__((weak));
int  sa2v_d3d9_nce_rs_eq(const uint16_t *idx, unsigned n, const uint32_t *in) __attribute__((weak));
void sa2v_d3d9_nce_digest_mask(int on) __attribute__((weak));
void sa2v_d3d9_nce_psf_snap(const uint16_t *idx, unsigned n, float (*out)[4]) __attribute__((weak));
int  sa2v_d3d9_nce_psf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]) __attribute__((weak));
void sa2v_d3d9_nce_vsf_snap(const uint16_t *idx, unsigned n, float (*out)[4]) __attribute__((weak));
int  sa2v_d3d9_nce_vsf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]) __attribute__((weak));
int  sa2v_d3d9_nce_vs_eq(const float in[31][4]) __attribute__((weak));
int  sa2v_d3d9_nce_vsrows_eq(unsigned first, unsigned n, const void *src) __attribute__((weak));
int  sa2v_d3d9_nce_psrows_eq(unsigned first, unsigned n, const void *src) __attribute__((weak));
int  sa2v_d3d9_nce_lane_eq(int ps, unsigned reg, unsigned lane, uint32_t bits) __attribute__((weak));
int  sa2v_d3d9_nce_vs_consistent(const uint8_t *rsblk) __attribute__((weak));
uint32_t sa2v_d3d9_nce_draw_count(void) __attribute__((weak));
uint32_t sa2v_d3d9_nce_state_digest(void) __attribute__((weak));
void sa2v_d3d9_nce_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n) __attribute__((weak));

#define NCE_VERTS   5400u                 /* vertices per block (24 bytes each; the buffer is 128 KB) */
#define NCE_IDX     32768u                /* 16-bit indices per block (64 KB) */
#define NCE_VBYTES  (128u * 1024u)
#define NCE_IBYTES  (NCE_IDX * 2u)
#define NCE_MAXBLK  16u
#define NCE_MAXST   48u                   /* strips per model */
#define NCE_VCAP    65536u                /* bytes of vertex list that are hashed */
#define NCE_TAB     1024u
#define NCE_PEND    384u
#define NCE_STRIDE  24u
#define NCE_NPROBE  24

enum { S_EMPTY = 0, S_PROB, S_BUILDING, S_PENDING, S_READY, S_BAD };
typedef struct nce_strip {
    uint32_t list, cw, uv16, varr, nexp, nvtx, f10_rel, f14, last_sv, last_slot, last_py, slen, gbase, gstart, glo, ghi;
    uint16_t blk; uint8_t *tv; uint16_t *ti;        /* tv / ti: staging (until the Present that uploads them) or the kept copy (modes 2 / 3, host KEEP) */
} nce_strip;
typedef struct nce_model {
    uint32_t model, vlist, plist, vhi, hash, stamp, bad_until, hparts[3];   /* hparts: hashes of the vertex list / the strip lists / the polygon list (which part changed = why a model is dynamic) */
    uint8_t state, fbits, fails, nstrip, nrng, stable, walk_ok, rv2ok, rv2ph_mut; uint16_t plen; uint32_t phash, rv2ph, rv2ph_st, rv2ph_pl;   /* rv2ph*: rv2h plist hash cache (value, display pass, plist); rv2ok: a renderer-v2 entry of this model is sealed (rv2=6: probes only at the first use of a display pass) */
    uint16_t rlo[8], rn[8];                         /* slots the vertex list writes: first .. first + count */
    uint8_t npr; struct { uint32_t a, w; } pr[NCE_NPROBE];   /* probes: words of the vertex / strip lists compared at EVERY use (a rewrite inside a display pass) */
    nce_strip *st;
} nce_model;
typedef struct nce_bs { uint32_t list, cw, uv16, varr, nexp, nvtx, f10_rel, f14, last_sv, last_slot, last_py, slen; uint8_t *tv; uint16_t *ti; } nce_bs;

static uint32_t group_sig(const u8 *g, const nce_strip *s); static int s_sig_nogw;
#if !defined(__arm__) && !defined(__vita__)
static uint64_t s_ikey; static uint32_t s_idraw;
#endif
static nce_model s_tab[NCE_TAB];
static nce_model *s_pend[NCE_PEND]; static unsigned s_npend;
static nce_bs s_bs[NCE_MAXST];
static nce_ctx s_stk[8]; static int s_depth;
static uintptr_t s_owner;
static const u8 *s_g;
static uint32_t s_scene = 0xFFFFFFFFu, s_stamp;
static int s_keep;
static struct { uint32_t vused, iused; uint8_t made; } s_blk[NCE_MAXBLK]; static uint32_t s_cur_blk;
static struct {
    uint32_t begins, nested, built, bad, hash_runs, hash_fail, dyn, served, served_strips, short_calls, fallback_calls, fallback_strips, vp_flush, shadow_ok, shadow_bad,
             cmp_ok, cmp_bad, arena_full, blocks, uploads, upload_bytes, models_ready, strips_ready, vtx_ready, idx_ready, scene_resets, blkfail, ineligible;
    uint32_t bad_why[8], inel_why[8], probation, cmp_why[8], probe_fail, fail_why[4], fail_stable[4], fail_reg[16], built_reg[16], served_reg[16];
    uint64_t us_served, us_engaged_other, us_none; uint32_t n_served_t;
    uint32_t l7_calls, l7_skip, l7_vok, l7_vbad, l7_why[3];
    uint32_t l7c_look, l7c_hit, l7c_rec, l7c_evict, l7c_why[2], l7c_vok, l7c_vbad, l7c_vwhy[3];
    uint32_t l7c_d_wr, l7c_d_unwr, l7c_d_more, l7c_d_less, l7c_d_mwr, l7c_d_munwr, l7c_d_mmore, l7c_d_mless, l7c_d_first[8], l7c_d_ents, l7c_d_thr;
    uint32_t l3c_look, l3c_hit, l3c_rec, l3c_why[4], l3c_vok, l3c_vbad, l3c_vwhy[4];
    uint32_t walk_twin, walk_vok, walk_vev, walk_vst, walk_no[4]; uint32_t lm_calls[8], lm_skip[8], lm_vok[8], lm_vbad[8], lm_vreg[8], lm_why[8][5];
    uint32_t cup_direct, cup_refused, cup_vok, cup_vbad, ca20n_calls, ca20n_skip, ca20n_run, lfn_calls[2], lfn_skip[2];
    uint32_t chain_direct, chain_refused, chain_vok, chain_vbad, lf_groups, lf_skip, lf_vok, lf_vbad_fe, lf_vbad_mem, lf_why[6], lf_vbad_by[4];
} s_st;

#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void nce_env(void) {
    const char *e;
    if ((e = getenv("SA2V_NCE"))) sa2v_nce_mode = atoi(e);
    if ((e = getenv("SA2V_NCE_VAL"))) sa2v_nce_val = atoi(e);
    if ((e = getenv("SA2V_NCE_BLOCKS"))) sa2v_nce_blocks = atoi(e);
    if ((e = getenv("SA2V_NCE_KEEP"))) s_keep = atoi(e);
    if ((e = getenv("SA2V_NCE_PROB"))) sa2v_nce_prob = atoi(e);
    if ((e = getenv("SA2V_NCE_LEAF"))) sa2v_nce_leaf = atoi(e);
    if ((e = getenv("SA2V_NCE_CHAIN"))) sa2v_nce_chain = atoi(e);
    { extern int sa2v_d2_mode __attribute__((weak)), sa2v_d2_mut __attribute__((weak)), sa2v_gfx_inst_mut __attribute__((weak));   /* D2 (s.15); mutants: SA2V_D2_MUT 3 / 5 / 6 (front end), SA2V_INST_MUT 1 / 2 (worker) */
      if (&sa2v_d2_mode && (e = getenv("SA2V_D2"))) sa2v_d2_mode = atoi(e); if (&sa2v_d2_mut && (e = getenv("SA2V_D2_MUT"))) sa2v_d2_mut = atoi(e);
      if (&sa2v_gfx_inst_mut && (e = getenv("SA2V_INST_MUT"))) sa2v_gfx_inst_mut = atoi(e); }
    { extern int sa2v_d1_set(int); extern int s_d1mut_env; if ((e = getenv("SA2V_D1"))) sa2v_d1_set(atoi(e)); if ((e = getenv("SA2V_D1_MUT"))) s_d1mut_env = atoi(e);
      extern int sa2v_d1_wide, sa2v_d1_ip, sa2v_d1_memo; if ((e = getenv("SA2V_D1_WIDE"))) sa2v_d1_wide = atoi(e); if ((e = getenv("SA2V_D1_IP"))) sa2v_d1_ip = atoi(e); if ((e = getenv("SA2V_D1_MEMO"))) sa2v_d1_memo = atoi(e); { extern int sa2v_d1_sparse, sa2v_d1_prof; if ((e = getenv("SA2V_D1_SPARSE"))) sa2v_d1_sparse = atoi(e); if ((e = getenv("SA2V_D1_PROF"))) sa2v_d1_prof = atoi(e); } 
      { extern int sa2v_d3d9_put31_nogen __attribute__((weak)); if (&sa2v_d3d9_put31_nogen && (e = getenv("SA2V_PUT31_NOGEN"))) sa2v_d3d9_put31_nogen = atoi(e); } }
    if ((e = getenv("SA2V_NCE_L730"))) sa2v_nce_l730 = atoi(e);
    if ((e = getenv("SA2V_NCE_L4D0"))) sa2v_nce_lm[0] = atoi(e);
    if ((e = getenv("SA2V_NCE_LCA20"))) sa2v_nce_lm[1] = atoi(e);
    if ((e = getenv("SA2V_NCE_L3F0"))) sa2v_nce_lm[2] = atoi(e);
    if ((e = getenv("SA2V_NCE_WALK"))) sa2v_nce_walk = atoi(e);
    if ((e = getenv("SA2V_NCE_PROBE"))) sa2v_nce_probe = atoi(e);
    if ((e = getenv("SA2V_NCE_PASS"))) sa2v_nce_pass = atoi(e);
    if ((e = getenv("SA2V_NCE_CUP"))) sa2v_nce_cup = atoi(e);
    if ((e = getenv("SA2V_NCE_CA20N"))) sa2v_nce_ca20n = atoi(e);
    if ((e = getenv("SA2V_NCE_LFN"))) sa2v_nce_lfn = atoi(e);
    if ((e = getenv("SA2V_NCE_L730C"))) sa2v_nce_l730c = atoi(e);
    if ((e = getenv("SA2V_NCE_L3F0C"))) sa2v_nce_l3f0c = atoi(e);
    if ((e = getenv("SA2V_NCE_L56"))) sa2v_nce_lm[3] = atoi(e);
    if ((e = getenv("SA2V_NCE_L4244"))) sa2v_nce_lm[4] = atoi(e);
}
#endif

static inline uint32_t hmix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }
static uint32_t hash_bytes(const u8 *p, uint32_t n, uint32_t h) {
    /* four independent lanes (the multiply latency of a single chain made hashing a model's 3-6 KB cost ~11 us on the Vita), then one mix of the lanes and the length */
    uint32_t i = 0, w, a = h, b = h ^ 0x85EBCA6Bu, c = h ^ 0xC2B2AE35u, d = h ^ 0x27D4EB2Fu, w1, w2, w3;
    for (; i + 16u <= n; i += 16u) {
        memcpy(&w, p + i, 4); memcpy(&w1, p + i + 4, 4); memcpy(&w2, p + i + 8, 4); memcpy(&w3, p + i + 12, 4);
        a = ((a ^ w) * 0x9E3779B1u); a ^= a >> 15; b = ((b ^ w1) * 0x9E3779B1u); b ^= b >> 15; c = ((c ^ w2) * 0x9E3779B1u); c ^= c >> 15; d = ((d ^ w3) * 0x9E3779B1u); d ^= d >> 15;
    }
    h = hmix(hmix(hmix(hmix(0u, a), b), c), d);
    for (; i + 4u <= n; i += 4u) { memcpy(&w, p + i, 4); h = hmix(h, w); }
    if (i < n) { w = 0; memcpy(&w, p + i, n - i); h = hmix(h, w ^ 0xA5000000u); }
    return hmix(h, n);
}
static uint32_t rd16u_(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
/* the polygon list's STRUCTURE (what the nce_walk twin's grammar depends on): per chunk its type byte, the size word of the 10h-3Fh / 40h+ chunks and the strip chunks' skin bit; the VALUES (material colours, texture ids, flag words) change per frame and the
 * twin reads them live like the stock loop, so they are not part of the validity. 0 = the list does not parse (a rewritten list) */
static uint32_t plist_struct(const u8 *g, uint32_t plist) {
    uint32_t h = 0x2468ACEu, p = plist;
    for (unsigned n = 0; n < 256; n++) {
        if (p < 0x00400000u || p >= 0x0C000000u) return 0;
        const uint32_t hdr = rd16u_(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) return hmix(h, 0xFFu);
        if (t < 8u) { h = hmix(h, t); p += 2u; }
        else if (t < 0x10u) { h = hmix(h, t); p += 4u; }
        else { const int16_t sz = (int16_t)rd16u_(g + p + 2u); if (sz < 0) return 0; h = hmix(h, t | (t >= 0x40u ? (hdr & 0x4000u) : 0u) | (uint32_t)sz << 16); if (t >= 0x40u) h = hmix(h, rd16u_(g + p + 4u)); p += 4u + 2u * (uint32_t)sz; }
    }
    return 0;
}
static uint32_t model_hash(const u8 *g, const nce_model *m, uint32_t *parts) {
    const uint32_t hv = hash_bytes(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
    uint32_t hs = 0x7654321u;
    for (unsigned i = 0; i < m->nstrip; i++) hs = hash_bytes(g + m->st[i].list, m->st[i].slen, hs ^ m->st[i].cw);
    const uint32_t hp = m->walk_ok ? plist_struct(g, m->plist) : 0u;   /* (the structure of the plist the nce_walk twin follows: checked per display pass) */
    if (parts) { parts[0] = hv; parts[1] = hs; parts[2] = hp; }
    return hmix(hmix(hv, hs), hp);
}
static uint32_t strip_len(const u8 *g, uint32_t list, uint32_t cw) {
    const uint32_t n = cw & 0x3FFFu, ES = 6u + 2u * ((cw >> 14) & 3u);
    uint32_t p = list;
    for (uint32_t k = 0; k < n; k++) {
        int32_t c = rd16s(g + p);
        if (c == 0 || c == -32768) return 0;
        if (c < 0) c = -c;
        p += 2u + (uint32_t)c * ES;
        if (p - list > 0x20000u) return 0;
    }
    return p - list;
}
static int in_guest(uint32_t a) { return a >= 0x00400000u && a < 0x0C000000u; }
/* the vertex list: only type 23h chunks (position + dword, 10h bytes per vertex), a sane size, <= 8 chunks */
static int vlist_scan(const u8 *g, uint32_t vlist, nce_model *m) {
    uint32_t p = vlist; unsigned nr = 0;
    for (unsigned n = 0; n < 16; n++) {
        if (!in_guest(p) || p - vlist > NCE_VCAP) return 0;
        const uint32_t w = rd32(g + p), t = w & 0xFFu;
        if (t == 0xFFu) { m->vhi = p + 4u; m->nrng = (uint8_t)nr; m->fbits = nr ? 3 : 0; return nr != 0; }
        if (t != 0x23u || nr >= 8u) return 0;
        const uint32_t w2 = rd32(g + p + 4u), first = w2 & 0xFFFFu, cnt = w2 >> 16, size = w >> 16;
        if (!cnt || size != 1u + 4u * cnt || first + cnt > 0xFFFFu) return 0;
        m->rlo[nr] = (uint16_t)first; m->rn[nr] = (uint16_t)cnt; nr++;
        p += 4u + 4u * size;
    }
    return 0;
}
static int slot_in(const nce_model *m, uint32_t s) {
    for (unsigned i = 0; i < m->nrng; i++) if (s >= m->rlo[i] && s < (uint32_t)m->rlo[i] + m->rn[i]) return 1;
    return 0;
}

static void probe_add(nce_model *m, const u8 *g, uint32_t a) { if (m->npr < NCE_NPROBE) { m->pr[m->npr].a = a; m->pr[m->npr].w = rd32(g + a); m->npr++; } }
static void probe_pick(nce_model *m, const u8 *g) {
    m->npr = 0;
    const uint32_t vn = (m->vhi - m->vlist) >> 2;               /* dwords: header, first | count << 16, 4 per vertex, end marker */
    if (vn > 8) for (unsigned k = 1; k <= 6; k++) probe_add(m, g, m->vlist + 4u * (2u + ((vn - 4u) * k) / 7u));
    for (unsigned i = 0; i < m->nstrip; i++) {
        const nce_strip *s = &m->st[i];
        if (s->slen < 12) continue;
        probe_add(m, g, s->list + 2u); probe_add(m, g, s->list + (s->slen >> 2) + 2u); probe_add(m, g, s->list + (s->slen >> 1) + 2u); probe_add(m, g, s->list + s->slen - 4u);
    }
}
static int probe_ok(const nce_model *m, const u8 *g) {
    for (unsigned i = 0; i < m->npr; i++) if (rd32(g + m->pr[i].a) != m->pr[i].w) return 0;
    return 1;
}
static void free_strips(nce_model *m) {
    if (m->st) { for (unsigned i = 0; i < m->nstrip; i++) { free(m->st[i].tv); free(m->st[i].ti); } free(m->st); }
    m->st = NULL; m->nstrip = 0;
}
static void reset_all(void) {
    for (unsigned i = 0; i < NCE_TAB; i++) { free_strips(&s_tab[i]); memset(&s_tab[i], 0, sizeof s_tab[i]); }
    s_npend = 0;
    for (unsigned b = 0; b < NCE_MAXBLK; b++) { s_blk[b].vused = 0; s_blk[b].iused = 0; }
    s_cur_blk = 0; s_st.scene_resets++;
}
static void mark_bad(nce_model *m, uint32_t until, unsigned why) {
    free_strips(m);
    m->state = S_BAD; m->bad_until = until; s_st.bad++; s_st.bad_why[why & 7u]++;
}
static nce_model *lookup(uint32_t model) {
    unsigned h = (model >> 2) * 2654435761u >> 22, first = h;   /* 10 bits */
    for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCE_TAB - 1u)) {
        nce_model *m = &s_tab[h];
        if (m->state == S_EMPTY && !m->model) { m->model = model; return m; }
        if (m->model == model) return m;
    }
    nce_model *m = &s_tab[first];   /* probe window full: evict the first one (a PENDING victim must leave the list) */
    for (unsigned i = 0; i < s_npend; i++) if (s_pend[i] == m) { s_pend[i] = s_pend[--s_npend]; break; }
    free_strips(m); memset(m, 0, sizeof *m); m->model = model;
    return m;
}

/* ------------------------------------------------------------------------------------------------ arena */
static int alloc_region(uint32_t nv, uint32_t ni, uint32_t *b, uint32_t *vb, uint32_t *ib) {
    uint32_t maxb = (uint32_t)sa2v_nce_blocks; if (maxb > NCE_MAXBLK) maxb = NCE_MAXBLK; if (!maxb) maxb = 1;
    if (nv > NCE_VERTS || ni > NCE_IDX) return 0;
    for (;;) {
        if (s_cur_blk >= maxb) return 0;
        if (s_blk[s_cur_blk].vused + nv <= NCE_VERTS && s_blk[s_cur_blk].iused + ni <= NCE_IDX) break;
        s_cur_blk++;
    }
    *b = s_cur_blk; *vb = s_blk[s_cur_blk].vused; *ib = s_blk[s_cur_blk].iused;
    s_blk[s_cur_blk].vused += nv; s_blk[s_cur_blk].iused += ni;
    return 1;
}

/* ------------------------------------------------------------------------------------------------ calls */
uint64_t sa2v_rv2_wc[8];   /* host sizing: cycles / calls of 0x42E6C0 and 0x42D340 (sa2v_drawwrap.c) */
uint32_t sa2v_rv2_pn[4];   /* renderer v2 Stage 2: probes skipped (rv2=6), probes of sealed models checked in verify (rv2=4), of those failed */
static const nce_model *s_rv2f_prehash;   /* rv2f_gap bit 2: set by sa2v_rv2f_commit for the nce_begin it calls right away (see there) */
int sa2v_nce_begin(const u8 *g, uint32_t model, int inel, uint32_t vlist, uint32_t varr) {
    const uintptr_t me = sa2v_self_tp();
    if (!s_owner) s_owner = me;
    if (me != s_owner) return 0;
    s_st.begins++;
#if !defined(__arm__) && !defined(__vita__)
    if (!(s_st.begins & 0xFFFu)) sa2v_nce_dump(NULL);   /* the harness leaves with _exit */
#endif
    nce_ctx *c;
    if (s_depth < 8) c = &s_stk[s_depth]; else c = &s_stk[7];
    const int d0 = s_depth++;
    memset(c, 0, sizeof *c);
    if (sa2v_cpu_sections && sa2v_plat_mono_us) c->t0 = sa2v_plat_mono_us();
    c->model = model; c->vlist = vlist; c->varr = varr;
    s_g = g;
    int skip = 0;
    extern int sa2v_cpk_nocache __attribute__((weak));
    if (d0 == 0 && !inel && vlist && sa2v_nce_mode && !(&sa2v_cpk_nocache && sa2v_cpk_nocache)) {
        /* Wave 26: key NCE scene on (GameMode, CurrentLevel) + true reload (gs<=4), NOT in-stage pause/respawn GameState flips (fixes 18 resets / 1272 rebuild spikes on Sand Ocean!) */
        const uint32_t gm = rd32(g + 0x0174B040u), lv = (uint32_t)*(const uint16_t *)(const void *)(g + 0x01934B70u);
        const uint32_t gs = (uint32_t)*(const uint16_t *)(const void *)(g + 0x01934BE0u);
        static uint32_t s_prev_gs;
        const uint32_t sc = (gm & 0xFFFFu) ^ (lv << 16) ^ 0x5A000000u;
        const int gs_reload = (gs <= 4u && s_prev_gs > 4u);
        s_prev_gs = gs;
        if (sc != s_scene || gs_reload) { reset_all(); s_scene = sc; }
        s_stamp = rd32(g + 0x0174B03Cu);
#if !defined(__arm__) && !defined(__vita__)
        { static int mh = -1; static uint32_t last; if (mh < 0) mh = getenv("SA2V_NCE_MEMHASH") != NULL;   /* host: a digest of the globals / caches the draw chain and the leaves write, at the first call of each display pass */
          if (mh && s_stamp != last) { last = s_stamp; uint32_t h = 2166136261u; const uint32_t w = rd32(g + 0x01A557C0u);
            h = hash_bytes(g + 0x01933000u, 0x2000u, h); h = hash_bytes(g + 0x0174B000u, 0x2000u, h); h = hash_bytes(g + 0x01A55000u, 0x1000u, h); h = hash_bytes(g + 0x02C41D00u, 0x1400u, h);
            if (in_guest(w)) h = hash_bytes(g + w, 0x400u, h);
            fprintf(stderr, "MEMH %u %08x\n", s_stamp, h); } }
#endif
        nce_model *m = lookup(model);
        const uint32_t plist = rd32(g + model + 4u);
        if (m->state != S_EMPTY && (m->vlist != vlist || m->plist != plist)) { free_strips(m); const uint8_t f = m->fails; memset(m, 0, sizeof *m); m->model = model; m->fails = f; }
        if (m->state == S_BAD && s_stamp >= m->bad_until) { const uint8_t f = m->fails; memset(m, 0, sizeof *m); m->model = model; m->fails = f; }
        if (m->state == S_EMPTY) {
            m->vlist = vlist; m->plist = plist;
            if (!vlist_scan(g, vlist, m)) mark_bad(m, 0xFFFFFFFFu, 0);
            else {
                /* Probation-before-build: prove vlist+plist static across 2 frames BEFORE allocating permanent GPU arena space (prevents dynamic Mad Space meshes from blowing all 8 blocks) */
                m->hash = hash_bytes(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
                m->phash = plist_struct(g, plist);
                m->stamp = s_stamp; m->stable = 0; m->state = S_PROB;
            }
        } else if (m->state == S_PROB) {
            if (m->stamp != s_stamp) {
                const uint32_t hv = hash_bytes(g + m->vlist, m->vhi - m->vlist, 0x1234567u);
                const uint32_t hp = plist_struct(g, plist);
                if (hv != m->hash || hp != m->phash) {
                    const uint8_t f = (uint8_t)(m->fails + 1u);
                    memset(m, 0, sizeof *m); m->model = model; m->vlist = vlist; m->plist = plist; m->fails = f;
                    if (f >= 2u) { mark_bad(m, 0xFFFFFFFFu, 1); s_st.dyn++; }
                    else {
                        if (vlist_scan(g, vlist, m)) { m->hash = hash_bytes(g + m->vlist, m->vhi - m->vlist, 0x1234567u); m->phash = plist_struct(g, plist); m->stamp = s_stamp; m->state = S_PROB; }
                        else mark_bad(m, 0xFFFFFFFFu, 0);
                    }
                } else {
                    m->stamp = s_stamp;
                    if (++m->stable >= 2u) { m->state = S_BUILDING; c->mode = NCE_BUILD; c->m = m; c->bs = s_bs; }
                }
            }
        } else if (m->state == S_READY) {
            NCE_T0();
            unsigned why_ = 0;   /* a failure: 0 probe word, 1 vertex list, 2 strip lists, 3 polygon list only */
            const int newpass = m->stamp != s_stamp;
            const int rv2sk = m->rv2ok && sa2v_rv2_mode == 6 && !newpass && !sa2v_nce_probe;   /* renderer v2 Stage 2: a sealed model's per-use probe is skipped (the per-pass hash stays) */
            const int pre_ = s_rv2f_prehash == m && newpass && sa2v_nce_probe && !sa2v_nce_val; s_rv2f_prehash = NULL;   /* rv2f_gap bit 2: the peek ran probe_ok + model_hash on these very words (nothing wrote the guest since): their result (equal) is used */
            int ok = pre_ ? 1 : (!sa2v_nce_probe || newpass) && !rv2sk ? probe_ok(m, g) : 1;   /* nce_probe=1: the 24 probe words only at the first use of a display pass (with the hash) */
            if (rv2sk) sa2v_rv2_pn[0]++;
            else if (m->rv2ok && sa2v_rv2_mode == 4 && !newpass && !sa2v_nce_probe) { sa2v_rv2_pn[1]++; if (!ok) sa2v_rv2_pn[2]++; }   /* verify: a skip here would have missed this probe failure */
            if (!ok) s_st.probe_fail++;
            else if (newpass || sa2v_nce_val) {
                s_st.hash_runs++;
                NCE_T0();
                uint32_t hpt_[3]; const uint32_t hh_ = pre_ ? m->hash : model_hash(g, m, hpt_); NCE_T1(11);
                if (hh_ != m->hash) { ok = 0; why_ = hpt_[0] != m->hparts[0] ? 1u : hpt_[1] != m->hparts[1] ? 2u : 3u; }
                else { m->stamp = s_stamp; if (newpass && m->stable < 255) m->stable++; }
            }
            NCE_T1(37);
            if (!ok) {
                s_st.hash_fail++; s_st.fail_why[why_ & 3u]++; s_st.fail_stable[m->stable < 3 ? m->stable : 3]++; s_st.fail_reg[(model >> 24) & 15u]++;
                const uint8_t f = (uint8_t)(m->fails + 1u);
                free_strips(m); memset(m, 0, sizeof *m); m->model = model; m->vlist = vlist; m->plist = plist; m->fails = f;
                if (f >= 2) { mark_bad(m, 0xFFFFFFFFu, 1); s_st.dyn++; }
                else { if (vlist_scan(g, vlist, m)) { m->state = S_BUILDING; c->mode = NCE_BUILD; c->m = m; c->bs = s_bs; } else mark_bad(m, 0xFFFFFFFFu, 0); }
            } else if (m->stable < sa2v_nce_prob) { s_st.probation++; }   /* probation: the hash must have been equal at the start of nce_prob display passes before the entry is trusted */
            else if (sa2v_nce_mode == 2) { c->mode = NCE_SHADOW; c->m = m; }
            else { s_st.served_reg[(model >> 24) & 15u]++; c->mode = NCE_SERVE; c->m = m; c->vp_pending = 1; c->verify = sa2v_nce_mode == 3; c->fbits = m->fbits; skip = 1; }
        }
    } else if (d0 == 0) { s_st.ineligible++; for (unsigned b = 0; b < 4; b++) if (inel >> b & 1) s_st.inel_why[b]++; if (!vlist) s_st.inel_why[4]++; if (inel == 1 && sa2v_nce_l730 && sa2v_nce_pass) c->mode = NCE_PASS; }
    else s_st.nested++;
#if !defined(__arm__) && !defined(__vita__)
    if (d0 == 0 && c->mode == NCE_SERVE && getenv("SA2V_NCE_INST")) {   /* host census (SA2V_NCE_INST=1): how many served draws of a display pass are repeats of one (model, state) key = what an instanced draw could batch */
        static uint32_t pass_stamp, nkeys; static uint64_t keys[1024]; static unsigned long calls, distinct, passes, consec, strips, runs, inpass_repeat_pass_sum; static uint64_t last_key; static unsigned long calls_p, distinct_p, groups_max;
        if (s_stamp != pass_stamp) { if (pass_stamp) { passes++; calls += calls_p; distinct += distinct_p; } pass_stamp = s_stamp; nkeys = 0; calls_p = distinct_p = 0; }
        uint64_t key = model;
        s_sig_nogw = 1; for (unsigned i = 0; i < c->m->nstrip; i++) key = key * 0x100000001B3ull ^ group_sig(s_g, &c->m->st[i]); s_sig_nogw = 0;
        calls_p++; strips += c->m->nstrip; s_ikey = key; s_idraw = sa2v_d3d9_nce_draw_count ? sa2v_d3d9_nce_draw_count() : 0;
        if (key == last_key) consec++; else runs++;
        last_key = key;
        int found = 0; for (uint32_t i = 0; i < nkeys; i++) if (keys[i] == key) { found = 1; break; }
        if (!found) { if (nkeys < 1024) keys[nkeys++] = key; distinct_p++; }
        (void)inpass_repeat_pass_sum; (void)groups_max;
        if (!(calls_p % 1) && (calls + calls_p) % 5000 == 0) fprintf(stderr, "NCEINST passes %lu served calls %lu distinct (model,state) keys %lu (%.1f per pass, %.1f calls per key) consecutive-same %lu runs %lu strips/call %.2f\n", passes, calls + calls_p, distinct + distinct_p, passes ? (double)distinct / passes : 0.0, (distinct + distinct_p) ? (double)(calls + calls_p) / (distinct + distinct_p) : 0.0, consec, runs, (double)strips / (calls + calls_p));
    }
    if (d0 == 0 && c->mode == NCE_SERVE) {   /* host census (SA2V_NCE_CENSUS=1): instance repetition of served models */
        static int on = -1; static uint32_t prev, seen_stamp, win[8], seen[4096], nseen_pass; static unsigned long tot, same_prev, in_win8, first_in_pass, nmodels_pass, strips_tot, rep_prev_groups;
        if (on < 0) on = getenv("SA2V_NCE_CENSUS") != NULL;
        if (on) {
            if (s_stamp != seen_stamp) { seen_stamp = s_stamp; nseen_pass = 0; }
            tot++; strips_tot += c->m->nstrip;
            if (model == prev) { same_prev++; rep_prev_groups += c->m->nstrip; }
            int w8 = 0; for (unsigned i = 0; i < 8; i++) if (win[i] == model) w8 = 1; in_win8 += w8;
            int found = 0; for (uint32_t i = 0; i < nseen_pass && i < 4096; i++) if (seen[i] == model) { found = 1; break; }
            if (!found) { if (nseen_pass < 4096) seen[nseen_pass++] = model; first_in_pass++; }
            memmove(win + 1, win, 7 * sizeof win[0]); win[0] = model; prev = model;
            if (!(tot % 20000)) { extern void sa2v_nce_census_print(void); sa2v_nce_census_print(); } if (!(tot % 20000)) fprintf(stderr, "NCECENSUS served %lu same-as-prev %lu (strips %lu) in-last-8 %lu first-in-pass %lu strips/call %.1f\n", tot, same_prev, rep_prev_groups, in_win8, first_in_pass, (double)strips_tot / tot);
        }
    }
#endif
    sa2v_nce_top = c->mode != NCE_NONE ? c : NULL;
    return 1 | (skip ? 2 : 0);
}

static uint32_t rd16u(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
/* the plist walk (the walker's grammar): the bytes between the previous strip chunk and this one's count word are what the state leaves of this strip group read */
static int groups_pick(const u8 *g, nce_model *m) {
    uint32_t p = m->plist, gs = p; unsigned k = 0;
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) return 0;
        const uint32_t t = rd16u(g + p) & 0xFFu;
        if (t == 0xFFu) break;
        if (t < 8u) { if (t == 4u || t == 5u) return 0; p += 2u; }
        else if (t < 0x10u) p += 4u;
        else if (t < 0x40u) p += 4u + 2u * rd16u(g + p + 2u);
        else {
            if (t > 0x42u || k >= m->nstrip || m->st[k].list != p + 6u) return 0;
            m->st[k].glo = gs; m->st[k].ghi = p + 6u; k++;
            p += 4u + 2u * rd16u(g + p + 2u); gs = p;
        }
    }
    return k == m->nstrip;
}

/* nce_walk: the plist grammar of the twin (sa2v_native_ninja2.c nce_walk_twin) and the per-call gate */
static void walk_scan(const u8 *g, nce_model *m) {
    m->walk_ok = 0; uint32_t p = m->plist;
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) return;
        const uint32_t hdr = rd16u(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) { m->plen = (uint16_t)(p + 2u - m->plist); m->phash = hash_bytes(g + m->plist, m->plen, 0x5151u); m->walk_ok = 1; return; }
        if (t < 8u) { if (t == 4u || t == 5u) return; p += 2u; }
        else if (t < 0x10u) p += 4u;
        else if (t < 0x40u) { const int32_t sz = rd16s(g + p + 2u); if (sz < 0) return; p += 4u + 2u * (uint32_t)sz; }
        else {
            if (t != 0x41u && t != 0x42u) return;
            if ((hdr >> 8) & 0x40u) return;                        /* the skin bit: another drawer */
            if (rd16u(g + p + 4u) & 0xC000u) return;               /* extra pass bits: the multi-pass loop */
            const int32_t sz = rd16s(g + p + 2u); if (sz < 0) return;
            p += 4u + 2u * (uint32_t)sz;
        }
    }
}
int sa2v_nce_walk_ok(nce_ctx *c, uint32_t plist) {
    if (c->mode != NCE_SERVE || !c->m->walk_ok || c->m->plist != plist) { s_st.walk_no[0]++; return 0; }
    const u8 *g = s_g;
    if ((rd32(g + 0x025F02D8u) & 0x800u) || !(g[0x019346DCu] & 2u)) { s_st.walk_no[1]++; return 0; }
    if (sa2v_nce_walk == 1) s_st.walk_twin++;
    return 1;
}
void sa2v_nce_walk_note(int ev_ok, int st_ok) { if (ev_ok && st_ok) s_st.walk_vok++; else { if (!ev_ok) s_st.walk_vev++; if (!st_ok) s_st.walk_vst++; } }
static void finalize(nce_ctx *c) {
    nce_model *m = c->m;
    unsigned n = c->nst;
    uint32_t nv = 0, ni = 0;
    if (c->failed || !n) { mark_bad(m, s_stamp + 120u, c->failed ? 2 : 3); goto free_bs; }
    for (unsigned i = 0; i < n; i++) { nv += s_bs[i].nvtx; ni += s_bs[i].nexp; }
    uint32_t b, vb, ib;
    if (s_npend >= NCE_PEND) { mark_bad(m, s_stamp + 30u, 4); goto free_bs; }
    if (!alloc_region(nv, ni, &b, &vb, &ib)) { s_st.arena_full++; mark_bad(m, 0xFFFFFFFFu, 5); goto free_bs; }
    m->st = (nce_strip *)calloc(n, sizeof(nce_strip));
    if (!m->st) { mark_bad(m, s_stamp + 30u, 6); goto free_bs; }
    m->nstrip = (uint8_t)n;
    for (unsigned i = 0; i < n; i++) {
        nce_strip *s = &m->st[i]; const nce_bs *q = &s_bs[i];
        s->list = q->list; s->cw = q->cw; s->uv16 = q->uv16; s->varr = q->varr; s->nexp = q->nexp; s->nvtx = q->nvtx; s->f10_rel = q->f10_rel; s->f14 = q->f14;
        s->last_sv = q->last_sv; s->last_slot = q->last_slot; s->last_py = q->last_py; s->slen = q->slen;
        s->blk = (uint16_t)b; s->gbase = vb; s->gstart = ib; s->tv = q->tv; s->ti = q->ti;
        vb += q->nvtx; ib += q->nexp;
    }
    if (!groups_pick(s_g, m)) { mark_bad(m, s_stamp + 600u, 6); return; }   /* (frees the strips with their staging) */
    if (sa2v_nce_walk) walk_scan(s_g, m); else m->walk_ok = 0;   /* the polygon list is part of the validity (hash + probes) only for a model the nce_walk twin may follow: material / texture / colour chunks change per frame without touching the geometry (host DL: 283 of 322 built models were failing the plist hash = "dynamic" for nothing); the strip lists, with their count words, are always hashed */
    m->hash = model_hash(s_g, m, m->hparts); m->stamp = s_stamp; probe_pick(m, s_g);
    m->state = S_PENDING; s_pend[s_npend++] = m; s_st.built++; s_st.built_reg[(m->model >> 24) & 15u]++;
    return;                                                    /* the staging buffers now belong to the strips */
free_bs:
    for (unsigned i = 0; i < n; i++) { free(s_bs[i].tv); free(s_bs[i].ti); }
}
static void nce_end_i(int tok) {
    if (!(tok & 1)) return;
    nce_ctx *c = s_depth <= 8 ? &s_stk[s_depth - 1] : &s_stk[7];
    s_depth--;
    if (c->t0 && sa2v_plat_mono_us) { const uint64_t dt = sa2v_plat_mono_us() - c->t0; if (c->mode == NCE_SERVE) { s_st.us_served += dt; s_st.n_served_t++; } else if (c->mode != NCE_NONE) s_st.us_engaged_other += dt; else s_st.us_none += dt; }
    if (c->mode == NCE_BUILD) finalize(c);
    else if (c->mode == NCE_SERVE) { if (c->k < c->m->nstrip) s_st.short_calls++; s_st.served++; }
    else if (c->mode == NCE_FALLBACK) s_st.fallback_calls++;
    nce_ctx *p = s_depth > 0 ? &s_stk[(s_depth <= 8 ? s_depth : 8) - 1] : NULL;
    sa2v_nce_top = p && p->mode != NCE_NONE ? p : NULL;
}

void sa2v_nce_end(int tok) { NCE_T0(); nce_end_i(tok); NCE_T1(30); }

/* ------------------------------------------------------------------------------------------------ strips */
void sa2v_nce_build_fail(nce_ctx *c) { if (c->mode == NCE_BUILD) c->failed = 1; }
void sa2v_nce_build_note(nce_ctx *c, const u8 *g, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py) {
    if (c->mode != NCE_BUILD || c->failed) return;
    if (c->nst >= NCE_MAXST || !d->vtx || !d->idx || !d->slot || d->stride != NCE_STRIDE || !d->nvtx || d->nvtx > NCE_VERTS || d->nexp > NCE_IDX) { c->failed = 1; return; }
    for (uint32_t i = 0; i < d->nvtx; i++) if (!slot_in(c->m, d->slot[i])) { c->failed = 1; return; }   /* a slot this model's vertex pass does not write: stale bytes */
    const uint32_t sl = strip_len(g, list, cw);
    if (!sl) { c->failed = 1; return; }
    nce_bs *q = &s_bs[c->nst];
    q->tv = (uint8_t *)malloc(d->nvtx * NCE_STRIDE); q->ti = (uint16_t *)malloc(d->nexp * 2u);
    if (!q->tv || !q->ti) { free(q->tv); free(q->ti); q->tv = NULL; q->ti = NULL; c->failed = 1; return; }
    memcpy(q->tv, d->vtx, d->nvtx * NCE_STRIDE); memcpy(q->ti, d->idx, d->nexp * 2u);
    q->list = list; q->cw = cw; q->uv16 = uv16; q->varr = varr; q->nexp = d->nexp; q->nvtx = d->nvtx;
    q->f10_rel = gl->f10 ? gl->f10 - gl->f08 : 0u; q->f14 = gl->f14; q->last_sv = gl->last_sv; q->last_slot = gl->last_slot; q->last_py = last_py; q->slen = sl;
    c->nst++;
}
int sa2v_nce_strip(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, uint32_t base, uint32_t off, sa2v_cpk_draw *d, sa2v_cpk_globals *gl, uint32_t *last_py) {
    if (c->mode != NCE_SERVE || c->k >= c->m->nstrip) return 0;
    const nce_strip *s = &c->m->st[c->k];
    if (s->list != list || s->cw != cw || s->uv16 != uv16 || s->varr != varr) return 0;
    c->k++;
    gl->f08 = off; gl->f0c = off + s->nexp * NCE_STRIDE; gl->f04 = s->nexp; gl->f10 = s->f10_rel ? off + s->f10_rel : 0u; gl->f14 = s->f14; gl->f00 = 0; gl->efc = 0x98u;
    gl->last_sv = s->last_sv; gl->last_slot = s->last_slot;
    *last_py = s->last_py;
    d->guest_ptr = base + off; d->prim_count = s->nexp - 2u; d->nexp = s->nexp; d->nvtx = s->nvtx; d->vtx = NULL; d->idx = NULL; d->slot = NULL; d->uv = NULL; d->fill = NULL; d->stride = NCE_STRIDE;
    d->gpu = (uint32_t)s->blk + 1u; d->gbase = s->gbase; d->gstart = s->gstart;
    s_st.served_strips++;
    return 1;
}
static int cmp_strip(const nce_strip *s, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, uint32_t off, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py) {
    int why = 0;
    if (s->list != list || s->cw != cw || s->uv16 != uv16 || s->varr != varr) why = 1;
    else if (d->nexp != s->nexp || d->nvtx != s->nvtx || d->stride != NCE_STRIDE) why = 2;
    else if (gl->f0c != off + s->nexp * NCE_STRIDE || gl->f04 != s->nexp || gl->f08 != off || gl->f14 != s->f14 || gl->last_sv != s->last_sv || gl->last_slot != s->last_slot ||
             gl->f10 != (s->f10_rel ? off + s->f10_rel : 0u) || last_py != s->last_py) why = 3;
    else if (!s->tv || !s->ti || !d->vtx || !d->idx) why = 4;
    else if (memcmp(s->tv, d->vtx, d->nvtx * NCE_STRIDE)) why = 5;
    else if (memcmp(s->ti, d->idx, d->nexp * 2u)) why = 6;
#if !defined(__arm__) && !defined(__vita__)
    if (why && getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 12) {
        fprintf(stderr, "NCEDBG cmp why %d list %08x cw %x nvtx %u/%u nexp %u/%u", why, list, cw, s->nvtx, d->nvtx, s->nexp, d->nexp);
        if (why == 3) fprintf(stderr, " bytes %s", (s->tv && d->vtx && !memcmp(s->tv, d->vtx, d->nvtx * NCE_STRIDE)) ? "equal" : "DIFFER");
        if (why == 3) fprintf(stderr, " off %x | f0c %x/%x f04 %x/%x f08 %x/%x f14 %x/%x sv %x/%x slot %x/%x f10 %x/%x py %x/%x", off, gl->f0c, off + s->nexp * NCE_STRIDE, gl->f04, s->nexp, gl->f08, off, gl->f14, s->f14, gl->last_sv, s->last_sv, gl->last_slot, s->last_slot, gl->f10, s->f10_rel ? off + s->f10_rel : 0u, last_py, s->last_py);
        if (why == 5) for (uint32_t i = 0; i < d->nvtx * NCE_STRIDE; i++) if (s->tv[i] != d->vtx[i]) { fprintf(stderr, " first vtx byte diff at vertex %u byte %u (%02x vs %02x)", i / NCE_STRIDE, i % NCE_STRIDE, s->tv[i], d->vtx[i]); break; }
        fprintf(stderr, "\n"); } }
#endif
    s_st.cmp_why[why]++;
    return why == 0;
}
void sa2v_nce_shadow_cmp(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py) {
    if (c->mode != NCE_SHADOW || c->k >= c->m->nstrip) { if (c->mode == NCE_SHADOW) s_st.shadow_bad++; return; }
    const nce_strip *s = &c->m->st[c->k++];
    if (cmp_strip(s, list, cw, uv16, varr, gl->f08, d, gl, last_py)) s_st.shadow_ok++; else s_st.shadow_bad++;
}
int sa2v_nce_cmp(nce_ctx *c, uint32_t list, uint32_t cw, uint32_t uv16, uint32_t varr, uint32_t off, const sa2v_cpk_draw *d, const sa2v_cpk_globals *gl, uint32_t last_py) {
    const nce_strip *s = &c->m->st[c->k ? c->k - 1u : 0];   /* sa2v_nce_strip already advanced */
    const int ok = cmp_strip(s, list, cw, uv16, varr, off, d, gl, last_py);
    if (ok) s_st.cmp_ok++; else s_st.cmp_bad++;
    return ok;
}
void sa2v_nce_expand_kept(nce_ctx *c, uint8_t *dst) {
    const nce_strip *s = &c->m->st[c->k ? c->k - 1u : 0];
    if (!s->tv || !s->ti) return;
    for (uint32_t i = 0; i < s->nexp; i++) memcpy(dst + i * NCE_STRIDE, s->tv + (uint32_t)s->ti[i] * NCE_STRIDE, NCE_STRIDE);
}

/* ------------------------------------------------------------------------------------------------ leaf elision
 * A strip group = the chunks between two strip draws of a served model (tiny texture, material, bits, the strip chunk's header). Its state leaves (0x42C4D0, 0x42C3F0, 0x42C730,
 * 0x42CA20) are functions of: those chunk bytes, the guard words below, and the device + guest render-state caches. If the previous draw of the whole front end was the engine's
 * own, left the same signature, and since then nothing but the model-matrix registers (and the stream / index bindings) changed, the leaves would find every state already set:
 * they are skipped (guest caches and device state are exactly what the previous identical group left). nce_leaf=2 runs them anyway and compares. */
static const uint32_t GW[] = { 0x01A55844u, 0x01A55798u, 0x025EFE48u, 0x025F02D8u, 0x025F0264u, 0x025F0268u, 0x025F02D4u, 0x01A55838u, 0x01A5583Cu, 0x01AEDE08u, 0x01A557BCu, 0x01934768u,
                               0x01A55840u, 0x019346DCu, 0x01A5570Au, 0x01A55830u, 0x025EFE50u, 0x025F0028u };
static uint32_t s_last_sig, s_last_draws, s_last_valid;
/* host census: leave the guard words (the state left by earlier draws) out of the signature */
static uint32_t group_sig(const u8 *g, const nce_strip *s) {
    uint32_t h = hash_bytes(g + s->glo, s->ghi - s->glo, 0x777u);
    {   /* the textures the group's tiny chunks name: texlist[id] (name, attr, texaddr) and the texture object word behind texaddr (an animated / replaced texture changes what 0x42C4D0 binds) */
        const uint32_t tl = rd32(g + 0x01934768u), tx = in_guest(tl) ? rd32(g + tl) : 0u;
        for (uint32_t p = s->glo; p < s->ghi && in_guest(tx); ) {
            const uint32_t t = rd16u(g + p) & 0xFFu;
            if (t < 8u) p += 2u;
            else if (t < 0x10u) { const uint32_t e = tx + (rd16u(g + p + 2u) & 0x1FFFu) * 12u; if (in_guest(e)) { h = hmix(h, rd32(g + e)); h = hmix(h, rd32(g + e + 4u)); const uint32_t ta = rd32(g + e + 8u); h = hmix(h, ta); if (in_guest(ta)) h = hmix(h, rd32(g + ta)); } p += 4u; }
            else if (t < 0x40u) p += 4u + 2u * rd16u(g + p + 2u);
            else break;
        }
    }
    if (!s_sig_nogw) for (unsigned i = 0; i < sizeof GW / 4; i++) h = hmix(h, (i == 13 || i == 14 || i == 15 || i == 16 || i == 17) ? (uint32_t)g[GW[i]] : rd32(g + GW[i]));
    return h;
}
static const struct { uint32_t lo, hi; } MR[] = { { 0x0174BB00u, 0x0174C300u }, { 0x02C41D00u, 0x02C43100u }, { 0x02B01AC0u, 0x02B01B80u }, { 0x00869240u, 0x00869290u }, { 0x019346E0u, 0x019349E0u } };   /* the render-state caches of the leaves (mdlprog trace) */
static uint32_t hash_ex(const u8 *g, uint32_t lo, uint32_t hi, uint32_t xlo, uint32_t xhi, uint32_t h) {   /* [lo, hi) without [xlo, xhi) */
    if (xhi <= lo || xlo >= hi) return hash_bytes(g + lo, hi - lo, h);
    if (xlo > lo) h = hash_bytes(g + lo, xlo - lo, h);
    if (xhi < hi) h = hash_bytes(g + xhi, hi - xhi, h);
    return h;
}
static uint32_t mem_digest_ex(const u8 *g, uint32_t xlo, uint32_t xhi) { uint32_t h = 2166136261u; for (unsigned i = 0; i < sizeof MR / sizeof MR[0]; i++) h = hash_ex(g, MR[i].lo, MR[i].hi, xlo, xhi, h); return h; }
static uint32_t mem_digest(const u8 *g) { uint32_t h = 2166136261u; for (unsigned i = 0; i < sizeof MR / sizeof MR[0]; i++) h = hash_bytes(g + MR[i].lo, MR[i].hi - MR[i].lo, h); return h; }
int sa2v_nce_leaf_dec(nce_ctx *c) {
    if (c->mode != NCE_SERVE || !sa2v_nce_leaf) return 0;
    if (c->gk == c->k + 1u) return c->gdec == 1;
    c->gk = (uint16_t)(c->k + 1u); c->gdec = 0;
    if (c->k >= c->m->nstrip || !sa2v_d3d9_nce_clean) return 0;
    c->gsig = group_sig(s_g, &c->m->st[c->k]);
    s_st.lf_groups++;
    if (!s_last_valid) s_st.lf_why[0]++;
    else if (c->gsig != s_last_sig) s_st.lf_why[1]++;
    else if (sa2v_d3d9_nce_draw_count() != s_last_draws) s_st.lf_why[2]++;
    else if (!sa2v_d3d9_nce_clean(s_last_draws)) s_st.lf_why[3]++;
    else if (sa2v_nce_leaf == 2) c->gdec = 2;
    else { c->gdec = 1; s_st.lf_skip++; }
    return c->gdec == 1;
}
void sa2v_nce_group_end(nce_ctx *c) { (void)c; }
/* nce_leaf=2: around each elidable leaf of a group that WOULD be skipped: device state + guest caches before / after, equal = the leaf was a no-op */
int sa2v_nce_lv_begin(nce_ctx *c) {
    if (c->mode != NCE_SERVE || sa2v_nce_leaf != 2 || c->gk != c->k + 1u || c->gdec != 2) return 0;
    c->gfe = sa2v_d3d9_nce_state_digest(); c->gmem = mem_digest(s_g);
    return 1;
}
void sa2v_nce_lv_end(nce_ctx *c, unsigned which) {
    const uint32_t fe = sa2v_d3d9_nce_state_digest(), mem = mem_digest(s_g);
    if (fe == c->gfe && mem == c->gmem) { s_st.lf_vok++; return; }
    if (fe != c->gfe) s_st.lf_vbad_fe++;
    if (mem != c->gmem) s_st.lf_vbad_mem++;
    s_st.lf_vbad_by[which & 3]++;
#if !defined(__arm__) && !defined(__vita__)
    if (getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 12) fprintf(stderr, "NCEDBG leaf verify: leaf %u group %u of model %08x: device %s guest caches %s\n", which, c->k, c->model, fe == c->gfe ? "equal" : "CHANGED", mem == c->gmem ? "equal" : "CHANGED"); }
#endif
}
void sa2v_nce_group_done(nce_ctx *c) {
    if (!sa2v_nce_leaf || !sa2v_d3d9_nce_draw_count) return;
    if (c->gk != c->k) { if (c->k == 0 || c->k > c->m->nstrip) { s_last_valid = 0; return; } c->gsig = group_sig(s_g, &c->m->st[c->k - 1u]); }
    s_last_sig = c->gsig; s_last_draws = sa2v_d3d9_nce_draw_count(); s_last_valid = 1;
}

/* ------------------------------------------------------------------------------------------------ 0x42C730 memo
 * 0x42C730 (-> 0x41F620 / 0x4241E0 via chunk_glue) is a function of the flags word it gets and six globals only (no model data, no instance matrix); it writes the light block of the
 * render-state object rs (rs+258h..2D8h) and the light / material vertex-shader registers c40-58, c70-81. If the inputs equal the last execution's and that footprint still holds the
 * values the last execution left, running it again would store the same bytes: skipped. nce_l730=2 runs it anyway and compares device state + guest caches. */
extern uint32_t sa2v_d3d9_nce_lver __attribute__((weak));   /* front end: bumped when a register of the l730 window changes value */
static struct { uint32_t key, pend_key, valid, verify, ver; uint32_t d0, d1; uint8_t rs[0x80]; } L7;
static uint32_t l7_key(const u8 *g, uint32_t ebx) {
    uint32_t h = hmix(0x730u, ebx);
    h = hmix(h, rd32(g + 0x025F02D8u)); h = hmix(h, rd32(g + 0x01A5580Cu)); h = hmix(h, g[0x019346DCu]); h = hmix(h, rd32(g + 0x0174B360u)); h = hmix(h, g[0x026702E0u]);
    h = hmix(h, rd32(g + 0x008AF004u)); h = hmix(h, rd32(g + 0x0165DFD4u)); h = hmix(h, rd32(g + 0x01A557BCu)); h = hmix(h, rd32(g + 0x01A557C0u));
    for (uint32_t o = 0x025EFFD0u; o < 0x025EFFE0u; o += 4u) h = hmix(h, rd32(g + o));   /* material colour accumulators 0x42C3F0 leaves */
    h = hmix(h, rd32(g + 0x01A55838u)); h = hmix(h, rd32(g + 0x01A5583Cu)); h = hmix(h, rd32(g + 0x025F0264u)); h = hmix(h, rd32(g + 0x025F0268u)); h = hmix(h, rd32(g + 0x025F02D4u));
    return h;
}
static uint32_t l7_digest(const u8 *g) { const uint32_t rs = rd32(g + 0x01A557BCu); uint32_t h = mem_digest(g); if (in_guest(rs)) h = hash_bytes(g + rs, 0x400u, h); return h; }
/* ------------------------------------------------------------------------------------------------ 0x42C730 result cache (nce_l730c; docs/NCE_20261121.md section 26)
 * The memo above remembers ONE execution. The player's nodes alternate between a few flag words (host DL: 15 distinct (ebx, [19346DC]) pairs, a key miss on almost every unflagged call), so there
 * the leaf still runs ~0.8 times a call (Vita np20: ~12 us sampled each). The leaf is a pure function (disassembly 0x42C730 / 0x41F620 / 0x4241E0, sa2v_chunkdraw.c cdw_41f620 / cdw_4241e0): it reads its
 * flags word ebx, [25F02D8] bit 80000h + [1A5580C] (the hook branch: never cached), the byte [19346DC], [174B360], [26702E0], the floats [8AF004] / [165DFD4], and the light block rs+258h..2F4h (one-register
 * uploads carry the three neighbouring rs floats in their other lanes); it writes rs+258h..2E8h and uploads registers of VS c40-58 / c70-81 (which ones depends on the flags). So an entry
 * {inputs, block before} -> {block after, the uploaded registers and their values} is the leaf: on a hit the block is stored and the registers set through the front end's own setter (value compare,
 * dirty bits, l730 version: as the uploads). Which registers the leaf uploads is recorded where every upload passes (cdw_866e80 before its same-value skip, and the front end's setters), not inferred
 * from value changes. Not reproduced (as the memo's skip): the leaf's dead frames, EAX / ECX / EDX, the x87 condition bits. nce_l730c=2: the leaf runs; block after, uploaded registers, the other 31-window
 * registers (unchanged), and the rest of the device state + guest caches (digest, the window masked) are compared with what the hit would have stored. */
int sa2v_nce_l730c, sa2v_nce_l3f0c;
extern uint32_t sa2v_d3d9_l7c_cap __attribute__((weak)), sa2v_d3d9_l7c_mask __attribute__((weak)), sa2v_d3d9_l7c_foreign __attribute__((weak));   /* front end: 1 while a leaf execution is being recorded; the registers its uploads name */
#define L7C_BLK 0x9Cu    /* rs+258h .. rs+2F4h (the last 0Ch bytes are read only) */
#define L7C_WR  0x90u    /* rs+258h .. rs+2E8h: what the leaf can write */
#define L7C_SETS 32u    /* x 4 ways x ~850 bytes = 109 KB */
#define L7C_WAYS 4u
typedef uint32_t __attribute__((may_alias, aligned(1))) nce_u32u;
static inline int nce_eq32(const void *a_, const void *b_, unsigned nw) {
    const nce_u32u *a = (const nce_u32u *)a_, *b = (const nce_u32u *)b_;
    for (unsigned i = 0; i < nw; i++) if (a[i] != b[i]) return 0;
    return 1;
}
typedef struct { uint32_t in[11], wmask, stamp; uint8_t rs0[L7C_BLK], rs1[L7C_WR], valid, badseen; float reg[31][4]; } l7c_ent;
static l7c_ent l7c_tab[L7C_SETS][L7C_WAYS];
static struct { uint32_t in[11], set, stamp; uint8_t rec, ver, rs0[L7C_BLK]; l7c_ent *ve; float reg0[31][4]; uint32_t d0, d1; } L7C;
static int l7c_mut = -1;
void sa2v_d3d9_nce_vs_put31(uint32_t mask, const float v[31][4]) __attribute__((weak));
static inline void l7c_cap(uint32_t on) { if (&sa2v_d3d9_l7c_cap) sa2v_d3d9_l7c_cap = on; }
const u8 *sa2v_nce_gmem;
static void l7c_inputs(const u8 *g, uint32_t ebx, uint32_t rs, uint32_t *in) {
    const uint32_t dev = rd32(g + 0x01A557C0u);
    in[0] = ebx; in[1] = rd32(g + 0x025F02D8u) & 0x80000u; in[2] = g[0x019346DCu]; in[3] = rd32(g + 0x0174B360u); in[4] = rd32(g + 0x026702E0u);
    in[5] = rd32(g + 0x008AF004u); in[6] = rd32(g + 0x0165DFD4u); in[7] = rs; in[8] = dev; in[9] = in_guest(dev) && in_guest(rd32(g + dev)) ? rd32(g + rd32(g + dev) + 0xF8u) : 0u; in[10] = 0;
}
static uint32_t l7c_other_digest(const u8 *g, uint32_t rs) {   /* guest caches + the rs object without the light block */
    uint32_t h = mem_digest_ex(g, rs + 0x258u, rs + 0x258u + L7C_WR);   /* (the caches include the rs object: the block the leaf writes is compared by value) */
    h = hash_ex(g, rs, rs + 0x800u, rs + 0x258u, rs + 0x258u + L7C_WR, h);
    h = hash_bytes(g + 0x01AF1900u, 0x100u, h); h = hash_bytes(g + 0x025EFE00u, 0x300u, h); h = hash_bytes(g + 0x01A55780u, 0xD0u, h);
    const uint32_t dev = rd32(g + 0x01A557C0u); if (in_guest(dev)) h = hash_bytes(g + dev, 0x400u, h);
    return h;
}
/* the memo did not skip: 1 = the cache did (the leaf's stores are made here); 0 = run the leaf (recorded when it can be) */
static int l7c_miss(const u8 *g_, uint32_t ebx, uint32_t rs) {
    L7C.rec = 0; L7C.ver = 0; l7c_cap(0);
    if (!sa2v_nce_l730c || sa2v_nce_l730 != 1 || !in_guest(rs) || !sa2v_d3d9_nce_vs_put31 || !&sa2v_d3d9_l7c_cap) return 0;
    NCE_T0();
    u8 *g = (u8 *)(uintptr_t)g_;   /* (the one place NCE stores into guest memory besides the replayed cells: the leaf's own writes) */
#if !defined(__arm__) && !defined(__vita__)
    if (l7c_mut < 0) { const char *e = getenv("SA2V_L7C_MUT"); l7c_mut = e ? atoi(e) : 0; }
#endif
    uint32_t in[11]; l7c_inputs(g, ebx, rs, in);
    uint32_t h = 0x730Cu; for (unsigned i = 0; i < 11; i++) h = hmix(h, (l7c_mut == 2 && i == 0) ? 0u : in[i]);
    { uint32_t x = 0; for (uint32_t o = 0; o < L7C_BLK; o += 4u) x = (x << 1 | x >> 31) ^ rd32(g + rs + 0x258u + o); h = hmix(h, l7c_mut == 3 ? 0u : x); }   /* (the block before is part of the entry's identity: one flags word meets several blocks) */
    const uint32_t set = h & (L7C_SETS - 1u);
    s_st.l7c_look++;
    if (in[9] != 0x00866E80u) { s_st.l7c_why[0]++; NCE_T1(68); return 0; }   /* not the wrapper method the analysis covers */
    l7c_ent *hit = NULL;
    for (unsigned w = 0; w < L7C_WAYS; w++) {
        l7c_ent *e = &l7c_tab[set][w];
        if (!e->valid || !nce_eq32(l7c_mut == 2 ? e->in + 1 : e->in, l7c_mut == 2 ? in + 1 : in, l7c_mut == 2 ? 10u : 11u)) continue;
        if (l7c_mut != 3 && !nce_eq32(e->rs0, g + rs + 0x258u, L7C_BLK / 4u)) continue;
        hit = e; break;
    }
    if (hit) {
        hit->stamp = ++L7C.stamp;
        if (sa2v_nce_l730c == 2) {   /* verify: the leaf runs, compared in l7c_done */
            L7C.ver = 1; L7C.ve = hit; sa2v_d3d9_nce_vs_snap(L7C.reg0);
            if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(2); L7C.d0 = sa2v_d3d9_nce_state_digest(); if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0);
            L7C.d1 = l7c_other_digest(g, rs);
            sa2v_d3d9_l7c_mask = 0; sa2v_d3d9_l7c_foreign = 0; l7c_cap(1);   /* (diagnostic: which registers this execution uploads) */
            NCE_T1(68); return 0;
        }
        memcpy(g + rs + 0x258u, hit->rs1, L7C_WR);
        sa2v_d3d9_nce_vs_put31(hit->wmask, hit->reg);
        memcpy(L7.rs, g + rs + 0x258u, sizeof L7.rs); L7.ver = sa2v_d3d9_nce_lver; L7.key = L7.pend_key; L7.valid = 1;   /* (the memo continues from this execution) */
        s_st.l7c_hit++;
        NCE_T1(68); return 1;
    }
    /* record this execution */
    memcpy(L7C.in, in, sizeof in); memcpy(L7C.rs0, g + rs + 0x258u, L7C_BLK); L7C.set = set; sa2v_d3d9_l7c_mask = 0; sa2v_d3d9_l7c_foreign = 0; L7C.rec = 1; l7c_cap(1);
    NCE_T1(68); return 0;
}
static void l7c_done(const u8 *g, uint32_t rs) {
    l7c_cap(0);
    if (L7C.ver) {
        L7C.ver = 0;
        const l7c_ent *e = L7C.ve; float now[31][4]; sa2v_d3d9_nce_vs_snap(now);
        int bad_rs = memcmp(g + rs + 0x258u, e->rs1, L7C_WR) != 0, bad_reg = 0;
        const uint32_t up_now = sa2v_d3d9_l7c_mask;
        for (unsigned i = 0; i < 31; i++) if (memcmp(now[i], (e->wmask >> i & 1u) ? e->reg[i] : L7C.reg0[i], 16)) {
            bad_reg = 1;
            if (e->wmask >> i & 1u) { s_st.l7c_d_wr++; s_st.l7c_d_mwr |= 1u << i; } else { s_st.l7c_d_unwr++; s_st.l7c_d_munwr |= 1u << i; }
            if (!s_st.l7c_d_first[0]) { uint32_t *f = s_st.l7c_d_first; f[0] = 1u + i; f[1] = e->wmask; f[2] = up_now; f[3] = e->in[0] | e->in[2] << 16; memcpy(f + 4, (e->wmask >> i & 1u) ? e->reg[i] : L7C.reg0[i], 8); memcpy(f + 6, now[i], 8); }
        }
        if (up_now & ~e->wmask) { s_st.l7c_d_more++; s_st.l7c_d_mmore |= up_now & ~e->wmask; }
        if (e->wmask & ~up_now) { s_st.l7c_d_less++; s_st.l7c_d_mless |= e->wmask & ~up_now; }
        if (sa2v_d3d9_l7c_foreign) s_st.l7c_d_thr++;
        if (bad_reg && !e->badseen) { ((l7c_ent *)(uintptr_t)e)->badseen = 1; s_st.l7c_d_ents++; }
        if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(2);
        const int bad_o = sa2v_d3d9_nce_state_digest() != L7C.d0 || l7c_other_digest(g, rs) != L7C.d1;
        if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0);
        if (bad_rs || bad_reg || bad_o) { s_st.l7c_vbad++; s_st.l7c_vwhy[0] += (uint32_t)bad_rs; s_st.l7c_vwhy[1] += (uint32_t)bad_reg; s_st.l7c_vwhy[2] += (uint32_t)bad_o; } else s_st.l7c_vok++;
        return;
    }
    if (!L7C.rec) return;
    L7C.rec = 0;
    if (sa2v_d3d9_l7c_foreign || !in_guest(rs) || rs != L7C.in[7]) { s_st.l7c_why[1]++; return; }
    l7c_ent *v = &l7c_tab[L7C.set][0];
    for (unsigned w = 0; w < L7C_WAYS; w++) { l7c_ent *e = &l7c_tab[L7C.set][w]; if (!e->valid) { v = e; break; } if (e->stamp < v->stamp) v = e; }
    if (v->valid) s_st.l7c_evict++;
    v->badseen = 0;
    memcpy(v->in, L7C.in, sizeof v->in); memcpy(v->rs0, L7C.rs0, L7C_BLK); memcpy(v->rs1, g + rs + 0x258u, L7C_WR);
    v->wmask = sa2v_d3d9_l7c_mask; sa2v_d3d9_nce_vs_snap(v->reg); v->stamp = ++L7C.stamp; v->valid = 1;
#if !defined(__arm__) && !defined(__vita__)
    if (l7c_mut == 1 && v->wmask) { unsigned i = 0; while (!(v->wmask >> i & 1u)) i++; v->reg[i][1] += 1.0f; }   /* mutant: a wrong recorded register lane */
    if (l7c_mut == 4) v->wmask &= v->wmask - 1u;                                                                   /* mutant: one uploaded register not recorded */
#endif
    s_st.l7c_rec++;
}
static int l730_dec_i(nce_ctx *c, uint32_t ebx) {
    if (!sa2v_nce_l730 || (c->mode != NCE_SERVE && c->mode != NCE_PASS) || !&sa2v_d3d9_nce_lver) return 0;
    s_st.l7_calls++;
    const u8 *g = s_g;
    L7.verify = 0; L7C.rec = 0; L7C.ver = 0; l7c_cap(0);
    if ((rd32(g + 0x025F02D8u) & 0x80000u) && rd32(g + 0x01A5580Cu)) { s_st.l7_why[0]++; L7.valid = 0; return 0; }   /* the hook branch: never memoised */
    const uint32_t key = l7_key(g, ebx), rs = rd32(g + 0x01A557BCu);
    L7.pend_key = key;
    if (!L7.valid || key != L7.key) { s_st.l7_why[1]++; return l7c_miss(g, ebx, rs); }
    if (!in_guest(rs) || !nce_eq32(g + rs + 0x258u, L7.rs, sizeof L7.rs / 4u) || sa2v_d3d9_nce_lver != L7.ver || !sa2v_d3d9_nce_vs_consistent(g + rs + 0x258u)) { s_st.l7_why[2]++; return l7c_miss(g, ebx, rs); }   /* (the registers: the front end counts every value change in the window since the leaf ran, instead of comparing 31 registers) */
    if (sa2v_nce_l730 == 2) {
#if !defined(__arm__) && !defined(__vita__)
        { extern void sa2v_d3d9_nce_dbg_save(void); sa2v_d3d9_nce_dbg_save(); }
#endif
        L7.verify = 1; L7.d0 = sa2v_d3d9_nce_state_digest(); L7.d1 = l7_digest(g); return 0; }
    s_st.l7_skip++;
    return 1;
}
static void l730_done_i(nce_ctx *c, int ran) {
    (void)c;
    if (!sa2v_nce_l730 || !ran) return;
    const u8 *g = s_g; const uint32_t rs = rd32(g + 0x01A557BCu);
    if (L7.verify) {
        if (sa2v_d3d9_nce_state_digest() == L7.d0 && l7_digest(g) == L7.d1) s_st.l7_vok++;
        else { s_st.l7_vbad++;
#if !defined(__arm__) && !defined(__vita__)
            if (getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 8) fprintf(stderr, "NCEDBG l730 verify: leaf changed state (device %s caches %s)\n", sa2v_d3d9_nce_state_digest() == L7.d0 ? "equal" : "CHANGED", l7_digest(g) == L7.d1 ? "equal" : "CHANGED"); { extern void sa2v_d3d9_nce_dbg_diff(void); sa2v_d3d9_nce_dbg_diff(); const uint32_t rs_ = rd32(g + 0x01A557BCu); fprintf(stderr, "  rs+258: %08x %08x %08x %08x | ebx-key inputs: 174b360=%x 26702e0=%x 19346dc=%x\n", rd32(g+rs_+0x258u), rd32(g+rs_+0x25Cu), rd32(g+rs_+0x260u), rd32(g+rs_+0x264u), rd32(g+0x0174B360u), g[0x026702E0u], g[0x019346DCu]); } }
#endif
        }
        L7.verify = 0;
    }
    if (L7C.rec || L7C.ver) l7c_done(g, rs);
    if (!in_guest(rs)) { L7.valid = 0; return; }
    memcpy(L7.rs, g + rs + 0x258u, sizeof L7.rs); L7.ver = sa2v_d3d9_nce_lver;
    L7.key = L7.pend_key; L7.valid = 1;
}

uint32_t sa2v_d1_wlog[8], sa2v_d1_wsrc[4]; float sa2v_d1_wv[4][8];
uint32_t sa2v_d1_l7[8]; extern int sa2v_d1_cap __attribute__((weak));   /* D1 debug: [0] 0x42C730 sites of the call in flight, [1] last ebx, [2] skipped, [3] l730 inputs hash, [4] rs+0..400h hash at the site */
int sa2v_nce_l730_dec(nce_ctx *c, uint32_t ebx) { NCE_T0(); const int r = l730_dec_i(c, ebx);
#if !defined(__arm__) && !defined(__vita__)
    if (&sa2v_d1_cap && sa2v_d1_cap && sa2v_nce_gmem) { const u8 *g = sa2v_nce_gmem; const uint32_t rs = rd32(g + 0x01A557BCu); uint32_t in[11]; l7c_inputs(g, ebx, rs, in); sa2v_d1_l7[0]++; sa2v_d1_l7[1] = ebx; sa2v_d1_l7[2] += (uint32_t)r; sa2v_d1_l7[3] = hash_bytes((const u8 *)in, sizeof in, 1u); sa2v_d1_l7[4] = hash_bytes(g + rs, 0x400u, 1u); for (unsigned i = 0; i < 3; i++) sa2v_d1_l7[5 + i] = in[2 + i]; }
#endif
    NCE_T1(28); return r; }
void sa2v_nce_l730_done(nce_ctx *c, int ran) { NCE_T0(); l730_done_i(c, ran); NCE_T1(29); }

/* ------------------------------------------------------------------------------------------------ leaf memo (0x42C4D0, then 0x42CA20 / 0x42C3F0)
 * Output-compare memo, same recipe as l730: a leaf is a function of a list of input words (the guest pointer chain it reads, its argument bits, the globals it consults) and of
 * the state it overwrites (its footprint: guest cells + the front end registers). If the inputs equal the last execution's and the footprint holds exactly what that execution
 * left, running it again would store the same values and every wrapper cache compare would skip the COM call: the leaf is skipped. nce_l4d0=2 runs it anyway and compares the
 * device-state digest and the guest caches. */
#define LM_IN 24
#define LM_FP 0x140
typedef struct { uint32_t a, n; } lm_reg;
typedef struct {
    uint32_t in[LM_IN], pin[LM_IN], nin, pnin, valid, verify, d0, d1, nfp, r4[4];
    uint8_t fp[LM_FP]; uint32_t dev[34]; uint32_t rsv[16]; float vsv[4][4]; float vrow[6][4], prow[4][4]; uint16_t vidx[6], pidx[4]; uint32_t nv, np;
} lm_t;
static lm_t LM[8];
/* CA20: the render states its blend routines set (device rs indices; filled from the verify diffs) */
static const uint16_t k_ca20_rs[] = { 14, 15, 20, 23, 27 };
#define K_CA20_NRS 5u
static const uint16_t k_3f0_vs[] = { 66 };   /* 0x42C3F0: the ambient / material colour register c66 */
#define K_3F0_NVS 1u
static unsigned lm_regs(unsigned w, const u8 *g, lm_reg *r) {
    if (w == NCE_LM_CA20) {
        const uint32_t dev = rd32(g + 0x01A557C0u);
        if (!in_guest(dev)) return 0;
        r[0].a = 0x025EFE50u; r[0].n = 4u;        /* the blend-mode cache */
        r[1].a = dev + 0x300u; r[1].n = 0x100u;   /* the wrapper's SetRenderState caches */
        return 2;
    }
    if (w == NCE_LM_56 || w == NCE_LM_4244) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        if (!in_guest(rs)) return 0;
        if (w == NCE_LM_56) { r[0].a = rs + 0x5E8u; r[0].n = 4u; r[1].a = rs + 0x3E8u; r[1].n = 0x40u; return 2; }
        r[0].a = rs + 0x3E8u; r[0].n = 0x100u; return 1;   /* the four 64-byte matrix slots */
    }
    if (w == NCE_LM_3F0) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        if (!in_guest(rs)) return 0;
        r[0].a = 0x025EFFD0u; r[0].n = 0x10u;     /* the colour accumulators (clamped in place by the 0x10 path) */
        r[1].a = rs + 0x308u; r[1].n = 0x10u;     /* the render-state object's ambient colour, slot 0 */
        return 2;
    }
    if (w != NCE_LM_4D0) return 0;
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (!in_guest(rs) || !in_guest(dev)) return 0;
    r[0].a = 0x01934768u; r[0].n = 0x20u;      /* the texture-stage record */
    r[1].a = rs + 0x620u; r[1].n = 0x20u;      /* the render-state object's texture-stage keys + texture */
    r[2].a = dev + 0xF8u; r[2].n = 8u;        /* the wrapper's SetTexture caches, stages 0 / 1 */
    r[3].a = dev + 0x138u; r[3].n = 0x38u;    /* its SetSamplerState caches, stages 0 / 1 */
    r[4].a = dev + 0x374u; r[4].n = 4u;       /* the cache-valid flag */
    r[5].a = 0x01AF1960u; r[5].n = 4u;        /* the front end's texture-enable flags */
    return 6;
}
/* the leaf's input words (0 = the memo does not apply to this call) */
static const uint32_t k_gw[] = { 0x01A55844u, 0x01A55798u, 0x025EFE48u, 0x025F02D8u, 0x025F0264u, 0x025F0268u, 0x025F02D4u, 0x01A55838u, 0x01A5583Cu, 0x01AEDE08u, 0x01A557BCu, 0x01934768u,
                                 0x01A55840u, 0x019346DCu, 0x01A5570Au, 0x01A55830u, 0x025EFE50u, 0x025F0028u };
int sa2v_cf_direct_ok(const void *memory) __attribute__((weak));
static unsigned lm_inputs(unsigned w, const u8 *g, uint32_t eax, uint32_t arg, uint32_t *in) {
    if (w == NCE_LM_CA20) {
        unsigned n = 0;
        in[n++] = arg & 0xFFu; in[n++] = g[0x01A55832u] | (uint32_t)g[0x01A55833u] << 8;
        const uint32_t tp = rd32(g + 0x01A55840u);
        in[n++] = tp ? (in_guest(tp) ? rd32(g + tp) : 0xFFFFFFFFu) : 0u;
        in[n++] = rd32(g + 0x025F0264u); in[n++] = rd32(g + 0x025F02D8u); in[n++] = rd32(g + 0x01A557BCu); in[n++] = rd32(g + 0x01A557C0u);
        in[n++] = rd32(g + 0x025EFE48u); in[n++] = rd32(g + 0x01A55830u); in[n++] = rd32(g + 0x025F0268u); in[n++] = rd32(g + 0x025F02D4u); in[n++] = rd32(g + 0x01A55838u); in[n++] = rd32(g + 0x01A5583Cu);
        return n;
    }
    if (w == NCE_LM_56) {   /* 0x56E4D0 (full): c155 <- 1.0, PS c0 <- [8AF004], rs+5E8h <- 0, VS c160-163 <- rs+3E8h */
        if (!sa2v_cf_direct_ok || !sa2v_cf_direct_ok(g)) return 0;
        const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u); if (!in_guest(rs) || !in_guest(dev)) return 0;
        unsigned n = 0; in[n++] = rd32(g + 0x008AF004u); in[n++] = rs; in[n++] = dev;
        for (uint32_t o = 0; o < 0x40u; o += 4u) in[n++] = rd32(g + rs + 0x3E8u + o);
        return n;
    }
    if (w == NCE_LM_4244) {   /* 0x424480 (arg, slot = ebx, matrix = edx): rs+3E8h + 64 * slot <- transposed matrix, VS + PS c(A0h + 4 * slot) <- it, VS c8Ch <- arg + 0.5 (slot 0) */
        const uint32_t slot = arg & 0xFFu, a = arg >> 8; if (a > 2u || slot > 3u || !in_guest(eax) || !sa2v_cf_direct_ok || !sa2v_cf_direct_ok(g)) return 0;
        const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u); if (!in_guest(rs) || !in_guest(dev)) return 0;
        unsigned n = 0; in[n++] = arg; in[n++] = rs; in[n++] = dev;
        for (uint32_t o = 0; o < 0x40u; o += 4u) in[n++] = rd32(g + eax + o);
        return n;
    }
    if (w == NCE_LM_3F0) {   /* eax = the chunk pointer (esi) */
        if (!in_guest(eax)) return 0;
        const uint32_t dev = rd32(g + 0x01A557C0u); if (!in_guest(dev)) return 0;
        const uint32_t vt = rd32(g + dev); if (!in_guest(vt)) return 0;
        unsigned n = 0;
        in[n++] = arg; in[n++] = (uint32_t)*(const uint16_t *)(const void *)(g + eax) | (uint32_t)*(const uint16_t *)(const void *)(g + eax + 2u) << 16;
        in[n++] = rd32(g + 0x025F02D8u);
        for (uint32_t o = 0; o < 0x10u; o += 4u) in[n++] = rd32(g + 0x025EFFD0u + o);
        in[n++] = rd32(g + 0x01A557BCu); in[n++] = dev; in[n++] = rd32(g + vt + 0xF4u);
        return n;
    }
    (void)k_gw;
    if (w != NCE_LM_4D0) return 0;
    const uint32_t id = eax & 0x1FFFu;
    const uint32_t p0 = rd32(g + 0x02670544u); if (!in_guest(p0)) return 0;
    const uint32_t q = rd32(g + p0 + 0x20u); if (!in_guest(q)) return 0;
    const uint32_t base = rd32(g + q); if (!in_guest(base)) return 0;
    const uint32_t ent = base + id * 12u, ta = rd32(g + ent + 8u); if (!in_guest(ta)) return 0;
    const uint32_t tx = rd32(g + ta + 0x0Cu); if (!in_guest(tx)) return 0;
    const uint32_t f = rd32(g + tx + 0x1Cu), tw = rd32(g + tx + 0x20u); if (!in_guest(tw)) return 0;
    const uint32_t ti = (f & 0x8000u) ? rd32(g + ta + 8u) : 0xFFFFFFFFu;
    const uint32_t tl = rd32(g + 0x01A55790u), dev = rd32(g + 0x01A557C0u);
    if (!in_guest(dev)) return 0;
    const uint32_t vt = rd32(g + dev); if (!in_guest(vt)) return 0;
    uint32_t tex2 = 0;
    if (ti != 0xFFFFFFFFu && tl) { if (!in_guest(tl + 4u * ti)) return 0; tex2 = rd32(g + tl + 4u * ti); if (tex2 && !in_guest(tex2)) return 0; }
    unsigned n = 0;
    in[n++] = id | (arg & 0xF000u) << 16; in[n++] = ent; in[n++] = ta; in[n++] = tx; in[n++] = f; in[n++] = tw; in[n++] = ti;
    in[n++] = rd32(g + 0x01A557A4u); in[n++] = rd32(g + 0x01A557A8u); in[n++] = rd32(g + 0x01A557ACu); in[n++] = rd32(g + 0x01A557B0u); in[n++] = rd32(g + 0x01A557B4u);
    in[n++] = rd32(g + 0x01A557BCu); in[n++] = dev; in[n++] = rd32(g + vt + 0xECu); in[n++] = rd32(g + tw + 0x0Cu);
    in[n++] = tl; in[n++] = tex2; in[n++] = tex2 ? rd32(g + tex2 + 0x0Cu) : 0u;
    return n;
}
/* the constant registers a leaf writes (from its inputs: the slot of 0x424480) */
static void lm_rows(unsigned w, lm_t *L) {
    L->nv = L->np = 0;
    if (w == NCE_LM_56) { L->vidx[0] = 155; L->vidx[1] = 160; L->vidx[2] = 161; L->vidx[3] = 162; L->vidx[4] = 163; L->nv = 5; L->pidx[0] = 0; L->np = 1; }
    else { const unsigned slot = L->pin[0] & 0xFFu; for (unsigned i = 0; i < 4; i++) { L->vidx[i] = (uint16_t)(0xA0u + 4u * slot + i); L->pidx[i] = (uint16_t)(0xA0u + 4u * slot + i); } L->nv = L->np = 4; if (!slot) L->vidx[L->nv++] = 0x8C; }
}
static int lm_dev_eq(unsigned w, const lm_t *L) {
    if (w == NCE_LM_4D0) return sa2v_d3d9_nce_samp_eq(L->dev);
    if (w == NCE_LM_CA20) return sa2v_d3d9_nce_rs_eq(k_ca20_rs, K_CA20_NRS, L->rsv);
    if (w == NCE_LM_3F0) return sa2v_d3d9_nce_vsf_eq(k_3f0_vs, K_3F0_NVS, L->vsv);
    if (w == NCE_LM_4244) return sa2v_d3d9_nce_vsf_eq(L->vidx, L->nv, L->vrow) && sa2v_d3d9_nce_psf_eq(L->pidx, L->np, L->prow);
    if (w == NCE_LM_56) {   /* c155 and PS c0 take their y / z / w lanes from dead stack words (the leaf uploads 4 floats from a 1-float cell): only lane x is compared */
        float v[6][4], p[4][4]; sa2v_d3d9_nce_vsf_snap(L->vidx, L->nv, v); sa2v_d3d9_nce_psf_snap(L->pidx, L->np, p);
        v[0][1] = v[0][2] = v[0][3] = 0; p[0][1] = p[0][2] = p[0][3] = 0;
        return nce_eq32(v, L->vrow, L->nv * 4u) && nce_eq32(p, L->prow, L->np * 4u);
    }
    return 1;
}
static void lm_dev_snap(unsigned w, lm_t *L) {
    if (w == NCE_LM_4D0) sa2v_d3d9_nce_samp_snap(L->dev);
    else if (w == NCE_LM_CA20 && K_CA20_NRS) sa2v_d3d9_nce_rs_snap(k_ca20_rs, K_CA20_NRS, L->rsv);
    else if (w == NCE_LM_3F0) sa2v_d3d9_nce_vsf_snap(k_3f0_vs, K_3F0_NVS, L->vsv);
    else if (w == NCE_LM_56 || w == NCE_LM_4244) { lm_rows(w, L); sa2v_d3d9_nce_vsf_snap(L->vidx, L->nv, L->vrow); sa2v_d3d9_nce_psf_snap(L->pidx, L->np, L->prow); if (w == NCE_LM_56) { L->vrow[0][1] = L->vrow[0][2] = L->vrow[0][3] = 0; L->prow[0][1] = L->prow[0][2] = L->prow[0][3] = 0; } }
}
#if !defined(__arm__) && !defined(__vita__)
/* host debug (SA2V_NCE_DBG): the guest words a leaf changed (the regions the digests cover, + rs / wrapper objects) */
static uint8_t lm_dbg_buf[0x20000]; static uint32_t lm_dbg_ranges[16][2]; static unsigned lm_dbg_n;
static void lm_dbg_rng(const u8 *g, uint32_t a, uint32_t n, unsigned *k, uint32_t *o) { (void)g; lm_dbg_ranges[*k][0] = a; lm_dbg_ranges[*k][1] = n; (*k)++; (void)o; }
static void lm_dbg_save(const u8 *g) {
    if (!getenv("SA2V_NCE_DBG")) return;
    unsigned k = 0; uint32_t o = 0; const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    for (unsigned i = 0; i < sizeof MR / sizeof MR[0]; i++) lm_dbg_rng(g, MR[i].lo, MR[i].hi - MR[i].lo, &k, &o);
    lm_dbg_rng(g, 0x01AF1900u, 0x100u, &k, &o); lm_dbg_rng(g, 0x01A55780u, 0xD0u, &k, &o); lm_dbg_rng(g, 0x025EFE00u, 0x300u, &k, &o);
    if (in_guest(rs)) lm_dbg_rng(g, rs, 0x800u, &k, &o);
    if (in_guest(dev)) lm_dbg_rng(g, dev, 0x400u, &k, &o);
    lm_dbg_n = k;
    for (unsigned i = 0; i < k && o + lm_dbg_ranges[i][1] <= sizeof lm_dbg_buf; i++) { memcpy(lm_dbg_buf + o, g + lm_dbg_ranges[i][0], lm_dbg_ranges[i][1]); o += lm_dbg_ranges[i][1]; }
}
static void lm_dbg_diff(const u8 *g, unsigned w) {
    static unsigned shown; uint32_t o = 0; unsigned n = 0;
    if (shown++ > 12) return;
    fprintf(stderr, "NCEDBG lm%u guest diffs:", w);
    for (unsigned i = 0; i < lm_dbg_n; i++) { for (uint32_t a = 0; a + 4 <= lm_dbg_ranges[i][1]; a += 4) { uint32_t was, now; memcpy(&was, lm_dbg_buf + o + a, 4); memcpy(&now, g + lm_dbg_ranges[i][0] + a, 4); if (was != now && n++ < 16) fprintf(stderr, " %08x:%x->%x", lm_dbg_ranges[i][0] + a, was, now); } o += lm_dbg_ranges[i][1]; }
    fprintf(stderr, "\n");
}
#endif
static uint32_t lm_digest(const u8 *g) { uint32_t h = mem_digest(g); h = hash_bytes(g + 0x01AF1900u, 0x100u, h); h = hash_bytes(g + 0x025EFE00u, 0x300u, h); h = hash_bytes(g + 0x01A55780u, 0xC0u, h); h = hash_bytes(g + 0x01A55844u, 0x0Cu, h);   /* ([1A55840] is replayed, not compared) */ const uint32_t dev = rd32(g + 0x01A557C0u); if (in_guest(dev)) h = hash_bytes(g + dev, 0x400u, h); const uint32_t rs_ = rd32(g + 0x01A557BCu); if (in_guest(rs_)) h = hash_bytes(g + rs_ + 0x3E0u, 0x210u, h); return h; }
#if !defined(__arm__) && !defined(__vita__)
static uint32_t lm_rsm[8][8], lm_vsm[8][8], lm_psm[8][8]; static int lm_rsdbg = -1;
#endif

/* nce_ca20n: 0x42CA20 (the blend leaf) is a no-op when its three wrapper SetRenderState calls (0x420480: states 7, 8, 9) all hit the wrapper's cache (0x869070: cache enabled, state not invalidated, same value) and the
 * routine it ends in (0x42C030 / 0x42C170 / 0x42C0A0, chosen from the argument byte, [25F0264] and the material pointer) returns at its first test ([1A55831] == 1 or [25EFE50] already that routine's mode). Nothing is
 * stored then, registers it saves are restored: the leaf can be skipped without any snapshot. 1 = skip, 0 = run it (also whenever a precondition is not as modelled). nce_ca20n=2: run it anyway and compare the device state
 * and the guest caches (lm verify). */
int sa2v_nce_ca20n;
static uint32_t ca20_tab(const u8 *g, uint32_t key) { for (uint32_t o = 0; o < 80u; o += 8u) if (rd32(g + 0x0174BBF0u + o) == key) return rd32(g + 0x0174BBF4u + o); return 0u; }
static int ca20_noop(const u8 *g, uint32_t arg) {
    const uint32_t bl = arg & 0xFFu, dev = rd32(g + 0x01A557C0u);
    if (!in_guest(dev) || !g[dev + 0x374u]) return 0;
    const uint32_t vt = rd32(g + dev);
    if (!in_guest(vt) || rd32(g + vt + 0x5Cu) != 0x00869070u) return 0;
    const uint32_t ebp = (g[0x01A55832u] || (bl & 0x88u)) ? 1u : 0u, G = rd32(g + 0x025F0264u);
    const uint32_t esi = (G >> 11) & 7u, edi = g[0x01A55833u] == 1u ? 3u : ((G >> 8) & 7u);
    const uint32_t v[3] = { ebp == 1u, ca20_tab(g, esi), ca20_tab(g, edi) };
    for (unsigned i = 0; i < 3; i++) { const uint32_t st = 7u + i; if (g[dev + 0x35Cu + st] || rd32(g + dev + 0x300u + 4u * st) != v[i]) return 0; }
    if (g[0x01A55831u] == 1u) return 1;
    const uint32_t mode = rd32(g + 0x025EFE50u);
    if (!ebp) return mode == 0u;
    const uint32_t mp = rd32(g + 0x01A55840u);
    const int c170 = (bl & 0x80u) || (G & 0x3800u) == 0x800u || (G & 0x700u) == 0x100u || !mp || !in_guest(mp) || rd32(g + mp) != 0xEu;
    return c170 ? mode == 2u : mode == 1u;
}

/* nce_lfn: the two constant-upload leaves of a strip group, 0x56E4D0 and 0x424480 (slot 0), are no-ops when the front end already holds what they would upload. 0x56E4D0: VS c155.x = 1.0, PS c0.x = [8AF004] (quieted; the other lanes
 * of both registers are dead stack words the game never reads), [rs+5E8h] = 0, VS c160-163 = the 16 floats at rs+3E8h. 0x424480 (arg = a << 8 | slot, matrix at eax): T = the matrix transposed with every word quieted (x87 load / store),
 * [rs+3E8h+64 slot] = T, VS and PS c(A0h + 4 slot).. = T, and for slot 0 VS c8Ch = { (float)(a + 0.5), T[0], T[1], T[2] }. The leaves' stack cells are dead (chunk_fuse's verify proves it). nce_lfn=2: the leaf runs anyway, device
 * state + guest caches (+ the rs block) are compared. */
int sa2v_nce_lfn;
static uint32_t nq(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
static int l56_noop(const u8 *g) {
    const uint32_t rs = rd32(g + 0x01A557BCu);
    if (!in_guest(rs) || !sa2v_cf_direct_ok || !sa2v_cf_direct_ok(g) || rd32(g + rs + 0x5E8u)) return 0;
    return sa2v_d3d9_nce_lane_eq(0, 0x9Bu, 0, 0x3F800000u) && sa2v_d3d9_nce_lane_eq(1, 0, 0, nq(rd32(g + 0x008AF004u))) && sa2v_d3d9_nce_vsrows_eq(0xA0u, 4, g + rs + 0x3E8u);
}
static int l4244_noop(const u8 *g, uint32_t mtx, uint32_t arg) {
    const uint32_t slot = arg & 0xFFu, a = arg >> 8, rs = rd32(g + 0x01A557BCu);
    if (a > 2u || slot > 3u || !in_guest(rs) || !in_guest(mtx) || !sa2v_cf_direct_ok || !sa2v_cf_direct_ok(g)) return 0;
    uint32_t T[16];
    for (uint32_t k = 0; k < 4; k++) for (uint32_t j = 0; j < 4; j++) T[4 * k + j] = nq(rd32(g + mtx + 16u * j + 4u * k));
    if (!nce_eq32(g + rs + 0x3E8u + (slot << 6), T, 16u) || !sa2v_d3d9_nce_vsrows_eq(0xA0u + 4u * slot, 4, T) || !sa2v_d3d9_nce_psrows_eq(0xA0u + 4u * slot, 4, T)) return 0;
    if (slot == 0) { const float f = (float)((double)(int32_t)a + 0.5); uint32_t c[4]; memcpy(&c[0], &f, 4); c[1] = T[0]; c[2] = T[1]; c[3] = T[2]; if (!sa2v_d3d9_nce_vsrows_eq(0x8Cu, 1, c)) return 0; }
    return 1;
}
/* ------------------------------------------------------------------------------------------------ 0x42C3F0 result cache (nce_l3f0c; docs/NCE_20261121.md section 26)
 * 0x42C3F0 (ecx -> the material chunk's colour words, [esp+4] = the chunk flags): bit 0 of the flags clear = nothing. Else the colour dword is { w1 low, w0 high, w0 low, w1 high } bytes; by the byte
 * [25F02D8]: bit 10h = the four accumulators [25EFFD0..] clamped IN PLACE and packed; else bit 20h = the colour unpacked, the accumulators added (x87 at the current precision), clamped, packed; else the
 * dword itself; then 0x41F4E0(eax = 4): the dword unpacked to four floats -> rs+308h..318h and ONE register upload VS c66 <- rs+308h through the wrapper's +F4h (0x866E30). So {w0, w1, the flag bits,
 * the accumulators, the precision} -> {the 16 bytes at rs+308h = c66} is the leaf (sa2v_chunkfuse.c cf_r42c3f0, sa2v_chunkdraw.c cdw_41f4e0; conversions difftested there). An entry is made only
 * when the execution left the accumulators as they were (bit 10h writes them back clamped: such a call is cached only if they already were). Hit: rs+308h..318h stored, c66 set through the front end's
 * setter. Not reproduced: the leaf's frames (it rewrites its own argument bytes: dead after the call), EAX / ECX / EDX, the x87 condition bits. nce_l3f0c=2: the leaf runs and is compared. */
#define L3C_N 128u
typedef struct { uint32_t in[8]; uint32_t out[4]; uint8_t valid; } l3c_ent;
static l3c_ent l3c_tab[L3C_N];
static struct { uint32_t in[8], slot, d0, d1, r4[4]; uint8_t rec, ver; l3c_ent *ve; } L3C;
static int l3c_mut = -1;
const void *sa2v_nce_cur_state;   /* the 0x42D500 call's register state (for the x87 precision bit) */
int sa2v_n29_pc24(const void *state) __attribute__((weak));
void sa2v_d3d9_nce_vs_put(unsigned reg, const void *v16) __attribute__((weak));
static int l3c_inputs(const u8 *g, uint32_t ptr, uint32_t arg, uint32_t *in) {
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (!in_guest(ptr) || !in_guest(rs) || !in_guest(dev) || !in_guest(rd32(g + dev)) || rd32(g + rd32(g + dev) + 0xF4u) != 0x00866E30u || !sa2v_n29_pc24 || !sa2v_nce_cur_state) return 0;
    const uint32_t al = g[0x025F02D8u] & 0x30u;
    uint16_t w0, w1; memcpy(&w0, g + ptr, 2); memcpy(&w1, g + ptr + 2u, 2);
    in[0] = (uint32_t)w0 | (uint32_t)w1 << 16; in[1] = al | (uint32_t)(sa2v_n29_pc24(sa2v_nce_cur_state) != 0) << 8; in[2] = rs; in[3] = dev;
    for (unsigned k = 0; k < 4; k++) in[4 + k] = al ? rd32(g + 0x025EFFD0u + 4u * k) : 0u;
    return 1;
}
static uint32_t l3c_other_digest(const u8 *g, uint32_t rs) {   /* the guest caches (they include the rs object) and the rs / wrapper objects, without the 16 bytes the leaf writes */
    uint32_t h = mem_digest_ex(g, rs + 0x308u, rs + 0x318u);
    h = hash_ex(g, rs, rs + 0x800u, rs + 0x308u, rs + 0x318u, h);
    h = hash_bytes(g + 0x01AF1900u, 0x100u, h); h = hash_bytes(g + 0x025EFE00u, 0x300u, h); h = hash_bytes(g + 0x01A55780u, 0xD0u, h);
    const uint32_t dev = rd32(g + 0x01A557C0u); if (in_guest(dev)) h = hash_bytes(g + dev, 0x400u, h);
    return h;
}
static int l3c_dec(const u8 *g_, uint32_t ptr, uint32_t arg, const uint32_t *r4) {
    L3C.rec = 0; L3C.ver = 0;
    if (!(arg & 1u) || !sa2v_d3d9_nce_vs_put) return 0;
    NCE_T0();
    u8 *g = (u8 *)(uintptr_t)g_;
#if !defined(__arm__) && !defined(__vita__)
    if (l3c_mut < 0) { const char *e = getenv("SA2V_L3C_MUT"); l3c_mut = e ? atoi(e) : 0; }
#endif
    uint32_t in[8];
    s_st.l3c_look++;
    if (!l3c_inputs(g, ptr, arg, in)) { s_st.l3c_why[0]++; NCE_T1(75); return 0; }
    uint32_t h = 0x3F0Cu; for (unsigned i = 0; i < 8; i++) h = hmix(h, (l3c_mut == 2 && i >= 4) ? 0u : in[i]);
    l3c_ent *e = &l3c_tab[h & (L3C_N - 1u)];
    if (e->valid && nce_eq32(e->in, in, l3c_mut == 2 ? 4u : 8u)) {
        if (sa2v_nce_l3f0c == 2) {
            L3C.ver = 1; L3C.ve = e; memcpy(L3C.in, in, sizeof in); memcpy(L3C.r4, r4, 16);
            if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(3); L3C.d0 = sa2v_d3d9_nce_state_digest(); if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0);
            L3C.d1 = l3c_other_digest(g, in[2]);
#if !defined(__arm__) && !defined(__vita__)
            if (getenv("SA2V_NCE_DBG")) { extern void sa2v_d3d9_nce_dbg_save(void); sa2v_d3d9_nce_dbg_save(); lm_dbg_save(g); }
#endif
            NCE_T1(75); return 0;
        }
        memcpy(g + in[2] + 0x308u, e->out, 16);
        sa2v_d3d9_nce_vs_put(66u, e->out);
        s_st.l3c_hit++;
        NCE_T1(75); return 1;
    }
    memcpy(L3C.in, in, sizeof in); L3C.slot = h & (L3C_N - 1u); L3C.rec = 1;
    NCE_T1(75); return 0;
}
static void l3c_done(const u8 *g, const uint32_t *r4) {
    const uint32_t rs = L3C.in[2];
    int acc_same = 1; for (unsigned k = 0; k < 4; k++) if ((L3C.in[1] & 0x30u) && rd32(g + 0x025EFFD0u + 4u * k) != L3C.in[4 + k]) acc_same = 0;
    if (L3C.ver) {
        L3C.ver = 0;
        const l3c_ent *e = L3C.ve;
        const int bad_rs = memcmp(g + rs + 0x308u, e->out, 16) != 0, bad_reg = !sa2v_d3d9_nce_vsrows_eq(66u, 1u, e->out), bad_acc = !acc_same || memcmp(L3C.r4, r4, 16);
        if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(3);
        const int bad_od = sa2v_d3d9_nce_state_digest() != L3C.d0, bad_om = l3c_other_digest(g, rs) != L3C.d1, bad_o = bad_od || bad_om;
        if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0);
#if !defined(__arm__) && !defined(__vita__)
        if (bad_o && getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 4) { fprintf(stderr, "NCEDBG l3c verify other: device %s memory %s\n", bad_od ? "CHANGED" : "equal", bad_om ? "CHANGED" : "equal"); lm_dbg_diff(g, NCE_LM_3F0); { extern void sa2v_d3d9_nce_dbg_diff(void); sa2v_d3d9_nce_dbg_diff(); } } }
#endif
        if (bad_rs || bad_reg || bad_acc || bad_o) { s_st.l3c_vbad++; s_st.l3c_vwhy[0] += (uint32_t)bad_rs; s_st.l3c_vwhy[1] += (uint32_t)bad_reg; s_st.l3c_vwhy[2] += (uint32_t)bad_acc; s_st.l3c_vwhy[3] += (uint32_t)bad_o; } else s_st.l3c_vok++;
        return;
    }
    if (!L3C.rec) return;
    L3C.rec = 0;
    if (!acc_same) { s_st.l3c_why[1]++; return; }                                                     /* (the leaf rewrote the accumulators: not a pure store of rs + c66) */
    if (rd32(g + 0x01A557BCu) != rs || !sa2v_d3d9_nce_vsrows_eq(66u, 1u, g + rs + 0x308u)) { s_st.l3c_why[2]++; return; }   /* (the upload did not happen as modelled) */
    l3c_ent *e = &l3c_tab[L3C.slot];
    memcpy(e->in, L3C.in, sizeof e->in); memcpy(e->out, g + rs + 0x308u, 16); e->valid = 1;
#if !defined(__arm__) && !defined(__vita__)
    if (l3c_mut == 1) e->out[1] ^= 0x00010000u;   /* mutant: a wrong recorded lane */
#endif
    s_st.l3c_rec++;
}
static int lm_dec_i(nce_ctx *c, unsigned w, uint32_t eax, uint32_t arg, const uint32_t *r4) {
    if (w == NCE_LM_3F0 && sa2v_nce_l3f0c && (c->mode == NCE_SERVE || c->mode == NCE_PASS) && sa2v_d3d9_nce_vsrows_eq && sa2v_d3d9_nce_state_digest) { if (l3c_dec(s_g, eax, arg, r4)) return 1; }
#if !defined(__arm__) && !defined(__vita__)
    if (lm_rsdbg < 0) lm_rsdbg = getenv("SA2V_NCE_RSDBG") != NULL;
    if (lm_rsdbg > 0 && sa2v_nce_lm[w]) { extern void sa2v_d3d9_nce_dbg_save(void); sa2v_d3d9_nce_dbg_save(); }
#endif
    lm_t *L = &LM[w]; L->pnin = 0;
    if (w == NCE_LM_CA20 && sa2v_nce_ca20n && (c->mode == NCE_SERVE || c->mode == NCE_PASS) && sa2v_d3d9_nce_state_digest) {
        s_st.ca20n_calls++;
        if (ca20_noop(s_g, arg)) {
            if (sa2v_nce_ca20n == 2) { L->verify = 1; if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0); L->d0 = sa2v_d3d9_nce_state_digest(); L->d1 = lm_digest(s_g); memcpy(L->r4, r4, 16); return 0; }
            s_st.ca20n_skip++;
            return 1;
        }
        s_st.ca20n_run++;
    }
    if ((w == NCE_LM_56 || w == NCE_LM_4244) && sa2v_nce_lfn && (c->mode == NCE_SERVE || c->mode == NCE_PASS) && sa2v_d3d9_nce_lane_eq && sa2v_d3d9_nce_vsrows_eq && sa2v_d3d9_nce_psrows_eq && sa2v_d3d9_nce_state_digest) {
        const unsigned q = w - NCE_LM_56;
        s_st.lfn_calls[q]++;
        if (w == NCE_LM_56 ? l56_noop(s_g) : l4244_noop(s_g, eax, arg)) {
            if (sa2v_nce_lfn == 2) { L->verify = 1; if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(w == NCE_LM_56); L->d0 = sa2v_d3d9_nce_state_digest(); L->d1 = lm_digest(s_g); memcpy(L->r4, r4, 16); return 0; }
            s_st.lfn_skip[q]++;
            return 1;
        }
    }
    if (!sa2v_nce_lm[w] || c->mode != NCE_SERVE || !sa2v_d3d9_nce_samp_eq) return 0;
    s_st.lm_calls[w]++;
    const u8 *g = s_g; lm_reg rg[8];
    L->verify = 0;
    const unsigned nr = lm_regs(w, g, rg);
    const unsigned nin = nr ? lm_inputs(w, g, eax, arg, L->pin) : 0;
    if (!nin) { s_st.lm_why[w][0]++; return 0; }
    L->pnin = nin;
    if (!L->valid || L->nin != nin || memcmp(L->in, L->pin, nin * 4u)) { s_st.lm_why[w][1]++; return 0; }
    uint32_t o = 0;
    for (unsigned i = 0; i < nr; i++) { if (memcmp(g + rg[i].a, L->fp + o, rg[i].n)) { s_st.lm_why[w][2]++; return 0; } o += rg[i].n; }
    if (!lm_dev_eq(w, L)) { s_st.lm_why[w][3]++; return 0; }
    if (sa2v_nce_lm[w] == 2) {
        L->verify = 1; if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(w == NCE_LM_56); L->d0 = sa2v_d3d9_nce_state_digest(); L->d1 = lm_digest(g); memcpy(L->r4, r4, 16);
#if !defined(__arm__) && !defined(__vita__)
        lm_dbg_save(g); { extern void sa2v_d3d9_nce_dbg_save(void); sa2v_d3d9_nce_dbg_save(); }
#endif
        return 0; }
    s_st.lm_skip[w]++;
    return 1;
}
int sa2v_nce_lm_dec(nce_ctx *c, unsigned w, uint32_t eax, uint32_t arg, const uint32_t *r4) { NCE_T0(); const int r = lm_dec_i(c, w, eax, arg, r4); if (w < 5u) NCE_T1(18 + w); return r; }
/* what a skipped leaf still stores (the strip draw clears [1A55840] after every strip, so it cannot be part of the footprint): 0x42C4D0 sets the material pointer = tx + 4 */
void sa2v_nce_lm_replay(uint8_t *g, unsigned w) { if (w == NCE_LM_4D0) { const uint32_t v = LM[w].pin[3] + 4u; memcpy(g + 0x01A55840u, &v, 4); } LM[w].pnin = 0; }
static void lm_done_i(nce_ctx *c, unsigned w, const uint32_t *r4) {
    (void)c;
    if (w == NCE_LM_3F0 && (L3C.rec || L3C.ver)) l3c_done(s_g, r4);
    if (!sa2v_nce_lm[w] && !(w == NCE_LM_CA20 && sa2v_nce_ca20n) && !((w == NCE_LM_56 || w == NCE_LM_4244) && sa2v_nce_lfn)) return;
#if !defined(__arm__) && !defined(__vita__)
    if (lm_rsdbg > 0 && !LM[w].verify) { extern void sa2v_d3d9_nce_dbg_rsmask(uint32_t *); sa2v_d3d9_nce_dbg_rsmask(lm_rsm[w]); extern void sa2v_d3d9_nce_dbg_cmask(uint32_t *, uint32_t *); sa2v_d3d9_nce_dbg_cmask(lm_vsm[w], lm_psm[w]); }
#endif
    lm_t *L = &LM[w]; const u8 *g = s_g; lm_reg rg[8];
    if (L->verify) {
        if (memcmp(L->r4, r4, 16)) { s_st.lm_vbad[w]++; s_st.lm_vreg[w]++;
#if !defined(__arm__) && !defined(__vita__)
            if (getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 6) fprintf(stderr, "NCEDBG lm%u verify: callee-saved registers changed: ebx %x->%x esi %x->%x edi %x->%x ebp %x->%x\n", w, L->r4[0], r4[0], L->r4[1], r4[1], L->r4[2], r4[2], L->r4[3], r4[3]); }
#endif
        }
        else if (sa2v_d3d9_nce_state_digest() == L->d0 && lm_digest(g) == L->d1) s_st.lm_vok[w]++;
        else { s_st.lm_vbad[w]++;
#if !defined(__arm__) && !defined(__vita__)
            if (getenv("SA2V_NCE_DBG")) { static int n; if (n++ < 8) { fprintf(stderr, "NCEDBG lm%u verify: leaf changed state (device %s caches %s)\n", w, sa2v_d3d9_nce_state_digest() == L->d0 ? "equal" : "CHANGED", lm_digest(g) == L->d1 ? "equal" : "CHANGED"); lm_dbg_diff(g, w); { extern void sa2v_d3d9_nce_dbg_diff(void); sa2v_d3d9_nce_dbg_diff(); } } }
#endif
        }
        L->verify = 0; if (sa2v_d3d9_nce_digest_mask) sa2v_d3d9_nce_digest_mask(0);
    }
    if (!L->pnin) { L->valid = 0; return; }
    const unsigned nr = lm_regs(w, g, rg);
    if (!nr) { L->valid = 0; return; }
    uint32_t o = 0;
    for (unsigned i = 0; i < nr; i++) { memcpy(L->fp + o, g + rg[i].a, rg[i].n); o += rg[i].n; }
    L->nfp = o; lm_dev_snap(w, L);
    memcpy(L->in, L->pin, L->pnin * 4u); L->nin = L->pnin; L->pnin = 0; L->valid = 1;
}

void sa2v_nce_lm_done(nce_ctx *c, unsigned w, const uint32_t *r4) { NCE_T0(); lm_done_i(c, w, r4); if (w < 5u) NCE_T1(23 + w); }


/* ------------------------------------------------------------------------------------------------ profile (Vita, run.cfg nce_prof=N)
 * One 0x42D500 call in N is timed section by section (the NCE_T0 / NCE_T1 ids of sa2v_nce.h, us from sceKernelGetProcessTimeWide). The sums are kept per config slot (the live-switch
 * state at the sampled call: nce / chain / l730 / memos / walk / leaf), so one ab_live boot yields a per-arm breakdown, and per category: 0 not eligible, 1 eligible and the engine off
 * (arm A), 2 served, 3 eligible, engine on, not served (probation / build / dynamic / fallback). Frames and frame time per slot come from the Present hook. The NCEP lines at the end
 * of the run carry the raw sums; tools/nce/np_report.py subtracts the timer overhead (calibrated here) and prints per-call and per-frame costs. */
int sa2v_nce_prof, sa2v_nce_prof_from;   /* nce_prof_from=S: nothing is recorded before S seconds of process time (the stage load) */
#if defined(__arm__) || defined(__vita__) || defined(SA2V_NP_TEST)
int sa2v_np_on; uintptr_t sa2v_np_tp;
#define NP_SLOTS 6
#define NP_CATS 10
static struct {
    uint32_t tag, used; uint64_t frames, frame_us, calls_all; uint64_t smp[NP_CATS], body[NP_CATS], sum[NP_CATS][NCE_NT]; uint32_t cnt[NP_CATS][NCE_NT];
} np_s[NP_SLOTS];
static uint64_t np_cur[NCE_NT]; static uint32_t np_curn[NCE_NT];
static uint64_t np_t0, np_last_present;
static uint32_t np_ctr; static int np_slot; static uintptr_t np_main;
static uint32_t np_tag(void) {
    uint32_t t = (uint32_t)(sa2v_nce_mode & 3) | (uint32_t)(sa2v_nce_chain & 3) << 2 | (uint32_t)(sa2v_nce_l730 & 3) << 4 | (uint32_t)(sa2v_nce_walk & 3) << 6 | (uint32_t)(sa2v_nce_leaf & 3) << 8;
    for (unsigned i = 0; i < 5; i++) if (sa2v_nce_lm[i]) t |= 1u << (10 + i);
    if (sa2v_nce_probe) t |= 1u << 15;
    if (sa2v_nce_pass) t |= 1u << 16;
    if (sa2v_nce_ca20n) t |= 1u << 17;
    if (sa2v_nce_cup) t |= 1u << 18;
    if (sa2v_nce_lfn) t |= 1u << 19;
    t |= (uint32_t)(sa2v_ncx_mode & 3) << 20; if (sa2v_ncx_vskip) t |= 1u << 22; if (sa2v_ncx_shd) t |= 1u << 23; if (sa2v_ncx_fast) t |= 1u << 24;
    if (sa2v_nce_l730c) t |= 1u << 25; if (sa2v_nce_l3f0c) t |= 1u << 26; if (sa2v_ncx_vw) t |= 1u << 27;
    return t;
}
static int np_find(uint32_t tag) {
    for (int i = 0; i < NP_SLOTS; i++) if (np_s[i].used && np_s[i].tag == tag) return i;
    for (int i = 0; i < NP_SLOTS; i++) if (!np_s[i].used) { np_s[i].used = 1; np_s[i].tag = tag; return i; }
    return NP_SLOTS - 1;
}
void sa2v_np_add(unsigned id, uint64_t dt) { if (id < NCE_NT && sa2v_np_on) { np_cur[id] += dt; np_curn[id]++; } }
int sa2v_np_begin(void) {
    if (sa2v_np_on || !sa2v_plat_mono_us) return 0;
    const uintptr_t me = sa2v_self_tp();
    if (!np_main || me != np_main) return 0;
    if (++np_ctr < (uint32_t)sa2v_nce_prof) return 0;
    np_ctr = 0;
    if (sa2v_plat_mono_us() < (uint64_t)sa2v_nce_prof_from * 1000000ull) return 0;
    memset(np_cur, 0, sizeof np_cur); memset(np_curn, 0, sizeof np_curn);
    np_slot = np_find(np_tag());
    sa2v_np_tp = me; sa2v_np_on = 1;
    np_t0 = sa2v_plat_mono_us();
    return 1;
}
void sa2v_np_end(int cat) {
    const uint64_t dt = sa2v_plat_mono_us() - np_t0;
    sa2v_np_on = 0;
    if (cat < 0 || cat >= NP_CATS) cat = 0;
    np_s[np_slot].smp[cat]++; np_s[np_slot].body[cat] += dt;
    for (unsigned i = 0; i < NCE_NT; i++) if (np_curn[i]) { np_s[np_slot].sum[cat][i] += np_cur[i]; np_s[np_slot].cnt[cat][i] += np_curn[i]; }
}
static void np_frame(void) {   /* Present, game thread: frames and frame time of the config that drew the frame */
    const uintptr_t me = sa2v_self_tp();
    if (!np_main) np_main = me;
    if (me != np_main || !sa2v_plat_mono_us) return;
    const uint64_t now = sa2v_plat_mono_us();
    if (now < (uint64_t)sa2v_nce_prof_from * 1000000ull) { np_last_present = 0; return; }
    if (np_last_present) { const int sl = np_find(np_tag()); np_s[sl].frames++; np_s[sl].frame_us += now - np_last_present; }
    np_last_present = now;
}
static void np_dump(void (*sink)(const char *)) {
    if (!sa2v_nce_prof || !sink) return;
    char line[600];
    /* calibration: R = cost of one read (a tight loop of reads), D = what an empty T0 / T1 pair measures */
    uint64_t t0 = sa2v_plat_mono_us(), acc = 0; const unsigned N = 3000;
    for (unsigned i = 0; i < N; i++) { const uint64_t a = sa2v_plat_mono_us(); const uint64_t b = sa2v_plat_mono_us(); acc += b - a; }
    const uint64_t t1 = sa2v_plat_mono_us();
    snprintf(line, sizeof line, "NCEP cal N %d read_ns %llu empty_pair_ns %llu | from %d s", sa2v_nce_prof, (unsigned long long)((t1 - t0) * 1000ull / (2ull * N)), (unsigned long long)(acc * 1000ull / N), sa2v_nce_prof_from);
    sink(line);
    for (int sl = 0; sl < NP_SLOTS; sl++) {
        if (!np_s[sl].used) continue;
        const uint32_t t = np_s[sl].tag;
        int k0 = snprintf(line, sizeof line, "NCEP slot %d tag %x nce %u chain %u l730 %u walk %u leaf %u lm %u%u%u%u%u probe %u pass %u ncx %x | frames %llu frame_us %llu | smp [", sl, t, t & 3u, t >> 2 & 3u, t >> 4 & 3u, t >> 6 & 3u, t >> 8 & 3u,
                 t >> 10 & 1u, t >> 11 & 1u, t >> 12 & 1u, t >> 13 & 1u, t >> 14 & 1u, t >> 15 & 1u, t >> 16 & 15u, t >> 20, (unsigned long long)np_s[sl].frames, (unsigned long long)np_s[sl].frame_us);
        for (int c = 0; c < NP_CATS; c++) k0 += snprintf(line + k0, sizeof line - (size_t)k0, "%s%llu", c ? " " : "", (unsigned long long)np_s[sl].smp[c]);
        k0 += snprintf(line + k0, sizeof line - (size_t)k0, "] body_us [");
        for (int c = 0; c < NP_CATS; c++) k0 += snprintf(line + k0, sizeof line - (size_t)k0, "%s%llu", c ? " " : "", (unsigned long long)np_s[sl].body[c]);
        snprintf(line + k0, sizeof line - (size_t)k0, "]");
        sink(line);
        for (int c = 0; c < NP_CATS; c++) {
            if (!np_s[sl].smp[c]) continue;
            int k = snprintf(line, sizeof line, "NCEP s%d c%d", sl, c);
            for (unsigned i = 0; i < NCE_NT; i++) {
                if (!np_s[sl].cnt[c][i]) continue;
                if (k > (int)sizeof line - 40) { sink(line); k = snprintf(line, sizeof line, "NCEP s%d c%d", sl, c); }
                k += snprintf(line + k, sizeof line - (size_t)k, " %u:%llu/%u", i, (unsigned long long)np_s[sl].sum[c][i], np_s[sl].cnt[c][i]);
            }
            sink(line);
        }
    }
}
#else
static void np_frame(void) {}
static void np_dump(void (*sink)(const char *)) { (void)sink; }
#endif

/* ------------------------------------------------------------------------------------------------ Present: upload */
static void d1_frame(void);
void sa2v_nce_frame(void) {
    d1_frame();
    sa2v_rv2_sync_reset();   /* (renderer v2: one full put after every Present, so nothing outside the dirty marks can carry a stale image across frames) */
#ifndef __arm__
    sa2v_ncx_census_frame();
#endif
    sa2v_ncx_frame();
    if (sa2v_nce_prof) np_frame();
    if (!s_npend) return;
    const int keep = s_keep || sa2v_nce_mode >= 2;
    for (unsigned i = 0; i < s_npend; i++) {
        nce_model *m = s_pend[i];
        int ok = sa2v_d3d9_nce_block != NULL && sa2v_d3d9_nce_put != NULL;
        for (unsigned k = 0; k < m->nstrip && ok; k++) {
            nce_strip *s = &m->st[k];
            if (!s_blk[s->blk].made) {
                if (sa2v_d3d9_nce_block(s->blk, NCE_VBYTES, NCE_IBYTES) != 0) { ok = 0; s_st.blkfail++; break; }
                s_blk[s->blk].made = 1; s_st.blocks++;
            }
            for (uint32_t o = 0; o < s->nvtx * NCE_STRIDE; o += 8192u) { const uint32_t n = s->nvtx * NCE_STRIDE - o < 8192u ? s->nvtx * NCE_STRIDE - o : 8192u; sa2v_d3d9_nce_put(s->blk, 0, s->gbase * NCE_STRIDE + o, s->tv + o, n); s_st.upload_bytes += n; s_st.uploads++; }
            for (uint32_t o = 0; o < s->nexp * 2u; o += 8192u) { const uint32_t n = s->nexp * 2u - o < 8192u ? s->nexp * 2u - o : 8192u; sa2v_d3d9_nce_put(s->blk, 1, s->gstart * 2u + o, (const uint8_t *)s->ti + o, n); s_st.upload_bytes += n; s_st.uploads++; }
        }
        if (!ok) { mark_bad(m, 0xFFFFFFFFu, 7); continue; }
        for (unsigned k = 0; k < m->nstrip; k++) {
            nce_strip *s = &m->st[k];
            s_st.vtx_ready += s->nvtx; s_st.idx_ready += s->nexp; s_st.strips_ready++;
            const int tiny_keep = (m->nstrip == 1 && s->nvtx <= 64u && s->nexp <= 64u && s->tv && s->ti);
            if (!keep && !tiny_keep) { free(s->tv); free(s->ti); s->tv = NULL; s->ti = NULL; }
        }
        m->state = S_READY; s_st.models_ready++;
    }
    s_npend = 0;
}

static void d1_dump(void (*sink)(const char *));
void sa2v_nce_dump(void (*sink)(const char *)) {
    sa2v_rv2_dump(sink);
    d1_dump(sink);
    sa2v_ncx_dump(sink);
    if (!sa2v_nce_mode && !s_st.begins && !sa2v_nce_prof) return;
    char line[900]; int k = 0;
#define P(...) (k += snprintf(line + k, sizeof line - (unsigned)k, __VA_ARGS__))
#define FLUSH() do { if (sink) sink(line); else fprintf(stderr, "%s\n", line); k = 0; } while (0)
    P("NCE mode %d val %d blocks %u/%d: calls %u (nested %u, ineligible %u) | built %u ready %u strips %u vtx %u idx %u | served %u calls %u strips (short %u) fallback %u calls %u strips %u vp_flush | hash runs %u fail %u (probe %u) dyn %u | bad %u [%u %u %u %u %u %u %u %u] arena_full %u",
      sa2v_nce_mode, sa2v_nce_val, s_st.blocks, sa2v_nce_blocks, s_st.begins, s_st.nested, s_st.ineligible, s_st.built, s_st.models_ready, s_st.strips_ready, s_st.vtx_ready,
      s_st.idx_ready, s_st.served, s_st.served_strips, s_st.short_calls, s_st.fallback_calls, s_st.fallback_strips, s_st.vp_flush, s_st.hash_runs, s_st.hash_fail, s_st.probe_fail, s_st.dyn, s_st.bad,
      s_st.bad_why[0], s_st.bad_why[1], s_st.bad_why[2], s_st.bad_why[3], s_st.bad_why[4], s_st.bad_why[5], s_st.bad_why[6], s_st.bad_why[7], s_st.arena_full);
    FLUSH();
    P("NCEB inel [flag %u dl %u cfg %u poly %u novlist %u] | uploads %u %u KB blkfail %u | shadow ok %u bad %u cmp ok %u bad %u | resets %u | cmp why [%u %u %u %u %u %u %u] | probation calls %u | fe static draws %u",
      s_st.inel_why[0], s_st.inel_why[1], s_st.inel_why[2], s_st.inel_why[3], s_st.inel_why[4], s_st.uploads, s_st.upload_bytes / 1024u, s_st.blkfail, s_st.shadow_ok, s_st.shadow_bad, s_st.cmp_ok, s_st.cmp_bad,
      s_st.scene_resets, s_st.cmp_why[0], s_st.cmp_why[1], s_st.cmp_why[2], s_st.cmp_why[3], s_st.cmp_why[4], s_st.cmp_why[5], s_st.cmp_why[6], s_st.probation, &sa2v_d3d9_nce_fe_draws ? sa2v_d3d9_nce_fe_draws : 0u);
    FLUSH();
    P("NCEE hash failures by cause [probe %u vlist %u strips %u plist-only %u] by passes stable before [0 %u 1 %u 2 %u 3+ %u] | by model address >>24 (0..11): failed [", s_st.fail_why[0], s_st.fail_why[1], s_st.fail_why[2], s_st.fail_why[3], s_st.fail_stable[0], s_st.fail_stable[1], s_st.fail_stable[2], s_st.fail_stable[3]);
    for (unsigned i = 0; i < 12; i++) P("%s%u", i ? " " : "", s_st.fail_reg[i]);
    P("] built ["); for (unsigned i = 0; i < 12; i++) P("%s%u", i ? " " : "", s_st.built_reg[i]);
    P("] served calls ["); for (unsigned i = 0; i < 12; i++) P("%s%u", i ? " " : "", s_st.served_reg[i]);
    P("]");
    FLUSH();
    P("NCEC cpu_sections ms: served %.2f (%u calls) build/fallback %.2f not engaged %.2f | l730 calls %u skipped %u verify ok %u bad %u (not skipped: hook %u key %u footprint %u) | chain direct %u refused %u verify ok %u bad %u",
      s_st.us_served / 1000.0, s_st.n_served_t, s_st.us_engaged_other / 1000.0, s_st.us_none / 1000.0, s_st.l7_calls, s_st.l7_skip, s_st.l7_vok, s_st.l7_vbad, s_st.l7_why[0], s_st.l7_why[1], s_st.l7_why[2],
      s_st.chain_direct, s_st.chain_refused, s_st.chain_vok, s_st.chain_vbad);
    FLUSH();
    P("NCEL l730c %d: lookups %u hits %u recorded %u evicted %u not cached [method %u foreign %u] verify ok %u bad %u [block %u regs %u other %u] | l3f0c %d: lookups %u hits %u recorded %u not cached [inputs %u acc %u upload %u] verify ok %u bad %u [rs %u c66 %u acc/regs %u other %u]",
      sa2v_nce_l730c, s_st.l7c_look, s_st.l7c_hit, s_st.l7c_rec, s_st.l7c_evict, s_st.l7c_why[0], s_st.l7c_why[1], s_st.l7c_vok, s_st.l7c_vbad, s_st.l7c_vwhy[0], s_st.l7c_vwhy[1], s_st.l7c_vwhy[2],
      sa2v_nce_l3f0c, s_st.l3c_look, s_st.l3c_hit, s_st.l3c_rec, s_st.l3c_why[0], s_st.l3c_why[1], s_st.l3c_why[2], s_st.l3c_vok, s_st.l3c_vbad, s_st.l3c_vwhy[0], s_st.l3c_vwhy[1], s_st.l3c_vwhy[2], s_st.l3c_vwhy[3]);
    FLUSH();
    if (s_st.l7c_vbad) { P("NCELD l730c bad detail: uploaded-reg value differs %u (mask %08x) | not-uploaded reg changed %u (mask %08x) | this run uploaded more than the entry %u (mask %08x) less %u (mask %08x) | runs with an upload outside the 31 registers %u | bad entries %u | first: reg#%u entry-mask %08x run-mask %08x ebx|f19346DC %08x want %08x %08x got %08x %08x",
      s_st.l7c_d_wr, s_st.l7c_d_mwr, s_st.l7c_d_unwr, s_st.l7c_d_munwr, s_st.l7c_d_more, s_st.l7c_d_mmore, s_st.l7c_d_less, s_st.l7c_d_mless, s_st.l7c_d_thr, s_st.l7c_d_ents,
      s_st.l7c_d_first[0], s_st.l7c_d_first[1], s_st.l7c_d_first[2], s_st.l7c_d_first[3], s_st.l7c_d_first[4], s_st.l7c_d_first[5], s_st.l7c_d_first[6], s_st.l7c_d_first[7]); FLUSH(); }
    P("NCEF cup direct %u refused %u verify ok %u bad %u | cup mode %d pass %d walk %d probe %d | dlo-pending static draws %u | ca20n %d calls %u skipped %u ran %u verify ok %u bad %u (regs %u) | lfn %d 56E4D0 %u/%u 424480 %u/%u (skipped/calls) verify ok %u/%u bad %u/%u", s_st.cup_direct, s_st.cup_refused, s_st.cup_vok, s_st.cup_vbad, sa2v_nce_cup, sa2v_nce_pass, sa2v_nce_walk, sa2v_nce_probe, &sa2v_d3d9_nce_dlo_pend ? sa2v_d3d9_nce_dlo_pend : 0u, sa2v_nce_ca20n, s_st.ca20n_calls, s_st.ca20n_skip, s_st.ca20n_run, s_st.lm_vok[NCE_LM_CA20], s_st.lm_vbad[NCE_LM_CA20], s_st.lm_vreg[NCE_LM_CA20], sa2v_nce_lfn, s_st.lfn_skip[0], s_st.lfn_calls[0], s_st.lfn_skip[1], s_st.lfn_calls[1], s_st.lm_vok[NCE_LM_56], s_st.lm_vok[NCE_LM_4244], s_st.lm_vbad[NCE_LM_56], s_st.lm_vbad[NCE_LM_4244]);
    FLUSH();
    if (sa2v_nce_leaf || s_st.lf_groups) { P("NCED leaf groups %u skipped %u verify ok %u bad fe %u mem %u (by leaf C4D0 %u C3F0 %u CA20 %u), not skipped [nolast %u sig %u draw %u dirty %u]",
      s_st.lf_groups, s_st.lf_skip, s_st.lf_vok, s_st.lf_vbad_fe, s_st.lf_vbad_mem, s_st.lf_vbad_by[0], s_st.lf_vbad_by[1], s_st.lf_vbad_by[2], s_st.lf_why[0], s_st.lf_why[1], s_st.lf_why[2], s_st.lf_why[3]); FLUSH(); }
    if (sa2v_nce_lm[0] || sa2v_nce_lm[1] || sa2v_nce_lm[2] || sa2v_nce_lm[3] || sa2v_nce_lm[4] || sa2v_nce_walk || s_st.lm_calls[0] || s_st.lm_calls[3]) {
        static const char *const nm[NCE_LM_N] = { "l4d0", "lca20", "l3f0", "l56e4d0", "l424480" };
        P("NCE2");
        for (unsigned w = 0; w < NCE_LM_N; w++) { P(" | %s calls %u skipped %u verify ok %u bad %u (regs %u) (not skipped: refuse %u inputs %u footprint %u device %u)", nm[w], s_st.lm_calls[w], s_st.lm_skip[w], s_st.lm_vok[w], s_st.lm_vbad[w], s_st.lm_vreg[w], s_st.lm_why[w][0], s_st.lm_why[w][1], s_st.lm_why[w][2], s_st.lm_why[w][3]); if (w == 2) FLUSH(); }
        FLUSH();
        P("NCE3 walk twin %u verify ok %u bad events %u state %u (gate refused: model %u state %u plist %u)", s_st.walk_twin, s_st.walk_vok, s_st.walk_vev, s_st.walk_vst, s_st.walk_no[0], s_st.walk_no[1], s_st.walk_no[2]);
        FLUSH();
#if !defined(__arm__) && !defined(__vita__)
        if (lm_rsdbg > 0) for (unsigned w2 = 0; w2 < NCE_LM_N; w2++) { fprintf(stderr, "NCERS lm%u rs indices changed:", w2); for (unsigned i = 0; i < 256; i++) if (lm_rsm[w2][i >> 5] & (1u << (i & 31))) fprintf(stderr, " %u", i); fprintf(stderr, " | vs c:"); for (unsigned i = 0; i < 256; i++) if (lm_vsm[w2][i >> 5] & (1u << (i & 31))) fprintf(stderr, " %u", i); fprintf(stderr, " | ps c:"); for (unsigned i = 0; i < 256; i++) if (lm_psm[w2][i >> 5] & (1u << (i & 31))) fprintf(stderr, " %u", i); fprintf(stderr, "\n"); }
#endif
    }
    np_dump(sink);
#undef FLUSH
#undef P
}
#if !defined(__arm__) && !defined(__vita__)
/* host census (SA2V_NCE_CENSUS=1): callers of 0x716520 (kind 0) / 0x42E6C0 (kind 1) by return address; printed with the NCECENSUS line */
static struct { uint32_t kind, ret; unsigned long n; } cs_call[64]; static unsigned cs_ncall;
void sa2v_nce_census_caller(unsigned kind, uint32_t ret, uint32_t attach, uint32_t flags) {
    static int on = -1; (void)attach; (void)flags; if (on < 0) on = getenv("SA2V_NCE_CENSUS") != NULL; if (!on) return;
    for (unsigned i = 0; i < cs_ncall; i++) if (cs_call[i].kind == kind && cs_call[i].ret == ret) { cs_call[i].n++; return; }
    if (cs_ncall < 64) { cs_call[cs_ncall].kind = kind; cs_call[cs_ncall].ret = ret; cs_call[cs_ncall].n = 1; cs_ncall++; }
}
void sa2v_nce_census_print(void) { for (unsigned i = 0; i < cs_ncall; i++) fprintf(stderr, "NCECENSUS caller kind %u ret %08x calls %lu\n", cs_call[i].kind, cs_call[i].ret, cs_call[i].n); }
void sa2v_nce_time_line(void) {
    static const char *const nm[NCE_NT] = { "vp", "e750", "body", "poly", "mat_pre", "mat_post", "l42C730", "l42CA20", "l42C4D0", "l42C3F0", "nce_begin", "nce_hash", "c41C740", "unused13", "dlo_compute", "dlo_uploads",
        "l56E4D0", "l424480", "md4D0", "mdCA20", "md3F0", "md56", "md4244", "mn4D0", "mnCA20", "mn3F0", "mn56", "mn4244", "d730", "n730", "nce_end", "nce_strip", "direct", "chain", "build2", "vp_flush", "vjsync", "ready_chk",
        "skinpre", "skinpost", "vjflush", "e1e0", "drawers", "shadow", "vjbegin", "cnt45", "cnt46", "cnt47", "vjend", "twb49", "twb50", "twb51", "twpro", "twin", "e750pre", "u55", "upent", "upbe", "upcl", "jobpost", "putst", "upfill", "ncx_begin", "ncx_stale", "shd_begin", "vw42D270", "shd_gather", "ncx_end", "l730c", "ncx_fastm", "up_static", "ncxdraw_pre", "ncxdraw_post", "k42EF90", "k42E520", "l3f0c", "ncx_hook_pre" };
    fprintf(stderr, "NCETIME");
    for (unsigned i = 0; i < NCE_NT; i++) if (sa2v_nce_hostt[NCE_NT + i]) fprintf(stderr, " %s %llu/%llu", nm[i] ? nm[i] : "?", (unsigned long long)sa2v_nce_hostt[i], (unsigned long long)sa2v_nce_hostt[NCE_NT + i]);
    fprintf(stderr, "\n");
}
#endif

#if !defined(__arm__) && !defined(__vita__)
/* host census of what an instanced draw could batch (SA2V_NCE_INST=1): per served strip the blend / alpha-test / z-write state of the draw, per (model, state) key in a display pass whether every strip is opaque (no blend, no alpha test),
 * and how many draws of other kinds (device draw counter) fall between two calls of one key */
void sa2v_nce_inst_strip(void) {
    static int on = -1; if (on < 0) on = getenv("SA2V_NCE_INST") != NULL; if (!on || !sa2v_d3d9_nce_rs_snap) return;
    static const uint16_t idx[5] = { 27, 15, 14, 19, 20 }; uint32_t v[5]; sa2v_d3d9_nce_rs_snap(idx, 5, v);
    static unsigned long bm[8][8], bmz[8][8]; if (v[0] && v[3] < 8 && v[4] < 8) { bm[v[3]][v[4]]++; if (v[2]) bmz[v[3]][v[4]]++; }
    static uint64_t keys[1024]; static uint8_t kblend[1024], kseen[1024]; static uint32_t kdraw[1024], nk, stamp; static unsigned long strips, strips_blend, strips_at, strips_nozw, passes, keys_tot, keys_opaque, calls_opaque, calls_tot, gap_sum, gap_n, gap_ge2;
    if (stamp != s_stamp) { if (stamp) { passes++; for (uint32_t i = 0; i < nk; i++) { keys_tot++; if (!kblend[i]) keys_opaque++; } } stamp = s_stamp; nk = 0; }
    uint32_t i; for (i = 0; i < nk; i++) if (keys[i] == s_ikey) break;
    const int blend = v[0] != 0, at = v[1] != 0;
    if (i == nk) { if (nk >= 1024) return; keys[nk] = s_ikey; kblend[nk] = 0; kseen[nk] = 0; kdraw[nk] = s_idraw; nk++; }
    else if (kseen[i]) { const uint32_t gap = s_idraw - kdraw[i]; gap_sum += gap; gap_n++; if (gap >= 2) gap_ge2++; kdraw[i] = s_idraw; }
    kseen[i] = 1; strips++; if (blend) { strips_blend++; kblend[i] = 1; } if (at) { strips_at++; kblend[i] |= 2; } if (!v[2]) strips_nozw++;
    if (!(strips % 20000)) fprintf(stderr, "NCEINST2 strips %lu blend %.1f %% alphatest %.1f %% no-zwrite %.1f %% | per pass keys %.1f of which fully opaque (no blend, no alpha test) %.1f | draws between two calls of one key: mean %.1f, >= 2: %.0f %%\n", strips, 100.0 * strips_blend / strips, 100.0 * strips_at / strips, 100.0 * strips_nozw / strips,
        passes ? (double)keys_tot / passes : 0.0, passes ? (double)keys_opaque / passes : 0.0, gap_n ? (double)gap_sum / gap_n : 0.0, gap_n ? 100.0 * gap_ge2 / gap_n : 0.0);
    if (!(strips % 60000)) { fprintf(stderr, "NCEINST3 blend modes (src dst: strips, of them with z-write):"); for (unsigned a = 0; a < 8; a++) for (unsigned b = 0; b < 8; b++) if (bm[a][b]) fprintf(stderr, " %u,%u:%lu(%lu)", a, b, bm[a][b], bmz[a][b]); fprintf(stderr, "\n"); }
    (void)calls_opaque; (void)calls_tot;
}
#endif
void sa2v_nce_note_vp_flush(void) { s_st.vp_flush++; }
void sa2v_nce_note_chain_cmp(int ok) { if (ok) s_st.chain_vok++; else s_st.chain_vbad++; }
void sa2v_nce_note_cup(int taken) { if (taken) s_st.cup_direct++; else s_st.cup_refused++; }
void sa2v_nce_note_cup_cmp(int ok) { if (ok) s_st.cup_vok++; else s_st.cup_vbad++; }
void sa2v_nce_note_chain(int taken) { if (taken) s_st.chain_direct++; else s_st.chain_refused++; }
void sa2v_nce_note_fallback_strip(void) { s_st.fallback_strips++; }

/* ================================================================================================ D1 (docs/NATIVE_S2.md section 11)
 * Render-only relaxation (Jast 2026-11-23 decision B; run.cfg d1=, default 0). A served flagged call made by one of objd's emitter templates does not run the
 * polygon walker 0x42CAD0 (twin or stock) and its state leaves when the same model was already drawn this frame with the same material inputs: the front-end
 * material slots recorded at that first instance's strip draws are put directly, the static strips are drawn, the previous slot values are put back.
 * Kept exact: everything else of 0x42D340 / 0x42D500 (they run), and the walker's draw bookkeeping words [1933EFC..F14], [174F7E8].
 * Differs from stock (render state only): the guest render caches (rs block, wrapper caches) and the front end keep the state of the last STOCK draw instead of
 * the last emitter instance's material. d1=2: the stock walker runs; the whole front-end value state at each of its strip draws is compared with the replay's. */
int sa2v_d1_sparse, sa2v_d1_prof;   /* s.14c: sparse bit 1 = compact hot records (word lists against one reference block), bit 2 = hash only the polygon list's non-strip chunks; prof = microsecond split in the D1 line */
int sa2v_d1_mode, sa2v_d1_scope, sa2v_d1_wide, sa2v_d1_ip, sa2v_d1_memo;   /* s.14: wide = also served calls outside objd's emitters; ip = compare in place; memo = full memo (1 per frame, 2 records survive Present) */
#if !defined(__arm__) && !defined(__vita__)
uint32_t sa2v_d1_live;   /* host draw log (tools/profile/prof_glue.c SA2V_DRAW_LOG): model of the D1 replay being drawn, else 0 */
#define D1_LIVE(v) (sa2v_d1_live = (v))
#else
#define D1_LIVE(v) ((void)0)
#endif
static inline void d1_wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
#define wr32 d1_wr32
extern int sa2v_cpk_e750; int sa2v_e750_cm_idle(void);
__attribute__((weak)) int sa2v_d3d9_d1_ok(uint32_t blk, uint32_t *vs, uint32_t *ps, uint32_t *gen);
__attribute__((weak)) uint32_t sa2v_d3d9_nce_draw_count(void);
extern int sa2v_d1_cap __attribute__((weak)); extern void (*sa2v_d1_cap_fn)(void) __attribute__((weak));
#define D1_TAB 64u
#define D1_POOL 96u
typedef struct { uint32_t model, texl, flags, acc[4], b6dc, w360, w2e0, f004, ffd4, vs, ps, gen, nstrip, ph, wc[3], rs, dev; const nce_model *m; } d1_key;
typedef struct { uint32_t frame, si, g838; d1_key k; u8 lblk[0x9Cu]; float r0[31][4]; uint32_t l7[8], w0[4]; } d1_ent;
static d1_ent s_d1t[D1_TAB]; static sa2v_d1_slots *s_d1pool, s_d1pre; static uint32_t s_d1pool_n, s_d1frame = 1, s_d1capn, s_d1draw0, s_d1vbad;
static d1_ent *s_d1rec, *s_d1cur; int s_d1mut_env;
#define s_d1mut s_d1mut_env
static const uint32_t d1_probe[][2] = { {0x025EFFD0u, 0x10u}, {0x025EFE50u, 0x10u}, {0x01934768u, 0x20u}, {0x01A55838u, 0x10u}, {0x0174F604u, 0x3Cu}, {0x019346DCu, 4u}, {0x01A557FCu, 4u}, {0x025F02D8u, 4u} };
static struct { uint32_t f0c, fmt; u8 pb[0xC0]; } s_d1v;
static struct { uint32_t calls, noscope, pre, replay, strips, rec, rec_fail, miss_key, miss_l730, miss_post, end_bad, pool, ver_ok, ver_bad, gbad, cat[8], first_cat, first_idx, first_model, chg[8], learn, conflict, passw, gmem_bad, gmem_first, wide_replay; } s_d1;
static sa2v_d1_slots *s_d1capdst; static uint32_t s_d1capmax;
/* round 3 (s.13): a == b in every material slot; lanes 1-3 of VS c155 and PS c0 (stack garbage of the game's upload leaf, read by no shader) are not compared */
static int d1m_begin(u8 *g, nce_ctx *c, const nce_model *m, const d1_key *k, uint32_t fmt); static const sa2v_d1_slots *d1m_garb(void);
static int d1_same_slots(const sa2v_d1_slots *a, const sa2v_d1_slots *b) {
    const unsigned g = 155u - D1_VB;
    return !memcmp(a, b, __builtin_offsetof(sa2v_d1_slots, vb)) && !memcmp(a->vb, b->vb, g * 16u) && !memcmp(a->vb[g], b->vb[g], 4) && !memcmp(a->vb[g + 1u], b->vb[g + 1u], (D1_VBN - g - 1u) * 16u) &&
           !memcmp(a->pf[0], b->pf[0], 4) && !memcmp(a->pf[1], b->pf[1], (D1_PN - 1u) * 16u) && !memcmp(a->pg, b->pg, sizeof a->pg);
}
static void d1_probe_get(const u8 *g, u8 *b) { unsigned k = 0; for (unsigned i = 0; i < 8; i++) { memcpy(b + k, g + d1_probe[i][0], d1_probe[i][1]); k += d1_probe[i][1]; } }
static void d1_cap(void) {
    if (sa2v_d1_cap == 1) { if (s_d1capdst && s_d1capn < s_d1capmax) sa2v_d3d9_d1_get(&s_d1capdst[s_d1capn]); }
    else {
        uint32_t idx = 0; uint32_t r = s_d1capn < D1_MAXS ? sa2v_d3d9_d1_vcmp(s_d1capn, &idx) : 0x40u;
#if !defined(__arm__) && !defined(__vita__)
        if ((r & 0x7Fu) && getenv("SA2V_D1_DBG")) { static int n; if (n++ < 4000) { extern void sa2v_d3d9_d1_vdiff(unsigned, uint32_t); sa2v_d3d9_d1_vdiff(s_d1capn, sa2v_nce_top ? sa2v_nce_top->model : 0); } }
#endif
        for (unsigned i = 7; i < 8; i++) if (r >> i & 1u) s_d1.cat[i]++;
        r &= 0x7Fu;
        if (r) { if (!s_d1.first_cat) { s_d1.first_cat = r; s_d1.first_idx = idx; } for (unsigned i = 0; i < 7; i++) if (r >> i & 1u) s_d1.cat[i]++; s_d1vbad = 1; }
    }
    s_d1capn++;
}
#if !defined(__arm__) && !defined(__vita__)
/* host write census of the walker + leaves (SA2V_D1_CENSUS=1: the candidate cache regions around every in-scope stock walker; =2: also all of 0x8A0000..0x2D00000 for every 16th call).
 * Prints `D1CEN region base+off count` at exit (d1_dump). Regions: 0-4 = MR[], 5 = rs object, 6 = 1AF1900, 7 = 25EFE00, 8 = 1A55780, 9 = wrapper object, 10 = data/bss (mode 2) */
static int s_d1cen = -1; static u8 *s_cenbuf, *s_cenbig; static uint32_t s_cen_n, s_cen_calls, s_cen_bign;
static struct { uint32_t lo, n; } s_cenr[10];
static struct { uint32_t reg, off, cnt, v0, v1; } s_cent[4096];
static void cen_add(uint32_t reg, uint32_t off, uint32_t v0, uint32_t v1) { for (uint32_t i = 0; i < s_cen_n; i++) if (s_cent[i].reg == reg && s_cent[i].off == off) { s_cent[i].cnt++; return; } if (s_cen_n < 4096u) { s_cent[s_cen_n].reg = reg; s_cent[s_cen_n].off = off; s_cent[s_cen_n].cnt = 1; s_cent[s_cen_n].v0 = v0; s_cent[s_cen_n].v1 = v1; s_cen_n++; } }
static void cen_begin(const u8 *g) {
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    for (unsigned i = 0; i < 5; i++) { s_cenr[i].lo = MR[i].lo; s_cenr[i].n = MR[i].hi - MR[i].lo; }
    s_cenr[5].lo = rs; s_cenr[5].n = 0x800u; s_cenr[6].lo = 0x01AF1900u; s_cenr[6].n = 0x100u; s_cenr[7].lo = 0x025EFE00u; s_cenr[7].n = 0x300u; s_cenr[8].lo = 0x01A55780u; s_cenr[8].n = 0xD0u; s_cenr[9].lo = dev; s_cenr[9].n = 0x400u;
    if (!s_cenbuf) s_cenbuf = (u8 *)malloc(0x4000u);
    uint32_t o = 0; for (unsigned i = 0; i < 10; i++) { memcpy(s_cenbuf + o, g + s_cenr[i].lo, s_cenr[i].n); o += s_cenr[i].n; }
    s_cen_calls++; s_cen_bign = 0;
    if (s_d1cen == 2 && !(s_cen_calls & 15u)) { if (!s_cenbig) s_cenbig = (u8 *)malloc(0x02D00000u - 0x008A0000u); memcpy(s_cenbig, g + 0x008A0000u, 0x02D00000u - 0x008A0000u); s_cen_bign = 1; }
}
static void cen_end(const u8 *g) {
    uint32_t o = 0;
    for (unsigned i = 0; i < 10; i++) { for (uint32_t k = 0; k + 4u <= s_cenr[i].n; k += 4u) if (memcmp(s_cenbuf + o + k, g + s_cenr[i].lo + k, 4)) cen_add(i, k, rd32(s_cenbuf + o + k), rd32(g + s_cenr[i].lo + k)); o += s_cenr[i].n; }
    if (s_cen_bign) for (uint32_t a = 0x008A0000u; a < 0x02D00000u; a += 4u) if (memcmp(s_cenbig + (a - 0x008A0000u), g + a, 4)) {
        int in = 0; for (unsigned i = 0; i < 10; i++) if (a >= s_cenr[i].lo && a < s_cenr[i].lo + s_cenr[i].n) in = 1;
        if (!in) cen_add(10, a, rd32(s_cenbig + (a - 0x008A0000u)), rd32(g + a)); }
}
static void cen_dump(void) { for (uint32_t i = 0; i < s_cen_n; i++) fprintf(stderr, "D1CEN %u %x+%x n %u of %u first %x->%x\n", s_cent[i].reg, s_cent[i].reg < 10u ? s_cenr[s_cent[i].reg].lo : 0u, s_cent[i].off, s_cent[i].cnt, s_cen_calls, s_cent[i].v0, s_cent[i].v1); }
#endif
static void d1m_dboff(void);
int sa2v_d1_set(int v) { d1m_dboff(); if (!&sa2v_d1_cap || !sa2v_d3d9_d1_ok) v = 0; if (v) sa2v_d1_cap_fn = d1_cap; sa2v_d1_mode = v; return v; }
static void d1_frame(void) { s_d1frame++; s_d1pool_n = 0; }
/* ---- s.14: the full memo (run.cfg d1_memo=1 records live one frame, 2 they survive Present). A record holds, per strip, the material slots the stock walker drew with, the
 * guest render-cache words its leaves wrote (write census: tools/s2/cen.py, SA2V_D1_CENSUS) and three word classes learnt from stock executions with an equal key:
 *   driven (D)       the walker changed the word: it stores the recorded value whatever was there (its leaves compare a cache and store on a difference);
 *   equal (E)        never seen changing: a replay requires the live word to equal the recorded one (then eliding = storing);
 *   pass-through (P) two executions left two different values untouched: the walker does not own the word; a replay neither compares nor stores it.
 * The light leaf is not a function of its targets alone (s.12): its footprint (rs+258h..2F4h, VS c40-58 / c70-81) is STRICT = the live values must equal what they were when the
 * record's walker started. A replay then puts the slots strip by strip and stores the guest words: front end AND guest render caches end as the stock walker leaves them (d1=2
 * compares both), so any key-matching call is replayable, not only the 2nd.. consecutive instance of a material (s.13's post_miss). */
enum { GB_ABS, GB_RS, GB_DEV };
static const struct { uint32_t base, off, nw; } D1G[] = { { GB_DEV, 0x60u, 4u }, { GB_DEV, 0xF0u, 4u }, { GB_DEV, 0x140u, 4u }, { GB_DEV, 0x310u, 8u }, { GB_RS, 0x258u, 48u }, { GB_RS, 0x620u, 8u }, { GB_RS, 0x3E0u, 16u },
                                                          { GB_ABS, 0x01934768u, 8u }, { GB_ABS, 0x025EFE50u, 1u }, { GB_ABS, 0x01A55838u, 3u } };
#define D1G_W 104u
#define D1G_STRICT0 20u      /* word index of rs+258h; the 39 words up to rs+2F4h are strict */
#define D1G_STRICTN 39u
#define D1_SW (sizeof(sa2v_d1_slots) / 4u)
#define D1M_SETS 64u     /* x 4 ways x 30 KB, one set (121 KB) calloc'ed at its first use (a model meets a few keys and light pre-states: one way each) */
#define D1M_WAYS 4u
#define D1M_TAB (D1M_SETS * D1M_WAYS)
typedef struct d1m_ent_ d1m_ent;
#define D1H_PUT 384u
#define D1H_EXC 64u
/* s.14c: the HOT part of a record (what a replay reads): which words are compare-exempt (bit mask), where the record's expected words differ from the one shared reference block
 * s_d1ref (exception list), and per strip the (word, value) pairs a replay stores. Built from the cold blocks below (which only record / learn runs touch). */
typedef struct { uint32_t ok, refver; uint32_t pmok, pmb[32];   /* s.17: pass-through words as a bit set; pmok = every cm / pm word is 0 or all ones, so the bit sets say everything */ uint32_t cmb[32], excb[32]; uint8_t gok, ngc, ngw, ngr, gci[D1G_W], gwi[D1G_W], grs[D1G_W], grl[D1G_W];   /* (gr*: the compare words as runs of consecutive addresses) */   /* s.14d: guest words to compare (equal class) / to store */
  uint16_t nexc, np[D1_MAXS + 1u]; uint16_t exi[D1H_EXC]; uint32_t exv[D1H_EXC]; uint16_t pi[D1H_PUT]; uint32_t pv[D1H_PUT]; } d1h_t;
struct d1m_ent_ { uint32_t valid, frame, any_pm, stamp, self_ok, ver, pa_ver; d1m_ent *pa_e;   /* pa: this entry passed the full compare right after pa_e's end state (and covers its pass-through words) */
  d1_key k; d1h_t h; sa2v_d1_slots s[D1_MAXS], x, cm, pm; uint32_t gpost[D1G_W], gx[D1G_W], gcm[D1G_W], gpm[D1G_W]; };
static d1m_ent *s_d1m[D1M_SETS], *s_d1mcur;   /* a set (4 ways, ~121 KB) is allocated when its first model arrives */ static sa2v_d1_slots s_d1mtmp[D1_MAXS], s_d1garb, s_d1strict; static uint32_t s_d1mgpre[D1G_W], s_d1mga[D1G_W]; static int s_d1mlearn, s_d1m_init; static uint32_t s_d1mstamp;
/* the sequence fast path: the entry whose replay (or verified stock execution) made the last draw. While no draw and no slot write happened since, the front end still holds that
 * entry's end state, so the same entry is valid again without reading the 4 KB (self_ok: its end state satisfies its own equal-class words) */
static struct { d1m_ent *e; uint32_t draws; } s_d1seq; static uint32_t s_d1fast, s_d1sets;
uint32_t s_d1sets_now(void) { return s_d1sets; }
_Static_assert(sizeof(sa2v_d1_slots) / 4u <= 1024u, "d1h_t masks");
static sa2v_d1_slots s_d1ref; static uint32_t s_d1refver, s_d1exc_since, s_d1h_over, s_d1h_rebase, s_d1h_built;
static uint32_t s_d1db[32], s_d1db_valid, s_d1db_bad, s_d1db_full, s_d1db_inc; static int s_d1dbchk = -1;   /* s.14d: the live-vs-reference bit set, kept up to date from the front end's sticky dirty masks */
static uint8_t s_d1mru[D1M_SETS];
static uint32_t s_d1wk[5];   /* work per call, for sizing: ways visited, guest words compared, exception words checked, non-shortcut matches, put words */
static uint64_t s_d1pt[6]; static uint32_t s_d1pn;   /* d1_prof: us in key / lookup+compare / put / draw / tail of replays, and of stock runs that record */
#define D1P_NOW() ((sa2v_d1_prof && sa2v_plat_mono_us) ? sa2v_plat_mono_us() : 0ull)
/* d1_prof=2 (s.16): the compare window split by clock reads: [0] way loop up to the key compare (first touch of a record), [1] guest word runs, [2] the front-end bit-set update
 * (dbupd / full diff), [3] bit test + exception words + the rest of d1m_match, [4] after the loop to the first put; s_d1pc_n = clock reads taken */
static uint64_t s_d1pc[5], s_d1pc_mark, s_d1pc_db; static uint32_t s_d1pc_n;
static uint32_t s_d1pair[4];   /* s.17 pair check: by bit sets, by the full scan, both (verify), disagreements */
#define D1P2(slot) do { if (__builtin_expect(sa2v_d1_prof == 2, 0)) { const uint64_t n_ = D1P_NOW(); s_d1pc[slot] += n_ - s_d1pc_mark; s_d1pc_mark = n_; s_d1pc_n++; } } while (0)
static void d1m_dboff(void) { s_d1db_valid = 0; sa2v_d1_acc_on = 0; }
static void d1h_build(d1m_ent *e) {
    d1h_t *h = &e->h; const uint32_t ns = e->k.nstrip;
    { unsigned nc = 0, nw = 0; for (unsigned w = 0; w < D1G_W; w++) { if (!e->gcm[w]) h->gci[nc++] = (uint8_t)w; if (!e->gpm[w] && (e->gcm[w] || e->gpost[w] != e->gx[w])) h->gwi[nw++] = (uint8_t)w; } h->ngc = (uint8_t)nc; h->ngw = (uint8_t)nw; h->gok = 1;
      unsigned nr = 0; for (unsigned i = 0; i < nc; i++) { const unsigned w = h->gci[i]; if (nr && h->grs[nr - 1u] + h->grl[nr - 1u] == w && s_d1mga[w] == s_d1mga[w - 1u] + 4u) h->grl[nr - 1u]++; else { h->grs[nr] = (uint8_t)w; h->grl[nr] = 1; nr++; } } h->ngr = (uint8_t)nr; }
    const uint32_t *x = (const uint32_t *)&e->x, *cm = (const uint32_t *)&e->cm, *pm = (const uint32_t *)&e->pm;
    { int full = 1; memset(h->pmb, 0, sizeof h->pmb);
      for (unsigned w = 0; w < D1_SW; w++) { if (pm[w]) h->pmb[w >> 5] |= 1u << (w & 31u); if ((pm[w] && pm[w] != 0xFFFFFFFFu) || (cm[w] && cm[w] != 0xFFFFFFFFu)) full = 0; }
      h->pmok = (uint32_t)full; }
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t *ref = (const uint32_t *)&s_d1ref; unsigned ne = 0, np = 0; int over = 0;
        memset(h->cmb, 0, sizeof h->cmb); memset(h->excb, 0, sizeof h->excb);
        for (unsigned w = 0; w < D1_SW; w++) {
            if (cm[w]) h->cmb[w >> 5] |= 1u << (w & 31u);
            else if (x[w] != ref[w]) { if (ne < D1H_EXC) { h->exi[ne] = (uint16_t)w; h->exv[ne] = x[w]; h->excb[w >> 5] |= 1u << (w & 31u); ne++; } else over = 1; }
        }
        h->nexc = (uint16_t)ne; h->np[0] = 0;
        for (unsigned i = 0; i < ns && !over; i++) {
            const uint32_t *si = (const uint32_t *)&e->s[i], *sp = i ? (const uint32_t *)&e->s[i - 1u] : x;
            for (unsigned w = 0; w < D1_SW; w++) if (!pm[w] && ((!i && cm[w]) || si[w] != sp[w])) { if (np < D1H_PUT) { h->pi[np] = (uint16_t)w; h->pv[np] = si[w]; np++; } else { over = 1; break; } }
            h->np[i + 1u] = (uint16_t)np;
        }
        h->refver = s_d1refver; h->ok = !over; s_d1h_built++;
        if (!over || pass) { if (over) s_d1h_over++; return; }
        /* the reference no longer resembles what records expect: take this record's expected block (every other record rebuilds its lists at its next lookup) */
        if (++s_d1exc_since < 16u) { s_d1h_over++; return; }
        s_d1exc_since = 0; s_d1ref = e->x; s_d1refver++; s_d1h_rebase++;
    }
}
/* the live front end satisfies the record's equal-class words: sparse = (live vs reference) bits outside the exempt / exception words must be clear, and the exception words equal */
static int d1m_match(d1m_ent *t, uint32_t *db, int *have_db) {
    d1h_t *h = &t->h;
    if (!(sa2v_d1_sparse & 1)) return sa2v_d3d9_d1_same(&t->x, &t->cm);
    if (h->refver != s_d1refver) d1h_build(t);
    if (!h->ok) return sa2v_d3d9_d1_same(&t->x, &t->cm);
    if (!*have_db) {
        const uint64_t dbt0 = sa2v_d1_prof == 2 ? D1P_NOW() : 0ull;
        *have_db = 1; (void)db;
        if ((sa2v_d1_sparse & 4) && s_d1db_valid == s_d1refver && s_d1mut != 12) {
            if (s_d1mut != 13) sa2v_d3d9_d1_dbupd(&s_d1ref, s_d1db);   /* (mutant 13: never updated) */
            s_d1db_inc++;
#if !defined(__arm__) && !defined(__vita__)
            if (s_d1dbchk < 0) s_d1dbchk = getenv("SA2V_D1_DBCHK") != NULL;
#endif
            if (s_d1dbchk > 0 || sa2v_d1_mode == 2) { uint32_t f[32]; sa2v_d3d9_d1_diff(&s_d1ref, f); if (memcmp(f, s_d1db, sizeof f)) { s_d1db_bad++; if (s_d1mut != 13) memcpy(s_d1db, f, sizeof f); } }   /* (verify / host check: the incremental set against a full pass) */
        } else {
            sa2v_d3d9_d1_diff(&s_d1ref, s_d1db); s_d1db_full++;
            if (sa2v_d1_sparse & 4) { sa2v_d3d9_d1_dbreset(); sa2v_d1_acc_on = 1; s_d1db_valid = s_d1refver; }
        }
        if (sa2v_d1_prof == 2) { s_d1pc_db += D1P_NOW() - dbt0; s_d1pc_n += 2; }
    }
    uint32_t r = 0; for (unsigned c2 = 0; c2 < 32u; c2++) r |= s_d1db[c2] & ~(h->cmb[c2] | h->excb[c2]);
    if (r) return 0;
    s_d1wk[3]++; s_d1wk[2] += h->nexc;
    for (unsigned i = 0; i < h->nexc; i++) if (sa2v_d3d9_d1_getw(h->exi[i]) != h->exv[i]) return 0;
    return 1;
}
static inline void d1m_put(const d1m_ent *e, unsigned i, const sa2v_d1_slots *pm) {
    const d1h_t *h = &e->h;
    if ((sa2v_d1_sparse & 1) && h->ok && h->refver == s_d1refver) { s_d1wk[4] += (uint32_t)(h->np[i + 1u] - h->np[i]); sa2v_d3d9_d1_putw(h->pi + h->np[i], h->pv + h->np[i], (unsigned)(h->np[i + 1u] - h->np[i])); }
    else sa2v_d3d9_d1_putm(&e->s[i], pm);
}
/* the polygon list without its strip chunks' payload (sparse bit 2): chunk headers and every non-strip chunk (material colours, texture ids, flag words = what the walker's leaves
 * read). The strips' bytes are NCE's own validity (model_hash / probes), and hashing them cost ~10 us a call on the Vita. 0 = does not parse. */
static uint32_t plist_mat_hash(const u8 *g, uint32_t plist) {
    uint32_t h = 0x811C9DC5u, p = plist;
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) return 0;
        const uint32_t hdr = rd16u_(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) return hmix(h, 0xFFu) | 1u;
        if (t < 8u) { h = hmix(h, hdr); p += 2u; }
        else if (t < 0x10u) { h = hmix(h, rd32(g + p)); p += 4u; }
        else { const int16_t sz = (int16_t)rd16u_(g + p + 2u); if (sz < 0) return 0; h = hmix(h, rd32(g + p));
               if (t < 0x40u) { for (uint32_t q = 0; q < 2u * (uint32_t)sz; q += 2u) h = hmix(h, rd16u_(g + p + 4u + q)); } else h = hmix(h, rd16u_(g + p + 4u));
               p += 4u + 2u * (uint32_t)sz; }
    }
    return 0;
}
static void d1m_self(d1m_ent *e) {
    const uint32_t *x = (const uint32_t *)&e->x, *cm = (const uint32_t *)&e->cm, *sl = (const uint32_t *)&e->s[e->k.nstrip - 1u]; uint32_t r = 0;
    for (unsigned w = 0; w < D1_SW; w++) r |= (x[w] ^ sl[w]) & ~cm[w];
    for (unsigned w = 0; w < D1G_W; w++) r |= (e->gx[w] ^ e->gpost[w]) & ~e->gcm[w];
    e->self_ok = !r; if (s_d1seq.e == e) s_d1seq.e = NULL;
    e->ver++; e->pa_e = NULL;
    if (sa2v_d1_sparse & 1) { if (!s_d1refver) { s_d1ref = e->x; s_d1refver = 1; } d1h_build(e); }
}
/* The sets live outside the C heap on the Vita: newlib's heap is 4 MB in total (main.c _newlib_heap_size_user); d1d's calloc per set failed after 8 sets (Vita verify: pool_full 84,745
 * of 158k calls). One USER_RW block for all 64 sets (7.8 MB, tried once at the first memo call); host: calloc per set. D1M_SETS_MAX (host env SA2V_D1_SETS) = the d1d failure as a test. */
static uint32_t s_d1sets_max = D1M_SETS; static int s_d1blk_err;
#if defined(__arm__) || defined(__vita__)
#include <psp2/kernel/sysmem.h>
static u8 *s_d1blk; static int s_d1blk_tried;
static d1m_ent *d1m_set_alloc(uint32_t si) {
    if (!s_d1blk_tried) {
        s_d1blk_tried = 1;
        const uint32_t bytes = (uint32_t)((sizeof(d1m_ent) * D1M_TAB + 0xFFFFFu) & ~(size_t)0xFFFFFu);
        SceUID b = sceKernelAllocMemBlock("sa2v_d1_memo", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, NULL); void *q = NULL;
        if (b < 0) s_d1blk_err = (int)b; else if (sceKernelGetMemBlockBase(b, &q) < 0) { sceKernelFreeMemBlock(b); s_d1blk_err = -1; } else s_d1blk = (u8 *)q;
    }
    if (!s_d1blk) return NULL;
    d1m_ent *e = (d1m_ent *)(void *)(s_d1blk + (size_t)si * D1M_WAYS * sizeof(d1m_ent));
    memset(e, 0, D1M_WAYS * sizeof(d1m_ent));
    return e;
}
#else
static d1m_ent *d1m_set_alloc(uint32_t si) { (void)si; { static int in; if (!in) { in = 1; const char *e = getenv("SA2V_D1_SETS"); if (e) s_d1sets_max = (uint32_t)atoi(e); } } extern uint32_t s_d1sets_now(void); if (s_d1sets_now() >= s_d1sets_max) return NULL; return (d1m_ent *)calloc(D1M_WAYS, sizeof(d1m_ent)); }
#endif
static void d1m_static(void) {
    memset(&s_d1garb, 0, sizeof s_d1garb); memset(&s_d1strict, 0, sizeof s_d1strict);
    s_d1garb.pad = 0xFFFFFFFFu; memset(&s_d1garb.vb[155u - D1_VB][1], 0xFF, 12); memset(&s_d1garb.pf[0][1], 0xFF, 12);
    for (unsigned t = 0; t < D1_ST; t++) s_d1garb.ss[t][0] = 0xFFFFFFFFu;   /* (sampler type 0 does not exist; a put never stores it) */
    memset(s_d1strict.vb[40u - D1_VB], 0xFF, 19u * 16u); memset(s_d1strict.vb[70u - D1_VB], 0xFF, 12u * 16u);
    s_d1m_init = 1;
}
static const sa2v_d1_slots *d1m_garb(void) { if (!s_d1m_init) d1m_static(); return &s_d1garb; }
static int d1g_addrs(uint32_t rs, uint32_t dev, uint32_t *a) {
    if (!in_guest(rs) || !in_guest(dev)) return 0;
    unsigned n = 0;
    for (unsigned i = 0; i < sizeof D1G / sizeof D1G[0]; i++) { const uint32_t b = (D1G[i].base == GB_RS ? rs : D1G[i].base == GB_DEV ? dev : 0u) + D1G[i].off; for (unsigned k = 0; k < D1G[i].nw; k++) a[n++] = b + 4u * k; }
    return 1;
}
/* d1=2: the candidate cache regions (the leaves' memos' digests cover the same ones) before the stock walker, with the record's stores applied = what they must be after it */
static struct { uint32_t lo, n; } s_d1vr[10]; static u8 *s_d1vbuf;
static void d1v_regions(const u8 *g) {
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    for (unsigned i = 0; i < 5; i++) { s_d1vr[i].lo = MR[i].lo; s_d1vr[i].n = MR[i].hi - MR[i].lo; }
    s_d1vr[5].lo = rs; s_d1vr[5].n = 0x800u; s_d1vr[6].lo = 0x01AF1900u; s_d1vr[6].n = 0x100u; s_d1vr[7].lo = 0x025EFE00u; s_d1vr[7].n = 0x300u; s_d1vr[8].lo = 0x01A55780u; s_d1vr[8].n = 0xD0u; s_d1vr[9].lo = dev; s_d1vr[9].n = 0x400u;
}
static void d1v_predict(const u8 *g, const d1m_ent *e, const uint32_t *ga) {
    if (!s_d1vbuf) s_d1vbuf = (u8 *)malloc(0x4000u);
    if (!s_d1vbuf) { s_d1.pool++; return; }   /* (counted: without the buffer the guest-region check is vacuous) */
    d1v_regions(g);
    uint32_t o = 0;
    for (unsigned i = 0; i < 10; i++) {
        memcpy(s_d1vbuf + o, g + s_d1vr[i].lo, s_d1vr[i].n);
        for (unsigned w = 0; w < D1G_W; w++) if (!e->gpm[w] && ga[w] >= s_d1vr[i].lo && ga[w] + 4u <= s_d1vr[i].lo + s_d1vr[i].n) memcpy(s_d1vbuf + o + (ga[w] - s_d1vr[i].lo), &e->gpost[w], 4);
        o += s_d1vr[i].n;
    }
}
static int d1v_check(const u8 *g) {
    if (!s_d1vbuf) return 1;
    uint32_t o = 0;
    for (unsigned i = 0; i < 10; i++) {
        if (memcmp(s_d1vbuf + o, g + s_d1vr[i].lo, s_d1vr[i].n)) {
            for (uint32_t k = 0; k + 4u <= s_d1vr[i].n; k += 4u) if (memcmp(s_d1vbuf + o + k, g + s_d1vr[i].lo + k, 4)) {
                if (!s_d1.gmem_first) s_d1.gmem_first = s_d1vr[i].lo + k;
#if !defined(__arm__) && !defined(__vita__)
                if (getenv("SA2V_D1_DBG")) { static int n; if (n++ < 200) fprintf(stderr, "D1GMEM region %u %x (rs%+d dev%+d) predicted %x stock %x\n", i, s_d1vr[i].lo + k, (int)(s_d1vr[i].lo + k - s_d1vr[5].lo), (int)(s_d1vr[i].lo + k - s_d1vr[9].lo), rd32(s_d1vbuf + o + k), rd32(g + s_d1vr[i].lo + k)); }
#endif
            }
            return 0;
        }
        o += s_d1vr[i].n;
    }
    return 1;
}
static void d1m_fresh(d1m_ent *e, const d1_key *k, const uint32_t *gnow) {
    const uint32_t ns = k->nstrip; const uint32_t *pre = (const uint32_t *)&s_d1pre, *t0 = (const uint32_t *)&s_d1mtmp[0], *gb = (const uint32_t *)&s_d1garb, *sb = (const uint32_t *)&s_d1strict;
    e->k = *k; e->any_pm = 0;
    for (unsigned i = 0; i < ns; i++) e->s[i] = s_d1mtmp[i];
    memset(&e->pm, 0, sizeof e->pm); memset(e->gpm, 0, sizeof e->gpm);
    uint32_t *x = (uint32_t *)&e->x, *cm = (uint32_t *)&e->cm;
    for (unsigned w = 0; w < D1_SW; w++) {
        if (sb[w]) { x[w] = pre[w]; cm[w] = 0; }
        else { x[w] = t0[w]; cm[w] = (gb[w] || pre[w] != t0[w] || s_d1mut == 8) ? 0xFFFFFFFFu : 0u; }   /* (mutant 8: every word driven = no equal-class check) */
    }
    for (unsigned w = 0; w < D1G_W; w++) {
        const int strict = w - D1G_STRICT0 < D1G_STRICTN;
        e->gpost[w] = gnow[w]; e->gx[w] = strict ? s_d1mgpre[w] : gnow[w]; e->gcm[w] = (!strict && (s_d1mgpre[w] != gnow[w] || s_d1mut == 8)) ? 0xFFFFFFFFu : 0u;
    }
    if (s_d1mut == 9) e->gpost[D1G_W - 3u] ^= 0x100u;   /* mutant 9: a wrong recorded guest cache word ([1A55838]) */
    e->frame = s_d1frame; e->valid = 1; d1m_self(e);
}
/* a stock execution with an equal key and equal strict words that a replay refused: what it teaches. 0 = it contradicts the record (the caller replaces the record) */
static int d1m_merge(d1m_ent *e, const uint32_t *gnow) {
    const uint32_t ns = e->k.nstrip; const uint32_t *pre = (const uint32_t *)&s_d1pre, *gb = (const uint32_t *)&s_d1garb, *sb = (const uint32_t *)&s_d1strict;
    uint32_t *cm = (uint32_t *)&e->cm, *pm = (uint32_t *)&e->pm; const uint32_t *t0 = (const uint32_t *)&s_d1mtmp[0], *r0 = (const uint32_t *)&e->s[0];
    /* pass 1: contradictions */
    for (unsigned w = 0; w < D1_SW; w++) {
        if (gb[w] || pm[w]) continue;
        int same = 1, untouched = 1, flat = 1;
        for (unsigned i = 0; i < ns; i++) { const uint32_t tv = ((const uint32_t *)&s_d1mtmp[i])[w], rv = ((const uint32_t *)&e->s[i])[w]; if (tv != rv) same = 0; if (tv != pre[w]) untouched = 0; if (rv != r0[w]) flat = 0; }
        if (same) continue;
        if (sb[w] || cm[w] || !untouched || !flat) return 0;
    }
    for (unsigned w = 0; w < D1G_W; w++) {
        if (e->gpm[w] || gnow[w] == e->gpost[w]) continue;
        if (w - D1G_STRICT0 < D1G_STRICTN || e->gcm[w] || gnow[w] != s_d1mgpre[w]) return 0;
    }
    /* pass 2: learn */
    for (unsigned w = 0; w < D1_SW; w++) {
        if (gb[w] || sb[w] || pm[w]) continue;
        if (t0[w] != r0[w]) { pm[w] = cm[w] = 0xFFFFFFFFu; e->any_pm = 1; s_d1.passw++; }
        else if (pre[w] != t0[w]) cm[w] = 0xFFFFFFFFu;
        else { int same = 1; for (unsigned i = 1; i < ns; i++) if (((const uint32_t *)&s_d1mtmp[i])[w] != ((const uint32_t *)&e->s[i])[w]) same = 0; if (!same) { pm[w] = cm[w] = 0xFFFFFFFFu; e->any_pm = 1; s_d1.passw++; } }
    }
    for (unsigned w = 0; w < D1G_W; w++) {
        if (e->gpm[w] || w - D1G_STRICT0 < D1G_STRICTN) continue;
        if (gnow[w] != e->gpost[w]) { e->gpm[w] = e->gcm[w] = 0xFFFFFFFFu; s_d1.passw++; }
        else if (s_d1mgpre[w] != gnow[w]) e->gcm[w] = 0xFFFFFFFFu;
    }
    d1m_self(e);
    return 1;
}
static int d1m_begin(u8 *g, nce_ctx *c, const nce_model *m, const d1_key *k, uint32_t fmt) {
    if (!s_d1m_init) d1m_static();
    uint32_t *ga = s_d1mga;
    { static uint32_t lrs, ldev; if (k->rs != lrs || k->dev != ldev || !lrs) { if (!d1g_addrs(k->rs, k->dev, ga)) { lrs = 0; s_d1.pre++; return 0; } lrs = k->rs; ldev = k->dev; } }
    if (!sa2v_d3d9_nce_vsrows_eq) { s_d1.pre++; return 0; }
    /* d1_sparse bit 8 (core-0 plan 2026-12-11): the set index hashes the whole key, not the model alone. A model drawn by many instances with
     * different keys (DC stage objects: 9-13 a frame) kept all its keys in one 4-way set and evicted them every frame (Vita DC: 49k records vs 118k
     * replays). Only which set a key lives in changes; lookup, compare and replay are as before (a switch mid-run = misses until re-recorded). */
    uint32_t si_ = (k->model * 2654435761u) >> 26;
    if (sa2v_d1_sparse & 8) { const uint32_t *kw = (const uint32_t *)(const void *)k; uint32_t h = 0x811C9DC5u;
        for (unsigned i = 0; i < offsetof(d1_key, m) / 4u; i++) h = (h ^ kw[i]) * 16777619u;
        si_ = (h * 2654435761u) >> 26; }
    if (!s_d1m[si_]) { s_d1m[si_] = d1m_set_alloc(si_); if (!s_d1m[si_]) { s_d1.pool++; return 0; } s_d1sets++; }
    d1m_ent *set = s_d1m[si_], *e = NULL, *le = NULL;
    s_d1mlearn = 0;
    int keyed = 0, model_seen = 0, fast = 0, have_db = 0; uint32_t db[32];
    const uint64_t pt1 = D1P_NOW(); s_d1pc_mark = pt1;
    const int seq = s_d1seq.e && (s_d1mut == 10 || (sa2v_d3d9_nce_draw_count() == s_d1seq.draws && sa2v_d3d9_d1_clean()));   /* (mutant 10: no cleanliness check) */
    for (unsigned wq = 0; wq < D1M_WAYS; wq++) {
        const unsigned wy = (wq + s_d1mru[si_]) & (D1M_WAYS - 1u);   /* (the way that matched last time first) */
        d1m_ent *t = &set[wy];
        if (!t->valid || (sa2v_d1_memo != 2 && t->frame != s_d1frame)) continue;
        if (t->k.model == k->model) model_seen = 1;
        s_d1wk[0]++;
        if (memcmp(&t->k, k, sizeof *k)) continue;
        keyed = 1;
        D1P2(0);
        uint32_t gr = 0;
        if ((sa2v_d1_sparse & 4) && t->h.gok) { const d1h_t *h_ = &t->h; for (unsigned i = 0; i < h_->ngr && !gr; i++) { const unsigned w = h_->grs[i]; const uint32_t *lv_ = (const uint32_t *)(const void *)(g + ga[w]); for (unsigned q = 0; q < h_->grl[i]; q++) gr |= rd32((const u8 *)(lv_ + q)) ^ t->gx[w + q]; } s_d1wk[1] += h_->ngr; }
        else for (unsigned w = 0; w < D1G_W; w++) gr |= (rd32(g + ga[w]) ^ t->gx[w]) & ~t->gcm[w];
        D1P2(1);
        if (!gr && seq && t == s_d1seq.e && t->self_ok) { e = t; fast = 1; s_d1fast++; break; }
        if (!gr && seq && t->pa_e == s_d1seq.e && t->pa_ver == s_d1seq.e->ver) { e = t; s_d1fast++; break; }
        s_d1pc_db = 0;
        const int mt_ = !gr && d1m_match(t, db, &have_db);
        if (__builtin_expect(sa2v_d1_prof == 2, 0)) { const uint64_t n_ = D1P_NOW(); s_d1pc[2] += s_d1pc_db; s_d1pc[3] += n_ - s_d1pc_mark - s_d1pc_db; s_d1pc_mark = n_; s_d1pc_n++; }
        if (mt_) {
            e = t;
            if (seq) {   /* remember the pair when the verdict cannot depend on the predecessor's pass-through words */
                const d1m_ent *pe = s_d1seq.e; uint32_t r = 0;
                /* s.17 (Vita m123: this scan of two cold 4 KB blocks was ~16 us a replay): with whole-word masks on both sides (pmok) the question "a pass-through
                 * word of the predecessor that this record compares" is the same on the bit sets, 32 words. Verify / SA2V_D1_DBCHK: both computed and compared. */
                if (pe->any_pm) {
                    const int bits = (sa2v_d1_sparse & 1) && pe->h.pmok && t->h.pmok && s_d1mut != 14;
                    if (bits) { for (unsigned c2 = 0; c2 < 32u; c2++) r |= pe->h.pmb[c2] & ~t->h.cmb[c2]; s_d1pair[0]++; }
                    if (!bits || s_d1dbchk > 0 || sa2v_d1_mode == 2) { uint32_t r2 = 0; const uint32_t *pp = (const uint32_t *)&pe->pm, *tc = (const uint32_t *)&t->cm; for (unsigned w = 0; w < D1_SW; w++) r2 |= pp[w] & ~tc[w];
                        if (bits) { s_d1pair[2]++; if ((r != 0) != (r2 != 0)) s_d1pair[3]++; } else s_d1pair[1]++; r = r2; }
                }
                if (!r) { t->pa_e = s_d1seq.e; t->pa_ver = pe->ver; }
            }
            break;
        }
        if (!le) {   /* strict words equal = a stock execution this way can learn from */
            uint32_t sg = 0; for (unsigned w = D1G_STRICT0; w < D1G_STRICT0 + D1G_STRICTN; w++) sg |= rd32(g + ga[w]) ^ t->gx[w];
            if (!sg && sa2v_d3d9_nce_vsrows_eq(40u, 19u, t->x.vb[40u - D1_VB]) && sa2v_d3d9_nce_vsrows_eq(70u, 12u, t->x.vb[70u - D1_VB])) le = t;
        }
    }
    if (e) {
        e->stamp = ++s_d1mstamp; s_d1mru[si_] = (uint8_t)(e - set);
        {
            const sa2v_d1_slots *pm = e->any_pm ? &e->pm : NULL;
            if (sa2v_d1_mode == 2) {
                s_d1mcur = e; sa2v_d3d9_d1_get(&s_d1pre);
                for (unsigned i = 0; i < m->nstrip; i++) { if (!(fast && m->nstrip == 1u)) d1m_put(e, i, pm); sa2v_d3d9_d1_vsave(i); }   /* (exactly what the replay would do, shortcut included) */
                sa2v_d3d9_d1_put(&s_d1pre);
                d1v_predict(g, e, ga);
                uint32_t off = rd32(g + 0x01933F0Cu); for (unsigned i = 0; i < m->nstrip; i++) off += m->st[i].nexp * NCE_STRIDE;
                s_d1v.f0c = off; s_d1v.fmt = fmt; d1_probe_get(g, s_d1v.pb);
                s_d1capn = 0; s_d1vbad = 0; sa2v_d1_cap = 2;
                return 3;
            }
            D1_LIVE(k->model);
            uint64_t pt2 = D1P_NOW(); s_d1pt[1] += pt2 - pt1;
            if (sa2v_d1_prof == 2) s_d1pc[4] += pt2 - s_d1pc_mark;
            for (unsigned i = 0; i < m->nstrip; i++) {
                const nce_strip *st = &m->st[i];
                if (__builtin_expect(s_d1mut == 2, 0)) { sa2v_d1_slots t = e->s[i]; t.rs[27] ^= 1u; sa2v_d3d9_d1_putm(&t, pm); }
                else if (!(fast && m->nstrip == 1u)) d1m_put(e, i, pm);   /* (fast + one strip: the front end holds exactly these slots) */
                if (sa2v_d1_prof) { const uint64_t t3 = D1P_NOW(); s_d1pt[2] += t3 - pt2; pt2 = t3; }
                sa2v_d3d9_d1_draw(st->blk, st->gbase, st->gstart, st->nvtx, st->nexp);
                if (sa2v_d1_prof) { const uint64_t t3 = D1P_NOW(); s_d1pt[3] += t3 - pt2; pt2 = t3; }
                wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + st->nexp * NCE_STRIDE);
            }
            D1_LIVE(0);
            if ((sa2v_d1_sparse & 4) && e->h.gok) { const d1h_t *h_ = &e->h; for (unsigned i = 0; i < h_->ngw; i++) { const unsigned w = h_->gwi[i]; wr32(g + ga[w], e->gpost[w]); } }
            else for (unsigned w = 0; w < D1G_W; w++) if (!e->gpm[w]) wr32(g + ga[w], e->gpost[w]);
            s_d1seq.e = e; s_d1seq.draws = sa2v_d3d9_nce_draw_count();
            wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
            wr32(g + 0x0174F7E8u, fmt);
            /* the native leaf memos that remember "the last execution" did not see this one: they start over (their value caches l730c / l3f0c stay: pure functions) */
            if (s_d1mut != 11) { L7.valid = 0; s_last_valid = 0; for (unsigned q = 0; q < 8; q++) LM[q].valid = 0; }
            c->k = m->nstrip; s_st.served_strips += m->nstrip; s_d1.replay++; s_d1.strips += m->nstrip; if (!sa2v_d1_scope) s_d1.wide_replay++;
            e->frame = s_d1frame;
            if (sa2v_d1_prof) { s_d1pt[4] += D1P_NOW() - pt2; s_d1pn++; }
            return 1;
        }
    }
    if (le) { e = le; s_d1mlearn = 1; s_d1.miss_post++; }
    else {
        if (keyed) s_d1.miss_l730++; else if (model_seen) s_d1.miss_key++;
        e = &set[0];
        for (unsigned wy = 0; wy < D1M_WAYS; wy++) { d1m_ent *t = &set[wy]; if (!t->valid || (sa2v_d1_memo != 2 && t->frame != s_d1frame)) { e = t; break; } if (t->stamp < e->stamp) e = t; }
    }
    e->stamp = ++s_d1mstamp;
    /* stock walker, recorded */
    sa2v_d3d9_d1_get(&s_d1pre);
    for (unsigned w = 0; w < D1G_W; w++) s_d1mgpre[w] = rd32(g + ga[w]);
    if (!s_d1mlearn) { e->valid = 0; e->k = *k; }
    s_d1mcur = e; s_d1capn = 0; s_d1draw0 = sa2v_d3d9_nce_draw_count(); s_d1capdst = s_d1mtmp; s_d1capmax = m->nstrip; sa2v_d1_cap = 1;
    return 2;
}
static void d1m_end2(const u8 *g, const nce_ctx *c) {
    d1m_ent *e = s_d1mcur; s_d1mcur = NULL;
    const uint32_t ns = e->k.nstrip;
    if (!(c && c->mode == NCE_SERVE && c->k == ns && s_d1capn == ns && sa2v_d3d9_nce_draw_count() - s_d1draw0 == ns)) { s_d1.rec_fail++; if (!s_d1mlearn) e->valid = 0; return; }
    uint32_t gnow[D1G_W]; for (unsigned w = 0; w < D1G_W; w++) gnow[w] = rd32(g + s_d1mga[w]);
    if (s_d1mlearn) { if (d1m_merge(e, gnow)) { s_d1.learn++; e->frame = s_d1frame; return; } s_d1.conflict++; }
    const d1_key k = e->k; d1m_fresh(e, &k, gnow); s_d1.rec++;
}
int sa2v_d1_begin(u8 *g, uint32_t model) {
    nce_ctx *c = sa2v_nce_top;
    if (!c || c->mode != NCE_SERVE) return 0;
    s_d1.calls++;
    const uint64_t pt0 = D1P_NOW();
    sa2v_nce_gmem = g; memset(sa2v_d1_l7, 0, sizeof sa2v_d1_l7); s_d1cur = NULL; sa2v_d1_wlog[0] = 0;
    if (!sa2v_d1_scope) { s_d1.noscope++; if (!sa2v_d1_wide) return 0; }
    const nce_model *m = c->m; const uint32_t w = rd32(g + 0x01A557C0u);
    d1_key k; memset(&k, 0, sizeof k);
    if (c->k || c->verify || !m->nstrip || m->nstrip > D1_MAXS || sa2v_nce_chain != 1 || sa2v_cpk_e750 != 1 || g[0x01A5570Au] || rd32(g + 0x01933F04u) || !w ||
        rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !sa2v_e750_cm_idle()) { s_d1.pre++; return 0; }
    uint32_t fmt = 0;
    for (unsigned i = 0; i < m->nstrip; i++) {
        fmt = rd32(g + (m->st[i].uv16 ? 0x0174F800u : 0x0174F804u));
        if (rd32(g + fmt + 0x24u) != 24u || !rd32(g + fmt + 0x1Cu) || !sa2v_d3d9_d1_ok(m->st[i].blk, &k.vs, &k.ps, &k.gen)) { s_d1.pre++; return 0; }
    }
    k.model = model; k.m = m; k.nstrip = m->nstrip; k.texl = s_d1mut == 3 ? 0u : rd32(g + rd32(g + 0x02670544u) + 0x20u); k.flags = rd32(g + 0x025F02D8u);
    memcpy(k.acc, g + 0x025EFFD0u, 16); k.b6dc = rd32(g + 0x019346DCu); k.w360 = rd32(g + 0x0174B360u); k.w2e0 = rd32(g + 0x026702E0u);
    k.f004 = rd32(g + 0x008AF004u); k.ffd4 = rd32(g + 0x0165DFD4u);
    /* the walker's change detector: [1A55838] = the material flags the last walker saw, [1A5583C] = forced bits (0x42D340 sets them), [1A55840]: it runs 0x42C730 and
     * the blend leaf only for changed / forced bits, so they are inputs of what the walker does (left as they are by a replay: more bits pending, never fewer) */
    if (s_d1mut != 6) memcpy(k.wc, g + 0x01A55838u, 12);
    if (!m->plist || !m->plen || !in_guest(m->plist)) { s_d1.pre++; return 0; }
    k.ph = s_d1mut == 5 ? 0u : (sa2v_d1_sparse & 2) ? plist_mat_hash(g, m->plist) : hash_bytes(g + m->plist, m->plen, 0x811C9DC5u);
    if ((sa2v_d1_sparse & 2) && !k.ph && s_d1mut != 5) { s_d1.pre++; return 0; }   /* the polygon list (material / texture chunks): the game rewrites some between instances */
#if !defined(__arm__) && !defined(__vita__)
    if (s_d1cen < 0) { const char *ce = getenv("SA2V_D1_CENSUS"); s_d1cen = ce ? atoi(ce) : 0; }
    if (s_d1cen) { cen_begin(g); return 4; }
#endif
    k.rs = rd32(g + 0x01A557BCu); k.dev = w;
    if (sa2v_d1_prof) s_d1pt[0] += D1P_NOW() - pt0;
    if (sa2v_d1_memo) return d1m_begin(g, c, m, &k, fmt);
    d1_ent *e = &s_d1t[(model * 2654435761u) >> 26];
    if (e->frame == s_d1frame && !memcmp(&e->k, &k, sizeof k)) {
        const sa2v_d1_slots *sl = &s_d1pool[e->si];
        if (sa2v_d1_ip && sa2v_d1_mode == 1 && s_d1mut != 7 && s_d1mut != 4 && s_d1mut != 1 && sa2v_d3d9_nce_vsrows_eq) {   /* s.14: the two preconditions against the live front end, no 4 KB copy */
            const uint32_t rs_ = k.rs;
            if (!in_guest(rs_) || memcmp(g + rs_ + 0x258u, e->lblk, sizeof e->lblk) || !sa2v_d3d9_nce_vsrows_eq(40u, 19u, e->r0[0]) || !sa2v_d3d9_nce_vsrows_eq(70u, 12u, e->r0[19])) { s_d1.miss_l730++; goto record; }
            if (!sa2v_d3d9_d1_same(&sl[m->nstrip - 1u], d1m_garb())) { s_d1.miss_post++; return 0; }
            goto replay;
        }
        sa2v_d3d9_d1_get(&s_d1pre);
        /* the light leaf 0x42C730 is a function of its inputs (in the key) AND of the rs light block as it is before the call (its one-register uploads carry rs
         * neighbours; found by verify: with the block the record's walker LEFT, the leaf computes other lanes). So the live block and the live light registers
         * (VS c40-58 / c70-81) must equal what they were when the record's walker STARTED: then the stock walker would leave exactly the record's state. */
        { const uint32_t rs_ = rd32(g + 0x01A557BCu);
          if (s_d1mut != 4 && (!in_guest(rs_) || memcmp(g + rs_ + 0x258u, e->lblk, sizeof e->lblk) || memcmp(s_d1pre.vb[40u - D1_VB], e->r0[0], 19u * 16u) || memcmp(s_d1pre.vb[70u - D1_VB], e->r0[19], 12u * 16u))) { s_d1.miss_l730++; goto record; } }
        /* round 3 (s.13, found by the per-draw log): stock draws after an emitter instance INHERIT its material (the game's vertex-colour strips set neither the
         * alpha test nor the texture), so a replay must leave the front end as the stock walker would: with the model's last strip's slots. It can only do that
         * without touching the guest's render caches when the front end already holds exactly those slots before the call (the previous drawer was an instance of
         * the same model and material): then the caches describe that state before and after, as in stock. Otherwise stock walker (the record stays valid). */
        if (s_d1mut != 7 && !d1_same_slots(&s_d1pre, &sl[m->nstrip - 1u])) { s_d1.miss_post++; return 0; }
        if (sa2v_d1_mode == 2) { s_d1cur = e;
            for (unsigned i = 0; i < m->nstrip; i++) { sa2v_d3d9_d1_put(&sl[i]); sa2v_d3d9_d1_vsave(i); }
            sa2v_d3d9_d1_put(&s_d1pre);
            uint32_t off = rd32(g + 0x01933F0Cu); for (unsigned i = 0; i < m->nstrip; i++) off += m->st[i].nexp * NCE_STRIDE;
            s_d1v.f0c = off; s_d1v.fmt = fmt; d1_probe_get(g, s_d1v.pb);
            s_d1capn = 0; s_d1vbad = 0; sa2v_d1_cap = 2;
            return 3;
        }
replay:
        D1_LIVE(model);
        for (unsigned i = 0; i < m->nstrip; i++) {
            const nce_strip *st = &m->st[i];
            if (__builtin_expect(s_d1mut == 2, 0)) { sa2v_d1_slots t = sl[i]; t.rs[27] ^= 1u; sa2v_d3d9_d1_put(&t); } else sa2v_d3d9_d1_put(&sl[i]);
            sa2v_d3d9_d1_draw(st->blk, st->gbase, st->gstart, st->nvtx, st->nexp);
            wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + st->nexp * NCE_STRIDE);
        }
        D1_LIVE(0);
        wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
        wr32(g + 0x0174F7E8u, fmt);
        if (s_d1mut == 1) sa2v_d3d9_d1_put(&s_d1pre);   /* mutant 1 = the round 1-2 bracket (put the previous slots back) */
        c->k = m->nstrip; s_st.served_strips += m->nstrip; s_d1.replay++; s_d1.strips += m->nstrip;
        return 1;
    }
    if (e->frame == s_d1frame && e->k.model == model) s_d1.miss_key++;
record:
    if (!s_d1pool) s_d1pool = (sa2v_d1_slots *)malloc(D1_POOL * sizeof *s_d1pool);
    if (!s_d1pool || s_d1pool_n + m->nstrip > D1_POOL) { s_d1.pool++; return 0; }
    { const uint32_t rs_ = rd32(g + 0x01A557BCu); if (!in_guest(rs_)) { s_d1.pre++; return 0; }
      e->frame = 0; sa2v_d3d9_d1_get(&s_d1pre); memcpy(e->lblk, g + rs_ + 0x258u, sizeof e->lblk); memcpy(e->r0[0], s_d1pre.vb[40u - D1_VB], 19u * 16u); memcpy(e->r0[19], s_d1pre.vb[70u - D1_VB], 12u * 16u); }
    e->frame = 0; e->k = k; e->si = s_d1pool_n; s_d1rec = e; s_d1capn = 0; s_d1draw0 = sa2v_d3d9_nce_draw_count(); s_d1capdst = &s_d1pool[e->si]; s_d1capmax = m->nstrip; sa2v_d1_cap = 1;
    return 2;
}
void sa2v_d1_end(u8 *g, int tok) {
    sa2v_d1_cap = 0;
    const nce_ctx *c = sa2v_nce_top;
    if (tok == 2 && s_d1mcur) d1m_end2(g, c);
    else if (tok == 2) {
        d1_ent *e = s_d1rec; s_d1rec = NULL;
        if (e && c && c->mode == NCE_SERVE && c->k == e->k.nstrip && s_d1capn == e->k.nstrip && sa2v_d3d9_nce_draw_count() - s_d1draw0 == e->k.nstrip) {
            int same = 1;
            memcpy(e->l7, sa2v_d1_l7, sizeof e->l7);
            if (same) { e->frame = s_d1frame; s_d1pool_n += e->k.nstrip; s_d1.rec++; } else s_d1.rec_fail++;
        }
        else s_d1.rec_fail++;
#if !defined(__arm__) && !defined(__vita__)
    } else if (tok == 4) { cen_end(g);
#endif
    } else if (tok == 3) {
        const int gok = rd32(g + 0x01933F0Cu) == s_d1v.f0c && !rd32(g + 0x01933EFCu) && !rd32(g + 0x01933F00u) && !rd32(g + 0x01933F04u) && !rd32(g + 0x01933F08u) && !rd32(g + 0x01933F10u) &&
                        !rd32(g + 0x01933F14u) && rd32(g + 0x0174F7E8u) == s_d1v.fmt;
        /* round 3: the front end as the stock walker LEAVES it must be what the replay leaves = its state at the last strip's draw */
        uint32_t eidx = 0; const int eok = c && c->m->nstrip && !(sa2v_d3d9_d1_vcmp(c->m->nstrip - 1u, &eidx) & 0x7Fu);
        d1m_ent *me = s_d1mcur; int mok = 1; if (me) { s_d1mcur = NULL; mok = d1v_check(g); if (!mok) s_d1.gmem_bad++; }
        const int ok = c && c->mode == NCE_SERVE && s_d1capn == c->m->nstrip && !s_d1vbad && gok && eok && mok;
        if (!gok) s_d1.gbad++;
        if (!eok) s_d1.end_bad++;
#if !defined(__arm__) && !defined(__vita__)
        if (!ok && s_d1cur && getenv("SA2V_D1_DBG")) { static int n2; if (n2++ < 40) for (unsigned i = 0; i < sa2v_d1_wlog[0]; i++) fprintf(stderr, "D1W model %x upload start %u count %u reg %u src rs%+d (guest %x) old(%g %g %g %g) new(%g %g %g %g)\n", s_d1cur->k.model, sa2v_d1_wlog[1 + i] >> 16, (sa2v_d1_wlog[1 + i] >> 8) & 255u, sa2v_d1_wlog[1 + i] & 255u, (int)(sa2v_d1_wsrc[i] - rd32(g + 0x01A557BCu)), sa2v_d1_wsrc[i], sa2v_d1_wv[i][0], sa2v_d1_wv[i][1], sa2v_d1_wv[i][2], sa2v_d1_wv[i][3], sa2v_d1_wv[i][4], sa2v_d1_wv[i][5], sa2v_d1_wv[i][6], sa2v_d1_wv[i][7]); }
        if (!ok && s_d1cur && getenv("SA2V_D1_DBG")) { static int n; if (n++ < 40) fprintf(stderr, "D1L7 model %x rec: sites %u ebx %x skip %u inh %x rsh %x in2-4 %x %x %x after838 %x %x %x | now: sites %u ebx %x skip %u inh %x rsh %x in2-4 %x %x %x after838 %x %x %x | key wc %x %x %x\n", s_d1cur->k.model,
            s_d1cur->l7[0], s_d1cur->l7[1], s_d1cur->l7[2], s_d1cur->l7[3], s_d1cur->l7[4], s_d1cur->l7[5], s_d1cur->l7[6], s_d1cur->l7[7], s_d1cur->w0[0], s_d1cur->w0[1], s_d1cur->w0[2],
            sa2v_d1_l7[0], sa2v_d1_l7[1], sa2v_d1_l7[2], sa2v_d1_l7[3], sa2v_d1_l7[4], sa2v_d1_l7[5], sa2v_d1_l7[6], sa2v_d1_l7[7], rd32(g + 0x01A55838u), rd32(g + 0x01A5583Cu), rd32(g + 0x01A55840u), s_d1cur->k.wc[0], s_d1cur->k.wc[1], s_d1cur->k.wc[2]); }
#endif
        if (me) { s_d1seq.e = ok ? me : NULL; s_d1seq.draws = sa2v_d3d9_nce_draw_count(); }
        if (ok) s_d1.ver_ok++; else { if (!s_d1.ver_bad) s_d1.first_model = c ? c->model : 0; s_d1.ver_bad++; }
        u8 pb[0xC0]; d1_probe_get(g, pb); unsigned o = 0;
        for (unsigned i = 0; i < 8; i++) { if (memcmp(pb + o, s_d1v.pb + o, d1_probe[i][1])) s_d1.chg[i]++; o += d1_probe[i][1]; }
    }
}
/* ================================================================================================ RV2 serve (renderer v2 Stage 1; docs/RV2_STAGE1.md; run.cfg rv2=3 / 4 / 5)
 * A served flagged 0x42D500 call (NCE serves all its strips) whose COOKED entry is sealed does not run the polygon walker 0x42CAD0 or its leaves (and does not run D1):
 *   key   = (model, NCE entry, texlist, the walker's global inputs D1 found, the polygon list's material hash, the front end's shaders + resource generation, rs / wrapper):
 *           the inputs of what the walker draws with. No live-state compare: what the walker produces for a key was learnt from RV2_SEAL stock executions in a row.
 *   light = per entry, ways keyed by the light leaf's inputs (rs+258h..2F4h, its six globals, the walker's change detector [1A55838..40]): the 31 light rows per strip
 *           and the light block the walker leaves (rs+258h..2E7h).
 *   draw  = per strip: the front end is made to hold the cooked slots (only the words that can differ: written since the last serve, or different from one shared reference
 *           image in either the previous or this image; the setters' bookkeeping), the light rows, then ONE static draw (rv2=3: an instance item for the GXM thread, 5: inline).
 *   state = every guest word the stock walker writes (D1's write set + the bookkeeping words) gets the value the stock executions left, except words those executions
 *           left with different values (not written). Game state therefore stays exact; [0x1A5583C] (read by 0x63DD00) is in the set.
 * Not put (the front end keeps its live value): VS c20 (camera) and c153 (per-frame integer), the dead lanes VS c155.yzw / PS c0.yzw, the pad word, sampler type 0.
 * rv2=4 verify: the prediction is made, the stock walker runs, its slots at every strip draw + the guest words after it are compared (RV2S verify line). */
extern int sa2v_rv2_mode; extern int sa2v_rv2_acc_on;
void sa2v_d3d9_rv2_take(uint32_t wb[32]) __attribute__((weak)); uint32_t sa2v_d3d9_rv2_putw(const sa2v_d1_slots *in, const uint32_t wb[32]) __attribute__((weak));
int sa2v_d3d9_rv2_take_fast(uint32_t wb[32]) __attribute__((weak)); void sa2v_d3d9_rv2_clear(void) __attribute__((weak));
uint32_t sa2v_d3d9_rv2_putdiff(const sa2v_d1_slots *ref, const uint16_t *lidx, unsigned ln, const uint16_t *eidx, const uint32_t *eval, unsigned en) __attribute__((weak));
int sa2v_d3d9_rv2_draw(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp, int item) __attribute__((weak));
int sa2v_d3d9_rv2_dead(uint32_t vs, uint32_t ps, uint32_t dead[32]) __attribute__((weak));
void sa2v_d3d9_rv2_putp(const uint16_t *idx, const uint32_t *val, unsigned n);
void sa2v_d3d9_nce_vs_put31(uint32_t mask, const float v[31][4]) __attribute__((weak));
extern uint32_t sa2v_rv2_items __attribute__((weak)), sa2v_rv2_inline __attribute__((weak));
#define RV2K_W 21u
#define RV2E_N 2048u
#define RV2_LW 8u
#define RV2_SEAL 3u
#define RV2_FAILS 4u
#define RV2_LB 0x90u     /* rs+258h .. 2E7h: what the light leaf can write */
typedef struct { uint32_t lkey, stamp, valid, pad; float rows[D1_MAXS][31][4]; u8 rs1[RV2_LB]; } rv2_lw;   /* r0: the front end's light rows when the stock walker STARTED (strict, as D1 s.12: the leaf uploads only some rows, the rest are inherited) */
#define RV2_NP 96u   /* rv2e: words a strip's image differs from the reference image (pairs); more = the entry serves through the cold path */
typedef struct { uint32_t state, fails, run, nobs, nstrip, fmt; uint32_t k[RV2K_W]; const nce_model *m;   /* state 0 empty, 1 cooking, 2 sealed, 3 refused */
                 /* HOT (rv2e, built at seal): what a serve reads, at the front of the entry: light-way headers (keys + row hashes), per-strip (word, value) pairs against the
                  * reference image, the guest stores as a bit set over the shared reference store list + exceptions */
                 struct { uint64_t r0h, rh[D1_MAXS]; uint32_t lkey, stamp, valid; } lwh[RV2_LW];
                 uint8_t last_lw;
                 uint32_t hot_ok, grefm[4], gexn; uint16_t np[D1_MAXS]; uint8_t gexw[D1G_W]; uint32_t gexv[D1G_W]; uint16_t pi[D1_MAXS][RV2_NP]; uint32_t pv[D1_MAXS][RV2_NP];
                 uint32_t gpost[D1G_W], gvar[4], gwn, gwa[D1G_W], gwv[D1G_W]; uint32_t xb[D1_MAXS][32], skip[32];   /* gw*: the guest stores of a serve as (address, value), built at seal */ rv2_lw lw[RV2_LW]; sa2v_d1_slots img[D1_MAXS]; } rv2_ent;   /* skip = the global skip set + the constant registers the entry's shaders do not read */
static rv2_ent *s_rv2t[RV2E_N];
static uint32_t s_rv2skip[32], s_rv2lrow[32], s_rv2_init, s_rv2stamp, s_rv2ga[D1G_W], s_rv2lrs, s_rv2ldev;
static sa2v_d1_slots s_rv2ref, s_rv2tmp[D1_MAXS]; static int s_rv2refok;
static struct { int valid; const rv2_ent *e; unsigned i; } s_rv2sync;
static struct { rv2_ent *e; rv2_lw *lw; uint32_t lkey, draw0, capn, tok; float c20[4], c153[4]; uint64_t r0h; } s_rv2c;
int sa2v_rv2_capon;
static struct { uint32_t calls, pre, served, strips, cook, cook_fail, light_miss, refused, evict, unstable, light_unstable, seals, entries, pool, put_full, put_sparse, put_words, put_strips,
                vok, vbad, vcls[10], refusals_now, live_unknown, live_unknown_ps, evk[20], hot_over, hot_serves, same_skip, rows_skip, hot_bytes; uint64_t serve_us; uint32_t serve_n; } s_rv2s;
static void rv2_init(void) {
    memset(s_rv2skip, 0, sizeof s_rv2skip); memset(s_rv2lrow, 0, sizeof s_rv2lrow);
#define RV2B(a, w) ((a)[(w) >> 5] |= 1u << ((w) & 31u))
    RV2B(s_rv2skip, 247u); RV2B(s_rv2skip, 212u); RV2B(s_rv2skip, 228u);   /* pad, sampler type 0 of both stages */
    for (unsigned l = 0; l < 4; l++) { RV2B(s_rv2skip, 280u + 4u * (20u - 16u) + l); RV2B(s_rv2skip, 280u + 4u * (153u - 16u) + l); }   /* VS c20, c153 */
    for (unsigned l = 1; l < 4; l++) { RV2B(s_rv2skip, 280u + 4u * (155u - 16u) + l); RV2B(s_rv2skip, 872u + l); }                   /* dead lanes */
    for (unsigned r = 40; r <= 58; r++) for (unsigned l = 0; l < 4; l++) RV2B(s_rv2lrow, 280u + 4u * (r - 16u) + l);
    for (unsigned r = 70; r <= 81; r++) for (unsigned l = 0; l < 4; l++) RV2B(s_rv2lrow, 280u + 4u * (r - 16u) + l);
    for (unsigned q = 0; q < 32; q++) s_rv2skip[q] |= s_rv2lrow[q];
    s_rv2_init = 1;
}
/* storage: host calloc; Vita one USER_RW block (newlib's heap is 4 MB, s.14b) carved into entries */
#if defined(__arm__) || defined(__vita__)
static u8 *s_rv2blk; static uint32_t s_rv2blk_n, s_rv2blk_cap; static int s_rv2blk_tried, s_rv2blk_err;
static void rv2_prealloc_blk(void) {
    if (s_rv2blk_tried) return;
    s_rv2blk_tried = 1;
    const uint32_t bytes = 12u << 20;
    SceUID b = sceKernelAllocMemBlock("sa2v_rv2", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, NULL); void *q = NULL;
    if (b < 0) s_rv2blk_err = (int)b; else if (sceKernelGetMemBlockBase(b, &q) < 0) { sceKernelFreeMemBlock(b); s_rv2blk_err = -1; } else { s_rv2blk = (u8 *)q; s_rv2blk_cap = bytes / (uint32_t)sizeof(rv2_ent); }
}
void sa2v_nce_prealloc(void) {
    if (!s_d1blk_tried) {
        s_d1blk_tried = 1;
        const uint32_t bytes = (uint32_t)((sizeof(d1m_ent) * D1M_TAB + 0xFFFFFu) & ~(size_t)0xFFFFFu);
        SceUID b = sceKernelAllocMemBlock("sa2v_d1_memo", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, bytes, NULL); void *q = NULL;
        if (b < 0) s_d1blk_err = (int)b; else if (sceKernelGetMemBlockBase(b, &q) < 0) { sceKernelFreeMemBlock(b); s_d1blk_err = -1; } else s_d1blk = (u8 *)q;
    }
    rv2_prealloc_blk();
}
static rv2_ent *rv2_alloc(void) {
    if (!s_rv2blk_tried) rv2_prealloc_blk();
    if (!s_rv2blk) return NULL;
    if (s_rv2blk_n < s_rv2blk_cap) {
        rv2_ent *e = (rv2_ent *)(void *)(s_rv2blk + (size_t)s_rv2blk_n++ * sizeof(rv2_ent)); memset(e, 0, sizeof *e); return e;
    }
    /* Wave 48: global LRU recycle when the 12 MB RV2S block is full (eliminates 12,041 pool fallbacks in Cannon's Core Rouge!) */
    int best_i = -1; uint32_t best_st = 0xFFFFFFFFu;
    for (unsigned i = 0; i < RV2E_N; i++) {
        rv2_ent *q = s_rv2t[i];
        if (!q || q == s_rv2c.e) continue;
        uint32_t st = 0;
        for (unsigned j = 0; j < RV2_LW; j++) if (q->lwh[j].valid && q->lwh[j].stamp > st) st = q->lwh[j].stamp;
        if (best_i < 0 || st < best_st) { best_st = st; best_i = (int)i; }
    }
    if (best_i < 0) return NULL;
    rv2_ent *e = s_rv2t[best_i];
    s_rv2t[best_i] = NULL;
    if (s_rv2sync.e == e) s_rv2sync.valid = 0;
    s_rv2s.evict++;
    memset(e, 0, sizeof *e);
    return e;
}
#else
void sa2v_nce_prealloc(void) {}
static int s_rv2blk_err; static rv2_ent *rv2_alloc(void) { return (rv2_ent *)calloc(1, sizeof(rv2_ent)); }
#endif
static inline int rv2_bit(const uint32_t *a, unsigned w) { return (int)((a[w >> 5] >> (w & 31u)) & 1u); }
/* ---- rv2h (run.cfg rv2pc=0/1/2, default 1; rv2v=0/1 default 0) ----
 * plist hash cache: the material hash of a model's polygon list is taken once a display pass ([0x174B03C]) per model; 2 = verify (recomputed, mismatches counted, the fresh
 * value used). Light key: its 49 inputs are compared with the last computed ones (the same reads, no 49-step multiply chain when equal: exact).
 * rv2v: the 1-in-64 clock samples (RV2V split, serve us, RV2F timers) only when set: no clock reads in the A/B builds. */
int sa2v_rv2_pc = 1, sa2v_rv2_prof;
static uint32_t s_rv2pc[4];   /* plist cache: 0 verify equal, 1 verify DIFFER, 2 hits, 3 misses */
static uint32_t rv2_ph(const u8 *g, const nce_model *mc) {
    nce_model *m = (nce_model *)(uintptr_t)mc; const uint32_t st = rd32(g + 0x0174B03Cu);
    if (sa2v_rv2_pc && !m->rv2ph_mut && m->rv2ph && m->rv2ph_st == st && m->rv2ph_pl == m->plist) {
        if (sa2v_rv2_pc == 2) { const uint32_t f = plist_mat_hash(g, m->plist); s_rv2pc[f == m->rv2ph ? 0 : 1]++; m->rv2ph = f; return f; }
        s_rv2pc[2]++; return m->rv2ph;
    }
    const uint32_t f = plist_mat_hash(g, m->plist); s_rv2pc[3]++;
    m->rv2ph = f; m->rv2ph_st = st; m->rv2ph_pl = m->plist;
    return f;
}
static uint32_t s_lkin[49], s_lkv; static int s_lkok; static uint32_t s_lkn[2];
/* Wave 34B: zero-copy NEON direct light-key compare/hash (eliminates 156B memcpy + 196B memcmp on every draw!) */
static __attribute__((hot)) uint32_t rv2_lkey_direct(const u8 *g, uint32_t rs, uint32_t w41, uint32_t w46, uint32_t w47) {
    const uint32_t w39 = rd32(g + 0x025F02D8u) & 0x80000u;
    const uint32_t w40 = rd32(g + 0x01A5580Cu);
    const uint32_t w42 = rd32(g + 0x0174B360u);
    const uint32_t w43 = rd32(g + 0x026702E0u);
    const uint32_t w44 = rd32(g + 0x008AF004u);
    const uint32_t w45 = rd32(g + 0x0165DFD4u);
    const uint32_t w48 = rd32(g + 0x01A55840u);
    const u8 *const rp = g + rs + 0x258u;
    if (__builtin_expect(s_lkok && sa2v_rv2_pc &&
        w41 == s_lkin[41] && w46 == s_lkin[46] && w47 == s_lkin[47] &&
        ((w39 ^ s_lkin[39]) | (w40 ^ s_lkin[40]) | (w42 ^ s_lkin[42]) | (w43 ^ s_lkin[43]) |
         (w44 ^ s_lkin[44]) | (w45 ^ s_lkin[45]) | (w48 ^ s_lkin[48])) == 0u &&
        rd32(rp) == s_lkin[0], 1)) {
#if defined(__ARM_NEON)
        const uint32_t *a = (const uint32_t *)(const void *)rp;
        const uint32_t *b = s_lkin;
        uint32x4_t acc = veorq_u32(vld1q_u32(a),      vld1q_u32(b));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 4),  vld1q_u32(b + 4)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 8),  vld1q_u32(b + 8)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 12), vld1q_u32(b + 12)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 16), vld1q_u32(b + 16)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 20), vld1q_u32(b + 20)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 24), vld1q_u32(b + 24)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 28), vld1q_u32(b + 28)));
        acc = vorrq_u32(acc, veorq_u32(vld1q_u32(a + 32), vld1q_u32(b + 32)));
        const uint32x2_t a2 = vorr_u32(vget_low_u32(acc), vget_high_u32(acc));
        if (__builtin_expect(((vget_lane_u32(a2, 0) | vget_lane_u32(a2, 1)) |
                              (a[36] ^ b[36]) | (a[37] ^ b[37]) | (a[38] ^ b[38])) == 0u, 1)) {
            s_lkn[0]++;
            return s_lkv;
        }
#else
        if (memcmp(rp, s_lkin, 0x9Cu) == 0) { s_lkn[0]++; return s_lkv; }
#endif
    }
    uint32_t h = 0x52564Cu;
    for (unsigned i = 0; i < 39u; i++) {
        const uint32_t v = rd32(rp + 4u * i);
        s_lkin[i] = v;
        h = hmix(h, v);
    }
    s_lkin[39] = w39; h = hmix(h, w39);
    s_lkin[40] = w40; h = hmix(h, w40);
    s_lkin[41] = w41; h = hmix(h, w41);
    s_lkin[42] = w42; h = hmix(h, w42);
    s_lkin[43] = w43; h = hmix(h, w43);
    s_lkin[44] = w44; h = hmix(h, w44);
    s_lkin[45] = w45; h = hmix(h, w45);
    s_lkin[46] = w46; h = hmix(h, w46);
    s_lkin[47] = w47; h = hmix(h, w47);
    s_lkin[48] = w48; h = hmix(h, w48);
    s_lkv = h | 1u; s_lkok = 1; s_lkn[1]++;
    return s_lkv;
}
/* static words of a captured strip equal the cooked image (everything but the skip set) */
static int rv2_static_eq(const sa2v_d1_slots *a, const sa2v_d1_slots *b, const uint32_t *skip, uint32_t *cls) {
    const uint32_t *x = (const uint32_t *)(const void *)a, *y = (const uint32_t *)(const void *)b;
#if defined(__ARM_NEON)
    if (__builtin_expect(!cls, 1)) {
        uint32x4_t acc = vdupq_n_u32(0u);
        for (unsigned q = 0; q < 31u; q++) {
            const uint32_t sk = skip[q];
            if (sk == 0xFFFFFFFFu) continue;
            const unsigned base = q << 5;
            if (sk == 0u) {
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base),      vld1q_u32(y + base)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 4),  vld1q_u32(y + base + 4)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 8),  vld1q_u32(y + base + 8)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 12), vld1q_u32(y + base + 12)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 16), vld1q_u32(y + base + 16)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 20), vld1q_u32(y + base + 20)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 24), vld1q_u32(y + base + 24)));
                acc = vorrq_u32(acc, veorq_u32(vld1q_u32(x + base + 28), vld1q_u32(y + base + 28)));
            } else {
                uint32_t m = ~sk;
                while (m) {
                    const unsigned w = base + (unsigned)__builtin_ctz(m);
                    m &= m - 1u;
                    if (x[w] != y[w]) return 0;
                }
            }
        }
        const uint32x2_t a2 = vorr_u32(vget_low_u32(acc), vget_high_u32(acc));
        if ((vget_lane_u32(a2, 0) | vget_lane_u32(a2, 1)) != 0u) return 0;
        for (unsigned w = 31u * 32u; w < D1_SW; w++) if (x[w] != y[w] && !rv2_bit(skip, w)) return 0;
        return 1;
    }
#endif
    int bad = 0;
    for (unsigned w = 0; w < D1_SW; w++) if (x[w] != y[w] && !rv2_bit(skip, w)) { bad = 1; if (!cls) break;
        cls[w < D1_RS ? 0 : w < 244u ? 1 : w < 248u ? 2 : w < 872u ? 3 : 4]++; }
    return !bad;
}
static void rv2_light_rows(const sa2v_d1_slots *s, float out[31][4]) { memcpy(out[0], s->vb[40u - D1_VB], 19u * 16u); memcpy(out[19], s->vb[70u - D1_VB], 12u * 16u); }
static float s_rv2r0[31][4];   /* the live light rows at the walker site (taken once per call) */
static uint64_t rv2_hrows(const float (*r)[4]) { uint64_t h = 1469598103934665603ull; const uint32_t *w = (const uint32_t *)(const void *)r; for (unsigned i = 0; i < 124u; i++) h = (h ^ w[i]) * 1099511628211ull; return h ^ (h >> 29); }
/* the live light rows' hash, recomputed only when the front end's l730-window version moved (every value change of VS c40-58 / c70-81 bumps it) */
static uint32_t s_lvv; static int s_lvok; static uint64_t s_lvh;
static uint64_t rv2_fe_rows_hash(void) { const uint32_t v = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u; if (s_lvok && v == s_lvv && &sa2v_d3d9_nce_lver) return s_lvh; sa2v_d3d9_nce_vs_snap(s_rv2r0); s_lvh = rv2_hrows((const float (*)[4])s_rv2r0); s_lvv = v; s_lvok = 1; return s_lvh; }
static uint64_t s_rv2r0h;   /* the live rows' hash at this walker site */
static rv2_lw *rv2_way(rv2_ent *e, uint32_t lkey) {
    const unsigned h = e->last_lw;
    if (h < RV2_LW && e->lwh[h].valid && e->lwh[h].lkey == lkey && e->lwh[h].r0h == s_rv2r0h) return &e->lw[h];
    for (unsigned i = 0; i < RV2_LW; i++) {
        if (i != h && e->lwh[i].valid && e->lwh[i].lkey == lkey && e->lwh[i].r0h == s_rv2r0h) { e->last_lw = (uint8_t)i; return &e->lw[i]; }
    }
    return NULL;
}
static uint32_t s_rv2gref[D1G_W], s_rv2gref_has[4]; static int s_rv2gref_ok;   /* rv2e: the shared reference of the guest stores (the first sealed entry's) */
static void rv2_gw_build(rv2_ent *e) {
    unsigned n = 0, x = 0;
    if (!s_rv2gref_ok) { for (unsigned w = 0; w < D1G_W; w++) if (!rv2_bit(e->gvar, w)) { s_rv2gref[w] = e->gpost[w]; s_rv2gref_has[w >> 5] |= 1u << (w & 31u); } s_rv2gref_ok = 1; }
    memset(e->grefm, 0, sizeof e->grefm);
    for (unsigned w = 0; w < D1G_W; w++) if (!rv2_bit(e->gvar, w) && (w < D1G_STRICT0 || w >= D1G_STRICT0 + RV2_LB / 4u)) {
        e->gwa[n] = s_rv2ga[w]; e->gwv[n] = e->gpost[w]; n++;
        if (rv2_bit(s_rv2gref_has, w) && s_rv2gref[w] == e->gpost[w]) e->grefm[w >> 5] |= 1u << (w & 31u);
        else { e->gexw[x] = (uint8_t)w; e->gexv[x] = e->gpost[w]; x++; }
    }
    e->gwn = n; e->gexn = x;
}
/* rv2e: per strip the (word, value) pairs where the image differs from the reference image (= its xb bits) */
static void rv2_pairs_build(rv2_ent *e) {
    e->hot_ok = 1;
    for (unsigned i = 0; i < e->nstrip; i++) {
        const uint32_t *x = (const uint32_t *)(const void *)&e->img[i]; unsigned n = 0;
        for (unsigned q = 0; q < 32; q++) { uint32_t b = e->xb[i][q]; while (b) { const unsigned w = q * 32u + (unsigned)__builtin_ctz(b); b &= b - 1u; if (n >= RV2_NP) { e->hot_ok = 0; break; } e->pi[i][n] = (uint16_t)w; e->pv[i][n] = x[w]; n++; } }
        e->np[i] = (uint16_t)n;
    }
    if (!e->hot_ok) s_rv2s.hot_over++;
}
static void rv2_seal(rv2_ent *e) {
    rv2_gw_build(e);
    if (!s_rv2refok) { s_rv2ref = e->img[0]; s_rv2refok = 1; }
    const uint32_t *r = (const uint32_t *)(const void *)&s_rv2ref;
    for (unsigned i = 0; i < e->nstrip; i++) { const uint32_t *x = (const uint32_t *)(const void *)&e->img[i]; memset(e->xb[i], 0, sizeof e->xb[i]);
        for (unsigned w = 0; w < D1_SW; w++) if (x[w] != r[w]) e->xb[i][w >> 5] |= 1u << (w & 31u);
        for (unsigned q = 0; q < 32; q++) e->xb[i][q] &= ~e->skip[q]; }
    rv2_pairs_build(e);
    e->state = 2; s_rv2s.seals++;
#if !defined(__arm__) && !defined(__vita__)
    { extern void sa2v_d3d9_rv2_live_print(uint32_t, uint32_t, uint32_t, unsigned) __attribute__((weak)); static int on = -1; if (on < 0) on = getenv("SA2V_RV2I_CEN") != NULL;
      if (on && sa2v_d3d9_rv2_live_print) sa2v_d3d9_rv2_live_print(e->k[14], e->k[15], e->k[0], e->nstrip); }
#endif
    ((nce_model *)(uintptr_t)e->m)->rv2ok = 1;
}
void sa2v_rv2_sync_reset(void) { extern void sa2v_ar_db_reset(void) __attribute__((weak)); s_rv2sync.valid = 0; if (&sa2v_ar_db_reset && sa2v_ar_db_reset) sa2v_ar_db_reset(); }
static void rv2_drop_sync(const rv2_ent *e) { if (s_rv2sync.e == e) s_rv2sync.valid = 0; }
static struct { nce_ctx *c; rv2_ent *e; rv2_lw *L; uint32_t rs; int on; } s_rv2p;   /* rv2=6: a serve decided before the matrix block, drawn at the walker site */
/* the native "last execution" memos did not see a served call: they start over (as after a D1 replay) */
static void rv2_memos_reset(void) { L7.valid = 0; s_last_valid = 0; for (unsigned q = 0; q < 8; q++) LM[q].valid = 0; }
void sa2v_nce_memos_reset(void) { rv2_memos_reset(); }   /* anim replay (sa2v_animreplay.c): a walker that did not run, as a D1 replay */
#if !defined(__arm__) && !defined(__vita__)
#include <x86intrin.h>
static uint64_t s_rv2hp[8]; static uint64_t s_rv2hp_n;   /* host cycles: 0 begin to serve (key, lkey, lookup), 1 take + put, 2 light rows, 3 draws, 4 guest words + tail */
#define RV2HP(i, t) do { const uint64_t n_ = __rdtsc(); s_rv2hp[i] += n_ - (t); (t) = n_; } while (0)
static uint64_t s_rv2hp_t;
#define RV2HP_(i) RV2HP(i, s_rv2hp_t)
#define RV2HP_START() (s_rv2hp_t = __rdtsc())
static int s_rv2smut = -1;   /* host mutants (SA2V_RV2_SMUT): 7 = the cold (rv2d) serve path, 1 the guest words are not written, 2 one light-row lane is off by one ulp, 3 the sparse put ignores the sticky set, 4 [1A5583C] alone is not written */
#define RV2_SMUT(n) (s_rv2smut == (n))
#else
#define RV2_SMUT(n) 0
/* Vita: one call in 64 split by clock reads (us; each read ~0.7 us, so the sums carry ~0.7 us per section of overhead): 0 begin (key, light key, lookup, Stage 2 matrices
 * are outside), 1 take + put, 2 light rows, 3 draws (items), 4 guest stores + tail */
static uint64_t s_rv2hp[8], s_rv2hp_n, s_rv2hp_t; static int s_rv2hp_on;
#define RV2HP_(i) do { if (__builtin_expect(s_rv2hp_on, 0) && sa2v_plat_mono_us) { const uint64_t n_ = sa2v_plat_mono_us(); s_rv2hp[i] += n_ - s_rv2hp_t; s_rv2hp_t = n_; } } while (0)
#define RV2HP_START() do { s_rv2hp_on = sa2v_rv2_prof && !(s_rv2s.calls & 63u) && sa2v_plat_mono_us; if (s_rv2hp_on) s_rv2hp_t = sa2v_plat_mono_us(); } while (0)
#endif
extern const void *sa2v_rv2f_last_e, *sa2v_rv2f_last_L;
static uint32_t s_rv2g[8];   /* rv2g sizing: 0 serves joining the previous one's batch, 1 batches (runs >= 2), 2 serves in them, 3 serves in runs >= 4, 4 serves, 5 strips, 6 guest stores (list), 7 exceptions */
/* ---- rv2i (docs/RV2_STAGE1.md "rv2i"; run.cfg rv2i=0/1/2 + gfx profile 2 (Performance), host env SA2V_RV2I): GPU instancing of the sorted foliage pass.
 * Inside the native sorted display 0x470D20, around the callbacks LEAF 0x6475A0 / FLOWER 0x6458A0 (rv2i=2: + the butterflies 0x647B30), a served model's
 * strip DRAWS are deferred: the serve still puts the image + rows into the front end and makes every guest store (game state and the guest render caches
 * stay exactly as with rv2i=0); only the D2 item is replaced by a group instance (the pending matrix). Instances of the same (entry, light way) form one
 * group; at the end of 0x470D20 (or earlier: a cook / verify / non-serve call, a full group table, a fallback-matrix change) every group is emitted in the
 * order of its first instance (back-to-front, as the sorted list): per strip the entry's image + the way's rows are put, one R_DRAW_GROUP record (the worker:
 * one sceGxmDrawInstanced, else single draws), then the front end is put back to what it held before the flush (state isolation). The only change is the
 * draw ORDER inside the blended foliage pass (Jast: allowed under the Performance profile). */
int sa2v_rv2i, sa2v_rv2i_win, sa2v_rv2i_prof2;   /* rv2i key; window flag (sa2v_sortdisp.c); 1 = gfx profile 2 (main.c) */
typedef struct { uint32_t flags; uint32_t m[16]; } rv2i_gi;   /* = sa2v_gfx_ginst (sa2v_d3d9.h) */
int sa2v_d3d9_rv2i_take(rv2i_gi *gi, uint32_t fbm[16]) __attribute__((weak)); void sa2v_d3d9_rv2i_fb(const uint32_t fbm[16]) __attribute__((weak));
void sa2v_d3d9_rv2i_strip(void) __attribute__((weak));
int sa2v_d3d9_rv2i_emit(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp, const rv2i_gi *in, uint32_t n) __attribute__((weak));
void sa2v_d3d9_d1_get(sa2v_d1_slots *o);
#define RV2I_G 32u
#define RV2I_N 64u
static struct { const rv2_ent *e; const rv2_lw *L; uint32_t n; rv2i_gi in[RV2I_N]; } s_rv2ig[RV2I_G];
static uint32_t s_rv2ign;
uint32_t sa2v_rv2i_st[12];   /* 0 deferred serves, 1 groups flushed, 2 instances flushed, 3 flushes, 4 flush: end of pass, 5 flush: table full, 6 flush: group full,
                              * 7 flush: fb change, 8 flush: non-serve call, 9 serves in the window not deferred (no matrix / not available), 10 largest group, 11 emit refused */
static sa2v_d1_slots s_rv2isnap;
uint32_t sa2v_rv2i_gx[8];   /* the GXM backend's rv2i counters (sa2v_gfx_gxm.c) */
uint64_t sa2v_rv2i_fus;   /* rv2v=1: us in flushes (every flush timed) */
static void rv2i_flush_(unsigned why);
static void rv2i_flush(unsigned why) {
    if (!s_rv2ign) return;
    const uint64_t t0 = sa2v_rv2_prof && sa2v_plat_mono_us ? sa2v_plat_mono_us() : 0;
    rv2i_flush_(why);
    if (t0) sa2v_rv2i_fus += sa2v_plat_mono_us() - t0;
}
static void rv2i_flush_(unsigned why) {
    sa2v_rv2i_st[3]++; sa2v_rv2i_st[4u + why]++;
    sa2v_d3d9_d1_get(&s_rv2isnap);   /* the front end before the flush (puts back at the end) */
    for (uint32_t gi = 0; gi < s_rv2ign; gi++) {
        const rv2_ent *e = s_rv2ig[gi].e; const rv2_lw *L = s_rv2ig[gi].L; const uint32_t n = s_rv2ig[gi].n; const nce_model *m = e->m;
        for (unsigned i = 0; i < m->nstrip; i++) {
            uint32_t wb[32]; for (unsigned q = 0; q < 32; q++) wb[q] = ~e->skip[q]; wb[31] &= 0x00FFFFFFu;
            sa2v_d3d9_rv2_putw(&e->img[i], wb);
            sa2v_d3d9_nce_vs_put31(0x7FFFFFFFu, L->rows[i]);
            const nce_strip *st = &m->st[i];
            if (!sa2v_d3d9_rv2i_emit(st->blk, st->gbase, st->gstart, st->nvtx, st->nexp, s_rv2ig[gi].in, n)) sa2v_rv2i_st[11]++;
        }
        sa2v_rv2i_st[1]++; sa2v_rv2i_st[2] += n; if (n > sa2v_rv2i_st[10]) sa2v_rv2i_st[10] = n;
    }
#if !defined(__arm__) && !defined(__vita__)
    static int mut = -1; if (mut < 0) { const char *ev = getenv("SA2V_RV2I_MUT"); mut = ev ? atoi(ev) : 0; }   /* host mutant 1: no state isolation */
    if (mut == 1) { s_rv2ign = 0; return; }
#endif
    { uint32_t wb[32]; memset(wb, 0xFF, sizeof wb); wb[31] &= 0x00FFFFFFu; sa2v_d3d9_rv2_putw(&s_rv2isnap, wb); }   /* state isolation: every slot word back (the changed ones marked) */
    s_rv2ign = 0;
}
void sa2v_rv2i_flush(void) { if (s_rv2ign) rv2i_flush(0); }
static inline int rv2i_on(void) { return sa2v_rv2i && sa2v_rv2i_win && sa2v_rv2i_prof2 && sa2v_rv2_mode != 5 && sa2v_rv2_mode != 4 && sa2v_d3d9_rv2i_take && sa2v_d3d9_rv2i_emit; }
/* defer this serve's draws (1) or not (0: draw as before). Called before the strip loop. */
static int rv2i_defer(const rv2_ent *e, const rv2_lw *L, rv2i_gi *out) {
    uint32_t fbm[16]; const int r = sa2v_d3d9_rv2i_take(out, fbm);
    if (!r) { sa2v_rv2i_st[9]++; return 0; }
    if (r & 4) { rv2i_flush(3); sa2v_d3d9_rv2i_fb(fbm); }   /* (the groups before it were taken with the old fallback matrix) */
    uint32_t k = 0; while (k < s_rv2ign && (s_rv2ig[k].e != e || s_rv2ig[k].L != L)) k++;
    if (k < s_rv2ign && s_rv2ig[k].n >= RV2I_N) { rv2i_flush(2); k = 0; }
    if (k >= s_rv2ign) { if (s_rv2ign >= RV2I_G) rv2i_flush(1); k = s_rv2ign++; s_rv2ig[k].e = e; s_rv2ig[k].L = L; s_rv2ig[k].n = 0; }
    s_rv2ig[k].in[s_rv2ig[k].n++] = *out;
    sa2v_rv2i_st[0]++;
    return 1;
}
static int rv2_serve(u8 *g, nce_ctx *c, rv2_ent *e, rv2_lw *L, uint32_t rs) {
    const nce_model *m = c->m; const int item = sa2v_rv2_mode != 5;
    rv2i_gi rv2i_in; const int grp = __builtin_expect(sa2v_rv2i != 0, 0) && rv2i_on() && rv2i_defer(e, L, &rv2i_in);
#if !defined(__arm__) && !defined(__vita__)
    if (s_rv2smut < 0) { const char *ev = getenv("SA2V_RV2_SMUT"); s_rv2smut = ev ? atoi(ev) : 0; }
#endif
    const uint64_t t0 = (sa2v_rv2_prof && sa2v_plat_mono_us && !(s_rv2s.served & 63u)) ? sa2v_plat_mono_us() : 0;   /* (one call in 64 is timed: two clock reads cost ~1.4 us on the Vita) */
    const int hot = e->hot_ok && !RV2_SMUT(7); uint32_t hb = 0;   /* (hb: bytes of the entry this serve reads, an estimate for the Vita cache-line check) */
    const unsigned wi = (unsigned)(L - e->lw);
#if !defined(__arm__) && !defined(__vita__)
    {   /* rv2g sizing (host only, RV2G line): would this serve join a batch of the previous one (same entry + light way, nothing written to the front end since)? */
        extern int sa2v_d3d9_rv2_any(void) __attribute__((weak)); static const rv2_ent *pe; static const rv2_lw *pl; static uint32_t run;
        const int join = pe == e && pl == L && s_rv2sync.valid && s_rv2sync.e == e && sa2v_d3d9_rv2_any && !sa2v_d3d9_rv2_any();
        if (join) { s_rv2g[0]++; run++; } else { if (run) { s_rv2g[1]++; s_rv2g[2] += run + 1u; if (run + 1u >= 4u) s_rv2g[3] += run + 1u; } run = 0; }
        s_rv2g[4]++; s_rv2g[5] += m->nstrip; s_rv2g[6] += e->gwn; s_rv2g[7] += e->gexn;
        pe = e; pl = L;
    }
#endif
    for (unsigned i = 0; i < m->nstrip; i++) {
        const nce_strip *st = &m->st[i]; uint32_t wb[32];
        if (hot && s_rv2sync.valid && s_rv2sync.e->hot_ok) {   /* rv2e: words written since the last serve + the previous image's pairs get the reference value, then this image's pairs */
            const int any = sa2v_d3d9_rv2_take_fast ? sa2v_d3d9_rv2_take_fast(wb) : (memset(wb, 0, sizeof wb), sa2v_d3d9_rv2_take(wb), 1);
            const rv2_ent *le = s_rv2sync.e; const unsigned li = s_rv2sync.i;
            if (!any && le == e && li == i) s_rv2s.same_skip++;
            else if (!any && sa2v_d3d9_rv2_putdiff) {
                s_rv2s.put_words += sa2v_d3d9_rv2_putdiff(&s_rv2ref, le->pi[li], le->np[li], e->pi[i], e->pv[i], e->np[i]);
                hb += 6u * e->np[i];
            } else {
                if (any) { for (unsigned q = 0; q < 32; q++) wb[q] &= ~e->skip[q]; hb += 128u; }
                else memset(wb, 0, sizeof wb);
                if (le != e || li != i) for (unsigned j = 0; j < le->np[li]; j++) { const unsigned w = le->pi[li][j]; wb[w >> 5] |= 1u << (w & 31u); }
                for (unsigned j = 0; j < e->np[i]; j++) { const unsigned w = e->pi[i][j]; wb[w >> 5] &= ~(1u << (w & 31u)); }
                s_rv2s.put_words += sa2v_d3d9_rv2_putw(&s_rv2ref, wb);
                sa2v_d3d9_rv2_putp(e->pi[i], e->pv[i], e->np[i]); s_rv2s.put_words += e->np[i]; hb += 6u * e->np[i];
            }
            s_rv2s.put_sparse++;
        } else if (!s_rv2sync.valid) {
            for (unsigned q = 0; q < 32; q++) wb[q] = ~e->skip[q];
            wb[31] &= 0x00FFFFFFu; if (sa2v_d3d9_rv2_clear) sa2v_d3d9_rv2_clear(); else { uint32_t dummy[32]; sa2v_d3d9_rv2_take(dummy); }
            s_rv2s.put_full++;
            s_rv2s.put_words += sa2v_d3d9_rv2_putw(&e->img[i], wb);
        } else {
            memset(wb, 0, sizeof wb); sa2v_d3d9_rv2_take(wb); if (RV2_SMUT(3)) memset(wb, 0, sizeof wb);
            const uint32_t *xa = s_rv2sync.e->xb[s_rv2sync.i], *xn = e->xb[i];
            for (unsigned q = 0; q < 32; q++) wb[q] = (wb[q] | xa[q] | xn[q]) & ~e->skip[q];
            s_rv2s.put_sparse++;
            s_rv2s.put_words += sa2v_d3d9_rv2_putw(&e->img[i], wb);
        }
        RV2HP_(1);
        if (RV2_SMUT(2)) { float t[31][4]; memcpy(t, L->rows[i], sizeof t); uint32_t u; memcpy(&u, &t[0][0], 4); u ^= 1u; memcpy(&t[0][0], &u, 4); sa2v_d3d9_nce_vs_put31(0x7FFFFFFFu, t); s_lvok = 0; }
        else if (hot && rv2_fe_rows_hash() == e->lwh[wi].rh[i]) s_rv2s.rows_skip++;   /* (the live rows already are this strip's: nothing to read or store) */
        else { sa2v_d3d9_nce_vs_put31(0x7FFFFFFFu, L->rows[i]); hb += 496u; if (&sa2v_d3d9_nce_lver) { s_lvv = sa2v_d3d9_nce_lver; s_lvh = e->lwh[wi].rh[i]; s_lvok = 1; } }
        RV2HP_(2);
        if (grp) sa2v_d3d9_rv2i_strip(); else sa2v_d3d9_rv2_draw(st->blk, st->gbase, st->gstart, st->nvtx, st->nexp, item);
        RV2HP_(3);
        wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + st->nexp * NCE_STRIDE);
        s_rv2sync.valid = 1; s_rv2sync.e = e; s_rv2sync.i = i;
    }
    if (sa2v_d3d9_rv2_clear) sa2v_d3d9_rv2_clear(); else { uint32_t dummy[32]; sa2v_d3d9_rv2_take(dummy); }   /* (the serve's own marks: the front end now holds image + rows, the sticky set restarts from here) */
    if (RV2_SMUT(1)) { }
    else if (hot && !RV2_SMUT(4)) {   /* rv2e: the shared reference values under this entry's bit set, then its exceptions */
        for (unsigned q = 0; q < 4; q++) { uint32_t b = e->grefm[q]; while (b) { const unsigned w = q * 32u + (unsigned)__builtin_ctz(b); b &= b - 1u; wr32(g + s_rv2ga[w], s_rv2gref[w]); } }
        for (uint32_t j = 0; j < e->gexn; j++) wr32(g + s_rv2ga[e->gexw[j]], e->gexv[j]);
        hb += 16u + 5u * e->gexn;
    } else { const uint32_t n = e->gwn; for (uint32_t j = 0; j < n; j++) if (!(RV2_SMUT(4) && e->gwa[j] == 0x01A5583Cu)) wr32(g + e->gwa[j], e->gwv[j]); }
    memcpy(g + rs + 0x258u, L->rs1, RV2_LB); hb += RV2_LB + 64u + 48u * RV2_LW;   /* (+ header / key, way headers) */
    if (hot) { s_rv2s.hot_serves++; s_rv2s.hot_bytes += hb; }
    wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
    wr32(g + 0x0174F7E8u, e->fmt);
    rv2_memos_reset();
    c->k = m->nstrip; s_st.served_strips += m->nstrip;
    s_rv2s.served++; s_rv2s.strips += m->nstrip; s_rv2s.put_strips += m->nstrip;
    L->stamp = ++s_rv2stamp;
    sa2v_rv2f_last_e = e; sa2v_rv2f_last_L = L;
    RV2HP_(4);
#if !defined(__arm__) && !defined(__vita__)
    s_rv2hp_n++;
#else
    if (s_rv2hp_on) { s_rv2hp_n++; s_rv2hp_on = 0; }
#endif
    if (t0) { const uint64_t t1 = sa2v_plat_mono_us(); if (t1 >= t0) { s_rv2s.serve_us += t1 - t0; s_rv2s.serve_n++; } }
    return 1;
}
/* the walker site of a served flagged 0x42D500 call: 0 = not engaged (D1 / stock as before), 1 = served (no walker), 2 = stock walker, recorded (cook), 3 = stock walker, compared (verify) */
int sa2v_rv2_begin(u8 *g, uint32_t model) {
    RV2HP_START();
    nce_ctx *c = sa2v_nce_top;
    if (!c || c->mode != NCE_SERVE || !sa2v_d3d9_rv2_take || !sa2v_d3d9_rv2_putw || !sa2v_d3d9_rv2_draw || !sa2v_d3d9_nce_vs_put31 || !sa2v_d3d9_d1_ok) return 0;
    if (!s_rv2_init) rv2_init();
    s_rv2s.calls++;
    const nce_model *m = c->m; const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    extern uint8_t sa2v_fr_anim_cur __attribute__((weak));
    if ((&sa2v_fr_anim_cur && sa2v_fr_anim_cur) || c->k || c->verify || !m->nstrip || m->nstrip > D1_MAXS || sa2v_nce_chain != 1 || sa2v_cpk_e750 != 1 || g[0x01A5570Au] || rd32(g + 0x01933F04u) || !in_guest(w) || !in_guest(rs) ||
        rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !sa2v_e750_cm_idle()) { s_rv2s.pre++; return 0; }
    uint32_t fmt = 0, vs = 0, ps = 0, gen = 0;
    for (unsigned i = 0; i < m->nstrip; i++) {
        fmt = rd32(g + (m->st[i].uv16 ? 0x0174F800u : 0x0174F804u));
        if (!in_guest(fmt) || rd32(g + fmt + 0x24u) != 24u || !rd32(g + fmt + 0x1Cu) || !sa2v_d3d9_d1_ok(m->st[i].blk, &vs, &ps, &gen)) { s_rv2s.pre++; return 0; }
    }
    if (!m->plist || !in_guest(m->plist)) { s_rv2s.pre++; return 0; }
    const uint32_t ph = rv2_ph(g, m); if (!ph) { s_rv2s.pre++; return 0; }
    const uint32_t p0 = rd32(g + 0x02670544u), texl = in_guest(p0) ? rd32(g + p0 + 0x20u) : 0u;
    const uint32_t texl_k = texl ^ (in_guest(texl) ? (rd32(g + texl) * 2654435761u) : 0u);
    const uint32_t f2d8 = rd32(g + 0x025F02D8u);
    uint32_t k[RV2K_W] = { model, (uint32_t)(uintptr_t)m, texl_k, f2d8, rd32(g + 0x025EFFD0u), rd32(g + 0x025EFFD4u), rd32(g + 0x025EFFD8u), rd32(g + 0x025EFFDCu),
                           rd32(g + 0x019346DCu), rd32(g + 0x0174B360u), rd32(g + 0x026702E0u), rd32(g + 0x008AF004u), rd32(g + 0x0165DFD4u), ph, vs, ps, gen, rs, w,
                           (f2d8 & 0x800u) ? rd32(g + 0x025F0268u) : 0u, (f2d8 & 0x800u) ? rd32(g + 0x025F02D4u) : 0u };
    if (rs != s_rv2lrs || w != s_rv2ldev) { if (!d1g_addrs(rs, w, s_rv2ga)) { s_rv2s.pre++; return 0; } s_rv2lrs = rs; s_rv2ldev = w; }
    /* Wave 33: 2-way set-associative pair probe (idx & idx^1) eliminates ping-pong collision evictions! */
    const unsigned idx0 = (hmix(hmix(hmix(0x52563245u, model), texl_k), ph) >> 7) & (RV2E_N - 1u);
    const unsigned idx1 = idx0 ^ 1u;
    rv2_ent *e0 = s_rv2t[idx0], *e1 = s_rv2t[idx1], *e = NULL;
    int keyeq = 0;
    if (e0 && e0->state && e0->m == m && nce_eq32(e0->k, k, RV2K_W)) { e = e0; keyeq = 1; }
    else if (e1 && e1->state && e1->m == m && nce_eq32(e1->k, k, RV2K_W)) { e = e1; keyeq = 1; }
    else if (!e0 || !e0->state) { if (!e0) { if (__builtin_expect(s_rv2ign != 0, 0)) rv2i_flush(4); e0 = s_rv2t[idx0] = rv2_alloc(); if (!e0) { s_rv2s.pool++; return 0; } s_rv2s.entries++; } e = e0; }
    else if (!e1 || !e1->state) { if (!e1) { if (__builtin_expect(s_rv2ign != 0, 0)) rv2i_flush(4); e1 = s_rv2t[idx1] = rv2_alloc(); if (!e1) { s_rv2s.pool++; return 0; } s_rv2s.entries++; } e = e1; }
    else if (e0->state != 2 && e1->state == 2) e = e0;
    else if (e1->state != 2 && e0->state == 2) e = e1;
    else {
        uint32_t s0 = 0, s1 = 0;
        for (unsigned i = 0; i < RV2_LW; i++) {
            if (e0->lwh[i].valid && e0->lwh[i].stamp > s0) s0 = e0->lwh[i].stamp;
            if (e1->lwh[i].valid && e1->lwh[i].stamp > s1) s1 = e1->lwh[i].stamp;
        }
        e = (s0 <= s1) ? e0 : e1;
    }
    const uint32_t lkey = rv2_lkey_direct(g, rs, g[0x019346DCu], rd32(g + 0x01A55838u), rd32(g + 0x01A5583Cu));
    s_rv2r0h = rv2_fe_rows_hash();
    rv2_lw *const Lk = keyeq && e->state == 2 ? rv2_way(e, lkey) : NULL;   /* (rv2j: one way lookup, shared with the rv2i check) */
    if (__builtin_expect(s_rv2ign != 0, 0) && !(Lk && sa2v_rv2_mode != 4)) rv2i_flush(4);   /* rv2i: a cook / verify / refused call: the groups first (no entry or way changes under them) */
    if (keyeq && e->state == 3) { s_rv2s.refused++; return 0; }
    if (keyeq && e->state == 2) {
        rv2_lw *L = Lk;
        if (L && sa2v_rv2_mode == 6) { s_rv2p.c = c; s_rv2p.e = e; s_rv2p.L = L; s_rv2p.rs = rs; s_rv2p.on = 1; RV2HP_(0); return 1; }
        if (L && sa2v_rv2_mode != 4) { RV2HP_(0); return rv2_serve(g, c, e, L, rs); }
        if (!L) s_rv2s.light_miss++;
        s_rv2c.tok = L ? 3u : 2u; s_rv2c.lw = L;
    } else {
        if (!keyeq) { if (e->state) { s_rv2s.evict++; unsigned q = 0; if (e->m == m) while (q < RV2K_W && e->k[q] == k[q]) q++; else q = RV2K_W; s_rv2s.evk[q < 20u ? q : 19u]++; } rv2_drop_sync(e); e->state = 0; e->fails = 0; memcpy(e->k, k, sizeof k); e->m = m; e->nstrip = m->nstrip; for (unsigned i = 0; i < RV2_LW; i++) { e->lw[i].valid = 0; e->lwh[i].valid = 0; } }
        s_rv2c.tok = 2u; s_rv2c.lw = NULL;
    }
    e->fmt = fmt;
    s_rv2c.e = e; s_rv2c.lkey = lkey; s_rv2c.capn = 0; s_rv2c.r0h = s_rv2r0h; s_rv2c.draw0 = sa2v_d3d9_nce_draw_count();
    if (s_rv2c.tok == 3u) { sa2v_d1_slots now; sa2v_d3d9_d1_get(&now); memcpy(s_rv2c.c20, now.vb[20u - D1_VB], 16); memcpy(s_rv2c.c153, now.vb[153u - D1_VB], 16); }
    if (s_rv2c.tok == 2u) s_rv2s.cook++;
    sa2v_rv2_capon = 1;
    return (int)s_rv2c.tok;
}
int sa2v_nce_tiny_get(uint32_t model, const uint8_t **tv_out, const uint16_t **ti_out, uint32_t *nvtx_out, uint32_t *nexp_out) {
    unsigned h = (model >> 2) * 2654435761u >> 22;
    for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCE_TAB - 1u)) {
        const nce_model *m = &s_tab[h];
        if (m->state == S_EMPTY && !m->model) return 0;
        if (m->model == model) {
            if (m->state != S_READY || m->nstrip != 1 || !m->st || !m->st[0].tv || !m->st[0].ti) return 0;
            if (m->st[0].nvtx > 64u || m->st[0].nexp > 64u) return 0;
            *tv_out = m->st[0].tv; *ti_out = m->st[0].ti;
            *nvtx_out = m->st[0].nvtx; *nexp_out = m->st[0].nexp;
            return 1;
        }
    }
    return 0;
}
int sa2v_rv2_draw_pending(u8 *g) { if (!s_rv2p.on) return 0; s_rv2p.on = 0;
#if !defined(__arm__) && !defined(__vita__)
    RV2HP_START();
#else
    if (s_rv2hp_on && sa2v_plat_mono_us) s_rv2hp_t = sa2v_plat_mono_us();   /* (the matrix block between the decision and the draw is not counted) */
#endif
    return rv2_serve(g, s_rv2p.c, s_rv2p.e, s_rv2p.L, s_rv2p.rs); }
/* rv1214ae: flock-batched UP variant of rv2_serve for 1-strip unlit models (Dry Lagoon butterflies):
 * applies exact RV2 state + light rows ONCE, emits ONE stitched view-space TRIANGLESTRIP draw with MV=I, and updates guest state for n_inst instances. */
int sa2v_d3d9_bfly_draw_up(const uint8_t *vtx, uint32_t nverts) __attribute__((weak));
int sa2v_d3d9_bfly_draw_insts(const void *insts, uint32_t n_inst, uint32_t nverts) __attribute__((weak));
static int rv2_draw_pending_up_core(u8 *g, const uint8_t *vtx, const void *insts, uint32_t nverts, uint32_t n_inst) {
    if (!s_rv2p.on || nverts < 3u) return 0;
    if (!insts && (!sa2v_d3d9_bfly_draw_up || !vtx)) return 0;
    if (insts && !sa2v_d3d9_bfly_draw_insts) return 0;
    nce_ctx *c = s_rv2p.c; rv2_ent *e = s_rv2p.e; rv2_lw *L = s_rv2p.L; const uint32_t rs = s_rv2p.rs;
    const nce_model *m = c->m;
    if (m->nstrip != 1) return 0;
    s_rv2p.on = 0;
    const int hot = e->hot_ok && !RV2_SMUT(7);
    const unsigned wi = (unsigned)(L - e->lw);
    const nce_strip *st = &m->st[0];
    uint32_t wb[32];
    if (hot && s_rv2sync.valid && s_rv2sync.e->hot_ok) {
        const int any = sa2v_d3d9_rv2_take_fast ? sa2v_d3d9_rv2_take_fast(wb) : (memset(wb, 0, sizeof wb), sa2v_d3d9_rv2_take(wb), 1);
        const rv2_ent *le = s_rv2sync.e; const unsigned li = s_rv2sync.i;
        if (!any && le == e && li == 0) s_rv2s.same_skip++;
        else if (!any && sa2v_d3d9_rv2_putdiff) {
            s_rv2s.put_words += sa2v_d3d9_rv2_putdiff(&s_rv2ref, le->pi[li], le->np[li], e->pi[0], e->pv[0], e->np[0]);
        } else {
            if (any) { for (unsigned q = 0; q < 32; q++) wb[q] &= ~e->skip[q]; }
            else memset(wb, 0, sizeof wb);
            if (le != e || li != 0) for (unsigned j = 0; j < le->np[li]; j++) { const unsigned w = le->pi[li][j]; wb[w >> 5] |= 1u << (w & 31u); }
            for (unsigned j = 0; j < e->np[0]; j++) { const unsigned w = e->pi[0][j]; wb[w >> 5] &= ~(1u << (w & 31u)); }
            s_rv2s.put_words += sa2v_d3d9_rv2_putw(&s_rv2ref, wb);
            sa2v_d3d9_rv2_putp(e->pi[0], e->pv[0], e->np[0]); s_rv2s.put_words += e->np[0];
        }
        s_rv2s.put_sparse++;
    } else if (!s_rv2sync.valid) {
        for (unsigned q = 0; q < 32; q++) wb[q] = ~e->skip[q];
        wb[31] &= 0x00FFFFFFu; if (sa2v_d3d9_rv2_clear) sa2v_d3d9_rv2_clear(); else { uint32_t dummy[32]; sa2v_d3d9_rv2_take(dummy); }
        s_rv2s.put_full++;
        s_rv2s.put_words += sa2v_d3d9_rv2_putw(&e->img[0], wb);
    } else {
        memset(wb, 0, sizeof wb); sa2v_d3d9_rv2_take(wb);
        const uint32_t *xa = s_rv2sync.e->xb[s_rv2sync.i], *xn = e->xb[0];
        for (unsigned q = 0; q < 32; q++) wb[q] = (wb[q] | xa[q] | xn[q]) & ~e->skip[q];
        s_rv2s.put_sparse++;
        s_rv2s.put_words += sa2v_d3d9_rv2_putw(&e->img[0], wb);
    }
    if (hot && rv2_fe_rows_hash() == e->lwh[wi].rh[0]) s_rv2s.rows_skip++;
    else { sa2v_d3d9_nce_vs_put31(0x7FFFFFFFu, L->rows[0]); if (&sa2v_d3d9_nce_lver) { s_lvv = sa2v_d3d9_nce_lver; s_lvh = e->lwh[wi].rh[0]; s_lvok = 1; } }
    int drew = insts ? sa2v_d3d9_bfly_draw_insts(insts, n_inst, nverts) : 0;
    if (!drew) {
        if (!vtx || !sa2v_d3d9_bfly_draw_up || !sa2v_d3d9_bfly_draw_up(vtx, nverts)) {
            sa2v_d3d9_rv2_draw(st->blk, st->gbase, st->gstart, st->nvtx, st->nexp, sa2v_rv2_mode != 5);
        }
    }
    wr32(g + 0x01933F0Cu, rd32(g + 0x01933F0Cu) + n_inst * st->nexp * NCE_STRIDE);
    s_rv2sync.valid = 1; s_rv2sync.e = e; s_rv2sync.i = 0;
    if (sa2v_d3d9_rv2_clear) sa2v_d3d9_rv2_clear(); else { uint32_t dummy[32]; sa2v_d3d9_rv2_take(dummy); }
    if (hot) {
        for (unsigned q = 0; q < 4; q++) { uint32_t b = e->grefm[q]; while (b) { const unsigned w = q * 32u + (unsigned)__builtin_ctz(b); b &= b - 1u; wr32(g + s_rv2ga[w], s_rv2gref[w]); } }
        for (uint32_t j = 0; j < e->gexn; j++) wr32(g + s_rv2ga[e->gexw[j]], e->gexv[j]);
    } else { const uint32_t n = e->gwn; for (uint32_t j = 0; j < n; j++) wr32(g + e->gwa[j], e->gwv[j]); }
    memcpy(g + rs + 0x258u, L->rs1, RV2_LB);
    wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
    wr32(g + 0x0174F7E8u, e->fmt);
    rv2_memos_reset();
    c->k = 1; s_st.served_strips += n_inst;
    s_rv2s.served += n_inst; s_rv2s.strips += n_inst; s_rv2s.put_strips++;
    L->stamp = ++s_rv2stamp;
    sa2v_rv2f_last_e = e; sa2v_rv2f_last_L = L;
    return 1;
}
int sa2v_rv2_draw_pending_up(u8 *g, const uint8_t *vtx, uint32_t nverts, uint32_t n_inst) {
    return rv2_draw_pending_up_core(g, vtx, NULL, nverts, n_inst);
}
int sa2v_rv2_draw_pending_bfly(u8 *g, const void *insts, uint32_t nverts, uint32_t n_inst) {
    return rv2_draw_pending_up_core(g, NULL, insts, nverts, n_inst);
}
uint32_t sa2v_rv2_mx[4];   /* Stage 2 matrix block: hoisted (native), refused (guest block ran), verify ok, verify bad (set by sa2v_native_ninja2.c) */
void sa2v_rv2_cap(void) { if (s_rv2c.capn < D1_MAXS) sa2v_d3d9_d1_get(&s_rv2tmp[s_rv2c.capn]); s_rv2c.capn++; }
void sa2v_rv2_end(u8 *g, int tok) {
    sa2v_rv2_capon = 0;
    const nce_ctx *c = sa2v_nce_top; rv2_ent *e = s_rv2c.e; s_rv2c.e = NULL;
    if (!e) return;
    const uint32_t ns = e->nstrip;
    if (!c || c->mode != NCE_SERVE || c->k != ns || s_rv2c.capn != ns || sa2v_d3d9_nce_draw_count() - s_rv2c.draw0 != ns) { s_rv2s.cook_fail++; return; }
    const uint32_t rs = rd32(g + 0x01A557BCu); uint32_t gnow[D1G_W];
    for (unsigned w = 0; w < D1G_W; w++) gnow[w] = rd32(g + s_rv2ga[w]);
    if (tok == 3) {   /* verify: what the serve would have done vs what the stock walker did */
        const rv2_lw *L = s_rv2c.lw; int bad = 0; uint32_t cls[5] = { 0 };
        for (unsigned i = 0; i < ns; i++) {
            if (!rv2_static_eq(&s_rv2tmp[i], &e->img[i], e->skip, cls)) { bad = 1;
#if !defined(__arm__) && !defined(__vita__)
                { static int dbg = -1, nd; if (dbg < 0) dbg = getenv("SA2V_RV2_DBG") != NULL; if (dbg && nd < 40) { nd++; const uint32_t *x = (const uint32_t *)(const void *)&s_rv2tmp[i], *y = (const uint32_t *)(const void *)&e->img[i];
                  fprintf(stderr, "RV2DBG model %x strip %u nobs %u:", e->k[0], i, e->nobs); unsigned sh = 0; for (unsigned w = 0; w < D1_SW && sh < 12; w++) if (x[w] != y[w] && !rv2_bit(e->skip, w)) { sh++; float fx, fy; memcpy(&fx, &x[w], 4); memcpy(&fy, &y[w], 4); fprintf(stderr, " w%u stock %08x(%g) cooked %08x(%g)", w, x[w], fx, y[w], fy); }
                  fprintf(stderr, " | k:"); for (unsigned q = 0; q < RV2K_W; q++) fprintf(stderr, " %x", e->k[q]); fprintf(stderr, "\n"); } }
#endif
            }
            float lr[31][4]; rv2_light_rows(&s_rv2tmp[i], lr); if (memcmp(lr, L->rows[i], sizeof lr)) { s_rv2s.vcls[5]++; bad = 1; }
            if (memcmp(s_rv2tmp[i].vb[20u - D1_VB], s_rv2c.c20, 16) || memcmp(s_rv2tmp[i].vb[153u - D1_VB], s_rv2c.c153, 16)) s_rv2s.vcls[8]++;   /* (informational: a per-frame word the walker changed) */
        }
        for (unsigned q = 0; q < 5; q++) s_rv2s.vcls[q] += cls[q];
        for (unsigned w = 0; w < D1G_W; w++) { if (rv2_bit(e->gvar, w) || (w >= D1G_STRICT0 && w < D1G_STRICT0 + RV2_LB / 4u)) continue; if (gnow[w] != e->gpost[w]) { s_rv2s.vcls[w >= D1G_W - 3u ? 6 : 7]++; bad = 1; } }
        if (memcmp(g + rs + 0x258u, L->rs1, RV2_LB)) { s_rv2s.vcls[9]++; bad = 1; }
        if (bad) s_rv2s.vbad++; else s_rv2s.vok++;
        return;
    }
    /* cook */
    rv2_lw *L = rv2_way(e, s_rv2c.lkey);
    if (e->state == 0) {
        { uint32_t dead[32]; const int lk = sa2v_d3d9_rv2_dead ? sa2v_d3d9_rv2_dead(e->k[14], e->k[15], dead) : 0; if (!sa2v_d3d9_rv2_dead) memset(dead, 0, sizeof dead); if (!(lk & 1)) s_rv2s.live_unknown++; if (!(lk & 2)) s_rv2s.live_unknown_ps++; for (unsigned q = 0; q < 32; q++) e->skip[q] = s_rv2skip[q] | dead[q]; }
        for (unsigned i = 0; i < ns; i++) e->img[i] = s_rv2tmp[i];
        memcpy(e->gpost, gnow, sizeof gnow); memset(e->gvar, 0, sizeof e->gvar); e->run = 1; e->nobs = 1; e->state = 1;
    } else {
        int eq = 1; for (unsigned i = 0; i < ns && eq; i++) eq = rv2_static_eq(&s_rv2tmp[i], &e->img[i], e->skip, NULL);
        e->nobs++;
        if (eq) {
            uint32_t gvar_new = 0u;
            for (unsigned w = 0; w < D1G_W; w++) if (gnow[w] != e->gpost[w]) {
                const uint32_t bit = 1u << (w & 31u);
                if (!(e->gvar[w >> 5] & bit)) { e->gvar[w >> 5] |= bit; gvar_new = 1u; }
            }
            if (e->state == 2 && gvar_new) rv2_gw_build(e);   /* (only rebuild when pass-through set actually widened!) */
            e->run++;
            if (e->state == 1 && e->run >= RV2_SEAL) rv2_seal(e);
        } else {
            nce_model *em = (nce_model *)(uintptr_t)e->m;
            if (sa2v_rv2_pc && !em->rv2ph_mut && plist_mat_hash(g, em->plist) != em->rv2ph) {
                /* rv1215e: shared plist mutated mid-frame (e.g. Crazy Gadget E CHAOS blobs): disable per-frame cache instead of poisoning entry */
                em->rv2ph_mut = 1;
                return;
            }
            s_rv2s.unstable++; rv2_drop_sync(e); if (e->m == sa2v_nce_top->m) em->rv2ok = 0;
            if (++e->fails >= RV2_FAILS) { e->state = 3; return; }
            for (unsigned i = 0; i < ns; i++) e->img[i] = s_rv2tmp[i];
            memcpy(e->gpost, gnow, sizeof gnow); memset(e->gvar, 0, sizeof e->gvar); e->run = 1; e->state = 1; for (unsigned i = 0; i < RV2_LW; i++) { e->lw[i].valid = 0; e->lwh[i].valid = 0; } L = NULL;
        }
    }
    if (!L) {
        L = &e->lw[0];
        for (unsigned i = 0; i < RV2_LW; i++) {
            if (!e->lw[i].valid) { L = &e->lw[i]; break; }
            if (e->lw[i].stamp < L->stamp) L = &e->lw[i];
        }
        L->valid = 0; e->lwh[L - e->lw].valid = 0;
    } else {
        int same = !memcmp(L->rs1, g + rs + 0x258u, RV2_LB);
        for (unsigned i = 0; i < ns && same; i++) {
            same = !memcmp(s_rv2tmp[i].vb[40u - D1_VB], L->rows[i][0], 19u * 16u) &&
                   !memcmp(s_rv2tmp[i].vb[70u - D1_VB], L->rows[i][19], 12u * 16u);
        }
        if (same) {
            const unsigned wi = (unsigned)(L - e->lw);
            L->stamp = ++s_rv2stamp;
            e->lwh[wi].stamp = L->stamp;
            e->last_lw = (uint8_t)wi;
            return;
        }
        s_rv2s.light_unstable++;
    }
    for (unsigned i = 0; i < ns; i++) rv2_light_rows(&s_rv2tmp[i], L->rows[i]);
    memcpy(L->rs1, g + rs + 0x258u, RV2_LB); L->lkey = s_rv2c.lkey; L->valid = 1; L->stamp = ++s_rv2stamp;
    { const unsigned wi = (unsigned)(L - e->lw); e->lwh[wi].lkey = L->lkey; e->lwh[wi].r0h = s_rv2c.r0h; for (unsigned i = 0; i < ns; i++) e->lwh[wi].rh[i] = rv2_hrows((const float (*)[4])L->rows[i]); e->lwh[wi].stamp = L->stamp; e->lwh[wi].valid = 1; e->last_lw = (uint8_t)wi; }
}
/* ---- rv2f (docs/RV2_STAGE1.md "rv2f"): the whole flagged draw chain of a 0x716520 instance, decided BEFORE the chain (sa2v_bfly.c rv2f_draw).
 * peek: read-only. Would the stock chain reach the walker site of 0x42D500 as a served NCE call (nce_begin's SERVE branch: same display pass, READY, probation
 * passed, nce_probe=1 so no probe) and would rv2=6's sa2v_rv2_begin then return 1 (sealed entry, key equal, a light way)? The chain itself writes three of the key
 * words before the walker site (0x42D340: [19346DC] = 0, [1A55838] = 0, [1A5583C] = -1; 0x42D500: [19346DC] |= the model's fbits): the peek uses those values.
 * Nothing else the key / light key / rows hash reads is written by the chain (0x41B1F0 is a no-op there, checked by the caller; the matrix uploads are dl_obj pending).
 * commit: nce_begin (it takes the same SERVE branch: nothing it reads is written by the chain) + the serve decision of the peek (s_rv2p, as rv2=6 sets it). */
static struct { nce_model *m; rv2_ent *e; rv2_lw *L; uint32_t rs, vlist, varr, model, gap; } s_rv2f;
uint32_t sa2v_rv2f_st[32];   /* sa2v_bfly.c fills most: see RV2F line */
extern int sa2v_rv2f;
static nce_model *nce_find(uint32_t model) {
    unsigned h = (model >> 2) * 2654435761u >> 22;
    for (unsigned n = 0; n < 8; n++, h = (h + 1u) & (NCE_TAB - 1u)) { nce_model *m = &s_tab[h]; if (m->model == model) return m; if (m->state == S_EMPTY && !m->model) return NULL; }
    return NULL;
}
extern int sa2v_rv2f_gap;
#ifndef __arm__
extern int sa2v_rv2fg_mut;
#define RV2FG_MUT(n) (sa2v_rv2fg_mut == (n))
#else
#define RV2FG_MUT(n) 0
#endif
uint32_t sa2v_rv2f_kor;   /* rv2f_gap bit 8: OR-ed into the key's [25F02D8] word (0x42D340's long path sets bit 100000h before 0x42D500) */
int sa2v_rv2f_why;   /* (host census) nce-entry sub-reason of the last peek: 1 scene 2 no entry 3 BAD 4 building 5 lists changed 6 probation 7 new display pass (rv2ok) 8 new pass, not rv2ok 9 same pass, not rv2ok */
#define RV2FWHY(x) (sa2v_rv2f_why = (x))
int sa2v_rv2f_peek(const u8 *g, uint32_t model, uint32_t *fbits) {
    sa2v_rv2f_why = 0;
    extern int sa2v_cpk_nocache __attribute__((weak));
    extern uint8_t sa2v_fr_anim_cur __attribute__((weak));
    if ((&sa2v_cpk_nocache && sa2v_cpk_nocache) || (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) ||
        sa2v_rv2_mode != 6 || sa2v_nce_mode != 1 || !sa2v_nce_probe || sa2v_nce_val || s_depth || !s_owner || sa2v_self_tp() != s_owner) { sa2v_rv2f_st[10]++; return 0; }
    const uint32_t vlist = rd32(g + model), plist = rd32(g + model + 4u);
    if (!vlist || !plist) { sa2v_rv2f_st[10]++; return 0; }
    const uint32_t gm = rd32(g + 0x0174B040u), lv = (uint32_t)*(const uint16_t *)(const void *)(g + 0x01934B70u);
    const uint32_t gs = (uint32_t)*(const uint16_t *)(const void *)(g + 0x01934BE0u);
    const uint32_t sc = (gm & 0xFFFFu) ^ (lv << 16) ^ 0x5A000000u;
    if (sc != s_scene || gs <= 4u) { sa2v_rv2f_st[11]++; RV2FWHY(1); return 0; }
    nce_model *m = nce_find(model);
    /* rv2f_gap (docs/RV2F_GAP.md): bit 1 = no rv2ok gate (with nce_probe=1 nce_begin's same-pass SERVE does not read rv2ok; the entry / key / way checks below decide
     * the serve), bit 2 = the first use in a display pass: the peek runs nce_begin's probe + hash (read-only) and its stable++ (the commit hands the result over) */
    const int np_ = m && m->stamp != rd32(g + 0x0174B03Cu);
    unsigned gap_ = 0;   /* (what the gap admitted: 1 rv2ok, 2 new pass) */
    if (!m || m->state != S_READY || m->vlist != vlist || m->plist != plist || (np_ && !(sa2v_rv2f_gap & 2)) || ((np_ ? (m->stable < 255u ? m->stable + 1u : 255u) : m->stable) < (unsigned)sa2v_nce_prob && !RV2FG_MUT(1)) ||
        (!m->rv2ok && !(sa2v_rv2f_gap & 1))) { sa2v_rv2f_st[11]++;
        RV2FWHY(!m ? 2 : m->state == S_BAD ? 3 : m->state != S_READY ? 4 : (m->vlist != vlist || m->plist != plist) ? 5 : m->stable < sa2v_nce_prob ? 6 : np_ ? (m->rv2ok ? 7 : 8) : 9); return 0; }
    if (!m->rv2ok) gap_ |= 1u;
    if (np_) {   /* nce_begin's newpass branch, read-only (nce_probe=1: probe words + hash; equal = SERVE after stable++) */
        if (!probe_ok(m, g) || model_hash(g, m, NULL) != m->hash) { sa2v_rv2f_st[11]++; RV2FWHY(10); return 0; }
        gap_ |= 2u;
    }
    /* sa2v_rv2_begin with c = {SERVE, m, k 0, verify 0} at the walker site */
    const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (!sa2v_d3d9_rv2_take || !sa2v_d3d9_rv2_putw || !sa2v_d3d9_rv2_draw || !sa2v_d3d9_nce_vs_put31 || !sa2v_d3d9_d1_ok || !s_rv2_init) { sa2v_rv2f_st[12]++; return 0; }
    if (!m->nstrip || m->nstrip > D1_MAXS || sa2v_nce_chain != 1 || sa2v_cpk_e750 != 1 || g[0x01A5570Au] || rd32(g + 0x01933F04u) || !in_guest(w) || !in_guest(rs) ||
        rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !sa2v_e750_cm_idle()) { sa2v_rv2f_st[12]++; return 0; }
    uint32_t fmt = 0, vs = 0, ps = 0, gen = 0, prev_blk = 0xFFFFFFFFu;
    uint32_t fmt_cache[2] = { 0u, 0u };
    for (unsigned i = 0; i < m->nstrip; i++) {
        const unsigned uv16 = m->st[i].uv16 ? 1u : 0u;
        if (!fmt_cache[uv16]) {
            const uint32_t fm = rd32(g + (uv16 ? 0x0174F800u : 0x0174F804u));
            if (!in_guest(fm) || rd32(g + fm + 0x24u) != 24u || !rd32(g + fm + 0x1Cu)) { sa2v_rv2f_st[12]++; return 0; }
            fmt_cache[uv16] = fm;
        }
        fmt = fmt_cache[uv16];
        const uint32_t blk = m->st[i].blk;
        if (blk != prev_blk) {
            if (!sa2v_d3d9_d1_ok(blk, &vs, &ps, &gen)) { sa2v_rv2f_st[12]++; return 0; }
            prev_blk = blk;
        }
    }
    if (!m->plist || !in_guest(m->plist)) { sa2v_rv2f_st[12]++; return 0; }
    const uint32_t ph = rv2_ph(g, m); if (!ph) { sa2v_rv2f_st[12]++; return 0; }
    const uint32_t p0 = rd32(g + 0x02670544u), texl = in_guest(p0) ? rd32(g + p0 + 0x20u) : 0u, fb = m->fbits;
    const uint32_t texl_k = texl ^ (in_guest(texl) ? (rd32(g + texl) * 2654435761u) : 0u);
    const uint32_t f2d8 = rd32(g + 0x025F02D8u) | sa2v_rv2f_kor;
    const uint32_t k[RV2K_W] = { model, (uint32_t)(uintptr_t)m, texl_k, f2d8, rd32(g + 0x025EFFD0u), rd32(g + 0x025EFFD4u), rd32(g + 0x025EFFD8u), rd32(g + 0x025EFFDCu),
                                 fb, rd32(g + 0x0174B360u), rd32(g + 0x026702E0u), rd32(g + 0x008AF004u), rd32(g + 0x0165DFD4u), ph, vs, ps, gen, rs, w,
                                 (f2d8 & 0x800u) ? rd32(g + 0x025F0268u) : 0u, (f2d8 & 0x800u) ? rd32(g + 0x025F02D4u) : 0u };
    if (rs != s_rv2lrs || w != s_rv2ldev) { sa2v_rv2f_st[12]++; return 0; }   /* (the guest store addresses are those of the last rs / device: rv2_begin rebuilds them) */
    const unsigned idx0 = (hmix(hmix(hmix(0x52563245u, model), texl_k), ph) >> 7) & (RV2E_N - 1u);
    rv2_ent *e = s_rv2t[idx0];
    if (!e || e->state != 2 || e->m != m || !nce_eq32(e->k, k, RV2K_W) || e->fmt != fmt) {
        rv2_ent *e1 = s_rv2t[idx0 ^ 1u];
        if (!e1 || e1->state != 2 || e1->m != m || !nce_eq32(e1->k, k, RV2K_W) || e1->fmt != fmt) {
            sa2v_rv2f_st[13]++; return 0;
        }
        e = e1;
    }
    const uint32_t lkey = rv2_lkey_direct(g, rs, fb & 0xFFu, 0u, 0xFFFFFFFFu);
    s_rv2r0h = rv2_fe_rows_hash();
    rv2_lw *L = rv2_way(e, lkey);
    if (!L) { sa2v_rv2f_st[14]++; return 0; }
    s_rv2f.m = m; s_rv2f.e = e; s_rv2f.L = L; s_rv2f.rs = rs; s_rv2f.vlist = vlist; s_rv2f.varr = rd32(g + 0x025EFE48u); s_rv2f.model = model; s_rv2f.gap = gap_;
    *fbits = fb;
    return 1;
}
/* after a successful peek, before any guest write: the nce token (2 set = SERVE), or 0 = not taken (nothing was changed but nce counters) */
int sa2v_rv2f_commit(u8 *g, uint32_t model) {
    if (s_rv2f.model != model) return 0;
#if defined(__arm__) || defined(__vita__)
    /* Fast same-pass commit: sa2v_rv2f_peek already verified owner, depth==0, scene, m==S_READY, vlist/plist, stable, and same pass */
    if (__builtin_expect(!(s_rv2f.gap & 2u) && s_depth == 0 && sa2v_nce_mode == 1, 1)) {
        nce_model *const m = s_rv2f.m;
        s_st.begins++;
        s_depth = 1;
        nce_ctx *const c = &s_stk[0];
        c->mode = NCE_SERVE; c->k = 0; c->verify = 0; c->vp_pending = 1;
        c->m = m; c->model = model; c->vlist = s_rv2f.vlist; c->varr = s_rv2f.varr; c->fbits = m->fbits; c->t0 = 0;
        s_g = g;
        s_stamp = rd32(g + 0x0174B03Cu);
        s_st.served_reg[(model >> 24) & 15u]++;
        sa2v_nce_top = c;
        s_rv2s.calls++;
        s_rv2p.c = c; s_rv2p.e = s_rv2f.e; s_rv2p.L = s_rv2f.L; s_rv2p.rs = s_rv2f.rs; s_rv2p.on = 1;
        return 3;
    }
#endif
    s_rv2f_prehash = (s_rv2f.gap & 2u) ? s_rv2f.m : NULL;   /* (consumed or cleared by this nce_begin) */
    const int tok = sa2v_nce_begin(g, model, 0, s_rv2f.vlist, s_rv2f.varr);
    s_rv2f_prehash = NULL;
    nce_ctx *c = sa2v_nce_top;
    if (!(tok & 2) || !c || c->mode != NCE_SERVE || c->m != s_rv2f.m) { if (tok) sa2v_nce_end(tok); sa2v_rv2f_st[15]++; return 0; }
    s_rv2s.calls++;
    s_rv2p.c = c; s_rv2p.e = s_rv2f.e; s_rv2p.L = s_rv2f.L; s_rv2p.rs = s_rv2f.rs; s_rv2p.on = 1;
    return tok;
}
/* verify: the serve the stock chain made (rv2_serve's last entry / way), and the served count */
const void *sa2v_rv2f_last_e, *sa2v_rv2f_last_L;
uint32_t sa2v_rv2f_served(void) { return s_rv2s.served; }
int sa2v_rv2f_serve_addr(uint32_t a) {   /* (host census) the words rv2_serve may store: its guest store list, the rs light block, the strip bookkeeping */
    for (unsigned w = 0; w < D1G_W; w++) if ((s_rv2ga[w] & ~3u) == a) return 1;
    if (a - (s_rv2f.rs + 0x258u) < RV2_LB || (a >= 0x01933EFCu && a <= 0x01933F14u) || a == 0x0174F7E8u) return 1;
    return 0;
}
uint32_t sa2v_rv2f_gapk(void) { return s_rv2f.gap; }   /* what rv2f_gap admitted in the last peek (bits 1 rv2ok, 2 new pass) */
int sa2v_rv2f_same(void) { return sa2v_rv2f_last_e == (const void *)s_rv2f.e && sa2v_rv2f_last_L == (const void *)s_rv2f.L; }
void sa2v_rv2_serve_line(char *b, size_t n, int part) {   /* (two lines: the Vita log keeps ~590 characters a line) */
#if !defined(__arm__) && !defined(__vita__)
    { extern uint64_t sa2v_rv2_wc[8]; if (part == 1 && sa2v_rv2_wc[1]) fprintf(stderr, "RV2WC host cycles: 0x42E6C0 whole %.0f (%llu calls) | 0x42D340 %.0f (%llu) | 0x42D500 body %.0f (%llu) | body of Stage 2 serves %.0f (%llu) | nce_begin %.0f\n", (double)sa2v_rv2_wc[0] / sa2v_rv2_wc[1], (unsigned long long)sa2v_rv2_wc[1],
        sa2v_rv2_wc[3] ? (double)sa2v_rv2_wc[2] / sa2v_rv2_wc[3] : 0.0, (unsigned long long)sa2v_rv2_wc[3], sa2v_nce_hostt[NCE_NT + 2] ? (double)sa2v_nce_hostt[2] / sa2v_nce_hostt[NCE_NT + 2] : 0.0, (unsigned long long)sa2v_nce_hostt[NCE_NT + 2], sa2v_rv2_wc[5] ? (double)sa2v_rv2_wc[4] / sa2v_rv2_wc[5] : 0.0, (unsigned long long)sa2v_rv2_wc[5],
        sa2v_nce_hostt[NCE_NT + 10] ? (double)sa2v_nce_hostt[10] / sa2v_nce_hostt[NCE_NT + 10] : 0.0); }
    if (part == 1 && s_rv2hp_n) fprintf(stderr, "RV2HP host cycles a served call over %llu: begin %.0f put %.0f rows %.0f draws %.0f tail %.0f\n", (unsigned long long)s_rv2hp_n,
        (double)s_rv2hp[0] / s_rv2hp_n, (double)s_rv2hp[1] / s_rv2hp_n, (double)s_rv2hp[2] / s_rv2hp_n, (double)s_rv2hp[3] / s_rv2hp_n, (double)s_rv2hp[4] / s_rv2hp_n);
#endif
    unsigned sealed = 0, cooking = 0, refused = 0; for (unsigned i = 0; i < RV2E_N; i++) if (s_rv2t[i]) { sealed += s_rv2t[i]->state == 2; cooking += s_rv2t[i]->state == 1; refused += s_rv2t[i]->state == 3; }
    if (!part) snprintf(b, n, "RV2S mode %d: calls %u SERVED %u (strips %u: items %u inline %u) | fallbacks [precond %u cook %u light-miss %u refused %u cook-fail %u pool %u] | entries %u sealed %u cooking %u refused %u evict %u unstable %u light-unstable %u | put full %u sparse %u words %u (%.1f a strip) | serve %.2f us a call (%u timed)",
             sa2v_rv2_mode, s_rv2s.calls, s_rv2s.served, s_rv2s.strips, &sa2v_rv2_items ? sa2v_rv2_items : 0u, &sa2v_rv2_inline ? sa2v_rv2_inline : 0u, s_rv2s.pre, s_rv2s.cook, s_rv2s.light_miss, s_rv2s.refused,
             s_rv2s.cook_fail, s_rv2s.pool, s_rv2s.entries, sealed, cooking, refused, s_rv2s.evict, s_rv2s.unstable, s_rv2s.light_unstable, s_rv2s.put_full, s_rv2s.put_sparse, s_rv2s.put_words,
             s_rv2s.put_strips ? (double)s_rv2s.put_words / (double)s_rv2s.put_strips : 0.0, s_rv2s.serve_n ? (double)s_rv2s.serve_us / (double)s_rv2s.serve_n : 0.0, s_rv2s.serve_n);
    else if (part == 1) snprintf(b, n, "RV2T stage2: matrix hoisted %u refused %u verify ok %u BAD %u | probes skipped %u (verify: checked %u failed %u) | verify ok %u BAD %u [rs %u tex/ss %u prog %u vsf %u psf %u light %u game-words %u cache-words %u rs-light %u; per-frame changed %u] | shader-live unknown vs %u ps %u | blk err %d",
             sa2v_rv2_mx[0], sa2v_rv2_mx[1], sa2v_rv2_mx[2], sa2v_rv2_mx[3], sa2v_rv2_pn[0], sa2v_rv2_pn[1], sa2v_rv2_pn[2], s_rv2s.vok, s_rv2s.vbad, s_rv2s.vcls[0], s_rv2s.vcls[1], s_rv2s.vcls[2], s_rv2s.vcls[3], s_rv2s.vcls[4],
             s_rv2s.vcls[5], s_rv2s.vcls[6], s_rv2s.vcls[7], s_rv2s.vcls[9], s_rv2s.vcls[8], s_rv2s.live_unknown, s_rv2s.live_unknown_ps, s_rv2blk_err);
    else if (part == 3) snprintf(b, n, "RV2V split of %llu sampled serves (Vita: us incl. ~0.7 us clock a section; host: cycles): begin %.2f put %.2f rows %.2f draws %.2f tail %.2f | rv2e hot serves %u (over %u) same-image skips %u rows skips %u entry bytes a serve %.0f",
             (unsigned long long)s_rv2hp_n, s_rv2hp_n ? (double)s_rv2hp[0] / (double)s_rv2hp_n : 0.0, s_rv2hp_n ? (double)s_rv2hp[1] / (double)s_rv2hp_n : 0.0, s_rv2hp_n ? (double)s_rv2hp[2] / (double)s_rv2hp_n : 0.0,
             s_rv2hp_n ? (double)s_rv2hp[3] / (double)s_rv2hp_n : 0.0, s_rv2hp_n ? (double)s_rv2hp[4] / (double)s_rv2hp_n : 0.0,
             s_rv2s.hot_serves, s_rv2s.hot_over, s_rv2s.same_skip, s_rv2s.rows_skip, s_rv2s.hot_serves ? (double)s_rv2s.hot_bytes / (double)s_rv2s.hot_serves : 0.0);
    else if (part == 4) { const uint32_t *f = sa2v_rv2f_st; snprintf(b, n, "RV2F rv2f %d: drawn instances %u SERVED %u | not taken: flag100000 %u shadow %u shader %u map41C740 %u stack %u dlo %u inel %u nce %u nce-entry %u rv2-pre %u rv2-key %u light-way %u commit %u | verify ok %u BAD %u (bits %x, stock-serve-differs %u, first caller %x) | census samples %u unexplained words %u | timed 1 in 64 (us): decision %.2f (%u) rv2f run %.2f (%u) | stock chain of decided (rv2f=3) %.2f (%u) | not decided, whole %.2f (%u)",
             sa2v_rv2f, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[20], f[10], f[11], f[12], f[13], f[14], f[15], f[8], f[9], f[16], f[21], f[19], f[17], f[18],
             f[27] ? (double)f[26] / f[27] / 100.0 : 0.0, f[27], f[23] ? (double)f[22] / f[23] / 100.0 : 0.0, f[23], f[29] ? (double)f[28] / f[29] / 100.0 : 0.0, f[29], f[25] ? (double)f[24] / f[25] / 100.0 : 0.0, f[25]); }
    else if (part == 5) { extern uint64_t sa2v_gfx_inst_ring[4] __attribute__((weak)); const uint64_t *r = &sa2v_gfx_inst_ring ? sa2v_gfx_inst_ring : NULL;
        { int k_ = snprintf(b, n, "RV2H rv2pc %d rv2v %d: plist cache hits %u misses %u verify equal %u DIFFER %u | light key reused %u computed %u || ", sa2v_rv2_pc, sa2v_rv2_prof, s_rv2pc[2], s_rv2pc[3], s_rv2pc[0], s_rv2pc[1], s_lkn[0], s_lkn[1]); b += k_; n = (size_t)k_ < n ? n - (size_t)k_ : 0; }
        snprintf(b, n, "RV2G batch sizing: serves %u joining the previous serve's batch %u (%.1f %%) | batches %u holding %u serves (%.2f a batch), in batches >= 4: %u | strips a serve %.2f | guest stores a serve %.1f (exceptions %.1f) | D2 item ring bytes %.1f (state delta %.1f) over %llu",
                 s_rv2g[4], s_rv2g[0], s_rv2g[4] ? 100.0 * s_rv2g[0] / s_rv2g[4] : 0.0, s_rv2g[1], s_rv2g[2], s_rv2g[1] ? (double)s_rv2g[2] / s_rv2g[1] : 0.0, s_rv2g[3], s_rv2g[4] ? (double)s_rv2g[5] / s_rv2g[4] : 0.0,
                 s_rv2g[4] ? (double)s_rv2g[6] / s_rv2g[4] : 0.0, s_rv2g[4] ? (double)s_rv2g[7] / s_rv2g[4] : 0.0, r && r[1] ? (double)r[0] / r[1] : 0.0, r && r[1] ? (double)r[2] / r[1] : 0.0, r ? (unsigned long long)r[1] : 0ull); }
    else if (part == 6) { extern uint32_t sa2v_rv2i_fe[4] __attribute__((weak)), sa2v_gfx_grp_n[8] __attribute__((weak)); 
        const uint32_t *x = sa2v_rv2i_st, *fe = &sa2v_rv2i_fe ? sa2v_rv2i_fe : NULL, *w = &sa2v_gfx_grp_n ? sa2v_gfx_grp_n : NULL; const uint32_t *gx = sa2v_rv2i_gx;
        snprintf(b, n, "RV2I rv2i %d prof2 %d: deferred serves %u (strips %u), not deferred in window %u | flushed groups %u instances %u (%.2f a group, largest %u) in %u flushes [end %u table %u group-full %u fb %u non-serve %u] emit refused %u/%u | flush us %.1f a flush (%.3f ms a frame at 1 flush a frame, rv2v=1) | worker: groups %u instances %u GPU-instanced %u expanded %u (draw_group refused %u) | gxm: programs %u refused %u, instanced draws %u instances %u refused %u list idx %u",
                 sa2v_rv2i, sa2v_rv2i_prof2, x[0], fe ? fe[0] : 0u, x[9], x[1], x[2], x[1] ? (double)x[2] / x[1] : 0.0, x[10], x[3], x[4], x[5], x[6], x[7], x[8], x[11], fe ? fe[3] : 0u, x[3] ? (double)sa2v_rv2i_fus / x[3] : 0.0, x[3] ? (double)sa2v_rv2i_fus / x[3] / 1000.0 : 0.0,
                 w ? w[0] : 0u, w ? w[1] : 0u, w ? w[2] : 0u, w ? w[3] : 0u, w ? w[4] : 0u, gx[0], gx[1], gx[2], gx[3], gx[4], gx[5]); }
    else snprintf(b, n, "RV2U evict by key word [model %u m %u texl %u flags %u acc %u b6dc %u w360 %u w2e0 %u f004 %u ffd4 %u ph %u vs %u ps %u gen %u rs %u dev %u entry %u]",
             s_rv2s.evk[0], s_rv2s.evk[1], s_rv2s.evk[2], s_rv2s.evk[3], s_rv2s.evk[4] + s_rv2s.evk[5] + s_rv2s.evk[6] + s_rv2s.evk[7], s_rv2s.evk[8], s_rv2s.evk[9], s_rv2s.evk[10], s_rv2s.evk[11], s_rv2s.evk[12], s_rv2s.evk[13],
             s_rv2s.evk[14], s_rv2s.evk[15], s_rv2s.evk[16], s_rv2s.evk[17], s_rv2s.evk[18], s_rv2s.evk[19]);
}
static int s_d2seen;
static void d1_dump(void (*sink)(const char *)) {
    if (!s_d1.calls) return;
    char b[1000];
    snprintf(b, sizeof b, "D1 mode %d: served calls %u noscope %u precond %u | replay %u (strips %u) record %u rec_fail %u key_miss %u light_miss %u post_miss %u pool_full %u | verify ok %u bad %u (guest %u end %u; cat rs %u ss %u tex %u bind %u vsf %u psf %u ib %u psc0-garbage %u; first cat %x idx %u model %x) | walker changed: acc %u efe50 %u 1934768 %u 1a55838 %u 174f604 %u 19346dc %u msp %u flags %u | frames %u",
             sa2v_d1_mode, s_d1.calls, s_d1.noscope, s_d1.pre, s_d1.replay, s_d1.strips, s_d1.rec, s_d1.rec_fail, s_d1.miss_key, s_d1.miss_l730, s_d1.miss_post, s_d1.pool, s_d1.ver_ok, s_d1.ver_bad, s_d1.gbad, s_d1.end_bad,
             s_d1.cat[0], s_d1.cat[1], s_d1.cat[2], s_d1.cat[3], s_d1.cat[4], s_d1.cat[5], s_d1.cat[6], s_d1.cat[7], s_d1.first_cat, s_d1.first_idx, s_d1.first_model,
             s_d1.chg[0], s_d1.chg[1], s_d1.chg[2], s_d1.chg[3], s_d1.chg[4], s_d1.chg[5], s_d1.chg[6], s_d1.chg[7], s_d1frame - 1u);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    snprintf(b, sizeof b, "D1X memo %d wide %d ip %d: learn %u conflict %u passw %u gmem_bad %u (first %x) wide_replay %u fast %u sets %u (entry %u B, block err %x) | sparse %d: built %u over %u rebase %u db full %u inc %u bad %u | work: ways %u gwords %u excwords %u matches %u putwords %u | prof %d us: key %u (all calls) cmp %u put %u draw %u tail %u over %u replays", sa2v_d1_memo, sa2v_d1_wide, sa2v_d1_ip, s_d1.learn, s_d1.conflict, s_d1.passw, s_d1.gmem_bad, s_d1.gmem_first, s_d1.wide_replay, s_d1fast, s_d1sets, (unsigned)sizeof(d1m_ent), (unsigned)s_d1blk_err, sa2v_d1_sparse, s_d1h_built, s_d1h_over, s_d1h_rebase, s_d1db_full, s_d1db_inc, s_d1db_bad, s_d1wk[0], s_d1wk[1], s_d1wk[2], s_d1wk[3], s_d1wk[4], sa2v_d1_prof, (unsigned)s_d1pt[0], (unsigned)s_d1pt[1], (unsigned)s_d1pt[2], (unsigned)s_d1pt[3], (unsigned)s_d1pt[4], s_d1pn);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    { extern uint32_t sa2v_d1_dbw[4]; snprintf(b, sizeof b, "D1W ways %u matches %u replays %u | dbupd calls %u word-bits recomputed %u registers visited %u | per dbupd: %.1f bits %.1f registers | prof 2 cmp split us: to the key compare %u, guest runs %u, bit-set update %u, bit test + exceptions %u, to the put %u (clock reads inside %u; all calls, not only replays) | pair check: bit sets %u, full scan %u, both %u, DISAGREE %u", s_d1wk[0], s_d1wk[3], s_d1.replay, sa2v_d1_dbw[0], sa2v_d1_dbw[1], sa2v_d1_dbw[2], sa2v_d1_dbw[1] / (double)(sa2v_d1_dbw[0] ? sa2v_d1_dbw[0] : 1u), sa2v_d1_dbw[2] / (double)(sa2v_d1_dbw[0] ? sa2v_d1_dbw[0] : 1u), (unsigned)s_d1pc[0], (unsigned)s_d1pc[1], (unsigned)s_d1pc[2], (unsigned)s_d1pc[3], (unsigned)s_d1pc[4], s_d1pc_n, s_d1pair[0], s_d1pair[1], s_d1pair[2], s_d1pair[3]); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
    { extern int sa2v_d3d9_d2_line(char *, int) __attribute__((weak)); extern int sa2v_d2_mode __attribute__((weak));   /* D2 (s.15): the draw of a replay as an instance item */
      if (sa2v_d3d9_d2_line && &sa2v_d2_mode && (sa2v_d2_mode || s_d2seen)) { s_d2seen = 1; sa2v_d3d9_d2_line(b, (int)sizeof b); if (sink) sink(b); else fprintf(stderr, "%s\n", b); } }
#if !defined(__arm__) && !defined(__vita__)
    if (s_d1cen > 0) cen_dump();
#endif
}
