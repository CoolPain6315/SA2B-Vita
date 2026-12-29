/* sa2v_animreplay.c: anim replay class A (branch ce60-animrp, 2026-12-05; design docs/ANIMREPLAY_DESIGN_20261205.md s.8-9).
 *
 * What it replaces: for an unflagged (CPU-transformed) 0x42D500 call that NCX serves (a rigid node of the player: Mech Tails / Mech Eggman / the
 * characters' rigid parts), the polygon-list walker 0x42CAD0 still runs in full: chunk decode, the state leaves (0x42C4D0 / 0x42CA20 / 0x42C730 /
 * 0x42C3F0 / 0x56E4D0 / 0x424480) and the strip hook, only to set the same material state every frame and draw NCX's static strips.
 *
 * A PROGRAM per (model, key) is learnt from stock walks (record + probation), then served instead of the walker:
 *   key      = D1's walker inputs (sa2v_nce.c d1_key: texlist, flags [25F02D8], acc [25EFFD0..], [19346DC], [174B360], [26702E0], [8AF004], [165DFD4],
 *              the change detector [1A55838..+0Ch], rs, device) + the polygon list's material hash (strip payload excluded: NCX validates it) + a hash of the
 *              texlist's entries and their texture-memory records (costume swaps) + the vertex format words the strips use;
 *   record   = the front end's material slots (sa2v_d1_slots) before the walk, at each served strip draw and after the walk; D1's 104 guest render-cache words
 *              (D1G) before / after; ECX / EDX and the x87 status the walker returns with;
 *   classes  = per slot / guest word, learnt as D1's memo: DRIVEN (the walker sets it: the replay stores the recorded value), EQUAL (untouched: the live
 *              word must equal the recorded pre value to serve), PASS-THROUGH (two walks left two different values untouched: neither compared nor stored);
 *              the light block (VS c40-58 / c70-81, rs+258h..2F4h) is STRICT: part of the program's identity (D1 s.12);
 *   serve    = per strip: put the strip's driven slots, NCX's own strip (sa2v_ncx_ar_fast: the values ncx_fast uses), the guest words the 0x42E1E0 hook
 *              writes, sa2v_d3d9_ncx_draw_up exactly as the hook calls it; then the walk's end slots, the guest words and the registers.
 * A program serves only after sa2v_ar_prob (default 3) further stock walks with the same key confirmed it without learning anything new.
 *
 * run.cfg anim_replay= 0 off (default) / 1 serve / 2 verify (stock walks; every call that would be served is predicted and compared: the full front-end
 * state at each strip draw and after the walk, the guest regions the leaves write, the registers; ANIMRP line "verify ok N bad M") / 3 mutant (serve with
 * one driven word of the first strip flipped: the host draw hash must differ). Host env SA2V_ANIM_REPLAY, SA2V_AR_PROB, SA2V_AR_MUT=1 (verify mutant),
 * SA2V_AR_CENSUS=1 (write census of the walker: every 32nd recorded walk diffs guest 0x8A0000..0x2D00000; ARCEN lines).
 * anim_replay_v2=1 (host SA2V_AR_V2=1): a served call's strips go to the GXM worker as ONE v2 run of SA2V_V2X_IDX items on NCX's static blocks ("v2 path"
 * below); anything not eligible, or a refused run, falls back to the front-end expansion (the strips drawn through sa2v_d3d9_ncx_draw_up). With
 * anim_replay=2 and anim_replay_v2=1 the verify predicts the worker's strip state (v2_apply) instead of the front end's.
 * anim_replay=4 (timing): the calls replay would serve are walked stock and timed alone (ANIMRP "servable-walk" us/call). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "sa2v_nce.h"
#include "sa2v_ncx.h"
#include "sa2v_chunkpkt.h"
#include "../d3d9/sa2v_d3d9.h"
#include "../platform/sa2v_tp.h"
#if defined(__arm__)
#include "offsets_vita.h"
#define AR_SW VITA_FPU_SW
#define AR_CW VITA_FPU_CW
#else
#include "offsets_host.h"
#define AR_SW HOST_FPU_SW
#define AR_CW HOST_FPU_CW
#endif
#define AR_SWF (AR_CW - 32)   /* x87 status flags (sa2v_native_sqrt.h N_SWF), 20 bytes */

typedef uint8_t u8;
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t rd16(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
static int in_guest(uint32_t a) { return a >= 0x00400000u && a < 0x0C000000u; }

int sa2v_anim_replay, sa2v_ar_prob, sa2v_ar_v2;
extern void (*sa2v_ar_cap_fn)(void);
unsigned sa2v_ncx_ar_nstrip(const ncx_ctx *c);
unsigned sa2v_ncx_ar_flags(const ncx_ctx *c);
void sa2v_d3d9_d1_putw(const uint16_t *idx, const uint32_t *val, unsigned n);
void sa2v_ncx_ar_strip(const ncx_ctx *c, unsigned k, uint32_t *list, uint32_t *cw, uint32_t *uv16, uint32_t *nexp);
void sa2v_ncx_ar_strip_ex(const ncx_ctx *c, unsigned k, uint32_t *list, uint32_t *cw, uint32_t *uv16, uint32_t *nexp, uint8_t *kind, uint8_t *stride);
int  sa2v_ncx_ar_fast(ncx_ctx *c, const sa2v_cpk_in *in, sa2v_cpk_draw *d, sa2v_cpk_globals *gl);
extern int sa2v_dlo_mbk(uint32_t m[16], uint32_t fb[16], int *p24, int take) __attribute__((weak));
void sa2v_nce_memos_reset(void);
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
void sa2v_d3d9_lbk_begin(void);
int  sa2v_d3d9_nce_vsrows_eq(unsigned first, unsigned n, const void *src);
extern void (*sa2v_cnk_strip_hook)(void *state, void *memory, unsigned type, unsigned flags, int phase) __attribute__((weak));
int  sa2v_skins_hook_idle(void *memory) __attribute__((weak));
int  sa2v_skins_cull_match(void *memory, uint32_t tl) __attribute__((weak));
uint32_t sa2v_skins_cull_key(void *memory, uint32_t tl) __attribute__((weak));
int  sa2v_d3d9_set_rs_direct(uint32_t state, uint32_t value) __attribute__((weak));
extern int sa2v_d1_cap;
extern int sa2v_ar_acc_on __attribute__((weak));
extern uint32_t sa2v_d3d9_nce_lver __attribute__((weak));
void sa2v_d3d9_d1_diff(const sa2v_d1_slots *r, uint32_t *bits);
uint32_t sa2v_d3d9_d1_getw(unsigned w);
void sa2v_d3d9_ar_dbupd(const sa2v_d1_slots *rf, uint32_t *bits) __attribute__((weak));
void sa2v_d3d9_ar_dbreset(void) __attribute__((weak));
int  sa2v_d3d9_d1_eqw(const uint16_t *idx, const uint32_t *val, unsigned n) __attribute__((weak));

/* ---- tables ---- */
enum { GB_ABS, GB_RS, GB_DEV };
static const struct { uint32_t base, off, nw; } ARG[] = { { GB_DEV, 0x60u, 4u }, { GB_DEV, 0xF0u, 4u }, { GB_DEV, 0x140u, 4u }, { GB_DEV, 0x310u, 8u }, { GB_RS, 0x258u, 48u }, { GB_RS, 0x620u, 8u },
                                                          { GB_RS, 0x3E0u, 16u }, { GB_ABS, 0x01934768u, 8u }, { GB_ABS, 0x025EFE50u, 1u }, { GB_ABS, 0x01A55838u, 3u } };   /* = sa2v_nce.c D1G */
#define AR_GW 104u
#define AR_GSTRICT0 20u      /* rs+258h .. rs+2F4h: the light block */
#define AR_GSTRICTN 39u
#define AR_SW_N ((unsigned)(sizeof(sa2v_d1_slots) / 4u))
#define AR_MAXD 48u          /* Wave 21: 24 -> 48 to cover high-strip Kart models (4244 big fallbacks in R280) + mech bones */
#define AR_SETS 128u
#define AR_WAYS 8u
#define AR_MAXP 768u         /* Wave 48: 128x8 sets (1024 slots, bounded by 12 MB AR_MAX_BYTES) eliminates 448-cap eviction thrash on Big Foot/Hot Shot/Shadow2/CG */
#define AR_MAX_BYTES (6u * 1024u * 1024u)  /* C-heap cap: 6 MB keeps generous headroom on Vita's 32 MB Newlib heap alongside audio/VFS */
typedef struct { uint32_t model, texl, flags, acc[4], b6dc, w360, w2e0, f004, ffd4, wc[3], rs, dev, ph, th, fmt0, fmt1, fmt2, nst, xflags, cull; } ar_key;
typedef struct ar_prog_s {
    uint32_t valid, stamp, last_pass, prob, conflicts, dyn, nd, served, learned, dd;   /* dd: front-end draw-counter delta of the walk */
    uint16_t b_cap;
    uint32_t b_bytes, slab_cap;
    void *slab;
    ar_key k;
    uint64_t lvh, lvh2;  /* 128-bit hash of P_pre->vb[40..58] + vb[70..81] (Wave 13: eliminates sa2v_d3d9_nce_vsrows_eq!) */
    uint32_t cm_ref[32]; /* bit w = 1 iff cm[w] == 0 && P_pre[w] == s_arref[w] (rv1214v: 128 B eq_ok) */
    uint16_t *eq_i; uint32_t *eq_v, eq_n;     /* cm[w] == 0 && P_pre[w] != s_arref[w] */
    uint16_t *post_i; uint32_t *post_v, post_n; /* deduplicated end-state driven slot words (v2 put_post_all) */
    uint8_t geq_i[AR_GW], gdrv_i[AR_GW]; uint32_t geq_v[AR_GW], gdrv_v[AR_GW], geq_n, gdrv_n;
    uint32_t geq_m[AR_GW];   /* Wave 21B: contiguous NEON mask for ARG[] runs (eliminates GCC gather/vmov stalls!) */
    sa2v_d1_slots *b;   /* [0] pre, [1..nd] at each draw, [nd+1] post, [nd+2] skip (nonzero = not stored), [nd+3] cm (nonzero = not compared) */
    uint32_t gpre[AR_GW], gpost[AR_GW], gdrv[AR_GW], gpm[AR_GW];
    uint32_t ecx, edx; u8 sw[2], swf[20];
    uint16_t *pi; uint32_t *pv, npc, np[AR_MAXD + 2u];   /* hot lists: the (slot word, value) pairs put before strip i ([np[i], np[i+1])) and at the end (i = nd) */
    int v2;                  /* v2 path: 0 not prepared since the last classes(), 1 ready, -1 not eligible (v2_why) */
    uint32_t v2why;
    uint64_t v2h[AR_MAXD][3];   /* per strip: content hashes of its cblk / rsb / ssb */
    uint8_t v2_hint[AR_MAXD][3]; /* O(1) last-known slot hint in s_v2c[k] */
    uint32_t vs_lver_ok;         /* Wave 8: sa2v_d3d9_nce_lver epoch at which vsf[40..58/70..81] matched P_pre */
    uint8_t v2_tg;               /* Wave 9: 0 = plain UV, 1 = normal env-map (1<=c140<2), 2 = pos env-map (c140<1) */
    uint8_t v2_clean_post;       /* Wave 15 R_AR_BATCH: 1 iff no state writes after last strip & v2_tg == 0 */
    uint8_t v2_acc_mode;         /* Wave 65B/66A: 1 = dynamic [0x25EFFD0..DC] decoupled into h.cam[9..15] for VS c66 */
    uint8_t v2_c66_n;            /* Wave 66A: number of unique base diffuse colors (1..7) */
    uint8_t v2_c66_last;         /* Wave 66A: 1-based unique slot of last strip writing VS c66 */
    uint8_t v2_c66_slot[AR_MAXD];/* Wave 66A: per-strip 1-based unique slot into v2_c66_base (0 = none) */
    float   v2_c66_base[7][4];   /* Wave 65B/66A: unique plist base {R,G,B,A} before OFFSET/CONSTANT_MATERIAL acc */
    float v2_tg_m[3][4];         /* Wave 9: base c160..162 texgen rows composed with m12 into h.cam[6..8] */
    uint32_t v2_decl_addr[AR_MAXD]; /* Wave 9: cached guest decl addr matching p->b[1+i].decl */
    uint8_t  v2_texm[AR_MAXD];      /* Wave 10: precomputed per-strip texture mask */
    uint32_t v2_tex[AR_MAXD][D1_ST];/* Wave 10: precomputed per-strip texture ids */
    uint32_t v2_blk_gen;            /* Wave 14: cached (vb, ib) per strip keyed on res_gen */
    uint32_t v2_gpu[AR_MAXD], v2_vb[AR_MAXD], v2_ib[AR_MAXD];
    /* Wave 17/23: 4-entry consecutive-call chain cache (works across bones AND 0x42E6C0 f29 props, incl. self-chain!) */
    struct { uint32_t model, tl, flags, b6dc, xfl, nst, gen; struct ar_prog_s *next; } ch[4];
} ar_prog;
int sa2v_ar_in_skel;
static ar_prog *s_ar_last_prog;
static uint32_t s_ar_last_pass, s_ar_last_lver, s_ar_last_cull, s_ar_last_w, s_ar_last_rs, s_ar_last_wc[3], s_ar_last_acc[4], s_ar_last_w360, s_ar_last_w2e0, s_ar_last_xfl, s_ar_chain_gen = 1u;
static int s_ar_last_v2;
extern void sa2v_arb_chain_invalidate(void) __attribute__((weak));
void sa2v_ar_chain_invalidate(void) { s_ar_last_prog = NULL; if (&sa2v_arb_chain_invalidate) sa2v_arb_chain_invalidate(); }
extern int sa2v_d3d9_ar_chain_clean(void) __attribute__((weak));
static ar_prog *s_set[AR_SETS];
static uint8_t s_set_last[AR_SETS];   /* Wave 12: MRU way hint per set for O(1) hit in find_way */
static uint16_t s_set_ev[AR_SETS];   /* Wave 19: rolling 120-frame eviction rate guard per set (resets on level change) */
static uint32_t s_set_ev_f[AR_SETS];
typedef struct { uint32_t model, last_pass; uint64_t kh; uint8_t hits, pad[3]; } ar_admit_t;
static ar_admit_t s_admit[1024];     /* Wave 19/50: 1024-slot 2-hit admission filter blocks 1-frame flash/searchlight/Chao transients from flooding 12 MB cap & evicting hot programs */
static uint16_t s_ar_lv;
static uint32_t s_nprog, s_stamp;
static size_t s_ar_bytes;
static sa2v_d1_slots s_garb, s_strict, s_arref; static int s_init, s_arref_ok, s_ardb_valid;
static uint32_t s_arref_gen = 1u;
static uint32_t s_ardb[32], s_ardb_nz, s_ardb_gen_seen;
extern uint32_t sa2v_ar_db_gen __attribute__((weak));
static uint32_t s_ga[AR_GW], s_ga_rs, s_ga_dev;
void sa2v_ar_db_reset(void) { s_ardb_valid = 0; }

static struct {
    uint32_t calls, gate[12], rec, learn, confirm, conflict, dyn, miss_eq, miss_new, evict, pool, rec_fail[6], served, sdraws, lost, vok, vbad, vbad_why[8], mut, census, v2ver;
    uint64_t t_stock, n_stock, t_serve, n_serve, t_plain, n_plain;
} st;
static uint32_t s_vfirst[4]; static char s_vmsg[3][200]; static unsigned s_nvmsg;

/* ---- the walk in flight (record / verify) ---- */
static struct {
    int tok;               /* 2 record, 3 verify */
    ar_prog *p; int fresh;
    unsigned n, ncap; uint32_t draws0, f0c0, fmt_last, decl_last, pass;
    uint64_t lvh, lvh2;
    ncx_ctx *c;
    uint64_t t0;
    sa2v_d1_slots *tmp;    /* [0] pre, [1..n] draws, [n+1] post */
    uint32_t gpre[AR_GW];
    uint32_t vbad;         /* verify: categories seen */
} W;
static sa2v_d1_slots *s_tmp; static sa2v_gfx_state *s_vst; static u8 *s_vreg;

#if !defined(__arm__) && !defined(__vita__)
#include <time.h>
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static int s_mut = -1, s_cen = -1;
__attribute__((constructor)) static void ar_env(void) {
    const char *e;
    if ((e = getenv("SA2V_ANIM_REPLAY"))) sa2v_anim_replay = atoi(e);
    if ((e = getenv("SA2V_AR_PROB"))) sa2v_ar_prob = atoi(e);
    if ((e = getenv("SA2V_AR_V2"))) sa2v_ar_v2 = atoi(e);
}
#else
uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
static uint64_t now_ns(void) { return sa2v_plat_mono_us ? sa2v_plat_mono_us() * 1000ull : 0ull; }
static const int s_mut = 0, s_cen __attribute__((unused)) = 0;
#endif

static void ar_static(void) {
    memset(&s_garb, 0, sizeof s_garb); memset(&s_strict, 0, sizeof s_strict);
    s_garb.pad = 0xFFFFFFFFu; memset(&s_garb.vb[155u - D1_VB][1], 0xFF, 12); memset(&s_garb.pf[0][1], 0xFF, 12);   /* (stack bytes the game uploads: sa2v_nce.c d1m_static) */
    for (unsigned t = 0; t < D1_ST; t++) s_garb.ss[t][0] = 0xFFFFFFFFu;
    memset(s_strict.vb[40u - D1_VB], 0xFF, 19u * 16u); memset(s_strict.vb[70u - D1_VB], 0xFF, 12u * 16u);
    s_init = 1;
}
static int ga_fill(uint32_t rs, uint32_t dev) {
    if (rs == s_ga_rs && dev == s_ga_dev && s_ga_rs) return 1;
    if (!in_guest(rs) || !in_guest(dev)) return 0;
    unsigned n = 0;
    for (unsigned i = 0; i < sizeof ARG / sizeof ARG[0]; i++) { const uint32_t b = (ARG[i].base == GB_RS ? rs : ARG[i].base == GB_DEV ? dev : 0u) + ARG[i].off; for (unsigned k = 0; k < ARG[i].nw; k++) s_ga[n++] = b + 4u * k; }
    s_ga_rs = rs; s_ga_dev = dev;
    return 1;
}
static inline uint32_t hmix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }
/* the polygon list without the strip payload (sa2v_nce.c plist_mat_hash); 0 = does not parse or has cache chunks (types 4 / 5).
 * Pass-cached per (plist, pass) in a 256-entry direct-mapped table (rv1214v: avoids re-walking every bone plist every frame). */
static struct { uint32_t plist, pass, h; uint8_t no_tid, pad[3]; } s_phc[256];
static uint32_t plist_mat_hash(const u8 *g, uint32_t plist, uint32_t pass, int bypass_cache, int *no_tid_out) {
    const unsigned sl = ((plist >> 2) * 2654435761u) >> 24;
    if (!bypass_cache && s_phc[sl].plist == plist && s_phc[sl].pass == pass && plist) {
        if (no_tid_out) *no_tid_out = s_phc[sl].no_tid;
        return s_phc[sl].h;
    }
    uint32_t h = 0x811C9DC5u, p = plist, out = 0;
    int has_tid = 0;
    for (unsigned n = 0; n < 256; n++) {
        if (!in_guest(p)) { out = 0; break; }
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) { out = hmix(h, 0xFFu) | 1u; break; }
        if (t < 8u) { if (t == 4u || t == 5u) { out = 0; break; } h = hmix(h, hdr); p += 2u; }
        else if (t < 0x10u) { has_tid = 1; h = hmix(h, rd32(g + p)); p += 4u; }
        else { const int16_t sz = (int16_t)rd16(g + p + 2u); if (sz < 0) { out = 0; break; } h = hmix(h, rd32(g + p));
               if (t < 0x40u) { for (uint32_t q = 0; q < 2u * (uint32_t)sz; q += 2u) h = hmix(h, rd16(g + p + 4u + q)); } else h = hmix(h, rd16(g + p + 4u));
               p += 4u + 2u * (uint32_t)sz; }
    }
    if (!bypass_cache) {
        s_phc[sl].plist = plist; s_phc[sl].pass = pass; s_phc[sl].h = out; s_phc[sl].no_tid = (uint8_t)(out != 0u && !has_tid);
    }
    if (no_tid_out) *no_tid_out = (out != 0u && !has_tid);
    return out;
}
#define D1O(f)    ((unsigned)(__builtin_offsetof(sa2v_d1_slots, f) / 4u))
#define AR_W_C66  (D1O(vb) + 4u * (66u - D1_VB))   /* 4 FE slot words: VS c66 */
#define AR_GW_C66 64u                               /* 4 guest words: rs+0x308..0x314 */

/* Wave 65B/66A: extract deduplicated per-strip base diffuse {R,G,B,A} from plist material chunks (0x11..0x3F odd).
 * Supports both CONSTANT_MATERIAL (0x10: 1 slot for any nd<=AR_MAXD) and OFFSET_MATERIAL (0x20: <=7 unique base colors for any nd<=AR_MAXD). */
static int ar_acc_decouple_ok(const u8 *g, uint32_t model, uint32_t flags, unsigned nd,
                              uint8_t slot_out[AR_MAXD], float base_out[7][4], uint8_t *nbase_out, uint8_t *last_out) {
    if ((sa2v_anim_replay != 1 && sa2v_anim_replay != 2) || (flags & 0x30u) == 0u || !nd || nd > AR_MAXD) return 0;
    const uint32_t plist = rd32(g + model + 4u);
    if (!in_guest(plist)) return 0;
    const int is_const = (flags & 0x10u) != 0u;
    float cur[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float uniq[7][4]; unsigned nu = 0u;
    if (is_const) { memset(uniq[0], 0, 16u); nu = 1u; }
    int has_mat = 0;
    unsigned si = 0u, p = plist;
    for (unsigned n = 0; n < 512u; n++) {
        if (!in_guest(p)) return 0;
        const uint32_t hdr = rd16(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) {
            if (si != nd) return 0;
            if (base_out) memcpy(base_out, uniq, nu * 16u);
            if (nbase_out) *nbase_out = (uint8_t)nu;
            if (last_out) *last_out = slot_out ? slot_out[nd - 1u] : (uint8_t)(is_const ? 1u : nu);
            return 1;
        }
        if (t < 8u) { if (t == 4u || t == 5u) return 0; p += 2u; }
        else if (t < 0x10u) { p += 4u; }
        else {
            const int16_t sz = (int16_t)rd16(g + p + 2u);
            if (sz < 0) return 0;
            if (t >= 0x11u && t <= 0x3Fu && (t & 1u) && sz >= 2) {
                /* Ninja chunk NJD_CM_D bytes at p+4: B, G, R, A */
                cur[0] = (float)g[p + 6u] / 255.0f;
                cur[1] = (float)g[p + 5u] / 255.0f;
                cur[2] = (float)g[p + 4u] / 255.0f;
                cur[3] = (float)g[p + 7u] / 255.0f;
                has_mat = 1;
            } else if (t >= 0x40u) {
                if ((!has_mat && !is_const) || si >= nd) return 0;
                uint8_t sl = 1u;
                if (!is_const) {
                    unsigned u = 0u;
                    for (; u < nu; u++) if (memcmp(uniq[u], cur, 16u) == 0) break;
                    if (u == nu) {
                        if (nu >= 7u) return 0;
                        memcpy(uniq[nu], cur, 16u);
                        nu++;
                    }
                    sl = (uint8_t)(u + 1u);
                }
                if (slot_out) slot_out[si] = sl;
                si++;
            }
            p += 4u + 2u * (uint32_t)sz;
        }
    }
    return 0;
}
static inline void ar_clamp_acc_guest(u8 *g) {
    float acc[4]; memcpy(acc, g + 0x025EFFD0u, 16u);
    for (unsigned c = 0; c < 4u; c++) { if (acc[c] > 1.0f) acc[c] = 1.0f; else if (acc[c] < 0.0f) acc[c] = 0.0f; }
    memcpy(g + 0x025EFFD0u, acc, 16u);
}
static inline void ar_apply_acc(float out_rgba[4], const float base_rgba[4], const float acc_argb[4], uint32_t flags) {
    static const uint8_t amap[4] = { 1u, 2u, 3u, 0u };
    const int is_const = (flags & 0x10u) != 0u;
    for (unsigned c = 0; c < 4u; c++) {
        float v = is_const ? acc_argb[amap[c]] : (base_rgba[c] + acc_argb[amap[c]]);
        if (v > 1.0f) v = 1.0f; else if (v < 0.0f) v = 0.0f;
        const uint8_t b = (uint8_t)(int32_t)((double)v * 255.0);
        out_rgba[c] = (float)((double)b / 255.0);
    }
}
static void ar_hrows2(const float (*a)[4], const float (*b)[4], uint64_t *h1_out, uint64_t *h2_out) {
    uint64_t h1 = 1469598103934665603ull, h2 = 0x9E3779B97F4A7C15ull;
    const uint32_t *wa = (const uint32_t *)(const void *)a, *wb = (const uint32_t *)(const void *)b;
    for (unsigned i = 0; i < 19u * 4u; i++) {
        const uint32_t x = wa[i];
        h1 = (h1 ^ x) * 1099511628211ull;
        h2 = (h2 + x) * 0xBF58476D1CE4E5B9ull;
    }
    for (unsigned i = 0; i < 12u * 4u; i++) {
        const uint32_t x = wb[i];
        h1 = (h1 ^ x) * 1099511628211ull;
        h2 = (h2 + x) * 0xBF58476D1CE4E5B9ull;
    }
    *h1_out = h1 ^ (h1 >> 29);
    *h2_out = h2 ^ (h2 >> 31);
}
static uint32_t s_ar_lvv; static int s_ar_lvok; static uint64_t s_ar_lvh, s_ar_lvh2;
static void ar_fe_rows_hash(const sa2v_gfx_state *fe, uint64_t *h1_out, uint64_t *h2_out) {
    const uint32_t v = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u;
    if (s_ar_lvok && v == s_ar_lvv && &sa2v_d3d9_nce_lver) { *h1_out = s_ar_lvh; *h2_out = s_ar_lvh2; return; }
    ar_hrows2(&fe->vsf[40], &fe->vsf[70], &s_ar_lvh, &s_ar_lvh2);
    s_ar_lvv = v; s_ar_lvok = 1;
    *h1_out = s_ar_lvh; *h2_out = s_ar_lvh2;
}
/* the texlist: every NJS_TEXNAME (12 bytes) and the first 30h bytes of the texture-memory record it names (a costume / texture swap changes one of them).
 * Memoised per (texlist, display pass) in a 32-entry direct-mapped cache (rv1214w: avoids thrashing when 2+ texlists alternate). 0 = not hashable */
static struct { uint32_t tl, pass, h; } m_tlc[32];
void sa2v_animreplay_texl_forget(void) { memset(m_tlc, 0, sizeof m_tlc); s_ar_last_prog = NULL; s_ar_chain_gen++; }   /* sa2v_somersault.c: entries of a list change inside a pass */
static uint32_t texl_hash(const u8 *g, uint32_t tl, uint32_t pass) {
    const unsigned sl = ((tl >> 2) * 2654435761u) >> 27;
    if (m_tlc[sl].tl == tl && m_tlc[sl].pass == pass && tl) return m_tlc[sl].h;
    uint32_t h = 0x7E57u;
    if (!in_guest(tl)) return 0;
    const uint32_t arr = rd32(g + tl), n = rd32(g + tl + 4u);
    if (n > 512u || (n && !in_guest(arr))) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const u8 *e = g + arr + 12u * i; h = hmix(hmix(hmix(h, rd32(e)), rd32(e + 4)), rd32(e + 8));
        const uint32_t ta = rd32(e + 8);
        if (in_guest(ta)) for (uint32_t q = 0; q < 0x30u; q += 4u) h = hmix(h, rd32(g + ta + q));
    }
    m_tlc[sl].tl = tl; m_tlc[sl].pass = pass; m_tlc[sl].h = h | 1u;
    return m_tlc[sl].h;
}
static sa2v_d1_slots *P_pre(ar_prog *p) { return &p->b[0]; }
static sa2v_d1_slots *P_skip(ar_prog *p) { return &p->b[p->nd + 2u]; }
static sa2v_d1_slots *P_cm(ar_prog *p) { return &p->b[p->nd + 3u]; }
static inline int ar_have_dbupd(void) { return &sa2v_ar_acc_on && &sa2v_d3d9_ar_dbupd; }
#define SW32(x) ((uint32_t *)(void *)(x))
#define CSW32(x) ((const uint32_t *)(const void *)(x))

static inline uint32_t ar_set_index(const ar_key *k, uint64_t lvh, uint64_t lvh2, const u8 *gstrict_p) {
    (void)lvh2; (void)gstrict_p;   /* Wave 36/51: spread distinct light states across 4 adjacent sets (32 ways) so 8 racing Chao never thrash 1 set, while capping light blast radius to 4/128 sets! */
    uint32_t h = hmix(k->model, k->th);
    h = hmix(h, k->flags ^ k->xflags ^ k->wc[0] ^ k->wc[1] ^ k->wc[2]);
    h = hmix(h, k->acc[0] ^ k->acc[1] ^ k->acc[2] ^ k->acc[3]);
    h = hmix(h, k->b6dc ^ k->w2e0 ^ k->w360 ^ (k->nst << 16));
    const uint32_t base = (h * 2654435761u) >> 25;
    return (base ^ ((uint32_t)(lvh ^ (lvh >> 32)) & 3u)) & (AR_SETS - 1u);
}
static inline uint64_t ar_miss_hash(const ar_key *k, uint64_t lvh, uint64_t lvh2, const u8 *gstrict_p) {
    uint64_t h = lvh ^ (lvh2 * UINT64_C(0x9E3779B97F4A7C15));
    const uint32_t *kp = (const uint32_t *)(const void *)k;
    for (unsigned i = 0; i < sizeof(*k) / 4u; i++) { h ^= (uint64_t)kp[i] + UINT64_C(0x9E3779B97F4A7C15) + (h << 6) + (h >> 2); }
    for (unsigned i = 0; i < AR_GSTRICTN; i++) { h ^= (uint64_t)rd32(gstrict_p + 4u * i) + UINT64_C(0x517CC1B727220A95) + (h << 6) + (h >> 2); }
    return h | 1ull;
}

/* Wave 19: NEON sequential classes() + single reusable slab (0 malloc/free churn, no redundant ar_hrows2, drops dead P_cm when dbupd linked) */
static void classes(ar_prog *p, uint64_t lvh_in, uint64_t lvh2_in, int have_lvh) {
    const uint32_t *pre = CSW32(P_pre(p)), *gb = CSW32(&s_garb), *sb = CSW32(&s_strict);
    if (!s_arref_ok) { s_arref = *P_pre(p); s_arref_ok = 1; s_ardb_valid = 0; s_arref_gen++; }
    const uint32_t *ref = CSW32(&s_arref);
    const int have_db = ar_have_dbupd();
    uint32_t *sk = SW32(P_skip(p)), *cm = have_db ? NULL : SW32(P_cm(p));
    memset(p->cm_ref, 0, sizeof p->cm_ref);
    uint32_t diff_acc[1024] __attribute__((aligned(16)));
    {
        const uint32_t *b0 = CSW32(&p->b[1u]);
#if defined(__ARM_NEON)
        unsigned w = 0;
        for (; w + 4u <= AR_SW_N; w += 4u)
            vst1q_u32(diff_acc + w, veorq_u32(vld1q_u32(b0 + w), vld1q_u32(pre + w)));
        for (; w < AR_SW_N; w++) diff_acc[w] = b0[w] ^ pre[w];
        for (unsigned i = 1u; i <= p->nd; i++) {
            const uint32_t *bi = CSW32(&p->b[1u + i]);
            w = 0;
            for (; w + 4u <= AR_SW_N; w += 4u)
                vst1q_u32(diff_acc + w, vorrq_u32(vld1q_u32(diff_acc + w), veorq_u32(vld1q_u32(bi + w), vld1q_u32(pre + w))));
            for (; w < AR_SW_N; w++) diff_acc[w] |= bi[w] ^ pre[w];
        }
#else
        for (unsigned w = 0; w < AR_SW_N; w++) diff_acc[w] = b0[w] ^ pre[w];
        for (unsigned i = 1u; i <= p->nd; i++) {
            const uint32_t *bi = CSW32(&p->b[1u + i]);
            for (unsigned w = 0; w < AR_SW_N; w++) diff_acc[w] |= bi[w] ^ pre[w];
        }
#endif
    }
    if (p->v2_acc_mode) {
        for (unsigned q = 0; q < 4u; q++) {
            sk[AR_W_C66 + q] = 0x5A5A5A5Au;
            p->gpm[AR_GW_C66 + q] = 1u;
        }
    }
    uint16_t eq_ti[AR_SW_N], post_ti[AR_SW_N];
    unsigned eqc = 0, postc = 0;
    for (unsigned w = 0; w < AR_SW_N; w++) {
        const int pm = sk[w] == 0x5A5A5A5Au;
        if (pm) { if (cm) cm[w] = 0xFFFFFFFFu; continue; }
        const int drv = diff_acc[w] != 0u;
        sk[w] = drv ? 0u : 0xFFFFFFFFu;
        const uint32_t cmv = gb[w] ? 0xFFFFFFFFu : sb[w] ? 0u : drv ? 0xFFFFFFFFu : 0u;
        if (cm) cm[w] = cmv;
        if (cmv == 0u) {
            if (pre[w] == ref[w]) p->cm_ref[w >> 5] |= 1u << (w & 31u);
            else eq_ti[eqc++] = (uint16_t)w;
        }
        if (drv) post_ti[postc++] = (uint16_t)w;
    }
    if (have_lvh) { p->lvh = lvh_in; p->lvh2 = lvh2_in; }
    else ar_hrows2(&P_pre(p)->vb[40u - D1_VB], &P_pre(p)->vb[70u - D1_VB], &p->lvh, &p->lvh2);
    p->geq_n = 0; p->gdrv_n = 0;
    for (unsigned w = 0; w < AR_GW; w++) {
        p->gdrv[w] = !p->gpm[w] && p->gpost[w] != p->gpre[w];
        if (p->gdrv[w]) { p->gdrv_i[p->gdrv_n] = (uint8_t)w; p->gdrv_v[p->gdrv_n] = p->gpost[w]; p->gdrv_n++; p->geq_m[w] = 0u; }
        else if (!p->gpm[w]) { p->geq_i[p->geq_n] = (uint8_t)w; p->geq_v[p->geq_n] = p->gpre[w]; p->geq_n++; p->geq_m[w] = 0xFFFFFFFFu; }
        else p->geq_m[w] = 0u;
    }
    /* Single-pass hot-list build into stack buffer when small (<= 2048 entries), avoiding double pass */
    uint16_t pi_s[2048]; uint32_t pv_s[2048];
    unsigned cnt = 0;
    const int fast_hot = ((p->nd + 1u) * postc <= 2048u);
    if (fast_hot) {
        for (unsigned i = 0; i <= p->nd; i++) {
            p->np[i] = cnt;
            const uint32_t *cur = CSW32(&p->b[1u + i]), *prv = i ? CSW32(&p->b[i]) : pre;
            for (unsigned di = 0; di < postc; di++) {
                const uint32_t w = post_ti[di];
                if (cur[w] != prv[w]) { pi_s[cnt] = (uint16_t)w; pv_s[cnt] = cur[w]; cnt++; }
            }
        }
        p->np[p->nd + 1u] = cnt;
    } else {
        for (unsigned i = 0; i <= p->nd; i++) {
            const uint32_t *cur = CSW32(&p->b[1u + i]), *prv = i ? CSW32(&p->b[i]) : pre;
            for (unsigned di = 0; di < postc; di++) {
                const uint32_t w = post_ti[di];
                if (cur[w] != prv[w]) cnt++;
            }
        }
    }
    const uint32_t n4 = eqc + postc + cnt + 1u;
    const uint32_t n2 = eqc + postc + cnt + 1u;
    const uint32_t need = n4 * 4u + ((n2 * 2u + 3u) & ~3u);
    if (need > p->slab_cap) {
        const uint32_t ncap = (need + 511u) & ~511u;
        void *ns = realloc(p->slab, ncap);
        if (!ns) { p->valid = 0; return; }
        s_ar_bytes += (size_t)ncap - (size_t)p->slab_cap;
        p->slab = ns; p->slab_cap = ncap;
    }
    uint32_t *s4 = (uint32_t *)p->slab;
    p->eq_v = eqc ? s4 : NULL; s4 += eqc;
    p->post_v = postc ? s4 : NULL; s4 += postc;
    p->pv = s4; s4 += (cnt + 1u);
    uint16_t *s2 = (uint16_t *)s4;
    p->eq_i = eqc ? s2 : NULL; s2 += eqc;
    p->post_i = postc ? s2 : NULL; s2 += postc;
    p->pi = s2;
    p->eq_n = eqc; p->post_n = postc; p->npc = cnt;
    const uint32_t *postw = CSW32(&p->b[p->nd + 1u]);
    for (unsigned j = 0; j < eqc; j++) { const uint16_t w = eq_ti[j]; p->eq_i[j] = w; p->eq_v[j] = pre[w]; }
    for (unsigned j = 0; j < postc; j++) { const uint16_t w = post_ti[j]; p->post_i[j] = w; p->post_v[j] = postw[w]; }
    if (fast_hot) {
        if (cnt) { memcpy(p->pi, pi_s, cnt * 2u); memcpy(p->pv, pv_s, cnt * 4u); }
    } else {
        unsigned k = 0;
        for (unsigned i = 0; i <= p->nd; i++) {
            p->np[i] = k;
            const uint32_t *cur = CSW32(&p->b[1u + i]), *prv = i ? CSW32(&p->b[i]) : pre;
            for (unsigned di = 0; di < postc; di++) {
                const uint32_t w = post_ti[di];
                if (cur[w] != prv[w]) { p->pi[k] = (uint16_t)w; p->pv[k] = cur[w]; k++; }
            }
        }
        p->np[p->nd + 1u] = k;
    }
    p->v2 = 0; p->vs_lver_ok = 0; memset(p->v2_decl_addr, 0, sizeof p->v2_decl_addr);
    s_ar_last_prog = NULL; s_ar_chain_gen++;
}
static inline int ar_better_victim(const ar_prog *q, const ar_prog *old) {
    if (!old) return 1;
    if (!q->valid && old->valid) return 1;
    if (q->valid && !old->valid) return 0;
    const int qs = q->served != 0u, os = old->served != 0u;
    if (!qs && os) return 1;
    if (qs && !os) return 0;
    if (q->last_pass != old->last_pass) return q->last_pass < old->last_pass;
    return q->stamp < old->stamp;
}
static int prog_reclaim_one(ar_prog *skip) {
    ar_prog *old = NULL;
    for (unsigned si = 0; si < AR_SETS; si++) {
        ar_prog *set = s_set[si];
        if (!set) continue;
        for (unsigned w = 0; w < AR_WAYS; w++) {
            ar_prog *q = &set[w];
            if (q != skip && q->b && ar_better_victim(q, old)) old = q;
        }
    }
    if (!old) return 0;
    s_ar_bytes = (s_ar_bytes >= (size_t)old->b_bytes + (size_t)old->slab_cap) ? (s_ar_bytes - (size_t)old->b_bytes - (size_t)old->slab_cap) : 0u;
    old->valid = 0; free(old->b); old->b = NULL; old->b_cap = 0; old->b_bytes = 0;
    if (old->slab) { free(old->slab); old->slab = NULL; old->slab_cap = 0; }
    old->pi = NULL; old->pv = NULL; old->eq_i = NULL; old->eq_v = NULL; old->post_i = NULL; old->post_v = NULL;
    s_nprog--;
    s_ar_last_prog = NULL; s_ar_chain_gen++;
    return 1;
}
static void ar_level_reset(void) {
    for (unsigned si = 0; si < AR_SETS; si++) {
        ar_prog *set = s_set[si];
        if (!set) continue;
        for (unsigned w = 0; w < AR_WAYS; w++) {
            ar_prog *q = &set[w];
            if (q->b) { free(q->b); q->b = NULL; }
            if (q->slab) { free(q->slab); q->slab = NULL; }
        }
        memset(set, 0, AR_WAYS * sizeof(ar_prog));
    }
    s_nprog = 0;
    s_ar_bytes = 0;
    memset(s_set_last, 0, sizeof s_set_last);
    memset(s_set_ev, 0, sizeof s_set_ev);
    memset(s_set_ev_f, 0, sizeof s_set_ev_f);
    memset(s_admit, 0, sizeof s_admit);
    s_ardb_valid = 0;
    s_arref_ok = 0; s_arref_gen++;   /* Wave 21B/29C: recapture s_arref per level so eq_n drops from 150-300 back to ~0-10! */
    s_ar_last_prog = NULL; s_ar_chain_gen++;
}
void sa2v_ar_release_level(void) {
    if (!s_init) return;
    ar_level_reset();
    s_ar_lv = 0xFFFFu;
}
static ar_prog *prog_alloc(ar_prog *p, unsigned nd) {
    const unsigned extra = ar_have_dbupd() ? 3u : 4u;
    if (p->b && (nd > p->b_cap || p->b_cap > nd + 6u)) {
        s_ar_bytes = (s_ar_bytes >= (size_t)p->b_bytes) ? (s_ar_bytes - (size_t)p->b_bytes) : 0u;
        free(p->b); p->b = NULL; p->b_cap = 0; p->b_bytes = 0; s_nprog--;
    }
    if (!p->b) {
        const size_t need = (size_t)(nd + extra) * sizeof(sa2v_d1_slots);
        while (s_nprog >= AR_MAXP || s_ar_bytes + need > AR_MAX_BYTES) {
            if (!prog_reclaim_one(p)) break;
        }
        if (s_nprog >= AR_MAXP || s_ar_bytes + need > AR_MAX_BYTES) return NULL;
        p->b = (sa2v_d1_slots *)malloc(need);
        for (unsigned tries = 0; !p->b && tries < 8u; tries++) {
            if (!prog_reclaim_one(p)) break;
            p->b = (sa2v_d1_slots *)malloc(need);
        }
        if (!p->b) return NULL;
        p->b_cap = (uint16_t)nd;
        p->b_bytes = (uint32_t)need;
        s_ar_bytes += need;
        s_nprog++;
    }
    p->nd = nd;
    return p;
}
/* registers the walk leaves: ECX, EDX, the x87 status word and flag bytes, except the x87 condition bits (SW 0x4700, flag
 * bytes c0 1 / c1 3 / c2 5 / c3 7). Those follow the last rounding of the walk's data (C1) and, as for the D1 memo's skip
 * (sa2v_nce.c "Not reproduced: ... the x87 condition bits"), are left as the recorded walk had them. */
static int reg_eq(const u8 *a, const u8 *b) {
    if (rd32(a) != rd32(b) || rd32(a + 4) != rd32(b + 4)) return 0;
    if (((a[8] ^ b[8]) | ((a[9] ^ b[9]) & (u8)~0x47u)) != 0) return 0;
    for (unsigned q = 0; q < 20u; q++) if (q != 1u && q != 3u && q != 5u && q != 7u && a[10u + q] != b[10u + q]) return 0;
    return 1;
}
static void reg_pack(u8 *o, const ar_prog *p) { wr32(o, p->ecx); wr32(o + 4, p->edx); memcpy(o + 8, p->sw, 2); memcpy(o + 10, p->swf, 20); }
static void prog_fresh(ar_prog *p, const ar_key *k, const u8 *g, const sa2v_d1_slots *tmp, const uint32_t *gpre, const uint32_t *gpost, const u8 *s, uint64_t lvh, uint64_t lvh2, uint32_t pass) {
    p->k = *k; p->valid = 1; p->last_pass = pass; p->prob = 0; p->served = 0; p->learned = 0; p->dyn = 0; p->vs_lver_ok = 0;
    p->v2_acc_mode = 0; p->v2_c66_n = 0; p->v2_c66_last = 0;
    memset(p->v2_c66_slot, 0, sizeof p->v2_c66_slot);
    if (ar_acc_decouple_ok(g, k->model, k->flags, p->nd, p->v2_c66_slot, p->v2_c66_base, &p->v2_c66_n, &p->v2_c66_last)) {
        p->v2_acc_mode = 1u;
    }
    memcpy(p->b, tmp, (p->nd + 2u) * sizeof(sa2v_d1_slots));
    memset(P_skip(p), 0, sizeof(sa2v_d1_slots));
    memcpy(p->gpre, gpre, sizeof p->gpre); memcpy(p->gpost, gpost, sizeof p->gpost); memset(p->gpm, 0, sizeof p->gpm);
    p->ecx = rd32(s + 0); p->edx = rd32(s + 4); memcpy(p->sw, s + 8, 2); memcpy(p->swf, s + 10, 20);
    classes(p, lvh, lvh2, 1);
}
/* Wave 34B: 64-word L1-tiled prog_merge (768 B stack vs 12 KB, ignores s_garb/0x5A5A5A5A, early-exit rollback!) */
static inline int ar_eq_u32(const void *a_, const void *b_, unsigned nw);
static int prog_merge(ar_prog *p, const sa2v_d1_slots *tmp, const uint32_t *gpre, const uint32_t *gpost, const u8 *s, int *learnt) {
    const unsigned nd = p->nd;
    const uint32_t *gb = CSW32(&s_garb), *sb = CSW32(&s_strict), *rpre = CSW32(P_pre(p)), *npre = CSW32(&tmp[0]);
    uint32_t *sk = SW32(P_skip(p));
    *learnt = 0;
    { u8 pr[30]; reg_pack(pr, p); if (!reg_eq(s, pr)) return 0; }
    /* Check guest words FIRST (small 101-word array, fails fast if guest state conflicted) */
    uint8_t g_act[AR_GW]; unsigned g_nact = 0u;
    for (unsigned w = 0; w < AR_GW; w++) {
        if (p->gpm[w]) continue;
        if (gpost[w] == p->gpost[w]) {
            if (gpre[w] != p->gpre[w] && p->gpost[w] == p->gpre[w] && !(w - AR_GSTRICT0 < AR_GSTRICTN)) g_act[g_nact++] = (uint8_t)(w | 0x80u);
            continue;
        }
        if (w - AR_GSTRICT0 < AR_GSTRICTN || p->gpost[w] != p->gpre[w] || gpost[w] != gpre[w]) return 0;
        g_act[g_nact++] = (uint8_t)w;
    }
    /* L1-tiled 64-word (256 B) pass over AR_SW_N (1016 words): defer mutations so any conflict rolls back cleanly */
    uint16_t pend_w[AR_SW_N]; uint8_t pend_op[AR_SW_N]; unsigned npend = 0u;
    uint32_t diff_nr[64] __attribute__((aligned(16)));
    uint32_t ntouch[64]  __attribute__((aligned(16)));
    uint32_t rtouch[64]  __attribute__((aligned(16)));
    uint32_t ign[64]     __attribute__((aligned(16)));
#if defined(__ARM_NEON)
    const uint32x4_t v_skip = vdupq_n_u32(0x5A5A5A5Au);
    const uint32x4_t v_zero = vdupq_n_u32(0u);
#endif
    for (unsigned w0 = 0; w0 < AR_SW_N; w0 += 64u) {
        const unsigned wn = (w0 + 64u <= AR_SW_N) ? 64u : (AR_SW_N - w0);
        uint32_t any_nr = 0u, any_pre = 0u, any_act = 0u;
#if defined(__ARM_NEON)
        uint32x4_t v_anr = v_zero, v_apre = v_zero, v_nact = vdupq_n_u32(0xFFFFFFFFu);
        unsigned k = 0;
        for (; k + 4u <= wn; k += 4u) {
            const unsigned w = w0 + k;
            const uint32x4_t vgb = vld1q_u32(gb + w), vsk = vld1q_u32(sk + w);
            const uint32x4_t vig = vorrq_u32(vmvnq_u32(vceqq_u32(vgb, v_zero)), vceqq_u32(vsk, v_skip));
            vst1q_u32(ign + k, vig);
            v_nact = vandq_u32(v_nact, vig);
        }
        for (; k < wn; k++) {
            const uint32_t ig = (gb[w0 + k] || sk[w0 + k] == 0x5A5A5A5Au) ? 0xFFFFFFFFu : 0u;
            ign[k] = ig; if (!ig) any_act = 1u;
        }
        { uint32x2_t t = vand_u32(vget_low_u32(v_nact), vget_high_u32(v_nact)); if ((vget_lane_u32(t, 0) & vget_lane_u32(t, 1)) != 0xFFFFFFFFu) any_act = 1u; }
        if (!any_act) continue;
        const uint32_t *nb0 = CSW32(&tmp[1u]) + w0, *rb0 = CSW32(&p->b[1u]) + w0;
        const uint32_t *np0 = npre + w0, *rp0 = rpre + w0;
        k = 0;
        for (; k + 4u <= wn; k += 4u) {
            const uint32x4_t vig = vld1q_u32(ign + k);
            const uint32x4_t vn = vld1q_u32(nb0 + k), vr = vld1q_u32(rb0 + k);
            const uint32x4_t vnp = vld1q_u32(np0 + k), vrp = vld1q_u32(rp0 + k);
            const uint32x4_t d = vbicq_u32(veorq_u32(vn, vr), vig);
            vst1q_u32(diff_nr + k, d);
            vst1q_u32(ntouch + k, veorq_u32(vn, vnp));
            vst1q_u32(rtouch + k, veorq_u32(vr, vrp));
            v_anr = vorrq_u32(v_anr, d);
            v_apre = vorrq_u32(v_apre, vbicq_u32(veorq_u32(vnp, vrp), vig));
        }
        for (; k < wn; k++) {
            const uint32_t m = ~ign[k];
            const uint32_t d = (nb0[k] ^ rb0[k]) & m;
            diff_nr[k] = d; ntouch[k] = nb0[k] ^ np0[k]; rtouch[k] = rb0[k] ^ rp0[k];
            any_nr |= d; any_pre |= (np0[k] ^ rp0[k]) & m;
        }
        for (unsigned i = 1u; i <= nd; i++) {
            const uint32_t *nbi = CSW32(&tmp[1u + i]) + w0, *rbi = CSW32(&p->b[1u + i]) + w0;
            k = 0;
            for (; k + 4u <= wn; k += 4u) {
                const uint32x4_t vig = vld1q_u32(ign + k);
                const uint32x4_t vn = vld1q_u32(nbi + k), vr = vld1q_u32(rbi + k);
                const uint32x4_t d = vbicq_u32(veorq_u32(vn, vr), vig);
                vst1q_u32(diff_nr + k, vorrq_u32(vld1q_u32(diff_nr + k), d));
                vst1q_u32(ntouch + k, vorrq_u32(vld1q_u32(ntouch + k), veorq_u32(vn, vld1q_u32(np0 + k))));
                vst1q_u32(rtouch + k, vorrq_u32(vld1q_u32(rtouch + k), veorq_u32(vr, vld1q_u32(rp0 + k))));
                v_anr = vorrq_u32(v_anr, d);
            }
            for (; k < wn; k++) {
                const uint32_t d = (nbi[k] ^ rbi[k]) & ~ign[k];
                diff_nr[k] |= d; ntouch[k] |= nbi[k] ^ np0[k]; rtouch[k] |= rbi[k] ^ rp0[k];
                any_nr |= d;
            }
        }
        { uint32x2_t t = vorr_u32(vget_low_u32(v_anr), vget_high_u32(v_anr)); any_nr |= vget_lane_u32(t, 0) | vget_lane_u32(t, 1); }
        { uint32x2_t t = vorr_u32(vget_low_u32(v_apre), vget_high_u32(v_apre)); any_pre |= vget_lane_u32(t, 0) | vget_lane_u32(t, 1); }
#else
        for (unsigned k = 0; k < wn; k++) {
            const uint32_t ig = (gb[w0 + k] || sk[w0 + k] == 0x5A5A5A5Au) ? 0xFFFFFFFFu : 0u;
            ign[k] = ig; if (!ig) any_act = 1u;
        }
        if (!any_act) continue;
        const uint32_t *nb0 = CSW32(&tmp[1u]) + w0, *rb0 = CSW32(&p->b[1u]) + w0;
        const uint32_t *np0 = npre + w0, *rp0 = rpre + w0;
        for (unsigned k = 0; k < wn; k++) {
            const uint32_t m = ~ign[k];
            const uint32_t d = (nb0[k] ^ rb0[k]) & m;
            diff_nr[k] = d; ntouch[k] = nb0[k] ^ np0[k]; rtouch[k] = rb0[k] ^ rp0[k];
            any_nr |= d; any_pre |= (np0[k] ^ rp0[k]) & m;
        }
        for (unsigned i = 1u; i <= nd; i++) {
            const uint32_t *nbi = CSW32(&tmp[1u + i]) + w0, *rbi = CSW32(&p->b[1u + i]) + w0;
            for (unsigned k = 0; k < wn; k++) {
                const uint32_t d = (nbi[k] ^ rbi[k]) & ~ign[k];
                diff_nr[k] |= d; ntouch[k] |= nbi[k] ^ np0[k]; rtouch[k] |= rbi[k] ^ rp0[k];
                any_nr |= d;
            }
        }
#endif
        if (any_nr | any_pre) {
            for (unsigned k = 0; k < wn; k++) {
                if (ign[k]) continue;
                const unsigned w = w0 + k;
                if (!diff_nr[k]) {
                    if (!rtouch[k] && npre[w] != rpre[w] && !sb[w]) { pend_w[npend] = (uint16_t)w; pend_op[npend++] = 1u; }
                    continue;
                }
                if (rtouch[k] || ntouch[k] || sb[w]) return 0;
                pend_w[npend] = (uint16_t)w; pend_op[npend++] = 2u;
            }
        }
    }
    if (npend) {
        *learnt = 1;
        uint32_t *ppre = SW32(P_pre(p));
        for (unsigned j = 0; j < npend; j++) {
            const unsigned w = pend_w[j];
            if (pend_op[j] == 1u) ppre[w] = npre[w];
            else sk[w] = 0x5A5A5A5Au;
        }
    }
    if (g_nact) {
        *learnt = 1;
        for (unsigned j = 0; j < g_nact; j++) {
            const unsigned w = g_act[j] & 0x7Fu;
            if (g_act[j] & 0x80u) p->gpre[w] = gpre[w];
            else p->gpm[w] = 1;
        }
    }
    if (*learnt) classes(p, p->lvh, p->lvh2, 1);
    return 1;
}
static inline int ar_eq_u32(const void *a_, const void *b_, unsigned nw) {
    /* Wave 26: pure ARM 4-unrolled compare (kills 20-cycle Cortex-A9 NEON->ARM vget_lane_u32 stall twice per ANIMRP call) */
    typedef uint32_t __attribute__((may_alias, aligned(1))) ar_u32u;
    const ar_u32u *a = (const ar_u32u *)a_, *b = (const ar_u32u *)b_;
    unsigned i = 0;
    for (; i + 4u <= nw; i += 4u) {
        if (__builtin_expect(((a[i] ^ b[i]) | (a[i + 1u] ^ b[i + 1u]) | (a[i + 2u] ^ b[i + 2u]) | (a[i + 3u] ^ b[i + 3u])) != 0u, 0))
            return 0;
    }
    for (; i < nw; i++) if (a[i] != b[i]) return 0;
    return 1;
}
static ar_prog *find_way(uint32_t si, ar_prog *set, const ar_key *k, const u8 *g, uint64_t lvh, uint64_t lvh2, ar_prog **lru, int *model_seen) {
    ar_prog *e = NULL, *lru_alloc = NULL; *lru = &set[0]; *model_seen = 0;
    const u8 *gstrict_p = g + s_ga[AR_GSTRICT0];   /* contiguous rs+258h..rs+2F4h (39 dwords = 156 B) */
    const unsigned lw = s_set_last[si] & (AR_WAYS - 1u);
    {
        ar_prog *t = &set[lw];
        if (t->valid && t->k.model == k->model && t->lvh == lvh && t->lvh2 == lvh2 && t->k.nst == k->nst &&
            ar_eq_u32(&t->k, k, sizeof(*k) / 4u) && ar_eq_u32(gstrict_p, &t->gpre[AR_GSTRICT0], AR_GSTRICTN)) {
            *model_seen = 1;
            return t;
        }
    }
    for (unsigned w = 0; w < AR_WAYS; w++) {
        ar_prog *t = &set[w];
        if (t->b && ar_better_victim(t, lru_alloc)) lru_alloc = t;
        if (!t->valid) { if ((*lru)->valid) *lru = t; continue; }
        if ((*lru)->valid && ar_better_victim(t, *lru)) *lru = t;
        if (t->k.model == k->model) *model_seen = 1;
        if (t->k.model != k->model || t->lvh != lvh || t->lvh2 != lvh2 || t->k.nst != k->nst || !ar_eq_u32(&t->k, k, sizeof(*k) / 4u)) continue;
        if (!ar_eq_u32(gstrict_p, &t->gpre[AR_GSTRICT0], AR_GSTRICTN)) continue;
        s_set_last[si] = (uint8_t)w;
        e = t; break;
    }
    if (!e && s_nprog >= AR_MAXP && !(*lru)->b && lru_alloc) *lru = lru_alloc;
    return e;
}
/* Wave 21B/33: contiguous masked NEON check over ARG[] runs (zero vmov/gather stalls; skips AR_GSTRICT when find_way already verified it, and skips k.wc[101..103] always) */
#if defined(__ARM_NEON)
static inline uint32x4_t ar_geq_acc(uint32x4_t acc, const u8 *live_b, const uint32_t *exp, const uint32_t *msk, unsigned nw) {
    for (unsigned i = 0; i + 4u <= nw; i += 4u) {
        const uint32x4_t lv = vld1q_u32((const uint32_t *)(live_b + 4u * i));
        const uint32x4_t ev = vld1q_u32(exp + i);
        const uint32x4_t mv = vld1q_u32(msk + i);
        acc = vorrq_u32(acc, vandq_u32(veorq_u32(lv, ev), mv));
    }
    return acc;
}
static inline int ar_geq_check(const ar_prog *p, const u8 *g, int skip_strict) {
    /* Wave 33: fuse all 8 NEON runs into ONE uint32x4_t acc -> ONE vget_lane_u32 stall instead of 8x ~20-cycle stalls! */
    uint32x4_t acc = vdupq_n_u32(0u);
    acc = ar_geq_acc(acc, g + s_ga[0],  p->gpre + 0,  p->geq_m + 0,  4u);
    acc = ar_geq_acc(acc, g + s_ga[4],  p->gpre + 4,  p->geq_m + 4,  4u);
    acc = ar_geq_acc(acc, g + s_ga[8],  p->gpre + 8,  p->geq_m + 8,  4u);
    acc = ar_geq_acc(acc, g + s_ga[12], p->gpre + 12, p->geq_m + 12, 8u);
    uint32_t r = ((rd32(g + s_ga[100]) ^ p->gpre[100]) & p->geq_m[100]);
    if (skip_strict) {
        acc = ar_geq_acc(acc, g + s_ga[59], p->gpre + 59, p->geq_m + 59, 8u);
        r |= (rd32(g + s_ga[67]) ^ p->gpre[67]) & p->geq_m[67];
    } else {
        acc = ar_geq_acc(acc, g + s_ga[20], p->gpre + 20, p->geq_m + 20, 48u);
    }
    acc = ar_geq_acc(acc, g + s_ga[68], p->gpre + 68, p->geq_m + 68, 8u);
    acc = ar_geq_acc(acc, g + s_ga[76], p->gpre + 76, p->geq_m + 76, 16u);
    acc = ar_geq_acc(acc, g + s_ga[92], p->gpre + 92, p->geq_m + 92, 8u);
    const uint32x2_t a2 = vorr_u32(vget_low_u32(acc), vget_high_u32(acc));
    r |= vget_lane_u32(a2, 0) | vget_lane_u32(a2, 1);
    return r == 0u;
}
#else
static inline int ar_geq_run(const u8 *live_b, const uint32_t *exp, const uint32_t *msk, unsigned nw) {
    uint32_t r = 0u;
    for (unsigned i = 0; i < nw; i++)
        r |= (rd32(live_b + 4u * i) ^ exp[i]) & msk[i];
    return r == 0u;
}
static inline int ar_geq_check(const ar_prog *p, const u8 *g, int skip_strict) {
    if (!ar_geq_run(g + s_ga[0],  p->gpre + 0,  p->geq_m + 0,  4u)) return 0;
    if (!ar_geq_run(g + s_ga[4],  p->gpre + 4,  p->geq_m + 4,  4u)) return 0;
    if (!ar_geq_run(g + s_ga[8],  p->gpre + 8,  p->geq_m + 8,  4u)) return 0;
    if (!ar_geq_run(g + s_ga[12], p->gpre + 12, p->geq_m + 12, 8u)) return 0;
    if (((rd32(g + s_ga[100]) ^ p->gpre[100]) & p->geq_m[100]) != 0u) return 0;
    if (skip_strict) {
        if (!ar_geq_run(g + s_ga[59], p->gpre + 59, p->geq_m + 59, 8u)) return 0;
        if (((rd32(g + s_ga[67]) ^ p->gpre[67]) & p->geq_m[67]) != 0u) return 0;
    } else {
        if (!ar_geq_run(g + s_ga[20], p->gpre + 20, p->geq_m + 20, 48u)) return 0;
    }
    if (!ar_geq_run(g + s_ga[68], p->gpre + 68, p->geq_m + 68, 8u)) return 0;
    if (!ar_geq_run(g + s_ga[76], p->gpre + 76, p->geq_m + 76, 16u)) return 0;
    if (!ar_geq_run(g + s_ga[92], p->gpre + 92, p->geq_m + 92, 8u)) return 0;
    return 1;
}
#endif
static inline void ar_db_sync(void) {
    if (!sa2v_ar_acc_on) { sa2v_ar_acc_on = 1; s_ardb_valid = 0; }
    if (!s_ardb_valid) {
        sa2v_d3d9_d1_diff(&s_arref, s_ardb);
        if (&sa2v_d3d9_ar_dbreset) sa2v_d3d9_ar_dbreset();
        uint32_t nz = 0u;
        for (unsigned q = 0; q < 32u; q++) if (s_ardb[q]) nz |= 1u << q;
        s_ardb_nz = nz;
        s_ardb_gen_seen = (&sa2v_ar_db_gen) ? sa2v_ar_db_gen : 0u;
        s_ardb_valid = 1;
    } else {
        const uint32_t g0 = (&sa2v_ar_db_gen) ? sa2v_ar_db_gen : 0u;
        sa2v_d3d9_ar_dbupd(&s_arref, s_ardb);
        const uint32_t g1 = (&sa2v_ar_db_gen) ? sa2v_ar_db_gen : (g0 + 1u);
        if (g1 != s_ardb_gen_seen) {
            uint32_t nz = 0u;
            for (unsigned q = 0; q < 32u; q++) if (s_ardb[q]) nz |= 1u << q;
            s_ardb_nz = nz;
            s_ardb_gen_seen = g1;
        }
    }
}
static int eq_ok(ar_prog *p, const u8 *g) {
    if (&sa2v_ar_acc_on && &sa2v_d3d9_ar_dbupd && s_arref_ok) {
        ar_db_sync();
        uint32_t m = s_ardb_nz;
        while (m) {
            const unsigned q = (unsigned)__builtin_ctz(m); m &= m - 1u;
            if (s_ardb[q] & p->cm_ref[q]) return 0;
        }
        if (p->eq_n) {
            if (&sa2v_d3d9_d1_eqw && sa2v_d3d9_d1_eqw) { if (!sa2v_d3d9_d1_eqw(p->eq_i, p->eq_v, p->eq_n)) return 0; }
            else for (uint32_t j = 0, en = p->eq_n; j < en; j++) if (sa2v_d3d9_d1_getw(p->eq_i[j]) != p->eq_v[j]) return 0;
        }
    } else if (!sa2v_d3d9_d1_same(P_pre(p), P_cm(p))) return 0;
    return ar_geq_check(p, g, 1);
}
/* Wave 29C: shared s_arref + s_ardb O(1) FE slot check for Class B (avoids double-clearing d3d9 ar_acc) */
const sa2v_d1_slots *sa2v_ar_ref_get(const sa2v_d1_slots *seed, uint32_t *out_gen) {
    if (!s_arref_ok && seed) { s_arref = *seed; s_arref_ok = 1; s_ardb_valid = 0; s_arref_gen++; }
    if (out_gen) *out_gen = s_arref_gen;
    return s_arref_ok ? &s_arref : NULL;
}
int sa2v_ar_eq_slots(uint32_t ref_gen, const uint32_t cm_ref[32], const uint16_t *eq_i, const uint32_t *eq_v, uint32_t eq_n) {
    if (!s_arref_ok || ref_gen != s_arref_gen || !&sa2v_ar_acc_on || !&sa2v_d3d9_ar_dbupd) return -1;
    ar_db_sync();
    uint32_t m = s_ardb_nz;
    while (m) {
        const unsigned q = (unsigned)__builtin_ctz(m); m &= m - 1u;
        if (s_ardb[q] & cm_ref[q]) return 0;
    }
    if (eq_n) {
        if (&sa2v_d3d9_d1_eqw && sa2v_d3d9_d1_eqw) return sa2v_d3d9_d1_eqw(eq_i, eq_v, eq_n) ? 1 : 0;
        for (uint32_t j = 0; j < eq_n; j++) if (sa2v_d3d9_d1_getw(eq_i[j]) != eq_v[j]) return 0;
    }
    return 1;
}
static void ar_cap(void);

/* ---- the replay: what the walker + the 0x42E1E0 hook leave for each served strip ---- */
static void put_draw(const ar_prog *p, unsigned i, int mut) {
    const uint32_t a = p->np[i], n = p->np[i + 1u] - a;
    if (__builtin_expect(mut && i == 0 && n, 0)) {   /* mutant: the first non-garbage word of the first strip, one bit off */
        const uint32_t *gb = CSW32(&s_garb); uint32_t q = a; while (q < a + n && gb[p->pi[q]]) q++;
        if (q < a + n) { if (q > a) sa2v_d3d9_d1_putw(p->pi + a, p->pv + a, q - a); uint32_t v = p->pv[q] ^ 1u; sa2v_d3d9_d1_putw(p->pi + q, &v, 1); if (q + 1u < a + n) sa2v_d3d9_d1_putw(p->pi + q + 1u, p->pv + q + 1u, a + n - q - 1u); st.mut++; return; }
    }
    if (n) sa2v_d3d9_d1_putw(p->pi + a, p->pv + a, n);
}

/* ---- v2 path (run.cfg anim_replay_v2=1; host env SA2V_AR_V2=1): the strips of a served call as ONE v2 run of indexed items (SA2V_V2X_IDX) drawn by the submission
 * thread from NCX's static blocks, instead of n front-end draws (state put, sa2v_d3d9_ncx_draw_up, the restore, a record each). Per strip the worker's scratch state =
 * the front end's state at the call (the run's delta) + the strip's blocks:
 *   cblk = the strip's VS / PS ids + VS c0-2 = the node matrix rows and c12-14 = (its xyz, the live w) as header rows 1-6 (what ncx_draw_up writes) + every
 *          constant register the walk has put by that strip, at the strip's recorded value (a register some of whose other lanes are pass-through or not yet
 *          put by the walk = the program is not eligible: the worker writes whole registers);
 *   rsb / ssb / item tex = the render / sampler states and textures the walk has put by that strip (mask), item decl = the strip's declaration;
 *   item = NCX's block (vb / ib front-end ids), prim 5, base_vertex / start_index / vertices as nce_draw_static draws it (stride 32).
 * After the run the front end gets the walk's end slots (put_draw(nd)) and stream 0 unbound, as after the last stock strip. Not eligible: the projection
 * pixel shaders (class 2: c164-182 per call do not fit the 16 header rows), a VS / PS that ncx_draw_up would refuse, c140.x < 2, > 90 constant registers.
 * Blocks are defined (v2_def) at indices AR_V2_IDX0 .. +AR_V2_NIDX-1 (animrp's share of the 256-entry tables: land bake 0..159, mbake 160..223, class B
 * 240..255), cached by a 64-bit content hash, least recently used evicted (never one the run being built uses). Counters: ANIMRP "v2 runs / items / defs / fallback / why". */
int  sa2v_d3d9_ar_v2_prep(uint32_t vs, uint32_t ps, uint32_t gpu, uint32_t *vb, uint32_t *ib);
int  sa2v_d3d9_ar_v2_blk(uint32_t gpu, uint32_t *vb, uint32_t *ib);
int  sa2v_d3d9_ar_v2_prep_f29(uint32_t vs, uint32_t ps, uint32_t gpu, uint32_t *vb, uint32_t *ib);
void sa2v_d3d9_ar_v2_rows(float (*o)[4]);
int  sa2v_d3d9_ar_v2_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x);
int  sa2v_d3d9_ar_v2_batch_mtx(const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x);
int  sa2v_d3d9_v2_ok(void);
int  sa2v_d3d9_mbk_ok(void);
int64_t sa2v_d3d9_ar_decl_id(uint32_t decl_addr);
int  sa2v_d3d9_v2_def(uint32_t kind, uint32_t idx, const void *data, uint32_t bytes);
#define AR_V2_IDX0 384u
#define AR_V2_NIDX 128u
_Static_assert(AR_V2_IDX0 + AR_V2_NIDX <= SA2V_V2_TAB, "animrp owns v2 block indices 384..511");
static struct { uint64_t h[AR_V2_NIDX]; uint32_t use[AR_V2_NIDX]; } s_v2c[3];
static uint32_t s_v2tick; static const void *s_v2dev;
static struct { uint64_t runs, items, defs, fallback, refused, why[8]; } s_v2st;
static uint64_t fnv64(const void *p, size_t n, uint64_t h) { const u8 *b = (const u8 *)p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull; return h; }
/* the words the walk has put by strip i (hot lists [0, np[i+1])) */
static void v2_set(const ar_prog *p, unsigned i, u8 *in) { memset(in, 0, AR_SW_N); for (uint32_t q = 0; q < p->np[i + 1u]; q++) in[p->pi[q]] = 1; }
/* the strip's blocks; returns 0 = not expressible (why) */
static int v2_blocks(ar_prog *p, unsigned i, sa2v_v2_cblk *cb, uint32_t *cbytes, sa2v_v2_rsb *rb, sa2v_v2_ssb *sb, uint32_t *why) {
    static u8 in[AR_SW_N];
    v2_set(p, i, in);
    const uint32_t *v = CSW32(&p->b[1u + i]), *gb = CSW32(&s_garb);
    memset(cb, 0, sizeof *cb); memset(rb, 0, sizeof *rb); memset(sb, 0, sizeof *sb);
    cb->vs = v[D1O(decl) + 1u]; cb->ps = v[D1O(decl) + 2u];
    unsigned n = 0;
    const int strip_tg = !(p->k.xflags & 1u) && p->v2_tg != 0u && !(p->b[1u + i].vb[140u - D1_VB][0] >= 2.0f);
    if (p->k.xflags & 1u) {   /* Wave 7: ncx_f29 via SA2V_V2H_MTX (worker expands dl_obj matrix into cam[0..3]=t1, cam[4..7]=t2) */
        for (unsigned r = 0; r < 4u; r++) { cb->r[n].reg = (u8)r; cb->r[n].kind = (u8)(1u + r); n++; }
        for (unsigned r = 0; r < 4u; r++) { cb->r[n].reg = (u8)(12u + r); cb->r[n].kind = (u8)(5u + r); n++; }
        for (unsigned r = 0; r < 4u; r++) { cb->r[n].reg = (u8)(100u + r); cb->r[n].ps = 1u; cb->r[n].kind = (u8)(1u + r); n++; }
    } else {
        for (unsigned r = 0; r < 3u; r++) { cb->r[n].reg = (u8)r; cb->r[n].kind = (u8)(1u + r); n++; }
        for (unsigned r = 0; r < 3u; r++) { cb->r[n].reg = (u8)(12u + r); cb->r[n].kind = (u8)(4u + r); n++; }
        if (strip_tg) {
            for (unsigned r = 0; r < 3u; r++) { cb->r[n].reg = (u8)(160u + r); cb->r[n].kind = (u8)(7u + r); n++; }
        }
    }
    static const struct { unsigned w0, nreg, reg0, ps; } CR[4] = { { D1O(va), D1_VAN, D1_VA, 0 }, { D1O(vb), D1_VBN, D1_VB, 0 }, { D1O(pf), D1_PN, 0, 1 }, { D1O(pg), D1_PGN, D1_PG, 1 } };
    for (unsigned c = 0; c < 4u; c++) for (unsigned r = 0; r < CR[c].nreg; r++) {
        if (strip_tg && CR[c].ps == 0 && (CR[c].reg0 + r >= 160u && CR[c].reg0 + r <= 162u)) continue;
        if (p->v2_acc_mode && CR[c].ps == 0 && (CR[c].reg0 + r) == 66u && p->v2_c66_slot[i]) {
            if (n >= SA2V_V2_CREG) { *why = 3; return 0; }
            cb->r[n].reg = 66u; cb->r[n].ps = 0u; cb->r[n].kind = (u8)(1u + 9u + (p->v2_c66_slot[i] - 1u)); cb->r[n].lmask = 0u;
            memset(cb->r[n].v, 0, 16);
            n++;
            continue;
        }
        const unsigned w = CR[c].w0 + 4u * r; unsigned dm = 0, bad = 0;
        for (unsigned l = 0; l < 4u; l++) {
            const uint32_t sk = CSW32(&p->b[p->nd + 2u])[w + l];
            if (in[w + l]) dm |= 1u << l;
            else if (!gb[w + l] && (sk == 0u || sk == 0x5A5A5A5Au)) bad = 1;
        }
        if (!dm) continue;
        if (n >= SA2V_V2_CREG) { *why = 3; return 0; }
        cb->r[n].reg = (u8)(CR[c].reg0 + r); cb->r[n].ps = (u8)CR[c].ps;
        if (bad) {
            cb->r[n].lmask = (u8)dm;
            for (unsigned l = 0; l < 4u; l++) {
                if ((dm >> l) & 1u) memcpy(&cb->r[n].v[l], v + w + l, 4);
                else cb->r[n].v[l] = 0.0f;
            }
        } else {
            cb->r[n].lmask = 0u;
            memcpy(cb->r[n].v, v + w, 16);
        }
        n++;
    }
    cb->n = n; *cbytes = 12u + n * (uint32_t)sizeof cb->r[0];
    for (unsigned w = 0; w < D1_RS; w++) if (in[w]) { rb->v[w] = v[w]; rb->m[w >> 5] |= 1u << (w & 31u); }
    for (unsigned t = 0; t < D1_ST; t++) for (unsigned k = 1; k < 16u; k++) { const unsigned w = D1O(ss) + 16u * t + k; if (in[w]) { sb->v[t][k] = v[w]; sb->m[t] |= (uint16_t)(1u << k); } }
    return 1;
}
/* once per program after classes(): eligibility + the block hashes */
static void v2_prep(ar_prog *p, const u8 *g) {
    static sa2v_v2_cblk cb; static sa2v_v2_rsb rb; static sa2v_v2_ssb sb; uint32_t cbytes = 0;
    (void)g;
    p->v2 = -1; p->v2_tg = 0;
    const int is_f29 = (p->k.xflags & 1u) != 0u;
    if (p->nd < 1u) return;
    /* Pass 1: shader + env-map texgen (c140 < 2.0f) compatibility check across all strips */
    for (unsigned i = 0; i < p->nd; i++) {
        const sa2v_d1_slots *b = &p->b[1u + i]; uint32_t vb, ib;
        if (is_f29) {
            if (!sa2v_d3d9_ar_v2_prep_f29(b->vs, b->ps, 0u, &vb, &ib)) { p->v2why = 4u; return; }
        } else {
            const int cls = sa2v_d3d9_ar_v2_prep(b->vs, b->ps, 0u, &vb, &ib);   /* (the shader check; the call's blocks are looked up per serve) */
            if (cls != 1) { p->v2why = cls == 2 ? 1u : 4u; return; }
            const float c140 = b->vb[140u - D1_VB][0];
            if (!(c140 >= 2.0f)) {
                if (c140 != c140 || !(p->k.xflags & 4u)) { p->v2why = 5u; return; }
                const uint8_t tg = (c140 >= 1.0f) ? 1u : 2u;
                if (p->v2_tg == 0u) {
                    p->v2_tg = tg;
                    memcpy(p->v2_tg_m, b->vb[160u - D1_VB], 48);
                } else if (p->v2_tg != tg || memcmp(p->v2_tg_m, b->vb[160u - D1_VB], 48) != 0) {
                    p->v2why = 5u; return;
                }
            }
        }
    }
    /* Pass 2: build & hash blocks now that p->v2_tg is finalized; precompute per-strip texm & tex[] */
    for (unsigned i = 0; i < p->nd; i++) {
        if (!v2_blocks(p, i, &cb, &cbytes, &rb, &sb, &p->v2why)) return;
        p->v2h[i][0] = fnv64(&cb, cbytes, 1469598103934665603ull); p->v2h[i][1] = fnv64(&rb, sizeof rb, 1469598103934665603ull); p->v2h[i][2] = fnv64(&sb, sizeof sb, 1469598103934665603ull);
        const uint32_t *v = CSW32(&p->b[1u + i]);
        uint8_t tm = 0u;
        const uint32_t np1 = p->np[i + 1u];
        for (uint32_t k = 0; k < np1; k++) { const unsigned w = p->pi[k]; if (w >= D1O(tex) && w < D1O(tex) + D1_ST) tm |= (u8)(1u << (w - D1O(tex))); }
        p->v2_texm[i] = tm;
        for (unsigned t = 0; t < D1_ST; t++) p->v2_tex[i][t] = v[D1O(tex) + t];
    }
    p->v2_clean_post = (uint8_t)(p->np[p->nd + 1u] == p->np[p->nd] && p->v2_tg == 0u && p->v2_acc_mode == 0u);
    p->v2 = 1;
}
/* the table index holding block kind k of strip i (defined now if missing); -1 = the def was refused */
static int v2_index(ar_prog *p, unsigned i, unsigned k) {
    const uint64_t h = p->v2h[i][k];
    const unsigned hj = p->v2_hint[i][k];
    if (__builtin_expect(hj < AR_V2_NIDX && s_v2c[k].use[hj] && s_v2c[k].h[hj] == h, 1)) {
        s_v2c[k].use[hj] = s_v2tick;
        return (int)(AR_V2_IDX0 + hj);
    }
    unsigned j, lru = 0; uint32_t lu = 0xFFFFFFFFu;
    for (j = 0; j < AR_V2_NIDX; j++) if (s_v2c[k].use[j] && s_v2c[k].h[j] == h) { s_v2c[k].use[j] = s_v2tick; p->v2_hint[i][k] = (uint8_t)j; return (int)(AR_V2_IDX0 + j); }
    for (j = 0; j < AR_V2_NIDX; j++) { if (s_v2c[k].use[j] == s_v2tick) continue; if (s_v2c[k].use[j] < lu) { lu = s_v2c[k].use[j]; lru = j; } }
    if (lu == 0xFFFFFFFFu) return -1;
    static sa2v_v2_cblk cb; static sa2v_v2_rsb rb; static sa2v_v2_ssb sb; uint32_t cbytes = 0, why = 0;
    if (!v2_blocks(p, i, &cb, &cbytes, &rb, &sb, &why)) return -1;
    s_v2c[k].use[lru] = 0;   /* (invalid until the def is accepted) */
    const int ok = k == 0 ? sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, AR_V2_IDX0 + lru, &cb, cbytes) : k == 1 ? sa2v_d3d9_v2_def(SA2V_V2_DEF_RSB, AR_V2_IDX0 + lru, &rb, sizeof rb)
                                                                                                    : sa2v_d3d9_v2_def(SA2V_V2_DEF_SSB, AR_V2_IDX0 + lru, &sb, sizeof sb);
    if (!ok) return -1;
    s_v2c[k].h[lru] = h; s_v2c[k].use[lru] = s_v2tick; p->v2_hint[i][k] = (uint8_t)lru; s_v2st.defs++;
    return (int)(AR_V2_IDX0 + lru);
}
/* the run for the strips d[0..n-1] of program p with node matrix m12; 1 = recorded (nothing drawn through the front end) */
static int v2_run(ar_prog *p, const u8 *g, const sa2v_cpk_draw *d, const uint32_t *decl, const u8 *skind, const float *m12) {
    if (p->v2 == 0) v2_prep(p, g);
    if (p->v2 != 1) { s_v2st.why[p->v2why & 7u]++; return 0; }
    const int is_f29 = (p->k.xflags & 1u) != 0u;
    if (!is_f29 && p->v2_tg) {
        for (unsigned i = 0; i < p->nd; i++) {
            if (!(p->b[1u + i].vb[140u - D1_VB][0] >= 2.0f) && skind[i] < 2u) { s_v2st.why[5]++; return 0; }
        }
    }
    int p24 = 0;
    float c12w[3];
    static sa2v_v2_hdr h; static sa2v_v2_item it[AR_MAXD]; static sa2v_v2_iext x[AR_MAXD];
    extern void sa2v_dlo_mbk_commit(void) __attribute__((weak));
    extern void sa2v_d3d9_ar_v2_c12w(float w3[3]) __attribute__((weak));
    if (is_f29) {
        if (!&sa2v_dlo_mbk || !sa2v_dlo_mbk || !sa2v_d3d9_mbk_ok() ||
            !sa2v_dlo_mbk((uint32_t *)(void *)h.cam[0], (uint32_t *)(void *)h.cam[4], &p24, 0)) { s_v2st.why[6]++; return 0; }
    } else {
        if (&sa2v_d3d9_ar_v2_c12w) sa2v_d3d9_ar_v2_c12w(c12w);
        else { float c12[3][4]; sa2v_d3d9_ar_v2_rows(c12); c12w[0] = c12[0][3]; c12w[1] = c12[1][3]; c12w[2] = c12[2][3]; }
        if (!sa2v_d3d9_v2_ok()) {
#if !defined(__arm__) && !defined(__vita__)
            { extern uint32_t sa2v_d3d9_v2_why(void); static uint32_t seen; const uint32_t y = sa2v_d3d9_v2_why(); if ((y & ~seen) != 0u) { seen |= y; fprintf(stderr, "ANIMRP v2 not ok: why %x\n", y); } }
#endif
            s_v2st.why[6]++; return 0; }
    }
    { if (s_v2dev != (const void *)sa2v_d3d9_nce_dev) { memset(s_v2c, 0, sizeof s_v2c); s_v2dev = sa2v_d3d9_nce_dev; } }   /* (another device: its worker tables are new) */
    if (++s_v2tick == 0xFFFFFFFFu) { memset(s_v2c, 0, sizeof s_v2c); s_v2tick = 1; }
    h.n = p->nd; h.pad[0] = 0u; h.pad[1] = 0u; h.pad[2] = 0u;
    if (is_f29) {
        h.pad[2] = SA2V_V2H_MTX | (p24 ? SA2V_V2H_P24 : 0u);
    } else {
        for (unsigned r = 0; r < 3u; r++) {
            const float a = m12[4u * r], b = m12[4u * r + 1u], c_ = m12[4u * r + 2u], d_ = m12[4u * r + 3u];
            h.cam[r][0] = a; h.cam[r][1] = b; h.cam[r][2] = c_; h.cam[r][3] = d_;
            h.cam[3u + r][0] = a; h.cam[3u + r][1] = b; h.cam[3u + r][2] = c_; h.cam[3u + r][3] = c12w[r];
        }
        if (p->v2_tg) {
            for (unsigned r = 0; r < 3u; r++) {
                const float tx = p->v2_tg_m[r][0], ty = p->v2_tg_m[r][1], tz = p->v2_tg_m[r][2];
                h.cam[6u + r][0] = (tx * m12[0] + ty * m12[4]) + tz * m12[8];
                h.cam[6u + r][1] = (tx * m12[1] + ty * m12[5]) + tz * m12[9];
                h.cam[6u + r][2] = (tx * m12[2] + ty * m12[6]) + tz * m12[10];
                h.cam[6u + r][3] = (p->v2_tg == 2u) ? (((tx * m12[3] + ty * m12[7]) + tz * m12[11]) + p->v2_tg_m[r][3]) : p->v2_tg_m[r][3];
            }
        }
    }
    if (p->v2_acc_mode && p->v2_c66_n) {
        float acc_now[4]; memcpy(acc_now, g + 0x025EFFD0u, 16u);
        for (unsigned u = 0; u < p->v2_c66_n; u++) ar_apply_acc(h.cam[9u + u], p->v2_c66_base[u], acc_now, p->k.flags);
    }
    extern uint32_t sa2v_d3d9_lbk_resgen(void) __attribute__((weak));
    const uint32_t rgen = &sa2v_d3d9_lbk_resgen ? sa2v_d3d9_lbk_resgen() : 0u;
    const int blk_hit = (rgen && p->v2_blk_gen == rgen);
    if (!blk_hit) p->v2_blk_gen = 0u;
    for (unsigned i = 0; i < p->nd; i++) {
        uint32_t vb = 0, ib = 0;
        if (blk_hit && p->v2_gpu[i] == d[i].gpu && p->v2_vb[i]) {
            vb = p->v2_vb[i]; ib = p->v2_ib[i];
        } else {
            if (!sa2v_d3d9_ar_v2_blk(d[i].gpu, &vb, &ib)) { s_v2st.why[7]++; return 0; }
            p->v2_gpu[i] = d[i].gpu; p->v2_vb[i] = vb; p->v2_ib[i] = ib;
        }
        /* Wave 23: inline v2_index hint fast-path (avoids 3 function calls per strip on steady-state hit!) */
        int ci, ri, si;
        {
            const unsigned h0 = p->v2_hint[i][0];
            if (__builtin_expect(h0 < AR_V2_NIDX && s_v2c[0].use[h0] && s_v2c[0].h[h0] == p->v2h[i][0], 1)) {
                s_v2c[0].use[h0] = s_v2tick; ci = (int)(AR_V2_IDX0 + h0);
            } else ci = v2_index(p, i, 0);
            const unsigned h1 = p->v2_hint[i][1];
            if (__builtin_expect(h1 < AR_V2_NIDX && s_v2c[1].use[h1] && s_v2c[1].h[h1] == p->v2h[i][1], 1)) {
                s_v2c[1].use[h1] = s_v2tick; ri = (int)(AR_V2_IDX0 + h1);
            } else ri = v2_index(p, i, 1);
            const unsigned h2 = p->v2_hint[i][2];
            if (__builtin_expect(h2 < AR_V2_NIDX && s_v2c[2].use[h2] && s_v2c[2].h[h2] == p->v2h[i][2], 1)) {
                s_v2c[2].use[h2] = s_v2tick; si = (int)(AR_V2_IDX0 + h2);
            } else si = v2_index(p, i, 2);
        }
        if (ci < 0 || ri < 0 || si < 0) { s_v2st.refused++; return 0; }
        sa2v_v2_item *q = &it[i];
        q->vb = vb; q->start = 0u; q->prim = 5u; q->count = d[i].prim_count; q->decl = decl[i];
        q->cb = (uint16_t)ci; q->rsb = (uint16_t)ri; q->ssb = (uint16_t)si;
        q->texm = p->v2_texm[i]; q->stride = (uint8_t)d[i].stride;
        memcpy(q->tex, p->v2_tex[i], sizeof q->tex);
        sa2v_v2_iext *e = &x[i];
        e->flags = SA2V_V2X_IDX; e->ib = ib; e->start_index = d[i].gstart; e->base_vertex = d[i].gbase;
        e->min_vertex = 0u; e->vertices = d[i].nvtx; e->index_format = 0u;
        e->voff = 0u; e->vbytes = 0u; e->ioff = 0u; e->ibytes = 0u; e->max_index = 0u;
    }
    const int sent = is_f29 ? sa2v_d3d9_ar_v2_batch_mtx(&h, it, x) : sa2v_d3d9_ar_v2_batch(&h, it, x);
    if (!sent) { s_v2st.refused++; return 0; }
    if (!blk_hit && rgen) p->v2_blk_gen = rgen;
    if (is_f29) {
        if (&sa2v_dlo_mbk_commit) sa2v_dlo_mbk_commit();
        else sa2v_dlo_mbk((uint32_t *)(void *)h.cam[0], (uint32_t *)(void *)h.cam[4], &p24, 1);
    }
    s_v2st.runs++; s_v2st.items += p->nd;
    return 1;
}
static inline void ar_put_c66(const float v[4]) {
    const uint16_t idx[4] = {
        (uint16_t)(D1O(vb) + 4u * (66u - D1_VB) + 0u),
        (uint16_t)(D1O(vb) + 4u * (66u - D1_VB) + 1u),
        (uint16_t)(D1O(vb) + 4u * (66u - D1_VB) + 2u),
        (uint16_t)(D1O(vb) + 4u * (66u - D1_VB) + 3u),
    };
    uint32_t w[4]; memcpy(w, v, 16u);
    sa2v_d3d9_d1_putw(idx, w, 4u);
}
/* verify of the v2 path (anim_replay=2 with anim_replay_v2=1): the state the worker would draw strip i with, as v2_exec builds it (sc = the front end's
 * state at the call, then each strip's blocks in order; the header rows c0-2 / c12-14 are left out: the stock draw restores them before the compare) */
static void v2_apply(ar_prog *p, unsigned i, sa2v_gfx_state *sc, const u8 *g) {
    static sa2v_v2_cblk cb; static sa2v_v2_rsb rb; static sa2v_v2_ssb sb; uint32_t cbytes = 0, why = 0;
    if (!v2_blocks(p, i, &cb, &cbytes, &rb, &sb, &why)) return;
    sc->vs = cb.vs; sc->ps = cb.ps;
    for (uint32_t c = 0; c < cb.n; c++) {
        if (cb.r[c].kind >= 10u && p->v2_acc_mode) {
            float acc_now[4], c66_s[4];
            memcpy(acc_now, g + 0x025EFFD0u, 16u);
            ar_apply_acc(c66_s, p->v2_c66_base[(cb.r[c].kind - 10u) & 7u], acc_now, p->k.flags);
            memcpy(sc->vsf[cb.r[c].reg], c66_s, 16u);
            continue;
        }
        if (!cb.r[c].kind) {
            float *dst = cb.r[c].ps ? sc->psf[cb.r[c].reg] : sc->vsf[cb.r[c].reg];
            const uint8_t lm = cb.r[c].lmask & 0xFu;
            if (lm == 0u || lm == 0xFu) memcpy(dst, cb.r[c].v, 16);
            else for (unsigned l = 0; l < 4u; l++) if ((lm >> l) & 1u) dst[l] = cb.r[c].v[l];
            if (s_mut == 2 && i == 0 && c == 6u) { uint32_t x; memcpy(&x, dst, 4); x ^= 1u; memcpy(dst, &x, 4); st.mut++; }   /* (host mutant SA2V_AR_MUT=2: the first block constant one bit off: verify must report bad) */
        }
    }
    for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (rb.m[r >> 5] >> (r & 31u) & 1u) sc->rs[r] = rb.v[r];
    for (unsigned t = 0; t < SA2V_V2_NSTG; t++) for (unsigned k = 1; k < 16u; k++) if (sb.m[t] >> k & 1u) sc->ss[t][k] = sb.v[t][k];
    const uint32_t *v = CSW32(&p->b[1u + i]);
    for (uint32_t k = 0; k < p->np[i + 1u]; k++) { const unsigned w = p->pi[k]; if (w >= D1O(tex) && w < D1O(tex) + D1_ST) sc->tex[w - D1O(tex)] = v[w]; }
    sc->decl = p->b[1u + i].decl;
}
/* v2: the front end is still at the call's state after the run, so the end puts EVERY word the walk drives at its end value (the hot list of the end
 * only holds the words that changed after the last strip) */
static void put_post_all(const ar_prog *p) {
    if (p->post_n) sa2v_d3d9_d1_putw(p->post_i, p->post_v, p->post_n);
}
static int replay(ar_prog *p, u8 *g, ncx_ctx *c, int mut, int skip_post, int *out_v2) {
    const uint32_t w = rd32(g + 0x01A557C0u), varr = rd32(g + 0x025EFE48u), base = rd32(g + 0x01933EF8u);
    int lost = 0;
    /* Wave 34B: static scratch avoids 4.5 KB stack frame setup per bone on single-threaded Core 0 walker */
    static sa2v_cpk_draw d[AR_MAXD]; static sa2v_cpk_globals gl[AR_MAXD];
    uint32_t fmt[AR_MAXD], decl[AR_MAXD]; u8 okd[AR_MAXD], skind[AR_MAXD];
    uint32_t off = rd32(g + 0x01933F0Cu); int all = 1;
    for (unsigned i = 0; i < p->nd; i++) {   /* NCX's strips (ncx_fast's values; c->k advances) */
        sa2v_cpk_in in = { 0 }; uint32_t list, cw, uv16, nx; uint8_t sstr = 32u;
        sa2v_ncx_ar_strip_ex(c, i, &list, &cw, &uv16, &nx, &skind[i], &sstr);
        in.list = list; in.uv16 = uv16; in.varr = varr; in.nstrip = cw; in.base = base; in.off = off; in.kind = skind[i];
        fmt[i] = rd32(g + (skind[i] >= 2u ? 0x0174F7F0u : skind[i] == 1u ? (uv16 ? 0x0174F800u : 0x0174F804u) : (uv16 ? 0x0174F80Cu : 0x0174F810u))); decl[i] = 0;
        okd[i] = (u8)sa2v_ncx_ar_fast(c, &in, &d[i], &gl[i]);
        if (okd[i]) { off = gl[i].f0c; decl[i] = rd32(g + fmt[i] + 0x1Cu); } else all = 0;
    }
    int v2 = 0;
    if (all && sa2v_ar_v2 && !mut && p->nd >= 1u) {   /* Wave 7: 1-strip bones also batch on V2 (zero C2 reset penalty via t->v2_live lazy sync) */
        uint32_t did[AR_MAXD]; int dok = 1;
        for (unsigned i = 0; i < p->nd && dok; i++) {
            if (decl[i] && decl[i] == p->v2_decl_addr[i]) { did[i] = p->b[1u + i].decl; continue; }
            const int64_t id = sa2v_d3d9_ar_decl_id(decl[i]);
            if (id < 0 || (uint32_t)id != p->b[1u + i].decl) dok = 0;
            else { did[i] = (uint32_t)id; p->v2_decl_addr[i] = decl[i]; }
        }
        if (dok) v2 = v2_run(p, g, d, did, skind, c->mtx); else s_v2st.why[0]++;
        if (!v2) s_v2st.fallback++;
    }
    if (v2) {
        const unsigned last = p->nd - 1u;
        wr32(g + 0x0174F7E8u, fmt[last]);
        wr32(g + 0x01933F0Cu, gl[last].f0c);
        wr32(g + w + 0x60u, decl[last]); wr32(g + w + 0x64u, 0u);
        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u);
        wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        for (unsigned i = 0; i < p->nd; i++) sa2v_ncx_served(c, 1, 0);
        if (!skip_post) put_post_all(p);
        { extern void sa2v_d3d9_ar_post_mark(int clean_post) __attribute__((weak)); if (&sa2v_d3d9_ar_post_mark) sa2v_d3d9_ar_post_mark(p->v2_clean_post); }
    } else {
        float acc_fb[4];
        if (p->v2_acc_mode) memcpy(acc_fb, g + 0x025EFFD0u, 16u);
        for (unsigned i = 0; i < p->nd; i++) {
            put_draw(p, i, mut);
            if (p->v2_acc_mode && p->v2_c66_slot[i]) {
                float c66_s[4]; ar_apply_acc(c66_s, p->v2_c66_base[p->v2_c66_slot[i] - 1u], acc_fb, p->k.flags);
                ar_put_c66(c66_s);
            }
            if (!okd[i]) { lost++; continue; }
            wr32(g + 0x0174F7E8u, fmt[i]);
            wr32(g + 0x01933F14u, gl[i].f14); wr32(g + 0x01933F00u, gl[i].f00); wr32(g + 0x01933F10u, gl[i].f10);
            wr32(g + 0x01933F04u, gl[i].f04); wr32(g + 0x01933EFCu, gl[i].efc); wr32(g + 0x01933F08u, gl[i].f08); wr32(g + 0x01933F0Cu, gl[i].f0c);
            uint32_t why = 0;
            const uint32_t cached = g[w + 0x374u] && rd32(g + w + 0x60u) == decl[i];
            sa2v_d3d9_ncx_k40 = (skind[i] >= 2u);
            const int xd = sa2v_d3d9_ncx_draw_up(&d[i], decl[i], !cached, NCX_M12(c), 0, &why);
            sa2v_d3d9_ncx_k40 = 0;
            if (xd) {
                wr32(g + w + 0x60u, decl[i]); wr32(g + w + 0x64u, 0);
                wr32(g + 0x01933EFCu, 0); wr32(g + 0x01933F00u, 0); wr32(g + 0x01933F04u, 0); wr32(g + 0x01933F08u, 0); wr32(g + 0x01933F10u, 0); wr32(g + 0x01933F14u, 0);
            } else lost++;
            sa2v_ncx_served(c, xd, why);
        }
        put_draw(p, p->nd, 0);
        { extern void sa2v_d3d9_ar_post_mark(int clean_post) __attribute__((weak)); if (&sa2v_d3d9_ar_post_mark) sa2v_d3d9_ar_post_mark(0); }
    }
    for (uint32_t j = 0, gn = p->gdrv_n; j < gn; j++) wr32(g + s_ga[p->gdrv_i[j]], p->gdrv_v[j]);
    if (p->v2_acc_mode && p->v2_c66_last) {
        float acc_now[4], c66_end[4];
        memcpy(acc_now, g + 0x025EFFD0u, 16u);
        ar_apply_acc(c66_end, p->v2_c66_base[p->v2_c66_last - 1u], acc_now, p->k.flags);
        ar_put_c66(c66_end);
        memcpy(g + rd32(g + 0x01A557BCu) + 0x308u, c66_end, 16u);
        if (p->k.flags & 0x10u) ar_clamp_acc_guest(g);
    }
    sa2v_nce_memos_reset();
    if (out_v2) *out_v2 = v2;
    return lost;
}

/* ---- verify: regions the leaves / hook may write, predicted ---- */
static const struct { uint32_t a, n; } VR[] = { { 0x0174BB00u, 0x800u }, { 0x02C41D00u, 0x1400u }, { 0x02B01AC0u, 0xC0u }, { 0x00869240u, 0x50u }, { 0x019346E0u, 0x300u }, { 0x01933EF0u, 0x30u },
                                                { 0x01A55780u, 0xE0u }, { 0x025EFE00u, 0x500u }, { 0x0174F600u, 0x200u }, { 0x01AF1900u, 0x100u }, { 0u, 0x400u }, { 1u, 0x800u } };   /* (0: the device object, 1: the rs object) */
#define VR_N (sizeof VR / sizeof VR[0])
static uint32_t vr_base(const u8 *g, unsigned i) { return VR[i].a == 0u ? rd32(g + 0x01A557C0u) : VR[i].a == 1u ? rd32(g + 0x01A557BCu) : VR[i].a; }
static uint32_t vr_total(void) { uint32_t t = 0; for (unsigned i = 0; i < VR_N; i++) t += VR[i].n; return t; }
static void vput(u8 *buf, const u8 *g, uint32_t a, uint32_t v) {   /* a predicted store into the region copy */
    uint32_t o = 0;
    for (unsigned i = 0; i < VR_N; i++) { const uint32_t b = vr_base(g, i); if (a >= b && a + 4u <= b + VR[i].n) memcpy(buf + o + (a - b), &v, 4); o += VR[i].n; }
}
static void vnote(unsigned cat, const char *fmt, uint32_t a, uint32_t b, uint32_t x) {
    W.vbad |= 1u << cat;
    if (s_nvmsg < 3) snprintf(s_vmsg[s_nvmsg++], sizeof s_vmsg[0], fmt, a, b, x);
}
/* the full front-end state the replay would draw strip i with (s_vst[i]) or end with (s_vst[n]) against the live one (the stock walk's) */
static void vcmp(const sa2v_gfx_state *a, const sa2v_gfx_state *b, unsigned i) {
    for (unsigned k = 0; k < SA2V_GFX_RS; k++) if (a->rs[k] != b->rs[k]) { vnote(0, "rs %u strip %u model %08x", k, i, W.p->k.model); break; }
    for (unsigned k = 0; k < SA2V_GFX_SAMPLERS; k++) for (unsigned t = 1; t < SA2V_GFX_SS_TYPES; t++) if (a->ss[k][t] != b->ss[k][t]) { vnote(1, "sampler %u strip %u model %08x", k * 16u + t, i, W.p->k.model); k = SA2V_GFX_SAMPLERS; break; }
    for (unsigned k = 0; k < SA2V_GFX_SAMPLERS; k++) if (a->tex[k] != b->tex[k]) { vnote(2, "tex %u strip %u model %08x", k, i, W.p->k.model); break; }
    if (a->decl != b->decl || a->vs != b->vs || a->ps != b->ps) vnote(3, "decl/vs/ps %u strip %u model %08x", (a->decl != b->decl) | (a->vs != b->vs) << 1 | (a->ps != b->ps) << 2, i, W.p->k.model);
    for (unsigned k = 0; k < SA2V_GFX_VS_F; k++) if (memcmp(a->vsf[k], b->vsf[k], k == 155u ? 4 : 16)) { vnote(4, "VS c%u strip %u model %08x", k, i, W.p->k.model); break; }
    for (unsigned k = 0; k < SA2V_GFX_PS_F; k++) if (memcmp(a->psf[k], b->psf[k], k == 0u ? 4 : 16)) { vnote(5, "PS c%u strip %u model %08x", k, i, W.p->k.model); break; }
    if (memcmp(a->vsi, b->vsi, sizeof a->vsi) || memcmp(a->psi, b->psi, sizeof a->psi) || memcmp(a->vsb, b->vsb, sizeof a->vsb) || memcmp(a->psb, b->psb, sizeof a->psb)) vnote(6, "int/bool regs strip %u model %08x%.0u", i, W.p->k.model, 0);
}

/* ---- census (host): every word a recorded walk changes in 0x8A0000..0x2D00000 outside the known sets ---- */
#if !defined(__arm__) && !defined(__vita__)
static u8 *s_cbuf; static uint32_t s_cn;
static struct { uint32_t a, n, v0, v1; } s_ct[512];
static void cen_add(uint32_t a, uint32_t v0, uint32_t v1) { for (uint32_t i = 0; i < s_cn; i++) if (s_ct[i].a == a) { s_ct[i].n++; return; } if (s_cn < 512u) { s_ct[s_cn].a = a; s_ct[s_cn].n = 1; s_ct[s_cn].v0 = v0; s_ct[s_cn].v1 = v1; s_cn++; } }
#define CEN_LO 0x008A0000u
#define CEN_HI 0x02D00000u
static int s_cen_on;
static void cen_begin(const u8 *g) { s_cen_on = 0; if (s_cen <= 0 || (st.rec + st.learn + st.confirm) % 32u) return; if (!s_cbuf) s_cbuf = (u8 *)malloc(CEN_HI - CEN_LO); if (!s_cbuf) return; memcpy(s_cbuf, g + CEN_LO, CEN_HI - CEN_LO); s_cen_on = 1; }
static void cen_end(const u8 *g, uint32_t esp) {
    if (!s_cen_on) return;
    s_cen_on = 0; st.census++;
    for (uint32_t a = CEN_LO; a < CEN_HI; a += 4u) if (memcmp(s_cbuf + (a - CEN_LO), g + a, 4)) {
        if (a < esp && a + 0x10000u >= esp) continue;   /* the walker's stack */
        int known = 0; for (unsigned w = 0; w < AR_GW && !known; w++) if (s_ga[w] == a) known = 1;
        if ((a >= 0x01933EFCu && a <= 0x01933F14u) || a == 0x0174F7E8u) known = 1;
        if (!known) cen_add(a, rd32(s_cbuf + (a - CEN_LO)), rd32(g + a));
    }
}
#endif

/* ---- the walker site (sa2v_native_ninja2.c n2_42d500_body, 0x42D624): 0 = stock, 1 = served (no walker), 2 = stock + record, 3 = stock + verify ---- */
int sa2v_ar_begin(void *state, uint8_t *g, uint32_t model, uint32_t esp, uint32_t *ecx, uint32_t *edx) {
    (void)esp;
    s_ar_last_prog = NULL;
    st.calls++;
    if (!s_init) ar_static();
    if (!sa2v_ar_prob) sa2v_ar_prob = 1;   /* Wave 56: 1-pass confirmation (was 2) halves 24-bone Mech landing & hit-blink warmup bursts (0 conflicts / 0 vbad) */
    ncx_ctx *c = sa2v_ncx_top;
    const unsigned n = sa2v_ncx_ar_nstrip(c);
    if (n < 1u) { st.gate[0]++; return 0; }   /* rv1215e: 1-strip bones replay via fast R_DRAW_NCX (skipping 0x42CAD0/CHUNKFUSE); 2+ strip bones batch in V2 */
    if (n > AR_MAXD) { st.gate[1]++; return 0; }
    if (g[0x01A5570Au] || rd32(g + 0x01933F04u)) { st.gate[2]++; return 0; }
    if (sa2v_d1_cap || sa2v_ar_cap_fn) { st.gate[3]++; return 0; }
    { extern uint32_t sa2v_fr_anim_cur __attribute__((weak)); if (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) { st.gate[3]++; return 0; } }
    const uint32_t tl_slot = rd32(g + 0x02670544u);
    const uint32_t tl = tl_slot ? rd32(g + tl_slot + 0x20u) : 0u;
    const uint32_t sk_cull = (&sa2v_cnk_strip_hook && sa2v_cnk_strip_hook && sa2v_skins_cull_key) ? sa2v_skins_cull_key(g, tl) : 0u;
    if (&sa2v_cnk_strip_hook && sa2v_cnk_strip_hook &&
        (sk_cull == 0xFFFFFFFFu || (!(&sa2v_d3d9_set_rs_direct != NULL) && (sa2v_skins_cull_match ? sa2v_skins_cull_match(g, tl) : (!sa2v_skins_hook_idle || !sa2v_skins_hook_idle(g)))))) { st.gate[4]++; return 0; }
    const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (!in_guest(w) || rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !ga_fill(rs, w)) { st.gate[5]++; return 0; }
    const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state();
    if (!fe) { st.gate[6]++; return 0; }
    const unsigned xfl = sa2v_ncx_ar_flags(c);
    if (!(xfl & 1u)) {   /* unflagged calls: skip full dl_obj matrix inverse flush when pending matrix is non-identity! */
        if (__builtin_expect(sa2v_dlo_pend, 0)) {
            extern int sa2v_dlo_pending_is_id(void) __attribute__((weak));
            if (&sa2v_dlo_pending_is_id && !sa2v_dlo_pending_is_id()) { st.gate[7]++; return 0; }
            SA2V_DLO_FLUSH(__LINE__);
        }
        static const uint32_t id16[16] = { 0x3F800000u, 0, 0, 0,  0, 0x3F800000u, 0, 0,  0, 0, 0x3F800000u, 0,  0, 0, 0, 0x3F800000u };
        if (!ar_eq_u32(fe->vsf[0], id16, 16u)) { st.gate[7]++; return 0; }
        const uint32_t *v12 = (const uint32_t *)(const void *)fe->vsf[12];
        if (((v12[0] ^ 0x3F800000u) | v12[1] | v12[2] | v12[4] | (v12[5] ^ 0x3F800000u) | v12[6] | v12[8] | v12[9] | (v12[10] ^ 0x3F800000u)) != 0u) { st.gate[7]++; return 0; }
    }
    const uint64_t t_entry =
#if defined(__arm__)
        (sa2v_anim_replay == 4) ? now_ns() : 0ull;
#else
        now_ns();
#endif
    ar_key k; memset(&k, 0, sizeof k);
    const uint32_t pass = rd32(g + 0x0174B03Cu);
    const uint16_t cur_lv = (uint16_t)rd16(g + 0x01934B70u);
    if (__builtin_expect(cur_lv != s_ar_lv, 0)) { ar_level_reset(); s_ar_lv = cur_lv; }
    int no_tid = 0;
    const uint32_t fl_now = rd32(g + 0x025F02D8u);
    uint32_t acc_w[4]; memcpy(acc_w, g + 0x025EFFD0u, 16);
    const uint32_t pl_va = rd32(g + model + 4u);
    /* Wave 76: 0x509DB0 (Artificial Chaos, 0x146E000..0x148B000) mutates plist TIDs per-enemy within the same pass */
    const int bypass_phc = ((fl_now & 0x30u) != 0u) || (pl_va >= 0x0146E000u && pl_va < 0x0148B000u);
    const int acc_decoupled = ar_acc_decouple_ok(g, model, fl_now, n, NULL, NULL, NULL, NULL);
    k.model = model; k.texl = 0u; k.flags = fl_now;
    if ((fl_now & 0x30u) == 0u || acc_decoupled) memset(k.acc, 0, 16); else memcpy(k.acc, acc_w, 16);
    k.b6dc = rd32(g + 0x019346DCu); k.w360 = rd32(g + 0x0174B360u);
    k.w2e0 = rd32(g + 0x026702E0u); k.f004 = rd32(g + 0x008AF004u); k.ffd4 = rd32(g + 0x0165DFD4u); memcpy(k.wc, g + 0x01A55838u, 12); k.rs = rs; k.dev = w;
    k.ph = plist_mat_hash(g, rd32(g + model + 4u), pass, bypass_phc, &no_tid); k.th = no_tid ? 1u : texl_hash(g, tl, pass); k.nst = n; k.xflags = xfl; k.cull = sk_cull;
    k.fmt0 = rd32(g + ((xfl & 2u) ? 0x0174F800u : 0x0174F80Cu));
    k.fmt1 = rd32(g + ((xfl & 2u) ? 0x0174F804u : 0x0174F810u));
    k.fmt2 = (xfl & 4u) ? rd32(g + 0x0174F7F0u) : 0u;
    if (!k.ph || !k.th || !in_guest(k.fmt0) || !in_guest(k.fmt1) || ((xfl & 4u) && !in_guest(k.fmt2))) { st.gate[8]++; return 0; }
    uint64_t lvh = 0, lvh2 = 0;
    ar_fe_rows_hash(fe, &lvh, &lvh2);
    const uint32_t si = ar_set_index(&k, lvh, lvh2, g + s_ga[AR_GSTRICT0]);
    /* Wave 53/57: unified per-frame d1_cap recording budget (covers fresh !p, probation confirm, AND miss_eq learn)
     * so 24-bone Mech landing / hit-blink bursts spread across 4-6 invisible 60 FPS frames instead of spiking 30-42 ms! */
    static uint32_t s_ar_fr_pass, s_ar_fr_cnt;
    if (pass != s_ar_fr_pass) { s_ar_fr_pass = pass; s_ar_fr_cnt = 0u; }
    extern uint64_t sa2v_frame_start_us __attribute__((weak));
    extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
    const int live_play = (g[0x0174AFFFu] == 1u);
#define AR_REC_OVER_BUDGET() (live_play && s_ar_fr_cnt >= 2u && (s_ar_fr_cnt >= 4u || (&sa2v_frame_start_us && sa2v_frame_start_us && &sa2v_plat_mono_us && (sa2v_plat_mono_us() - sa2v_frame_start_us) >= 7500u)))
    if (!s_set[si]) {
        if (AR_REC_OVER_BUDGET()) { st.gate[9]++; return 0; }
        s_set[si] = (ar_prog *)calloc(AR_WAYS, sizeof(ar_prog));
        for (unsigned tries = 0; !s_set[si] && tries < 8u; tries++) {
            if (!prog_reclaim_one(NULL)) break;
            s_set[si] = (ar_prog *)calloc(AR_WAYS, sizeof(ar_prog));
        }
        if (!s_set[si]) { st.pool++; return 0; }
    }
    ar_prog *lru, *p; int model_seen;
    p = find_way(si, s_set[si], &k, g, lvh, lvh2, &lru, &model_seen);
    if (p && p->dyn) { st.gate[9]++; return 0; }
    W.fresh = 0;
    if (!p) {
        if (AR_REC_OVER_BUDGET()) { st.gate[9]++; return 0; }
        /* Wave 47/51/52/76: only inspect [0x25EFFD0] when fl_now & 0x30 is set (fixes Mech Eggman/Tails unflagged negative acc[0] blocking ANIMRP!) */
        int cm_fade = 0;
        if ((fl_now & 0x30u) != 0u && !acc_decoupled) { float acc[4]; memcpy(acc, g + 0x025EFFD0u, 16);
          if (acc[0] < -0.001f) { st.gate[9]++; return 0; }
          if ((fl_now & 0x800u) &&
              ((acc[0] > 0.001f && acc[0] < 0.999f) ||
               acc[1] > 0.001f || acc[1] < -0.001f ||
               acc[2] > 0.001f || acc[2] < -0.001f ||
               acc[3] > 0.001f || acc[3] < -0.001f)) cm_fade = 1;
        }
        /* Wave 19/37/50/51: 2-hit admission filter whenever set is full, cm_fade active, or cache >= 192 progs / 6 MB */
        const uint64_t kh = ar_miss_hash(&k, lvh, lvh2, g + s_ga[AR_GSTRICT0]);
        ar_admit_t *ad = &s_admit[((uint32_t)(kh ^ (kh >> 32))) & 1023u];
        const int need_2hit = (cm_fade || lru->valid || s_nprog >= 192u || s_ar_bytes >= (AR_MAX_BYTES / 2u));
        if (ad->kh != kh || ad->model != k.model) {
            ad->model = k.model; ad->kh = kh; ad->last_pass = pass; ad->hits = 1u;
            if (need_2hit) return 0;
        } else {
            if (ad->hits < 255u) ad->hits++;
            ad->last_pass = pass;
        }
        /* Wave 51: protect BOTH served AND freshly-recorded entries (< 8 passes) from immediate eviction (fixes 8-Chao Race thrash!) */
        if (lru->valid && (uint32_t)(pass - lru->last_pass) < 8u) { st.gate[9]++; return 0; }
        if ((uint32_t)(pass - s_set_ev_f[si]) >= 120u) { s_set_ev[si] = 0; s_set_ev_f[si] = pass; }
        const int persist_ev = (ad->hits >= 4u && (!lru->valid || (uint32_t)(pass - lru->last_pass) >= 30u));
        if (lru->valid && s_set_ev[si] >= 3u && !persist_ev) { st.gate[9]++; return 0; }
        s_ar_fr_cnt++;
        st.miss_new++; p = lru; if (p->valid) { st.evict++; if (s_set_ev[si] < 0xFFFFu) s_set_ev[si]++; } p->valid = 0; p->conflicts = 0; p->last_pass = pass; W.fresh = 1;
    }
    p->stamp = ++s_stamp;
    if (!W.fresh) {
        const int eq = eq_ok(p, g);
        if (!eq) st.miss_eq++;
        if (eq && p->prob >= (uint32_t)sa2v_ar_prob && p->nd == n) {
            if (sa2v_anim_replay == 1 || sa2v_anim_replay == 3) {
                int used_v2 = 0;
                const int lost = replay(p, g, c, sa2v_anim_replay == 3, 0, &used_v2);
                *ecx = p->ecx; *edx = p->edx; memcpy((u8 *)state + AR_SW, p->sw, 2); memcpy((u8 *)state + AR_SWF, p->swf, 20);
                st.served++; st.sdraws += n; st.lost += (uint32_t)lost; p->served++; p->last_pass = pass;
                if (sa2v_anim_replay == 1) {
                    s_ar_last_prog = p; s_ar_last_pass = pass;
                    s_ar_last_w = w; s_ar_last_rs = rs; s_ar_last_xfl = k.xflags; s_ar_last_v2 = used_v2;
                    s_ar_last_lver = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u;
                    s_ar_last_cull = sk_cull;
                    memcpy(s_ar_last_wc, g + 0x01A55838u, 12);
                    memcpy(s_ar_last_acc, g + 0x025EFFD0u, 16);
                    s_ar_last_w360 = rd32(g + 0x0174B360u); s_ar_last_w2e0 = rd32(g + 0x026702E0u);
                } else {
                    s_ar_last_prog = NULL;
                }
                if (t_entry) { st.t_serve += now_ns() - t_entry; st.n_serve++; }
                return 1;
            }
            if (sa2v_anim_replay == 4) { W.tok = 4; W.t0 = now_ns(); return 4; }   /* timing (host): a call replay would serve, walked stock and timed alone (no record / compare) */
            if (sa2v_anim_replay == 2) {   /* verify: predict, then the stock walk is compared */
                if (!s_vst) s_vst = (sa2v_gfx_state *)malloc((AR_MAXD + 1u) * sizeof *s_vst);
                if (!s_vreg) s_vreg = (u8 *)malloc(vr_total());
                if (!s_tmp) s_tmp = (sa2v_d1_slots *)malloc((AR_MAXD + 2u) * sizeof *s_tmp);
                if (!s_vst || !s_vreg || !s_tmp) { st.pool++; return 0; }
                sa2v_d3d9_lbk_begin();
                sa2v_d3d9_d1_get(&s_tmp[0]);
                static sa2v_gfx_state v2s; const int v2v = sa2v_ar_v2 && s_mut != 1 && (p->v2 != 0 || (v2_prep(p, g), 1)) && p->v2 == 1;
                if (v2v) { v2s = *fe; st.v2ver++; }
                for (unsigned i = 0; i < n; i++) { put_draw(p, i, s_mut > 0); s_vst[i] = *fe; if (v2v) { v2_apply(p, i, &v2s, g); s_vst[i] = v2s; } }   /* (v2: the worker's strip state is what is compared) */
                if (v2v) { sa2v_d3d9_d1_put(&s_tmp[0]); put_post_all(p); } else put_draw(p, n, 0);   /* (v2: the end state is put from the call's state) */
                if (p->v2_acc_mode && p->v2_c66_last) {
                    float acc_v[4], c66_v[4]; memcpy(acc_v, g + 0x025EFFD0u, 16u);
                    ar_apply_acc(c66_v, p->v2_c66_base[p->v2_c66_last - 1u], acc_v, p->k.flags);
                    ar_put_c66(c66_v);
                }
                s_vst[n] = *fe;
                sa2v_d3d9_d1_put(&s_tmp[0]);
                uint32_t o = 0; for (unsigned i = 0; i < VR_N; i++) { const uint32_t b = vr_base(g, i); if (in_guest(b)) memcpy(s_vreg + o, g + b, VR[i].n); o += VR[i].n; }
                for (unsigned q = 0; q < AR_GW; q++) if (p->gdrv[q]) vput(s_vreg, g, s_ga[q], p->gpost[q]);
                if (p->v2_acc_mode && p->v2_c66_last) {
                    float acc_v[4], c66_v[4]; uint32_t wv[4]; memcpy(acc_v, g + 0x025EFFD0u, 16u);
                    ar_apply_acc(c66_v, p->v2_c66_base[p->v2_c66_last - 1u], acc_v, p->k.flags);
                    memcpy(wv, c66_v, 16u);
                    const uint32_t rs = rd32(g + 0x01A557BCu);
                    for (unsigned l = 0; l < 4u; l++) vput(s_vreg, g, rs + 0x308u + 4u * l, wv[l]);
                    if (p->k.flags & 0x10u) {
                        for (unsigned l = 0; l < 4u; l++) {
                            float af = acc_v[l]; if (af > 1.0f) af = 1.0f; else if (af < 0.0f) af = 0.0f;
                            uint32_t aw; memcpy(&aw, &af, 4u);
                            vput(s_vreg, g, 0x025EFFD0u + 4u * l, aw);
                        }
                    }
                }
                {   /* the hook's words after the last strip */
                    uint32_t off = rd32(g + 0x01933F0Cu), fmt = 0, decl = 0;
                    for (unsigned i = 0; i < n; i++) { uint32_t list, cw, uv16, nx; uint8_t sk = 0, ss = 32u; sa2v_ncx_ar_strip_ex(c, i, &list, &cw, &uv16, &nx, &sk, &ss); fmt = rd32(g + (sk >= 2u ? 0x0174F7F0u : sk == 1u ? (uv16 ? 0x0174F800u : 0x0174F804u) : (uv16 ? 0x0174F80Cu : 0x0174F810u))); decl = rd32(g + fmt + 0x1Cu); off += nx * (uint32_t)ss; }
                    vput(s_vreg, g, 0x01933F0Cu, off);
                    vput(s_vreg, g, 0x0174F7E8u, fmt); vput(s_vreg, g, w + 0x60u, decl); vput(s_vreg, g, w + 0x64u, 0);
                    for (uint32_t a = 0x01933EFCu; a <= 0x01933F14u; a += 4u) if (a != 0x01933F0Cu) vput(s_vreg, g, a, 0);
                    W.f0c0 = rd32(g + 0x01933F0Cu);
                }
                W.tok = 3; W.p = p; W.n = n; W.ncap = 0; W.c = c; W.vbad = 0; W.draws0 = sa2v_d3d9_nce_draw_count();
                sa2v_ar_cap_fn = ar_cap;
                W.t0 = now_ns();
                return 3;
            }
        }
        if (AR_REC_OVER_BUDGET()) { st.gate[9]++; return 0; }
        s_ar_fr_cnt++;
        if (p->nd != n) { W.fresh = 1; p->valid = 0; }
    }
#undef AR_REC_OVER_BUDGET
    /* stock walk, recorded (new program, or learning / probation of an existing one) */
    if (!s_tmp) s_tmp = (sa2v_d1_slots *)malloc((AR_MAXD + 2u) * sizeof *s_tmp);
    if (!s_tmp) { st.pool++; return 0; }
    sa2v_d3d9_d1_get(&s_tmp[0]);
    for (unsigned q = 0; q < AR_GW; q++) W.gpre[q] = rd32(g + s_ga[q]);
    if (W.fresh) p->k = k;
    W.tok = 2; W.p = p; W.n = n; W.ncap = 0; W.c = c; W.draws0 = sa2v_d3d9_nce_draw_count();
    W.lvh = lvh; W.lvh2 = lvh2; W.pass = pass;
    sa2v_ar_cap_fn = ar_cap;
#if !defined(__arm__) && !defined(__vita__)
    cen_begin(g);
#endif
    W.t0 =
#if defined(__arm__)
        (sa2v_anim_replay == 4) ? now_ns() : 0ull;
#else
        now_ns();
#endif
    return 2;
}
/* Wave 14: serve-only fast path for sa2v_n2_42d500_fast (never opens record mode; returns 1 iff served, else 0 cleanly) */
int sa2v_ar_try_serve(void *state, uint8_t *g, uint32_t model, uint32_t *ecx, uint32_t *edx) {
    if (sa2v_anim_replay != 1 || !s_init || !s_nprog) return 0;
    if (!sa2v_ar_prob) sa2v_ar_prob = 1;   /* Wave 56: 1-pass confirmation (was 2) halves 24-bone Mech landing & hit-blink warmup bursts (0 conflicts / 0 vbad) */
    ncx_ctx *c = sa2v_ncx_top;
    const unsigned n = sa2v_ncx_ar_nstrip(c);
    if (n < 1u || n > AR_MAXD) return 0;
    if (g[0x01A5570Au] || rd32(g + 0x01933F04u)) return 0;
    if (sa2v_d1_cap || sa2v_ar_cap_fn) return 0;
    { extern uint32_t sa2v_fr_anim_cur __attribute__((weak)); if (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) return 0; }
    const uint16_t cur_lv = (uint16_t)rd16(g + 0x01934B70u);
    if (__builtin_expect(cur_lv != s_ar_lv, 0)) return 0;
    const uint32_t tl_slot = rd32(g + 0x02670544u);
    const uint32_t tl = tl_slot ? rd32(g + tl_slot + 0x20u) : 0u;
    const uint32_t sk_cull = (&sa2v_cnk_strip_hook && sa2v_cnk_strip_hook && sa2v_skins_cull_key) ? sa2v_skins_cull_key(g, tl) : 0u;
    if (&sa2v_cnk_strip_hook && sa2v_cnk_strip_hook &&
        (sk_cull == 0xFFFFFFFFu || (!(&sa2v_d3d9_set_rs_direct != NULL) && (sa2v_skins_cull_match ? sa2v_skins_cull_match(g, tl) : (!sa2v_skins_hook_idle || !sa2v_skins_hook_idle(g)))))) return 0;
    const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    const unsigned xfl = sa2v_ncx_ar_flags(c);
    const uint32_t pass = rd32(g + 0x0174B03Cu);
    const uint32_t flags_now = rd32(g + 0x025F02D8u), b6dc_now = rd32(g + 0x019346DCu);
    const uint32_t lver_now = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u;
    uint32_t wc_now[3], acc_now[4]; memcpy(wc_now, g + 0x01A55838u, 12);
    if ((flags_now & 0x30u) != 0u) memcpy(acc_now, g + 0x025EFFD0u, 16); else memset(acc_now, 0, 16);
    const uint32_t w360_now = rd32(g + 0x0174B360u), w2e0_now = rd32(g + 0x026702E0u);
    /* Wave 17/21B/23/36: consecutive-call chain across bones AND f29 props (check cp->k.wc per link so 0x42E660/0x42E6C0 pre-write 0xFFFFFFFF chains!) */
    const int can_chain = (s_ar_last_prog != NULL &&
                           &sa2v_d3d9_ar_chain_clean && sa2v_d3d9_ar_chain_clean() &&
                           ((xfl & 1u) || (!(s_ar_last_xfl & 1u) && !sa2v_dlo_pend)) &&
                           s_ar_last_w == w && s_ar_last_rs == rs &&
                           s_ar_last_pass == pass && s_ar_last_lver == lver_now && s_ar_last_cull == sk_cull &&
                           s_ar_last_w360 == w360_now && s_ar_last_w2e0 == w2e0_now &&
                           s_ar_last_acc[0] == acc_now[0] && s_ar_last_acc[1] == acc_now[1] &&
                           s_ar_last_acc[2] == acc_now[2] && s_ar_last_acc[3] == acc_now[3]);
    int no_tid_now = 0;
    const int bypass_phc_now = ((flags_now & 0x30u) != 0u);
    const uint32_t ph_now = plist_mat_hash(g, rd32(g + model + 4u), pass, bypass_phc_now, &no_tid_now);
    const uint32_t th_now = no_tid_now ? 1u : texl_hash(g, tl, pass);
    if (can_chain && ph_now && th_now) {
        for (unsigned ci = 0; ci < 4u; ci++) {
            if (s_ar_last_prog->ch[ci].gen == s_ar_chain_gen && s_ar_last_prog->ch[ci].model == model &&
                s_ar_last_prog->ch[ci].tl == th_now && s_ar_last_prog->ch[ci].flags == flags_now &&
                s_ar_last_prog->ch[ci].b6dc == b6dc_now && s_ar_last_prog->ch[ci].xfl == xfl &&
                s_ar_last_prog->ch[ci].nst == n) {
                ar_prog *cp = s_ar_last_prog->ch[ci].next;
                if (cp && cp->valid && !cp->dyn && cp->prob >= (uint32_t)sa2v_ar_prob && cp->nd == n &&
                    cp->k.wc[0] == wc_now[0] && cp->k.wc[1] == wc_now[1] && cp->k.wc[2] == wc_now[2] &&
                    cp->k.ph == ph_now && cp->k.th == th_now) {
                    if (ar_geq_check(cp, g, 0)) {
                        const int skip_post = (cp->v2_clean_post && s_ar_last_v2 && cp == s_ar_last_prog);
                        int used_v2 = 0;
                        cp->stamp = ++s_stamp;
                        st.calls++;
                        const int lost = replay(cp, g, c, 0, skip_post, &used_v2);
                        *ecx = cp->ecx; *edx = cp->edx; memcpy((u8 *)state + AR_SW, cp->sw, 2); memcpy((u8 *)state + AR_SWF, cp->swf, 20);
                        st.served++; st.sdraws += n; st.lost += (uint32_t)lost; cp->served++; cp->last_pass = pass;
                        s_ar_last_prog = cp; s_ar_last_xfl = xfl; s_ar_last_v2 = used_v2;
                        s_ar_last_lver = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u;
                        memcpy(s_ar_last_wc, g + 0x01A55838u, 12);
                        memcpy(s_ar_last_acc, g + 0x025EFFD0u, 16);
                        s_ar_last_w360 = rd32(g + 0x0174B360u); s_ar_last_w2e0 = rd32(g + 0x026702E0u);
                        return 1;
                    }
                }
            }
        }
    }
    if (!in_guest(w) || rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !ga_fill(rs, w)) return 0;
    const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state();
    if (!fe) return 0;
    if (!(xfl & 1u)) {
        if (__builtin_expect(sa2v_dlo_pend, 0)) {
            extern int sa2v_dlo_pending_is_id(void) __attribute__((weak));
            if (&sa2v_dlo_pending_is_id && !sa2v_dlo_pending_is_id()) return 0;
            SA2V_DLO_FLUSH(__LINE__);
        }
        static const uint32_t id16[16] = { 0x3F800000u, 0, 0, 0,  0, 0x3F800000u, 0, 0,  0, 0, 0x3F800000u, 0,  0, 0, 0, 0x3F800000u };
        if (!ar_eq_u32(fe->vsf[0], id16, 16u)) return 0;
        const uint32_t *v12 = (const uint32_t *)(const void *)fe->vsf[12];
        if (((v12[0] ^ 0x3F800000u) | v12[1] | v12[2] | v12[4] | (v12[5] ^ 0x3F800000u) | v12[6] | v12[8] | v12[9] | (v12[10] ^ 0x3F800000u)) != 0u) return 0;
    }
    ar_key k;
    const int acc_decoupled_now = ar_acc_decouple_ok(g, model, flags_now, n, NULL, NULL, NULL, NULL);
    k.model = model; k.texl = 0u; k.flags = flags_now;
    if ((flags_now & 0x30u) == 0u || acc_decoupled_now) memset(k.acc, 0, 16); else memcpy(k.acc, acc_now, 16);
    k.b6dc = b6dc_now; k.w360 = rd32(g + 0x0174B360u); k.w2e0 = rd32(g + 0x026702E0u);
    k.f004 = rd32(g + 0x008AF004u); k.ffd4 = rd32(g + 0x0165DFD4u); memcpy(k.wc, wc_now, 12);
    k.rs = rs; k.dev = w;
    k.ph = ph_now; k.th = th_now;
    k.fmt0 = rd32(g + ((xfl & 2u) ? 0x0174F800u : 0x0174F80Cu));
    k.fmt1 = rd32(g + ((xfl & 2u) ? 0x0174F804u : 0x0174F810u));
    k.fmt2 = (xfl & 4u) ? rd32(g + 0x0174F7F0u) : 0u;
    k.nst = n; k.xflags = xfl; k.cull = sk_cull;
    if (!k.ph || !k.th || !in_guest(k.fmt0) || !in_guest(k.fmt1) || ((xfl & 4u) && !in_guest(k.fmt2))) return 0;
    uint64_t lvh = 0, lvh2 = 0;
    ar_fe_rows_hash(fe, &lvh, &lvh2);
    const uint32_t si = ar_set_index(&k, lvh, lvh2, g + s_ga[AR_GSTRICT0]);
    if (!s_set[si]) return 0;
    ar_prog *lru, *p; int model_seen;
    p = find_way(si, s_set[si], &k, g, lvh, lvh2, &lru, &model_seen);
    if (!p || p->dyn || p->prob < (uint32_t)sa2v_ar_prob || p->nd != n) return 0;
    if (!eq_ok(p, g)) return 0;
    if (can_chain) {
        int dup = 0;
        for (unsigned ci = 0; ci < 4u; ci++) if (s_ar_last_prog->ch[ci].gen == s_ar_chain_gen && s_ar_last_prog->ch[ci].next == p &&
            s_ar_last_prog->ch[ci].model == model && s_ar_last_prog->ch[ci].tl == th_now && s_ar_last_prog->ch[ci].xfl == xfl) { dup = 1; break; }
        if (!dup) {
            s_ar_last_prog->ch[3] = s_ar_last_prog->ch[2];
            s_ar_last_prog->ch[2] = s_ar_last_prog->ch[1];
            s_ar_last_prog->ch[1] = s_ar_last_prog->ch[0];
            s_ar_last_prog->ch[0].model = model; s_ar_last_prog->ch[0].tl = th_now; s_ar_last_prog->ch[0].flags = flags_now;
            s_ar_last_prog->ch[0].b6dc = b6dc_now; s_ar_last_prog->ch[0].xfl = xfl; s_ar_last_prog->ch[0].nst = n;
            s_ar_last_prog->ch[0].gen = s_ar_chain_gen; s_ar_last_prog->ch[0].next = p;
        }
    }
    p->stamp = ++s_stamp;
    st.calls++;
    int used_v2 = 0;
    const int lost = replay(p, g, c, 0, 0, &used_v2);
    *ecx = p->ecx; *edx = p->edx; memcpy((u8 *)state + AR_SW, p->sw, 2); memcpy((u8 *)state + AR_SWF, p->swf, 20);
    st.served++; st.sdraws += n; st.lost += (uint32_t)lost; p->served++; p->last_pass = pass;
    s_ar_last_prog = p; s_ar_last_pass = pass; s_ar_last_w = w; s_ar_last_rs = rs;
    s_ar_last_lver = &sa2v_d3d9_nce_lver ? sa2v_d3d9_nce_lver : 0u;
    s_ar_last_cull = sk_cull; s_ar_last_xfl = xfl; s_ar_last_v2 = used_v2;
    memcpy(s_ar_last_wc, g + 0x01A55838u, 12);
    memcpy(s_ar_last_acc, g + 0x025EFFD0u, 16);
    s_ar_last_w360 = rd32(g + 0x0174B360u); s_ar_last_w2e0 = rd32(g + 0x026702E0u);
    return 1;
}
static void ar_cap(void) {
    const unsigned i = W.ncap++;
    if (i >= W.n) return;
    if (W.tok == 2) sa2v_d3d9_d1_get(&s_tmp[1u + i]);
    else { sa2v_d3d9_lbk_begin(); vcmp(&s_vst[i], sa2v_d3d9_lbk_state(), i); }
}
void sa2v_ar_end(void *state, uint8_t *g, int tok, uint32_t esp, uint32_t ecx, uint32_t edx) {
    sa2v_ar_cap_fn = NULL;
    if (tok == 4) { st.t_plain += now_ns() - W.t0; st.n_plain++; return; }
    if (W.t0) { st.t_stock += now_ns() - W.t0; st.n_stock++; }
    ar_prog *p = W.p; ncx_ctx *c = W.c;
    const unsigned n = W.n;
    const uint32_t dd = sa2v_d3d9_nce_draw_count() - W.draws0;
    const int ok = c == sa2v_ncx_top && c && !c->failed && c->k == n && W.ncap == n && dd == n;
    u8 rg[32]; wr32(rg, ecx); wr32(rg + 4, edx); memcpy(rg + 8, (const u8 *)state + AR_SW, 2); memcpy(rg + 10, (const u8 *)state + AR_SWF, 20);
#if !defined(__arm__) && !defined(__vita__)
    if (tok == 2) cen_end(g, esp);
#else
    (void)esp;
#endif
    if (tok == 3) {
        if (!ok) { st.vbad++; st.vbad_why[7]++; p->prob = 0; return; }
        sa2v_d3d9_lbk_begin(); vcmp(&s_vst[n], sa2v_d3d9_lbk_state(), n);
        uint32_t o = 0;
        for (unsigned i = 0; i < VR_N; i++) {
            const uint32_t b = vr_base(g, i);
            if (in_guest(b) && memcmp(s_vreg + o, g + b, VR[i].n)) for (uint32_t q = 0; q + 4u <= VR[i].n; q += 4u) if (memcmp(s_vreg + o + q, g + b + q, 4)) { vnote(7, "guest %08x predicted %08x stock %08x", b + q, rd32(s_vreg + o + q), rd32(g + b + q)); break; }
            o += VR[i].n;
        }
        u8 pr[30]; reg_pack(pr, p);
        if (!reg_eq(rg, pr)) {
            uint32_t fm = 0; for (unsigned q = 0; q < 20u; q++) if (rg[10u + q] != p->swf[q]) fm |= 1u << q;
            vnote(6, "registers edx %08x/%08x sw/swf-mask %08x", p->edx, rd32(rg + 4), (uint32_t)(memcmp(rg + 8, p->sw, 2) != 0) << 31 | fm);
        }
        if (W.vbad) { st.vbad++; for (unsigned b = 0; b < 8; b++) if (W.vbad >> b & 1u) st.vbad_why[b]++; p->prob = 0; p->valid = 0; } else st.vok++;
        return;
    }
    if (!ok) {
#if !defined(__arm__) && !defined(__vita__)
        { static int nd_; if (nd_++ < 5) fprintf(stderr, "ARDBG rec_fail model %08x n %u k %u ncap %u failed %d draws %u top %p c %p\n", p->k.model, n, c ? c->k : 0u, W.ncap, c ? c->failed : -1, sa2v_d3d9_nce_draw_count() - W.draws0, (void *)sa2v_ncx_top, (void *)c); }
#endif
        st.rec_fail[c && c->failed ? 0 : W.ncap != n ? 1 : 2]++; if (W.fresh) p->valid = 0; return; }
    sa2v_d3d9_d1_get(&s_tmp[n + 1u]);
    uint32_t gpost[AR_GW]; for (unsigned q = 0; q < AR_GW; q++) gpost[q] = rd32(g + s_ga[q]);
    if (W.fresh || !p->valid) {
        if (!prog_alloc(p, n)) { st.pool++; p->valid = 0; return; }
        const ar_key k = p->k; prog_fresh(p, &k, g, s_tmp, W.gpre, gpost, rg, W.lvh, W.lvh2, W.pass); st.rec++;
        return;
    }
    int learnt = 0;
    /* Wave 51: when prog_merge succeeds with zero conflict on an already-served program (p->served > 0), it only widened untouched pass-through masks — keep p->prob >= sa2v_ar_prob instead of resetting to 0 (stops 4-frame Mech Boss hit-blink stock-walk cascades!). */
    if (prog_merge(p, s_tmp, W.gpre, gpost, rg, &learnt)) {
        if (learnt) {
            st.learn++;
            if (p->served > 0u) { if (p->prob < (uint32_t)sa2v_ar_prob) p->prob = (uint32_t)sa2v_ar_prob; }
            else p->prob = (p->learned > 0u && sa2v_ar_prob > 1) ? (uint32_t)(sa2v_ar_prob - 1) : 0u;
            p->learned++;
            p->last_pass = W.pass;
        } else { st.confirm++; p->prob++; p->last_pass = W.pass; }
        return;
    }
    st.conflict++;
    if (++p->conflicts >= 4u) { p->dyn = 1; st.dyn++; return; }
    const ar_key k = p->k; prog_fresh(p, &k, g, s_tmp, W.gpre, gpost, rg, W.lvh, W.lvh2, W.pass); st.rec++;
}
void sa2v_ar_dump(void (*sink)(const char *)) {
    if (!sa2v_anim_replay && !st.calls) return;
    char b[900];
    const double us_stock = st.n_stock ? (double)st.t_stock / 1000.0 / (double)st.n_stock : 0.0, us_serve = st.n_serve ? (double)st.t_serve / 1000.0 / (double)st.n_serve : 0.0;
    snprintf(b, sizeof b, "ANIMRP mode %d prob %d: calls %u gates [nostrip %u big %u dlcache %u cap %u skinhook %u dev %u fe %u ident %u key %u dyn %u] | programs %u rec %u learn %u confirm %u conflict %u dyn %u"
             " | miss new %u eq %u evict %u pool %u rec_fail [%u %u %u] | served %u draws %u lost %u | verify ok %u bad %u [rs %u ss %u tex %u shd %u vs %u ps %u reg %u guest %u] mut %u census %u"
             " | us/call stock-walk %.2f replay %.2f servable-walk %.2f (%llu)",
             sa2v_anim_replay, sa2v_ar_prob, st.calls, st.gate[0], st.gate[1], st.gate[2], st.gate[3], st.gate[4], st.gate[5], st.gate[6], st.gate[7], st.gate[8], st.gate[9],
             s_nprog, st.rec, st.learn, st.confirm, st.conflict, st.dyn, st.miss_new, st.miss_eq, st.evict, st.pool, st.rec_fail[0], st.rec_fail[1], st.rec_fail[2],
             st.served, st.sdraws, st.lost, st.vok, st.vbad, st.vbad_why[0], st.vbad_why[1], st.vbad_why[2], st.vbad_why[3], st.vbad_why[4], st.vbad_why[5], st.vbad_why[6], st.vbad_why[7], st.mut, st.census,
             us_stock, us_serve, st.n_plain ? (double)st.t_plain / 1000.0 / (double)st.n_plain : 0.0, (unsigned long long)st.n_plain);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    if (sa2v_ar_v2) {
        snprintf(b, sizeof b, "ANIMRP v2: verified calls %u | runs %llu items %llu defs %llu fallback %llu refused %llu | not eligible [decl %llu proj %llu lanes %llu regs %llu shader %llu c140 %llu v2_ok %llu blk %llu]",
                 st.v2ver, (unsigned long long)s_v2st.runs, (unsigned long long)s_v2st.items, (unsigned long long)s_v2st.defs, (unsigned long long)s_v2st.fallback, (unsigned long long)s_v2st.refused,
                 (unsigned long long)s_v2st.why[0], (unsigned long long)s_v2st.why[1], (unsigned long long)s_v2st.why[2], (unsigned long long)s_v2st.why[3], (unsigned long long)s_v2st.why[4],
                 (unsigned long long)s_v2st.why[5], (unsigned long long)s_v2st.why[6], (unsigned long long)s_v2st.why[7]);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    for (unsigned i = 0; i < s_nvmsg; i++) { snprintf(b, sizeof b, "ANIMRPV %s", s_vmsg[i]); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
#if !defined(__arm__) && !defined(__vita__)
    if (!sink && getenv("SA2V_AR_LIST")) for (unsigned i = 0; i < AR_SETS; i++) if (s_set[i]) for (unsigned w = 0; w < AR_WAYS; w++) { const ar_prog *p = &s_set[i][w];
        if (p->valid) fprintf(stderr, "ARPROG model %08x texl %08x strips %u served %u prob %u\n", p->k.model, p->k.texl, p->nd, p->served, p->prob); }   /* host: the programs (probation pokes pick a texlist from here) */
    if (!sink && s_cen > 0) for (uint32_t i = 0; i < s_cn; i++) fprintf(stderr, "ARCEN %08x n %u first %08x->%08x\n", s_ct[i].a, s_ct[i].n, s_ct[i].v0, s_ct[i].v1);
#endif
    (void)s_vfirst;
}
#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void ar_env2(void) { const char *e; if ((e = getenv("SA2V_AR_MUT"))) s_mut = atoi(e); if ((e = getenv("SA2V_AR_CENSUS"))) s_cen = atoi(e); }
#endif
