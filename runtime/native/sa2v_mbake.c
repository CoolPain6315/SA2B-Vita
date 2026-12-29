/* sa2v_mbake.c: model bake / replay of the GC model draw 0x42BED0 (ce60-mbake, docs/MBAKE_DESIGN_20261205.md s.4, s.9, s.10).
 * run.cfg mbake= (host env SA2V_MBAKE): 0 off (default: one load + branch at the hook in body_42b5a0), 1 bake + replay, 2 verify (stock drawn,
 * every baked call compared with what the replay would have done), 3 census only (sample + classify, never replay).
 * run.cfg mbake_land= (SA2V_MBAKE_LAND): 1 = also the stock-land calls (class 3) the land bake leaves stock (not lit, rejected, land bake off);
 * never an entry the land bake has baked or is sampling (its tap is set then). Default 0.
 *
 * CAPTURE: per entry (caller class, model) a few calls run through the whole-call record of the packet build (sa2v_pkt_whole_42bed0: every guest
 * write / stamp / copy / COM call in program order, every input word) with the front end's draw tap on (every draw's resolved state) and the
 * pending dl_obj upload peeked (its 12 registers computed as the flush will). Records must agree: inputs (address, value), ops, exit registers.
 * CLASSIFY (from the record, not from values): walking the ops in program order gives, before each draw, the front-end items the call has set
 * (wrapper cache writes + COM setters): render states, samplers, textures, declaration, stream 0, shaders, constants. A constant's last writer is
 *   the dl_obj flush (VS c0-3 / PS c100-103 / VS c12-15: ROW, the worker computes them from the matrix: header flag SA2V_V2H_MTX),
 *   a Set*ShaderConstantF whose source bytes the call wrote first (STATIC: a function of the checked inputs),
 *   a Set*ShaderConstantF whose source the call never writes (GUEST: read live at replay into a header row 8-15), else REJECT.
 * Everything else is STATIC (a function of the inputs); every sample checks the classification against the tapped values.
 * REPLAY (mbake=1): inputs checked (one compare per word), then one v2 run (worker draws on a scratch copy of its state, blocks in v2 indices
 * 160..223), the guest writes replayed, the front end's exit state set through its setters; the pending dl_obj upload is marked taken (its late
 * flush = the registers the stock flush made). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_packet_engine.h"
#include "sa2v_d3d9.h"
#if defined(__arm__)
#  include "offsets_vita.h"
#  define MB_CW VITA_FPU_CW
#  define MB_EAX VITA_EAX
#  define MB_ECX VITA_ECX
#  define MB_EDX VITA_EDX
#  define MB_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define MB_CW HOST_FPU_CW
#  define MB_EAX HOST_EAX
#  define MB_ECX HOST_ECX
#  define MB_EDX HOST_EDX
#  define MB_ESP HOST_ESP
#endif
#if !defined(__vita__)
void sa2v_mbake_host_tick(void);
#endif

int sa2v_mbake;            /* run.cfg mbake= / SA2V_MBAKE */
int sa2v_mbake_land;       /* run.cfg mbake_land= / SA2V_MBAKE_LAND */
int sa2v_mbake_h2 = 1;     /* run.cfg mbake_h2= / SA2V_MBAKE_H2: 1 = also the second caller, 0x42D8E0's call [0x1934764] at 0x42D9B4 (0x42B530 -> 0x42DC20 tree walk
                            * -> 0x42B580 -> 0x42D790 batch of 10 -> 0x42D8E0), hooked at sub_42bed0's entry (sa2v_chunkdraw.c), class MB_CLS_H2 */
int sa2v_mbake_split;      /* run.cfg mbake_split= / SA2V_MBAKE_SPLIT (docs/MBAKE_INPUTS_20261210.md s.6): 0 = every input checked at every replay (default),
                            * 1 = L words per call + the shared S table once per frame, 2 = 1 and also the full check (counted: MBAKE split line; replays need both) */
int sa2v_mbake_mut;        /* host tests (SA2V_MBAKE_MUT): 1 = one GUEST row byte flipped, 2 = the first exit render state written wrong (value ^ 1; dropping it was equivalent), 3 = one guest write dropped, 4 = the dl_obj upload not taken */
extern int sa2v_mbk_rec;   /* 1 = the next 0x42BED0 call runs the whole-call record (sub_42bed0, sa2v_chunkdraw.c), which sets 2 and sa2v_mbk_cap */
extern const void *sa2v_mbk_cap;   /* (both defined in sa2v_chunkdraw.c) */
__attribute__((weak)) uint32_t cdw_map_epoch = 1;   /* sa2v_chunkdraw.c's (SA2V_HAVE_CDX_41C150: the Vita); the host harness has none */
extern int sa2v_land_bake; extern unsigned sa2v_lbk_cur_st;   /* sa2v_landbake.c */
extern void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
extern void (*sa2v_d3d9_mbk_destroy_hook)(uint32_t id);
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
struct sa2v_d3d9 *sa2v_d3d9_lbk_dev(void);
uint32_t sa2v_d3d9_lbk_resgen(void);
uint32_t sa2v_d3d9_lbk_devgen(void);
const uint8_t *sa2v_d3d9_lbk_vb_bytes(uint32_t id, uint32_t *bytes, uint32_t *wgen);
uint32_t sa2v_cdw_nd_sig_at(uint32_t i);   /* sa2v_packet.c's chunkdraw build */
#define MB_HAVE_NDSIG 1   /* sa2v_chunkdraw.c: a node-table entry's state word */
void sa2v_d3d9_lbk_set_shader_id(int ps, uint32_t id);
int sa2v_d3d9_mbk_ok(void);
int sa2v_d3d9_mbk_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it);
int sa2v_d3d9_v2_def(uint32_t kind, uint32_t idx, const void *data, uint32_t bytes);
int sa2v_dlo_mbk(uint32_t m[16], uint32_t fbm[16], int *p24, int commit);
void sa2v_dlo_regs(const uint32_t m[16], int p24, const uint32_t fbm[16], uint32_t t1[16], uint32_t t2[16]);

#define MB_ENT 2048u
#define MB_NS 3u                   /* samples per entry */
#define MB_GAP 7u                  /* calls between two samples */
#define MB_DR 32u                  /* draws per call */
/* GUEST rows a run's draws can use: header rows 8..15 when the call takes the dl_obj upload (rows 0..7 = the SA2V_V2H_MTX matrix rows), else 0..15 */
#define MB_CLS_H2 0x80000000u       /* the second hook's caller class bit (body_42b5a0's are 0..4); | 0x42BED0's entry ESP: entries per stack depth
                                    * (0x42D8E0 runs at the tree walk's depth; a bake replays only at its own ESP, MBF_E) */
#define MB_RA_H2 0x0042D9BAu        /* its return address (0x42D8E0, after call [0x1934764]) */
#define MB_GB(b) ((b)->has_flush ? 8u : 0u)
#define MB_GS 16u                  /* GUEST sources per call (draws + exit) */
#define MB_VB 16u                  /* vertex buffers per call (4 refused most CE objhelp calls) */
#define MB_ND_MAX PK_ND_MAX
#define MB_V2_LO 160u              /* v2 block indices of the model bake: 160..223 (coordinator, 2026-12-05) */
#define MB_V2_N 64u
#define MB_FC 0x01A5578Cu          /* the frame counter (node stamps) */
enum { MBS_NEW = 0, MBS_SAMP, MBS_OK, MBS_REJ };
enum { MBR_NONE = 0, MBR_REFUSED, MBR_NIN, MBR_INADDR, MBR_INVAL, MBR_NOPS, MBR_OPADDR, MBR_OPVAL, MBR_NCALLS, MBR_CALLM, MBR_CALLARG, MBR_REGS, MBR_MEM,
       MBR_DRAWS, MBR_DRAWK, MBR_CACHE, MBR_STAGE, MBR_CREG, MBR_GSRC, MBR_ROWV, MBR_GUESTV, MBR_BAKE, MBR_NOPEND, MBR_TABLE, MBR_ADDR, MBR_CW, MBR_E, MBR_ND, MBR_N };
static const char *const mbr_name[MBR_N] = { "-", "record refused", "input count", "input address", "input value", "op count", "op address", "op value",
                                             "call count", "COM method", "call argument", "exit registers", "memory", "draw count / sequence", "draw kind",
                                             "unknown wrapper cache word", "stage / stream", "too many constants", "constant source", "ROW value",
                                             "GUEST value", "bake differs", "no pending upload", "tables full", "address >= 0x08000000", "x87 control word", "stack depth", "node table entries" };
/* replay fallbacks (per call) */
enum { MBF_TAP = 0, MBF_V2, MBF_EPOCH, MBF_IN, MBF_PEND, MBF_INH, MBF_VB, MBF_DEF, MBF_BATCH, MBF_GEN, MBF_E, MBF_ND, MBF_GK, MBF_N };
static const char *const mbf_name[MBF_N] = { "tap busy", "v2 refused", "cache epoch", "inputs", "no upload", "inherited state", "vertex data", "block def", "batch", "x87 control word", "stack depth", "node table", "guest constant" };

typedef struct { uint16_t r; uint32_t v; } mb_rsv;
typedef struct { uint8_t st, ty; uint16_t pad; uint32_t v; } mb_ssv;
typedef struct { uint8_t ps, kind, n, pad; uint16_t start; uint16_t vi; uint32_t src; } mb_xc;   /* exit constants: kind 0 = values e->xf[vi..], 1 = GUEST rows vi.. */
/* a GUEST source: 16 bytes at src read live BEFORE the replayed writes (= as the stock Set*ShaderConstantF read them), except the bytes in mask, which
 * the call wrote before that call (sb: a function of the checked inputs) */
typedef struct { uint32_t src; uint16_t mask, pad; uint8_t sb[16]; } mb_gs;
/* a checked GUEST constant (when the header rows run out): baked as the value the sample read, valid while the guest bytes it read from memory
 * (gm: the bytes the call had not written before that call) still hold v; checked with the inputs (mb_ready, MBF_GK) */
typedef struct { uint32_t src; uint16_t gm, pad; uint8_t v[16]; } mb_gk;
#define MB_GK 16u
typedef struct {                   /* a baked call (one allocation) */
    uint32_t nd, has_flush, ngs, nhr; mb_gs gs[MB_GS];
    uint32_t ngk; mb_gk gk[MB_GK];
    uint32_t chk; uint32_t cvs, cps, cdecl, cvb, coff, cstride;     /* inherited checks: 1 vs 2 ps 4 decl 8 stream 0 */
    uint32_t nvb, vb[MB_VB], vwg[MB_VB];
    uint32_t xmisc; uint32_t xvs, xps, xdecl, xvb, xoff, xstride;    /* exit: 1 vs 2 ps 4 decl 8 stream 0 */
    uint32_t nxrs, nxss, nxtex, nxc, nxf;
    mb_rsv *xrs; mb_ssv *xss; uint32_t (*xtex)[2]; mb_xc *xc; float (*xf)[4];
    sa2v_v2_item *it; uint16_t (*blk)[3];
} mb_bake;
typedef struct {
    uint32_t model, cls, calls, next, epoch, E;
    uint8_t state, why, ns, pad, warm, has_cw, pad2[2];
    uint16_t cw, pad3;
    uint32_t nin, nops, ncalls, regs[3];
    uint32_t nnd, nd_i[MB_ND_MAX], nd_sig[MB_ND_MAX];   /* the chunkdraw node-table entries the draws came from, and their state words (inputs) */
    uint64_t bh;                   /* the classification hash of the first sample */
    pk_word *in, *ops; pk_call *calls_;
    mb_bake *bk;
    uint8_t *olast;                /* verify: 1 = the last write of its address */
    uint32_t sg, pfr, nl;          /* mbake_split: the split generation its L list was made at (0 = none), the frame serial + 1 of its first passed full check, L words */
    pk_word *lw;                   /* mbake_split: the inputs checked at every call (L); the others are in the shared table, checked once per frame */
} mb_ent;
static mb_ent *mbt; static unsigned mb_n;
static struct { uint64_t calls, samples, refused[PKR_N], rej[MBR_N], ok, ok_calls, replays, rdraws, fb[MBF_N], skip_cls, skip_tap, skip_land, nopend,
                v_calls, v_bad, v_draw, v_dstate, v_vsf, v_psf, v_rs, v_ss, v_tex, v_misc, v_exit, v_ops, v_regs, v_nd, defs, flushes, slot_miss, v_late; } MS;
#define MV_N 4096u
static struct { uint32_t a, n; uint8_t k; } mv[MV_N]; static unsigned mv_n;
static void mv_note(int k, uint32_t a) {
    for (unsigned i = 0; i < mv_n; i++) if (mv[i].a == a && mv[i].k == k) { mv[i].n++; return; }
    if (mv_n < MV_N) { mv[mv_n].a = a; mv[mv_n].k = (uint8_t)k; mv[mv_n].n = 1; mv_n++; }
}
static mb_ent *mb_find(uint32_t model, uint32_t cls) {
    if (!mbt) { mbt = calloc(MB_ENT, sizeof *mbt); if (!mbt) return NULL; }
    uint32_t h = ((model >> 2) * 2654435761u ^ cls * 0x9E37u) & (MB_ENT - 1u);
    for (unsigned k = 0; k < 32u; k++, h = (h + 1u) & (MB_ENT - 1u)) {
        mb_ent *e = &mbt[h];
        if (e->model == model && e->cls == cls) return e;
        if (!e->model) { if (mb_n >= MB_ENT * 3u / 4u) return NULL; e->model = model; e->cls = cls; mb_n++; return e; }
    }
    return NULL;
}
static inline uint32_t rd32g(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
/* stack-relative normalization: addresses in [E - 32 KB, E + 64) (0x42BED0's frame, its argument) become E-relative with bit 27 set
 * (guest addresses at or above 0x08000000 are refused at record time, so the bit is free) */
static uint32_t mb_E;
/* (2026-12-05: addresses stay absolute; the guest window reaches 0x0A000000, so no address bit is free for a stack-relative marker: an entry keeps
 * the frame address E of its samples, every sample and every replay must have the same E, else it is refused / the call runs stock) */
static inline uint32_t nrm(uint32_t a) { return a; }
static inline uint32_t dnrm(uint32_t a, uint32_t E) { (void)E; return a; }
static mb_ent *mb_cur;
static uint32_t mb_dev;
static int mb_deadw;     /* SA2V_MBK_DEADW=1 (host test): the call's writes into its own dead frame below the entry ESP are replayed too */
static int mb_cachein;   /* SA2V_MBK_CACHEIN=1 (host test): the wrapper-cache words the call reads stay inputs */
static int mb_cmp_in(const void *x, const void *y) { const uint32_t a = ((const pk_word *)x)->a, b = ((const pk_word *)y)->a; return a < b ? -1 : a > b; }
static int mb_merge(mb_ent *e, const pk_word *f, uint32_t nf) {
    static pk_word u[2u * PK_MAXIN]; uint32_t n = 0, i = 0, j = 0;
    while (i < e->nin || j < nf) {
        if (j == nf || (i < e->nin && e->in[i].a < f[j].a)) u[n++] = e->in[i++];
        else if (i == e->nin || f[j].a < e->in[i].a) u[n++] = f[j++];
        else { if (e->in[i].v != f[j].v) { mv_note(1, e->in[i].a); return MBR_INVAL; } u[n++] = e->in[i++]; j++; }
    }
    if (n != e->nin) { pk_word *x = realloc(e->in, n * sizeof *x); if (!x) return MBR_MEM; e->in = x; memcpy(e->in, u, n * sizeof *u); e->nin = n; }
    return MBR_NONE;
}
/* the device wrapper's redundant-state CACHE value fields ([0x1A557C0] = dev): dev+60h decl, +64h stream 0, +78h..97h vertex-sampler textures,
 * +F8h..137h textures, +138h..2FFh sampler states, +300h..35Bh render states (docs s.9). Not inputs of the replay: it sets the recorded state and
 * writes the same final cache words, PROVIDED the cache describes the front end (the guest's own assumption). */
static inline int mb_cache_word(uint32_t a) {
    if (a >> 27) return 0;
    const uint32_t o = a - mb_dev;
    return o - 0x60u < 8u || o - 0x78u < 0x20u || o - 0xF8u < 0x264u;
}
#if !defined(__vita__)
static int mb_rs_of(const uint8_t *g, uint32_t k, uint32_t *rs);
static uint32_t mb_rs_cache(const uint8_t *g, uint32_t rs) {   /* trace: the wrapper cache word of render state rs (0xEEEEEEEE = none) */
    for (uint32_t k = 0; k < 0x5Cu / 4u; k++) { uint32_t r; if (mb_rs_of(g, k, &r) && r == rs) return rd32g(g, mb_dev + 0x300u + 4u * k); }
    return 0xEEEEEEEEu;
}
static uint8_t *mb_trg; static int mb_incall;   /* trace: the guest base, inside an engine-hooked call */
static int mb_trace_on(const uint8_t *g) { static int lo = -2, hi; if (lo == -2) { const char *v = getenv("SA2V_MBK_TRACE"); lo = -1; if (v) sscanf(v, "%d-%d", &lo, &hi); }
    const uint32_t fc = rd32g(g, MB_FC); return lo >= 0 && (int)fc >= lo && (int)fc <= hi; }
#endif
static void mb_reject(mb_ent *e, int why) { if (e->state == MBS_REJ) return; e->state = MBS_REJ; e->why = (uint8_t)why; MS.rej[why]++; }

/* ---------------------------------------------------------------------------------------------- the draw tap (sampling / verify) */
static sa2v_gfx_state *mb_tst;     /* [MB_DR]: each draw's resolved state */
static sa2v_gfx_draw mb_tdr[MB_DR]; static int mb_tkind[MB_DR];
static unsigned mb_tn; static int mb_tbad;
static sa2v_gfx_state *mb_pre;     /* verify: the front end at the hook */
static void mb_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    if (mb_tn >= MB_DR) { mb_tbad = 1; mb_tn++; return; }
    memcpy(&mb_tst[mb_tn], st, sizeof *st); mb_tdr[mb_tn] = *g; mb_tkind[mb_tn] = kind; mb_tn++;
}
static int mb_tap_alloc(void) {
    if (!mb_tst) mb_tst = malloc(MB_DR * sizeof *mb_tst);
    if (!mb_pre) mb_pre = malloc(sizeof *mb_pre);
    return mb_tst && mb_pre;
}
/* per sample: the pending upload (peeked at the hook) and its 12 registers */
static int mb_pend; static uint32_t mb_m[16], mb_fb[16], mb_t1[16], mb_t2[16]; static int mb_p24;

/* ---------------------------------------------------------------------------------------------- classification of one sample */
typedef struct { uint32_t rs[8], vc[8], pc[8]; uint16_t ss[4]; uint8_t tex, misc; } mb_tset;   /* misc: 1 vs 2 ps 4 decl 8 stream 0 */
#define TS_SET(w, b) ((w)[(b) >> 5] |= 1u << ((b) & 31u))
#define TS_HAS(w, b) (((w)[(b) >> 5] >> ((b) & 31u)) & 1u)
static const uint8_t mb_ss_order[7] = { 6, 5, 7, 1, 2, 3, 4 };
typedef struct {
    uint32_t nd; int has_flush;
    mb_tset ts[MB_DR + 1];                 /* before each draw; [nd] = the whole call */
    uint16_t wr[MB_DR + 1][2][256];        /* each constant's last writer before the draw: 0 none, 0xFFFF the flush, else 1 + call index */
} mb_walk;
static mb_walk W;
static int mb_rs_of(const uint8_t *g, uint32_t k, uint32_t *rs) {   /* the wrapper's render-state cache index -> D3D state */
    const uint32_t t = rd32g(g, 0x0174C1E4u); if (!t || t > 0x07F00000u) return 0;
    *rs = rd32g(g, t + 8u * k + 4u); return *rs < SA2V_GFX_RS;
}
static int mb_walk_rec(const uint8_t *g, const pk_cap *c, uint32_t d3d) {
    memset(&W, 0, sizeof W);
    mb_tset t; memset(&t, 0, sizeof t); uint16_t wr[2][256]; memset(wr, 0, sizeof wr); int flushed = 0;
    for (uint32_t i = 0; i < c->nops; i++) {
        const uint32_t k = c->ops[i].a >> 28, a = c->ops[i].a & PK_ADDR_MASK;
        if (k == PK_CALL) {
            const pk_call *cl = &c->calls[c->ops[i].v];
            if (cl->self != d3d) { mv_note(4, cl->vo | 0x80000000u); return MBR_CALLM; }
            const uint32_t vo = cl->vo;
            if (vo == 0x144u) {
                if (mb_pend && !flushed) { flushed = 1; for (unsigned r = 0; r < 4u; r++) { wr[0][r] = wr[1][100u + r] = wr[0][12u + r] = 0xFFFFu; TS_SET(t.vc, r); TS_SET(t.pc, 100u + r); TS_SET(t.vc, 12u + r); } }
                if (W.nd >= MB_DR) return MBR_DRAWS;
                W.ts[W.nd] = t; memcpy(W.wr[W.nd], wr, sizeof wr); W.nd++;
            } else if (vo == 0x178u || vo == 0x1B4u) {
                const int ps = vo == 0x1B4u; const uint32_t s0 = cl->a[0], n = cl->a[2];
                if (s0 + n > (ps ? 224u : 256u)) return MBR_CREG;
                if (mb_pend && !flushed) { int ov = 0; for (uint32_t r = s0; r < s0 + n; r++) if (ps ? (r - 100u < 4u) : (r < 4u || r - 12u < 4u)) ov = 1;
                    if (ov) { flushed = 1; for (unsigned r = 0; r < 4u; r++) { wr[0][r] = wr[1][100u + r] = wr[0][12u + r] = 0xFFFFu; TS_SET(t.vc, r); TS_SET(t.pc, 100u + r); TS_SET(t.vc, 12u + r); } } }
                for (uint32_t r = s0; r < s0 + n; r++) { wr[ps][r] = (uint16_t)(1u + c->ops[i].v); if (ps) TS_SET(t.pc, r); else TS_SET(t.vc, r); }
            } else if (vo == 0xE4u) { if (cl->a[0] >= SA2V_GFX_RS) return MBR_STAGE; TS_SET(t.rs, cl->a[0]); }
            else if (vo == 0x114u) { if (cl->a[0] >= 4u || cl->a[1] >= SA2V_GFX_SS_TYPES) return MBR_STAGE; t.ss[cl->a[0]] |= (uint16_t)(1u << cl->a[1]); }
            else if (vo == 0x104u) { if (cl->a[0] >= 4u) return MBR_STAGE; t.tex |= (uint8_t)(1u << cl->a[0]); }
            else if (vo == 0x15Cu) t.misc |= 4u;
            else if (vo == 0x190u) { if (cl->a[0] != 0u) return MBR_STAGE; t.misc |= 8u; }
            else if (vo == 0x170u) t.misc |= 1u;
            else if (vo == 0x1ACu) t.misc |= 2u;
            else { mv_note(4, vo); return MBR_CALLM; }
            continue;
        }
        const uint32_t sz = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u;   /* (a PK_CREAD: a read of a cache word = an item the call decides about, set or found set) */
        for (uint32_t b = a & ~3u; b < a + sz; b += 4u) {
            if (!mb_cache_word(b)) continue;
            const uint32_t o = b - mb_dev;
            if (o == 0x60u) t.misc |= 4u;
            else if (o == 0x64u) t.misc |= 8u;
            else if (o - 0xF8u < 0x40u) { const uint32_t s = (o - 0xF8u) >> 2; if (s >= 4u) return MBR_STAGE; t.tex |= (uint8_t)(1u << s); }
            else if (o - 0x138u < 0x1C8u) { const uint32_t q = (o - 0x138u) >> 2, s = q / 7u, ty = mb_ss_order[q % 7u]; if (s >= 4u) return MBR_STAGE; t.ss[s] |= (uint16_t)(1u << ty); }
            else if (o - 0x300u < 0x5Cu) { uint32_t r; if (!mb_rs_of(g, (o - 0x300u) >> 2, &r)) { mv_note(7, o); return MBR_CACHE; } TS_SET(t.rs, r); }
            else { mv_note(7, o); return MBR_CACHE; }   /* vertex-sampler textures */
        }
    }
    W.ts[W.nd] = t; memcpy(W.wr[W.nd], wr, sizeof wr); W.has_flush = flushed;
    return 0;
}
/* the source of constant `r` written by call `ci` (1-based): 0 = refused; *kind 0 STATIC (the call wrote every byte before the call), 1 GUEST
 * (the call never writes it) */
static int mb_csrc(const pk_cap *c, uint32_t ci, int ps, uint32_t r, uint32_t *src, uint16_t *mbefore, uint16_t *many) {
    const pk_call *cl = &c->calls[ci - 1u];
    const uint32_t s = cl->a[1] + 16u * (r - cl->a[0]);
    uint32_t before = 0, any = 0, pos = 0xFFFFFFFFu;   /* byte masks of [s, s + 16): written before the call / anywhere */
    for (uint32_t i = 0; i < c->nops; i++) {
        const uint32_t k = c->ops[i].a >> 28;
        if (k == PK_CALL) { if (c->ops[i].v == ci - 1u) pos = i; continue; }
        if (k == PK_CREAD) continue;
        const uint32_t a = c->ops[i].a & PK_ADDR_MASK, sz = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u;
        if (a + sz <= s || a >= s + 16u) continue;
        uint32_t m = 0; for (uint32_t b = a; b < a + sz; b++) if (b - s < 16u) m |= 1u << (b - s);
        any |= m; if (pos == 0xFFFFFFFFu) before |= m;
    }
    *src = s; *mbefore = (uint16_t)before; *many = (uint16_t)any;
    if (before == 0xFFFFu || !(s + 16u > mb_E - 0x8000u && s < mb_E)) return 1;   /* (external bytes in 0x42BED0's own frame = uninitialised stack) */
    mv_note(5, s);
    { static unsigned nshow; if (nshow < 12u) { nshow++; fprintf(stderr, "MBAKE constant source %08x (%s c%u, call %u at op %u): bytes written before %04x anywhere %04x, frame E %08x\n", s, ps ? "PS" : "VS", r, ci - 1u, pos, before, any, mb_E); } }
    return 0;
}
/* the bake of one sample (B: scratch); returns 0 or a reject reason. Values of ROW / GUEST registers are checked against the tap, not baked. */
typedef struct {
    mb_bake b; sa2v_v2_item it[MB_DR]; uint16_t blk[MB_DR][3];
    sa2v_v2_cblk cb[MB_DR]; sa2v_v2_rsb rs[MB_DR]; sa2v_v2_ssb ss[MB_DR];
    mb_rsv xrs[SA2V_GFX_RS]; mb_ssv xss[64]; uint32_t xtex[4][2]; mb_xc xc[2 * 256]; float xf[2 * 256][4];
} mb_tmp;
static mb_tmp *T;
static uint64_t fnv(uint64_t h, const void *p, size_t n) { const uint8_t *b = p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull; return h; }
static int mb_grow(mb_bake *b, uint32_t src, uint16_t mask, const float *tapv, uint32_t cap) {   /* -1 = not there and `cap` rows in use */
    mb_gs x; memset(&x, 0, sizeof x); x.src = src; x.mask = mask; for (unsigned i = 0; i < 16u; i++) if (mask >> i & 1u) x.sb[i] = ((const uint8_t *)tapv)[i];
    for (uint32_t i = 0; i < b->ngs; i++) if (!memcmp(&b->gs[i], &x, sizeof x)) return (int)i;
    if (b->ngs >= cap || b->ngs >= MB_GS) return -1; b->gs[b->ngs] = x; return (int)b->ngs++;
}
static int mb_gkadd(mb_bake *b, uint32_t src, uint16_t mask, const float *tapv) {   /* 0 = no room */
    mb_gk x; memset(&x, 0, sizeof x); x.src = src; x.gm = (uint16_t)~mask; for (unsigned i = 0; i < 16u; i++) if (x.gm >> i & 1u) x.v[i] = ((const uint8_t *)tapv)[i];
    for (uint32_t i = 0; i < b->ngk; i++) if (b->gk[i].src == src) {   /* (same bytes read twice: must agree) */
        for (unsigned j = 0; j < 16u; j++) if ((b->gk[i].gm & x.gm) >> j & 1u && b->gk[i].v[j] != x.v[j]) return 0;
        for (unsigned j = 0; j < 16u; j++) if (x.gm >> j & 1u) b->gk[i].v[j] = x.v[j];
        b->gk[i].gm |= x.gm; return 1; }
    if (b->ngk >= MB_GK) return 0; b->gk[b->ngk++] = x; return 1;
}
/* the sample's check of a GUEST value: the bytes the call never writes equal guest memory now */
static int mb_gchk(const uint8_t *g, uint32_t src, uint16_t any, const float *tapv) { const uint8_t *t = (const uint8_t *)tapv; for (unsigned i = 0; i < 16u; i++) if (!(any >> i & 1u) && t[i] != g[src + i]) return 0; return 1; }
static inline void mb_grow_read(const uint8_t *g, const mb_gs *x, uint8_t *out) { memcpy(out, g + x->src, 16); if (x->mask) for (unsigned i = 0; i < 16u; i++) if (x->mask >> i & 1u) out[i] = x->sb[i]; }
#if !defined(__vita__)
static void mb_gsdbg(const mb_bake *b, int where, uint32_t k, int ps, uint32_t r, int gi, uint32_t src, uint16_t m) {   /* host SA2V_MBK_GSDBG: why GUEST rows ran out */
    static int on = -1; static unsigned n; extern uint32_t sa2v_mbake_ret; if (on < 0) on = getenv("SA2V_MBK_GSDBG") != NULL; if (!on || n >= 40u) return; n++;
    fprintf(stderr, "MBKGS ret %06x %s k %u %s c%u gi %d ngs %u src %08x m %04x |", sa2v_mbake_ret, where ? "exit" : "draw", k, ps ? "PS" : "VS", r, gi, b->ngs, src, m);
    for (uint32_t i = 0; i < b->ngs; i++) fprintf(stderr, " %08x/%04x", b->gs[i].src, b->gs[i].mask);
    { unsigned rr = 0; for (uint32_t q = 0; q <= W.nd && q <= k; q++) for (unsigned r = 0; r < 4u; r++) { if (W.wr[q][0][r] == 0xFFFFu || W.wr[q][1][100u + r] == 0xFFFFu) rr |= 1u << r; if (W.wr[q][0][12u + r] == 0xFFFFu) rr |= 16u << r; } fprintf(stderr, " | flush %u rowsused %02x", b->has_flush, rr); }
    fputc('\n', stderr);
}
#else
#define mb_gsdbg(...) ((void)0)
#endif
static uint32_t mb_dk[8];   /* draw-kind refusals: 0 not a draw tap kind 0, 1 UP, 2 indexed UP, 3 indexed, 4 prim, 5 stream / decl, 6 > 4 VBs, 7 VB not in the pool table */
static int mb_build(const uint8_t *g, const pk_cap *c, const sa2v_gfx_state *ex, uint64_t *hash) {
    mb_bake *b = &T->b; memset(b, 0, sizeof *b);
    if (mb_tbad || mb_tn != W.nd) return MBR_DRAWS;
    b->nd = W.nd; b->has_flush = (uint32_t)W.has_flush;
    for (uint32_t k = 0; k < b->nd; k++) {
        const sa2v_gfx_state *st = &mb_tst[k]; const sa2v_gfx_draw *dr = &mb_tdr[k]; const mb_tset *t = &W.ts[k];
        if (mb_tkind[k] != 0) { mb_dk[0]++; return MBR_DRAWK; }
        if (dr->up) { mb_dk[dr->indexed ? 2 : 1]++; return MBR_DRAWK; }
        if (dr->indexed) { mb_dk[3]++; return MBR_DRAWK; }
        if ((dr->prim != 4u && dr->prim != 5u && dr->prim != 6u) || !dr->prim_count) { mb_dk[4]++; return MBR_DRAWK; }
        const uint32_t stv = st->stream[0].stride; if (!stv || stv > 255u || st->stream[0].offset % stv || !st->decl || !st->stream[0].vb) { mb_dk[5]++; return MBR_DRAWK; }
        sa2v_v2_item *it = &T->it[k]; memset(it, 0, sizeof *it);
        it->vb = st->stream[0].vb; it->start = dr->start_vertex + st->stream[0].offset / stv; it->prim = dr->prim; it->count = dr->prim_count; it->decl = st->decl; it->stride = (uint8_t)stv;
        for (unsigned s = 0; s < 4u; s++) if (t->tex >> s & 1u) { it->tex[s] = st->tex[s]; it->texm |= (uint8_t)(1u << s); }
        { uint32_t i; for (i = 0; i < b->nvb; i++) if (b->vb[i] == it->vb) break;
          if (i == b->nvb) { if (b->nvb >= MB_VB) { mb_dk[6]++; return MBR_DRAWK; } uint32_t by = 0, wg = 0; if (!sa2v_d3d9_lbk_vb_bytes(it->vb, &by, &wg)) { mb_dk[7]++; return MBR_DRAWK; } b->vb[b->nvb] = it->vb; b->vwg[b->nvb] = wg; b->nvb++; } }
        if (k == 0) {   /* inherited (not set before the first draw): the replay checks the front end holds the same */
            if (!(t->misc & 1u)) { b->chk |= 1u; b->cvs = st->vs; }
            if (!(t->misc & 2u)) { b->chk |= 2u; b->cps = st->ps; }
            if (!(t->misc & 4u)) { b->chk |= 4u; b->cdecl = st->decl; }
            if (!(t->misc & 8u)) { b->chk |= 8u; b->cvb = st->stream[0].vb; b->coff = st->stream[0].offset; b->cstride = stv; }
        } else {
            if (!(t->misc & 1u) && st->vs != b->cvs) return MBR_BAKE;
            if (!(t->misc & 2u) && st->ps != b->cps) return MBR_BAKE;
        }
        /* constants */
        sa2v_v2_cblk *cb = &T->cb[k]; memset(cb, 0, sizeof *cb); cb->vs = st->vs; cb->ps = st->ps;
        for (int ps = 0; ps < 2; ps++) for (unsigned r = 0; r < (ps ? 224u : 256u); r++) {
            const uint32_t w = W.wr[k][ps][r]; if (!w) continue;
            if (cb->n >= SA2V_V2_CREG) return MBR_CREG;
            sa2v_v2_creg *q = &cb->r[cb->n++]; q->reg = (uint8_t)r; q->ps = (uint8_t)ps;
            const float *live = ps ? st->psf[r] : st->vsf[r];
            if (w == 0xFFFFu) {
                const unsigned row = ps ? r - 100u : r < 4u ? r : 4u + r - 12u;
                q->kind = (uint8_t)(1u + row);
                if (memcmp(live, row < 4u ? &mb_t1[4u * row] : &mb_t2[4u * (row - 4u)], 16)) return MBR_ROWV;
            } else {
                uint32_t src; uint16_t mbf, many; if (!mb_csrc(c, w, ps, r, &src, &mbf, &many)) return MBR_GSRC;
                if (mbf == 0xFFFFu) memcpy(q->v, live, 16);   /* STATIC: every byte written by the call first */
                else { if (!mb_gchk(g, src, many, live)) return MBR_GUESTV;
                       const int gi = mb_grow(b, src, mbf, live, 16u - MB_GB(b));
                       if (gi < 0) { if (!mb_gkadd(b, src, mbf, live)) { mb_gsdbg(b, 0, k, ps, r, gi, src, mbf); return MBR_GSRC; } memcpy(q->v, live, 16); }   /* header rows full: checked */
                       else { if ((uint32_t)gi + 1u > b->nhr) b->nhr = (uint32_t)gi + 1u; q->kind = (uint8_t)(1u + MB_GB(b) + (uint32_t)gi); } }
            }
        }
        sa2v_v2_rsb *rb = &T->rs[k]; memset(rb, 0, sizeof *rb);
        for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (TS_HAS(t->rs, r)) { rb->v[r] = st->rs[r]; rb->m[r >> 5] |= 1u << (r & 31u); }
        sa2v_v2_ssb *sb = &T->ss[k]; memset(sb, 0, sizeof *sb);
        for (unsigned s = 0; s < 4u; s++) for (unsigned q = 1; q < SA2V_GFX_SS_TYPES; q++) if (t->ss[s] >> q & 1u) { sb->v[s][q] = st->ss[s][q]; sb->m[s] |= (uint16_t)(1u << q); }
    }
    /* exit state: the whole call's set items, as the front end holds them after the call */
    const mb_tset *t = &W.ts[b->nd];
    if (t->misc & 1u) { b->xmisc |= 1u; b->xvs = ex->vs; }
    if (t->misc & 2u) { b->xmisc |= 2u; b->xps = ex->ps; }
    if (t->misc & 4u) { b->xmisc |= 4u; b->xdecl = ex->decl; }
    if (t->misc & 8u) { b->xmisc |= 8u; b->xvb = ex->stream[0].vb; b->xoff = ex->stream[0].offset; b->xstride = ex->stream[0].stride; }
    for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (TS_HAS(t->rs, r)) { T->xrs[b->nxrs].r = (uint16_t)r; T->xrs[b->nxrs].v = ex->rs[r]; b->nxrs++; }
    for (unsigned s = 0; s < 4u; s++) for (unsigned q = 1; q < SA2V_GFX_SS_TYPES; q++) if (t->ss[s] >> q & 1u) { mb_ssv *v = &T->xss[b->nxss++]; v->st = (uint8_t)s; v->ty = (uint8_t)q; v->pad = 0; v->v = ex->ss[s][q]; }
    for (unsigned s = 0; s < 4u; s++) if (t->tex >> s & 1u) { T->xtex[b->nxtex][0] = s; T->xtex[b->nxtex][1] = ex->tex[s]; b->nxtex++; }
    for (int ps = 0; ps < 2; ps++) for (unsigned r = 0; r < (ps ? 224u : 256u); r++) {
        const uint32_t w = W.wr[b->nd][ps][r]; if (!w) continue;
        const float *live = ps ? ex->psf[r] : ex->vsf[r];
        if (w == 0xFFFFu) { const unsigned row = ps ? r - 100u : r < 4u ? r : 4u + r - 12u;   /* flushed: the late flush of the taken upload puts it there */
            if (memcmp(live, row < 4u ? &mb_t1[4u * row] : &mb_t2[4u * (row - 4u)], 16)) return MBR_ROWV; continue; }
        uint32_t src; uint16_t mbf, many; if (!mb_csrc(c, w, ps, r, &src, &mbf, &many)) return MBR_GSRC;
        mb_xc *x = b->nxc ? &T->xc[b->nxc - 1u] : NULL;
        int gi = -1;
        if (mbf != 0xFFFFu) { if (!mb_gchk(g, src, many, live)) return MBR_GUESTV;
            gi = mb_grow(b, src, mbf, live, MB_GS); if (gi < 0 && !mb_gkadd(b, src, mbf, live)) { mb_gsdbg(b, 1, b->nd, ps, r, gi, src, mbf); return MBR_GSRC; } }
        if (gi < 0) { memcpy(T->xf[b->nxf], live, 16);
            if (x && x->ps == ps && x->kind == 0u && x->start + x->n == r && x->vi + x->n == b->nxf && x->n < 32u) x->n++;
            else { x = &T->xc[b->nxc++]; memset(x, 0, sizeof *x); x->ps = (uint8_t)ps; x->kind = 0; x->start = (uint16_t)r; x->n = 1; x->vi = (uint16_t)b->nxf; }
            b->nxf++; }
        else {
            if (x && x->ps == ps && x->kind == 1u && x->start + x->n == r && x->vi + x->n == (uint32_t)gi && x->n < 32u) x->n++;
            else { x = &T->xc[b->nxc++]; memset(x, 0, sizeof *x); x->ps = (uint8_t)ps; x->kind = 1; x->start = (uint16_t)r; x->n = 1; x->vi = (uint16_t)gi; x->src = src; } }
    }
    /* the hash of everything the bake fixes (not the ROW / GUEST values) */
    uint64_t h = 1469598103934665603ull;
    h = fnv(h, &b->nd, 4); h = fnv(h, &b->has_flush, 4); h = fnv(h, &b->ngs, 4); h = fnv(h, &b->nhr, 4); h = fnv(h, b->gs, b->ngs * sizeof b->gs[0]); h = fnv(h, &b->ngk, 4); h = fnv(h, b->gk, b->ngk * sizeof b->gk[0]);
    h = fnv(h, &b->chk, 7 * 4); h = fnv(h, &b->nvb, 4); h = fnv(h, b->vb, sizeof b->vb); h = fnv(h, b->vwg, sizeof b->vwg);
    h = fnv(h, &b->xmisc, 7 * 4); h = fnv(h, &b->nxrs, 5 * 4);
    h = fnv(h, T->it, b->nd * sizeof T->it[0]);
    for (uint32_t k = 0; k < b->nd; k++) { h = fnv(h, &T->cb[k], 12u + T->cb[k].n * sizeof(sa2v_v2_creg)); h = fnv(h, &T->rs[k], sizeof T->rs[k]); h = fnv(h, &T->ss[k], sizeof T->ss[k]); }
    h = fnv(h, T->xrs, b->nxrs * sizeof T->xrs[0]); h = fnv(h, T->xss, b->nxss * sizeof T->xss[0]); h = fnv(h, T->xtex, b->nxtex * 8u);
    h = fnv(h, T->xc, b->nxc * sizeof T->xc[0]); h = fnv(h, T->xf, b->nxf * 16u);
    *hash = h;
    return 0;
}

/* ---------------------------------------------------------------------------------------------- v2 blocks: interned, defined on demand into 160..223 */
typedef struct { void *p; uint32_t bytes; uint64_t h; uint8_t slot; } mb_blk;
#define MB_NBLK 1024u
static mb_blk mbk[3][MB_NBLK]; static unsigned mbk_n[3];
static uint16_t mbk_owner[3][MB_V2_N]; static uint32_t mbk_pin[3][MB_V2_N], mbk_hand[3], mbk_stamp;
static void mb_slots_clear(void) { for (int k = 0; k < 3; k++) { for (unsigned i = 0; i < MB_V2_N; i++) mbk_owner[k][i] = 0xFFFFu; for (unsigned i = 0; i < mbk_n[k]; i++) mbk[k][i].slot = 0xFFu; } }
static int mb_intern(int kind, const void *data, uint32_t bytes) {
    const uint64_t h = fnv(1469598103934665603ull, data, bytes);
    for (unsigned i = 0; i < mbk_n[kind]; i++) if (mbk[kind][i].h == h && mbk[kind][i].bytes == bytes && !memcmp(mbk[kind][i].p, data, bytes)) return (int)i;
    if (mbk_n[kind] >= MB_NBLK) return -1;
    void *p = malloc(bytes); if (!p) return -1; memcpy(p, data, bytes);
    if (!mbk_n[0] && !mbk_n[1] && !mbk_n[2]) mb_slots_clear();
    mb_blk *x = &mbk[kind][mbk_n[kind]]; x->p = p; x->bytes = bytes; x->h = h; x->slot = 0xFFu; return (int)mbk_n[kind]++;
}
/* the v2 index of block `id` of `kind` (0 cb 1 rsb 2 ssb), defining it now if needed; -1 = no free slot / refused */
static int mb_slot(int kind, unsigned id) {
    mb_blk *x = &mbk[kind][id];
    if (x->slot != 0xFFu) { mbk_pin[kind][x->slot] = mbk_stamp; return (int)(MB_V2_LO + x->slot); }
    unsigned s = 0, tries = 0;
    for (; tries < MB_V2_N; tries++) { s = mbk_hand[kind]; mbk_hand[kind] = (mbk_hand[kind] + 1u) % MB_V2_N; if (mbk_pin[kind][s] != mbk_stamp) break; }
    if (tries == MB_V2_N) return -1;
    const unsigned idx = MB_V2_LO + s;
    if (idx < MB_V2_LO || idx >= MB_V2_LO + MB_V2_N) return -1;   /* the coordinator's range: never outside 160..223 */
    if (mbk_owner[kind][s] != 0xFFFFu) mbk[kind][mbk_owner[kind][s]].slot = 0xFFu;
    mbk_owner[kind][s] = 0xFFFFu; MS.slot_miss++;
    int ok;
    if (kind == 1) { static sa2v_v2_rsb rb; memset(&rb, 0, sizeof rb); const mb_rsv *v = x->p; for (uint32_t i = 0; i < x->bytes / sizeof *v; i++) { rb.v[v[i].r] = v[i].v; rb.m[v[i].r >> 5] |= 1u << (v[i].r & 31u); }
                     ok = sa2v_d3d9_v2_def(SA2V_V2_DEF_RSB, idx, &rb, sizeof rb); }
    else ok = sa2v_d3d9_v2_def(kind == 0 ? SA2V_V2_DEF_CB : SA2V_V2_DEF_SSB, idx, x->p, x->bytes);
    if (!ok) return -1;
    MS.defs++; x->slot = (uint8_t)s; mbk_owner[kind][s] = (uint16_t)id; mbk_pin[kind][s] = mbk_stamp;
    return (int)idx;
}
/* the final sample: the bake becomes the entry's (blocks interned, one allocation) */
static int mb_commit(mb_ent *e) {
    const mb_bake *b = &T->b;
    for (uint32_t k = 0; k < b->nd; k++) {
        const int c0 = mb_intern(0, &T->cb[k], 12u + T->cb[k].n * (uint32_t)sizeof(sa2v_v2_creg));
        static mb_rsv rv[SA2V_GFX_RS]; uint32_t nr = 0; for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (T->rs[k].m[r >> 5] >> (r & 31u) & 1u) { rv[nr].r = (uint16_t)r; rv[nr].v = T->rs[k].v[r]; nr++; }
        const int c1 = mb_intern(1, rv, nr * (uint32_t)sizeof *rv);
        const int c2 = mb_intern(2, &T->ss[k], sizeof T->ss[k]);
        if (c0 < 0 || c1 < 0 || c2 < 0) return MBR_TABLE;
        T->blk[k][0] = (uint16_t)c0; T->blk[k][1] = (uint16_t)c1; T->blk[k][2] = (uint16_t)c2;
    }
    size_t sz = sizeof(mb_bake) + b->nd * (sizeof(sa2v_v2_item) + 6u) + b->nxrs * sizeof(mb_rsv) + b->nxss * sizeof(mb_ssv) + b->nxtex * 8u + b->nxc * sizeof(mb_xc) + b->nxf * 16u + 64u;
    uint8_t *p = malloc(sz); if (!p) return MBR_MEM;
    mb_bake *o = (mb_bake *)(void *)p; *o = *b; uint8_t *q = p + ((sizeof(mb_bake) + 15u) & ~15u);
#define TAKE(dst, src, n) do { (dst) = (void *)q; memcpy(q, (src), (n)); q += ((n) + 15u) & ~(size_t)15u; } while (0)
    TAKE(o->it, T->it, b->nd * sizeof(sa2v_v2_item)); TAKE(o->blk, T->blk, b->nd * 6u); TAKE(o->xrs, T->xrs, b->nxrs * sizeof(mb_rsv)); TAKE(o->xss, T->xss, b->nxss * sizeof(mb_ssv));
    TAKE(o->xtex, T->xtex, b->nxtex * 8u); TAKE(o->xc, T->xc, b->nxc * sizeof(mb_xc)); TAKE(o->xf, T->xf, b->nxf * 16u);
#undef TAKE
    (void)sz; e->bk = o; return 0;
}

/* ---------------------------------------------------------------------------------------------- invalidation */
static uint32_t mb_resgen, mb_devgen; static int mb_gen_ok;
static uint8_t mb_ids[8192];       /* bit per front-end id a baked call names (textures, VBs, declarations, shaders) */
static void ms_clear(int why);
static void mb_flush_all(void) {   /* every baked entry back to NEW (ids may be gone): the next calls sample again */
    for (unsigned i = 0; mbt && i < MB_ENT; i++) { mb_ent *e = &mbt[i]; if (!e->model) continue;
        if (e->lw) { free(e->lw); e->lw = NULL; } e->sg = e->pfr = e->nl = 0;
        if (e->state == MBS_OK || e->state == MBS_SAMP) { free(e->bk); e->bk = NULL; free(e->olast); e->olast = NULL; free(e->in); free(e->ops); free(e->calls_); e->in = e->ops = NULL; e->calls_ = NULL;
            if (e->state == MBS_OK) MS.ok--; e->state = MBS_NEW; e->ns = 0; e->warm = 0; e->nin = e->nops = 0; e->next = e->calls + 1u; } }
    memset(mb_ids, 0, sizeof mb_ids); mb_slots_clear(); MS.flushes++;
    if (sa2v_mbake_split) ms_clear(1);
}
static void mb_destroy(uint32_t id) { if (id < 65536u && (mb_ids[id >> 3] >> (id & 7u) & 1u)) mb_flush_all(); }
static inline void mb_id_mark(uint32_t id) { if (id && id < 65536u) mb_ids[id >> 3] |= (uint8_t)(1u << (id & 7u)); }
static void mb_ids_of(const mb_bake *b) {
    for (uint32_t k = 0; k < b->nd; k++) { const sa2v_v2_item *it = &b->it[k]; mb_id_mark(it->vb); mb_id_mark(it->decl); for (unsigned s = 0; s < 4u; s++) if (it->texm >> s & 1u) mb_id_mark(it->tex[s]);
        const sa2v_v2_cblk *cb = mbk[0][b->blk[k][0]].p; mb_id_mark(cb->vs); mb_id_mark(cb->ps); }
    for (uint32_t i = 0; i < b->nxtex; i++) mb_id_mark(b->xtex[i][1]);
    if (b->xmisc & 1u) mb_id_mark(b->xvs); if (b->xmisc & 2u) mb_id_mark(b->xps); if (b->xmisc & 4u) mb_id_mark(b->xdecl); if (b->xmisc & 8u) mb_id_mark(b->xvb);
}
static int mb_gen_check(void) {
    const uint32_t dg = sa2v_d3d9_lbk_devgen();
    if (!mb_gen_ok) { mb_gen_ok = 1; mb_devgen = dg; sa2v_d3d9_mbk_destroy_hook = mb_destroy; return 1; }
    if (dg != mb_devgen) { mb_devgen = dg; mb_flush_all(); return 0; }
    return 1;
}

/* ---------------------------------------------------------------------------------------------- replay / verify */
static int mb_vcur;                /* verify: the entry being compared runs stock now */
static mb_ent *mb_vent; static uint32_t mb_vE; static uint8_t mb_vgr[MB_GS][16];
#if defined(SA2V_MBK_INP_BUILD) && !defined(__vita__)
#include "sa2v_mbake_inp.inc"   /* host-only input census (tools/mbake/run_inp.sh; never in the default or Vita builds) */
#endif
/* ---------------------------------------------------------------------------------------------- mbake_split (docs/MBAKE_INPUTS_20261210.md s.6)
 * Every input of a baked entry is either L (checked at every call, as before) or S (in ONE shared table of guest words, deduplicated, checked
 * once per frame BEFORE the frame's first replay). Classification by rule, from data, never from a route's address list; L when:
 *   - the word is in 0x42BED0's stack window [E - 64 KB, E + 64 KB);
 *   - MSF_W: a 0x42BED0 record (any sample of any entry) wrote it (the call's own writes: the per-call context it sets itself);
 *   - MSF_CONF: two entries recorded different values for it (per-call context: the value depends on the model drawn);
 *   - MSF_VAR: a full check found it changed (a fallback on it, or the frame validation found it changed);
 *   - MSF_FREE: a guest heap free / ReadFile covered it (memory reused);
 *   - its page holds a MSF_CONF / MSF_VAR word (ms_vpg: a page of varying context words is per call as a whole);
 *   - MSF_KNOWN: the census's V / R words of CE route 3 + WB route 1 (ms_known; exe .data globals, fixed addresses): the 1 (CE) / 5 (WB) R
 *     words the rules above did not catch there (0x93BEB3, 0x9E8A90, 0x1A5579C, 0x1A557A4, 0x26702E0) are why it exists;
 *   - the table is full (not found) -> L.
 * Audit (mbake_split=1): every MS_AUDIT-th passed split check also runs the full check; a failure = a word the rules put in S changed at a call:
 * counted (mismatches), the word becomes MSF_VAR, the call runs stock. mbake_split=2 audits every call.
 * Guard: mb_sgen (one word). Any reclassification of a word some entry may hold as S, a mismatch in the frame validation, a stage cache clear
 * (cdw_map_epoch), mb_flush_all, a heap free / file read over a table page: mb_sgen++. An entry whose sg != mb_sgen runs the FULL check (today's
 * path) and, when it passes, re-derives its L list and takes the new generation. A new entry is on probation (full checks) for MS_PROB frames
 * after its first passed full check, so that its varying words show (MSF_VAR) before it relies on the table. */
#if !defined(__vita__)
#if defined(__x86_64__)
#  include <x86intrin.h>
static inline uint64_t mb_tick(void) { return __rdtsc(); }   /* host SA2V_MBK_RTIME: TSC ticks */
#else
#  include <time.h>
static inline uint64_t mb_tick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
#endif
static uint64_t mb_rt_ns, mb_rt_n, mb_rt_val, mb_rt_in, mb_rt_fr; static int mb_rt_on = -1;   /* host SA2V_MBK_RTIME=1: ticks in mb_ready / in the frame validation (MBAKE ready-time line) */
#endif
#define MS_TN 16384u                    /* table slots (2^14); full = not found = L */
#define MS_PROB 8u                      /* probation frames */
#define MS_FORCE 1024u                  /* calls without a frame change after which the table is validated anyway */
#define MS_STK 0x10000u                 /* stack window half size around E */
#define MS_AUDIT 64u                    /* mbake_split=1: 1 passed split check in 64 also runs the full check */
enum { MSF_IN = 1, MSF_W = 2, MSF_CONF = 4, MSF_VAR = 8, MSF_FREE = 16, MSF_KNOWN = 32 };
#define MSF_L (MSF_W | MSF_CONF | MSF_VAR | MSF_FREE | MSF_KNOWN)
static const uint32_t ms_known[] = {   /* docs/MBAKE_INPUTS_20261210.md s.3 + s.6 (tools/mbake/inputs_split.py V + R, both routes) */
    0x0093BEB0u, 0x009E8A90u, 0x0174F818u, 0x019346D8u, 0x019346E8u, 0x019346ECu, 0x019346F0u, 0x019346F8u, 0x019346FCu, 0x01934708u, 0x0193470Cu, 0x01934710u,
    0x01934714u, 0x01934718u, 0x0193471Cu, 0x01934724u, 0x01934728u, 0x01934734u, 0x01934738u, 0x0193473Cu, 0x0193474Cu, 0x01A5579Cu, 0x01A557A4u, 0x01A55830u,
    0x01A55840u, 0x01AF1960u, 0x025EFE50u, 0x025EFEE0u, 0x025EFFD0u, 0x025EFFD4u, 0x025EFFD8u, 0x025EFFDCu, 0x025F0020u, 0x025F02D8u, 0x026702E0u };
typedef struct { uint32_t w, v; uint8_t m, f; uint16_t pad; } ms_slot;   /* w: word address (0 = empty), v: the expected bytes where m (byte mask) */
static ms_slot *ms_t; static uint32_t ms_tn, *ms_list, ms_nl; static int ms_dirty, ms_bad;
typedef struct { uint32_t w, v, m, i; } ms_vw;   /* the validation array: the S-class words of ms_list (address order), rebuilt when the list or mb_sgen moved */
static ms_vw *ms_va; static uint32_t ms_nv, ms_vgen;
static uint32_t *ms_pend, *ms_l2, ms_np;   /* slots that became MSF_IN since the last frame step (merged into ms_list there) */
static uint8_t *ms_tpg, *ms_vpg;        /* page bitmaps (0x10000 pages): holds an MSF_IN word / holds a varying word */
static uint32_t mb_sgen = 1, ms_fser, ms_fkey_p, ms_fkey_c = 0xFFFFFFFFu, ms_since, ms_epoch;
static uint32_t ms_aud;
static struct { uint64_t checks, lchecks, lwords, fchecks, prob, mism, vals, vwords, audits; uint32_t bump[8]; } MSS;   /* bump: 0 validation 1 conflict 2 write 3 learn 4 free 5 epoch 6 flush */
static const uint32_t ms_bm[16] = { 0, 0xFFu, 0xFF00u, 0xFFFFu, 0xFF0000u, 0xFF00FFu, 0xFFFF00u, 0xFFFFFFu, 0xFF000000u, 0xFF0000FFu, 0xFF00FF00u, 0xFF00FFFFu, 0xFFFF0000u, 0xFFFF00FFu, 0xFFFFFF00u, 0xFFFFFFFFu };
static inline int ms_pg(const uint8_t *b, uint32_t a) { return b[a >> 15 & 0x1FFFu] >> (a >> 12 & 7u) & 1; }
static inline void ms_pgset(uint8_t *b, uint32_t a) { b[a >> 15 & 0x1FFFu] |= (uint8_t)(1u << (a >> 12 & 7u)); }
static void ms_bump(int why) { mb_sgen++; if (!mb_sgen) mb_sgen = 1; MSS.bump[why]++; }
static void ms_seed(void);
static int ms_alloc(void) {
    if (ms_t) return 1; if (ms_bad) return 0;
    ms_t = calloc(MS_TN, sizeof *ms_t); ms_list = malloc(MS_TN * sizeof *ms_list); ms_tpg = calloc(0x2000u, 1); ms_vpg = calloc(0x2000u, 1); ms_va = malloc(MS_TN * sizeof *ms_va);
    ms_pend = malloc(MS_TN * sizeof *ms_pend); ms_l2 = malloc(MS_TN * sizeof *ms_l2);
    if (!ms_t || !ms_list || !ms_tpg || !ms_vpg || !ms_va || !ms_pend || !ms_l2) { free(ms_t); free(ms_list); free(ms_tpg); free(ms_vpg); free(ms_va); free(ms_pend); free(ms_l2); ms_t = NULL; ms_bad = 1; return 0; }
    void sa2v_mbake_ms_range(uint32_t lo, uint32_t hi);
    { extern void (*volatile sa2v_heap_mbk_hook)(uint32_t, uint32_t) __attribute__((weak)); if (&sa2v_heap_mbk_hook) sa2v_heap_mbk_hook = sa2v_mbake_ms_range; }
    { extern void (*volatile sa2v_files_mbk_hook)(uint32_t, uint32_t) __attribute__((weak)); if (&sa2v_files_mbk_hook) sa2v_files_mbk_hook = sa2v_mbake_ms_range; }
    ms_epoch = cdw_map_epoch; ms_seed(); return 1;
}
static void ms_clear(int why) {   /* (mb_flush_all) every entry is NEW again: their samples mark the written words again before any commit */
    if (!ms_t) return;
    memset(ms_t, 0, MS_TN * sizeof *ms_t); memset(ms_tpg, 0, 0x2000u); memset(ms_vpg, 0, 0x2000u); ms_tn = ms_nl = ms_np = 0; ms_dirty = 0;
    ms_seed(); ms_bump(why ? 6 : 5);
}
static ms_slot *ms_find(uint32_t w, int add) {
    uint32_t h = (w >> 2) * 2654435761u >> 18;
    for (unsigned k = 0; k < 64u; k++, h = (h + 1u) & (MS_TN - 1u)) {
        ms_slot *x = &ms_t[h];
        if (x->w == w) return x;
        if (!x->w) { if (!add || ms_tn >= MS_TN * 3u / 4u) return NULL; x->w = w; ms_tn++; return x; }
    }
    return NULL;
}
static void ms_seed(void) { for (unsigned i = 0; i < sizeof ms_known / sizeof ms_known[0]; i++) { ms_slot *x = ms_find(ms_known[i], 1); if (x) x->f |= MSF_KNOWN; } }
#if !defined(__vita__)
static uint32_t ms_mut_w;   /* host SA2V_MBK_SPLIT_MUT=word: that word is S-class whatever the rules say (mutant: mbake_split=2 must count mismatches) */
static inline int ms_isl(const ms_slot *x) { if (x && x->w == ms_mut_w) return 0; return !x || (x->f & MSF_L) || ms_pg(ms_vpg, x->w); }
#else
static inline int ms_isl(const ms_slot *x) { return !x || (x->f & MSF_L) || ms_pg(ms_vpg, x->w); }
#endif
/* a word became L-class (flag f): bump when an entry may hold it as S now (it is an input word and was S-class) */
static void ms_mark(ms_slot *x, uint8_t f, int why) {
    const int was = ms_isl(x); x->f |= f;
    if ((f & (MSF_CONF | MSF_VAR)) && !ms_pg(ms_vpg, x->w)) { ms_pgset(ms_vpg, x->w); if (ms_pg(ms_tpg, x->w)) { ms_bump(why); return; } }
    if (!was && (x->f & MSF_IN)) ms_bump(why);
}
/* the words [a, a + n) covers: 1 or 2 aligned words, each with its byte mask */
static inline uint32_t ms_cov(uint32_t a, uint32_t n, uint32_t *w, uint8_t *m) {
    const uint32_t o = a & 3u; w[0] = a & ~3u; m[0] = (uint8_t)(((1u << n) - 1u) << o & 15u);
    if (o + n <= 4u) return 1u;
    w[1] = w[0] + 4u; m[1] = (uint8_t)((1u << (o + n - 4u)) - 1u); return 2u;
}
static inline int ms_stk(uint32_t a, uint32_t E) { return a - (E - MS_STK) < 2u * MS_STK; }
/* a record's writes (every sample, every entry): MSF_W */
static void ms_rec_writes(const pk_cap *c) {
    if (!ms_alloc()) return;
    for (uint32_t i = 0; i < c->nops; i++) {
        const uint32_t k = c->ops[i].a >> 28, a = c->ops[i].a & PK_ADDR_MASK;
        if (k == PK_CALL || k == PK_CREAD) continue;
        if (ms_stk(a, mb_E)) continue;
        uint32_t w[2]; uint8_t m[2]; const uint32_t nw = ms_cov(a, k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u, w, m);
        for (uint32_t j = 0; j < nw; j++) { ms_slot *x = ms_find(w[j], 1); if (x && !(x->f & MSF_W)) ms_mark(x, MSF_W, 2); }
    }
}
/* a full check failed on [a, n): the word changes (MSF_VAR) */
static void ms_learn(uint32_t a, uint32_t n) {
    if (!ms_alloc()) return;
    uint32_t w[2]; uint8_t m[2]; const uint32_t nw = ms_cov(a, n, w, m);
    for (uint32_t j = 0; j < nw; j++) { ms_slot *x = ms_find(w[j], 1); if (x && !(x->f & MSF_VAR)) ms_mark(x, MSF_VAR, 3); }
}
/* guest heap free / ReadFile over [lo, hi): table words there are L from now on (memory reused) */
void sa2v_mbake_ms_range(uint32_t lo, uint32_t hi) {
    if (!ms_t || hi <= lo) return;
    int any = 0; for (uint32_t p = lo & ~0xFFFu; p < hi && p >= (lo & ~0xFFFu); p += 0x1000u) if (ms_pg(ms_tpg, p)) { any = 1; break; }
    if (!any) return;
    int hit = 0;
    if (ms_dirty) { for (uint32_t i = 0; i < MS_TN; i++) { ms_slot *x = &ms_t[i]; if (x->w && (x->f & MSF_IN) && x->w + 4u > lo && x->w < hi && !(x->f & MSF_FREE)) { if (!ms_isl(x)) hit = 1; x->f |= MSF_FREE; } } }
    else {   /* the validation list is sorted by address: binary search */
        uint32_t l = 0, r = ms_nl; while (l < r) { const uint32_t mid = (l + r) >> 1; if (ms_t[ms_list[mid]].w + 4u <= lo) l = mid + 1u; else r = mid; }
        for (; l < ms_nl && ms_t[ms_list[l]].w < hi; l++) { ms_slot *x = &ms_t[ms_list[l]]; if (!(x->f & MSF_FREE)) { if (!ms_isl(x)) hit = 1; x->f |= MSF_FREE; } }
    }
    if (hit) ms_bump(4);
}
static int ms_cmp(const void *x, const void *y) { const uint32_t a = ms_t[*(const uint32_t *)x].w, b = ms_t[*(const uint32_t *)y].w; return a < b ? -1 : a > b; }
/* once per frame, before the frame's first replay: every S word of the table against guest memory */
static void ms_frame(const uint8_t *g) {
    extern uint32_t sa2v_d3d9_frame_count(void) __attribute__((weak));
    const uint32_t kp = &sa2v_d3d9_frame_count ? sa2v_d3d9_frame_count() : 0u, kc = rd32g(g, MB_FC);
    if (kp == ms_fkey_p && kc == ms_fkey_c && ++ms_since < MS_FORCE) return;
    ms_fkey_p = kp; ms_fkey_c = kc; ms_since = 0; ms_fser++;
    if (cdw_map_epoch != ms_epoch) { ms_epoch = cdw_map_epoch; ms_bump(5); }
    if (ms_dirty) {   /* new MSF_IN slots: sorted, merged into the address-ordered list */
        qsort(ms_pend, ms_np, sizeof *ms_pend, ms_cmp);
        uint32_t i = 0, j = 0, n = 0;
        while (i < ms_nl || j < ms_np) ms_l2[n++] = (j == ms_np || (i < ms_nl && ms_t[ms_list[i]].w < ms_t[ms_pend[j]].w)) ? ms_list[i++] : ms_pend[j++];
        uint32_t *t = ms_list; ms_list = ms_l2; ms_l2 = t; ms_nl = n; ms_np = 0; ms_dirty = 0; ms_vgen = 0; }
    if (ms_vgen != mb_sgen) { ms_nv = 0; for (uint32_t i = 0; i < ms_nl; i++) { const ms_slot *x = &ms_t[ms_list[i]]; if (!ms_isl(x)) { ms_va[ms_nv].w = x->w; ms_va[ms_nv].v = x->v; ms_va[ms_nv].m = ms_bm[x->m]; ms_va[ms_nv].i = ms_list[i]; ms_nv++; } } ms_vgen = mb_sgen; }
    MSS.vals++;
#if !defined(__vita__)
    const uint64_t tv0 = mb_rt_on > 0 ? mb_tick() : 0u;
#endif
    MSS.vwords += ms_nv;
    for (uint32_t i = 0; i < ms_nv; i++) {
        if (__builtin_expect(((rd32g(g, ms_va[i].w) ^ ms_va[i].v) & ms_va[i].m) != 0u, 0)) {
            ms_slot *x = &ms_t[ms_va[i].i]; if (ms_isl(x)) continue;
            ms_mark(x, MSF_VAR, 0);
            if (sa2v_mbake_split == 2) { static unsigned nshow; if (nshow < 12u) { nshow++; fprintf(stderr, "MBAKE split validation: word %08x mask %x changed %08x -> %08x (frame %u)\n", x->w, x->m, x->v, rd32g(g, x->w), kc); } }
        }
    }
#if !defined(__vita__)
    if (mb_rt_on > 0) mb_rt_val += mb_tick() - tv0;
#endif
}
/* after a passed full check: the entry's words into the table (pass 1), then its L list (pass 2) */
static void ms_partition(mb_ent *e, uint32_t E) {
    for (uint32_t i = 0; i < e->nin; i++) {
        const uint32_t a = e->in[i].a & PK_ADDR_MASK, n = e->in[i].a >> 28, v = e->in[i].v;
        if (ms_stk(a, E)) continue;
        uint32_t w[2]; uint8_t m[2]; const uint32_t nw = ms_cov(a, n, w, m);
        const uint32_t vs = v << 8u * (a & 3u), vh = (a & 3u) ? v >> (32u - 8u * (a & 3u)) : 0u;
        for (uint32_t j = 0; j < nw; j++) {
            ms_slot *x = ms_find(w[j], 1); if (!x) continue;
            const uint32_t vv = j ? vh : vs, bm = ms_bm[m[j]], have = ms_bm[x->m & m[j]];
            if ((x->v ^ vv) & have) { if (!(x->f & MSF_CONF)) ms_mark(x, MSF_CONF, 1); continue; }
            if ((x->m | m[j]) != x->m) { x->v = (x->v & ~bm) | (vv & bm); x->m |= m[j]; ms_vgen = 0; }   /* (more bytes of the word: the validation array again) */
            if (!(x->f & MSF_IN)) { x->f |= MSF_IN; ms_pgset(ms_tpg, x->w); ms_pend[ms_np++] = (uint32_t)(x - ms_t); ms_dirty = 1; }
        }
    }
    static pk_word lw[PK_MAXIN]; uint32_t nl = 0, nv = 0;
    for (int pass = 0; pass < 2; pass++)   /* varying words first (they fail first), then the rest */
        for (uint32_t i = 0; i < e->nin; i++) {
            const uint32_t a = e->in[i].a & PK_ADDR_MASK, n = e->in[i].a >> 28;
            int l = 0, var = 0;
            if (ms_stk(a, E)) l = 1;
            else { uint32_t w[2]; uint8_t m[2]; const uint32_t nw = ms_cov(a, n, w, m);
                   for (uint32_t j = 0; j < nw; j++) { const ms_slot *x = ms_find(w[j], 0); if (ms_isl(x)) l = 1; if (!x || (x->f & (MSF_CONF | MSF_VAR)) || ms_pg(ms_vpg, w[j])) var = 1; } }
            if (l && var == !pass) { lw[nl++] = e->in[i]; nv += var; }
        }
    (void)nv;
    if (nl > e->nl || !e->lw) { pk_word *p = realloc(e->lw, (nl + 1u) * sizeof *p); if (!p) { e->sg = 0; return; } e->lw = p; }
    memcpy(e->lw, lw, nl * sizeof *lw); e->nl = nl; e->sg = mb_sgen;
}
static int mb_full_in(const uint8_t *g, const mb_ent *e, uint32_t E, uint32_t *fa) {   /* today's input loop: 1 = all equal, else *fa = the first failing (addr | n << 28) */
    for (uint32_t i = 0; i < e->nin; i++) {
        const uint32_t a = dnrm(e->in[i].a, E) & PK_ADDR_MASK, n = e->in[i].a >> 28;
        if (pk_rdn(g, a, n) != e->in[i].v) { *fa = a | n << 28; return 0; }
    }
    return 1;
}
/* the input part of mb_ready under mbake_split (1 = all inputs as recorded, as far as this mode checks) */
static int ms_ready_in(const uint8_t *g, mb_ent *e, uint32_t E, int *why) {
    MSS.checks++;
    if (e->sg == mb_sgen && e->lw) {
        for (uint32_t i = 0; i < e->nl; i++) {
            const uint32_t a = e->lw[i].a & PK_ADDR_MASK, n = e->lw[i].a >> 28;
            if (pk_rdn(g, a, n) != e->lw[i].v) { *why = MBF_IN; mv_note(0, a | n << 28); return 0; }
        }
        MSS.lchecks++; MSS.lwords += e->nl;
        if (sa2v_mbake_split == 2 || ++ms_aud >= MS_AUDIT) { uint32_t fa = 0; ms_aud = 0; MSS.audits++;
            if (!mb_full_in(g, e, E, &fa)) { MSS.mism++; ms_learn(fa & PK_ADDR_MASK, fa >> 28); *why = MBF_IN; mv_note(0, fa);
                static unsigned nshow; if (nshow < 12u) { nshow++; fprintf(stderr, "MBAKE split MISMATCH model %08x cls %x: split ready, full check (audit) fails at %08x (size %u) = %08x, frame %u\n", e->model, e->cls, fa & PK_ADDR_MASK, fa >> 28, pk_rdn(g, fa & PK_ADDR_MASK, fa >> 28), rd32g(g, MB_FC)); }
                return 0; } }
        return 1;
    }
    MSS.fchecks++;
    { uint32_t fa = 0; if (!mb_full_in(g, e, E, &fa)) { *why = MBF_IN; mv_note(0, fa); ms_learn(fa & PK_ADDR_MASK, fa >> 28); return 0; } }
    if (!e->pfr) e->pfr = ms_fser + 1u;
    if (ms_fser + 1u >= e->pfr + MS_PROB) ms_partition(e, E); else MSS.prob++;
    return 1;
}
/* every check the replay makes; 0 = replayable now (*why = the fallback reason otherwise) */
static int mb_ready_(const uint8_t *s, uint8_t *g, mb_ent *e, uint32_t E, int *why) {
    const mb_bake *b = e->bk;
#if defined(SA2V_MBK_INP_BUILD) && !defined(__vita__)
    mbi_check(e, g, E);
#endif
    const int split = sa2v_mbake_split && ms_alloc();
#if !defined(__vita__)
    const uint64_t tf0 = mb_rt_on > 0 ? mb_tick() : 0u;
#endif
    if (split) ms_frame(g);   /* once per frame, before anything of this call: the table validation precedes the frame's first replay */
#if !defined(__vita__)
    if (mb_rt_on > 0) mb_rt_fr += mb_tick() - tf0;
#endif
    if (e->has_cw) { uint16_t cw; memcpy(&cw, s + MB_CW, 2); if (cw != e->cw) { *why = MBF_GEN; return 0; } }
    if (e->epoch != cdw_map_epoch) { *why = MBF_EPOCH; return 0; }
    if (E != e->E) { *why = MBF_E; return 0; }
    for (uint32_t i = 0; i < e->nnd; i++) if (sa2v_cdw_nd_sig_at(e->nd_i[i]) != e->nd_sig[i]) { *why = MBF_ND; return 0; }
#if !defined(__vita__)
    const uint64_t ti0 = mb_rt_on > 0 ? mb_tick() : 0u;
#  define MB_RT_IN() do { if (mb_rt_on > 0) mb_rt_in += mb_tick() - ti0; } while (0)
#else
#  define MB_RT_IN() ((void)0)
#endif
    if (split) { const int ok = ms_ready_in(g, e, E, why); MB_RT_IN(); if (!ok) return 0; }
    else {
    for (uint32_t i = 0; i < e->nin; i++) {
        const uint32_t a = dnrm(e->in[i].a, E) & PK_ADDR_MASK, n = e->in[i].a >> 28;
        if (pk_rdn(g, a, n) != e->in[i].v) { *why = MBF_IN; mv_note(0, a | n << 28); MB_RT_IN(); return 0; }
    }
    MB_RT_IN(); }
    for (uint32_t i = 0; i < b->ngk; i++) { const mb_gk *x = &b->gk[i];
        for (unsigned j = 0; j < 16u; j++) if ((x->gm >> j & 1u) && g[x->src + j] != x->v[j]) { *why = MBF_GK; return 0; } }
    if (b->nd) {
        const sa2v_gfx_state *st = sa2v_d3d9_lbk_state(); if (!st) { *why = MBF_V2; return 0; }
        if (((b->chk & 1u) && st->vs != b->cvs) || ((b->chk & 2u) && st->ps != b->cps) || ((b->chk & 4u) && st->decl != b->cdecl)
            || ((b->chk & 8u) && (st->stream[0].vb != b->cvb || st->stream[0].offset != b->coff || st->stream[0].stride != b->cstride))) { *why = MBF_INH; return 0; }
        for (uint32_t i = 0; i < b->nvb; i++) { uint32_t by = 0, wg = 0; if (!sa2v_d3d9_lbk_vb_bytes(b->vb[i], &by, &wg) || wg != b->vwg[i]) { *why = MBF_VB; return 0; } }
    }
    return 1;
}
#if !defined(__vita__)
static int mb_ready(const uint8_t *s, uint8_t *g, mb_ent *e, uint32_t E, int *why) {
    if (mb_rt_on < 0) mb_rt_on = getenv("SA2V_MBK_RTIME") != NULL;
    if (!mb_rt_on) return mb_ready_(s, g, e, E, why);
    const uint64_t t0 = mb_tick();
    const int r = mb_ready_(s, g, e, E, why);
    mb_rt_ns += mb_tick() - t0; mb_rt_n++;
    return r;
}
#else
#define mb_ready mb_ready_
#endif
/* mbake=4 (replay check): the replay path itself runs at the hook into shadows (mb_chk = 1: no guest write, no front-end setter, no backend
 * record); the stock call then runs and its draws / exit state / guest words / registers / upload flush are compared with what the replay made.
 * This catches faults in the replay code (sa2v_mbake_mut 1-4) that the verify mode (mbake=2, an independent prediction from the bake) cannot. */
static int mb_chk;
static sa2v_gfx_state *mb_cx;                    /* check: the front end as the replay's exit leaves it (from the state at the hook) */
#define MB_CWN PK_MAXOPS
static struct { uint32_t a, n, v; } mb_cw[MB_CWN]; static uint32_t mb_cwn;   /* check: the replay's guest writes, in order (values as written) */
static sa2v_v2_hdr mb_ch; static sa2v_v2_item mb_cit[MB_DR]; static int mb_clate, mb_cpend; static uint32_t mb_crx[3];
static void mb_ops(uint8_t *g, const mb_ent *e, uint32_t E) {
    for (uint32_t i = 0; i < e->nops; i++) {
        if (sa2v_mbake_mut == 3 && i == e->nops / 2u) continue;
        const uint32_t a = dnrm(e->ops[i].a, E) & PK_ADDR_MASK, k = e->ops[i].a >> 28, v = e->ops[i].v;
        if (mb_chk) {
            if (mb_cwn >= MB_CWN) continue;
            uint32_t n = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u, x = v;
            if (k == PK_STAMP) x = rd32g(g, MB_FC); else if (k == PK_COPY) x = rd32g(g, dnrm(v, E) & PK_ADDR_MASK); else if (k != PK_W1 && k != PK_W2 && k != PK_W4) continue;
            if (n == 1u) x &= 0xFFu; else if (n == 2u) x &= 0xFFFFu;
            mb_cw[mb_cwn].a = a; mb_cw[mb_cwn].n = n; mb_cw[mb_cwn].v = x; mb_cwn++;
            continue;
        }
        switch (k) {
        case PK_W4: memcpy(g + a, &v, 4); break;
        case PK_W1: g[a] = (uint8_t)v; break;
        case PK_W2: { const uint16_t h = (uint16_t)v; memcpy(g + a, &h, 2); break; }
        case PK_STAMP: memcpy(g + a, g + MB_FC, 4); break;
        case PK_COPY: memmove(g + a, g + (dnrm(v, E) & PK_ADDR_MASK), 4); break;
        default: break;
        }
    }
}
static void mb_exit(uint8_t *g, const mb_bake *b, const uint8_t (*rows)[16]) {
    struct sa2v_d3d9 *d = sa2v_d3d9_lbk_dev();
    if (mb_chk) {   /* the same items in the same order, into the shadow front end */
        sa2v_gfx_state *x = mb_cx;
        if (b->xmisc & 1u) x->vs = b->xvs;
        if (b->xmisc & 2u) x->ps = b->xps;
        if (b->xmisc & 4u) x->decl = b->xdecl;
        if (b->xmisc & 8u) { x->stream[0].vb = b->xvb; x->stream[0].offset = b->xoff; x->stream[0].stride = b->xstride; }
        for (uint32_t i = 0; i < b->nxtex; i++) x->tex[b->xtex[i][0]] = b->xtex[i][1];
        for (uint32_t i = 0; i < b->nxrs; i++) x->rs[b->xrs[i].r] = b->xrs[i].v ^ (sa2v_mbake_mut == 2 && i == 0 ? 1u : 0u);
        for (uint32_t i = 0; i < b->nxss; i++) x->ss[b->xss[i].st][b->xss[i].ty] = b->xss[i].v;
        for (uint32_t i = 0; i < b->nxc; i++) { const mb_xc *c = &b->xc[i]; for (unsigned j = 0; j < c->n; j++)
            memcpy(c->ps ? x->psf[c->start + j] : x->vsf[c->start + j], c->kind ? (const void *)rows[c->vi + j] : (const void *)b->xf[c->vi + j], 16); }
        (void)g; (void)d; return;
    }
    if (b->xmisc & 1u) sa2v_d3d9_lbk_set_shader_id(0, b->xvs);
    if (b->xmisc & 2u) sa2v_d3d9_lbk_set_shader_id(1, b->xps);
    if (b->xmisc & 4u) sa2v_d3d9_fe_set_decl_id(d, b->xdecl);
    if (b->xmisc & 8u) sa2v_d3d9_fe_set_stream_id(d, 0, b->xvb, b->xoff, b->xstride);
    for (uint32_t i = 0; i < b->nxtex; i++) sa2v_d3d9_fe_set_texture_id(d, b->xtex[i][0], b->xtex[i][1]);
    for (uint32_t i = 0; i < b->nxrs; i++) sa2v_d3d9_fe_set_rs(d, b->xrs[i].r, b->xrs[i].v ^ (sa2v_mbake_mut == 2 && i == 0 ? 1u : 0u));   /* (mutant 2: the first exit render state wrong; skipping it was equivalent: the call leaves it as it found it) */
    for (uint32_t i = 0; i < b->nxss; i++) sa2v_d3d9_fe_set_sampler(d, b->xss[i].st, b->xss[i].ty, b->xss[i].v);
    for (uint32_t i = 0; i < b->nxc; i++) { const mb_xc *x = &b->xc[i]; sa2v_d3d9_fe_set_consts_host(d, x->ps, x->start, x->kind ? (const void *)rows[x->vi] : (const void *)b->xf[x->vi], x->n); }
    (void)g;
}
static int mb_replay(const uint8_t *s, uint8_t *g, mb_ent *e, uint32_t E, uint32_t *rx) {
    const mb_bake *b = e->bk; int why = 0;
#if !defined(__vita__)
    { static int init; static uint32_t ms[64]; static unsigned nm; static int excl;   /* host bisection: SA2V_MBK_MSET=[!]m1,m2,... replays only (or all but) these models */
      if (!init) { init = 1; const char *v = getenv("SA2V_MBK_MSET"); if (v) { if (*v == '!') { excl = 1; v++; } while (*v && nm < 64u) { ms[nm++] = (uint32_t)strtoul(v, (char **)&v, 16); if (*v == ',') v++; else break; } } }
      if (nm && !mb_chk) { unsigned i; for (i = 0; i < nm && ms[i] != e->model; i++) {} if ((i < nm) == excl) return 0; } }
#endif
    if (!mb_ready(s, g, e, E, &why)) { MS.fb[why]++; return 0; }
    static sa2v_v2_hdr h; static sa2v_v2_item it[MB_DR]; static uint8_t rows[MB_GS][16];
    int p24 = 0; uint32_t m[16], fb[16];
    if (b->has_flush) { if (!sa2v_dlo_mbk(m, fb, &p24, 0)) { MS.fb[MBF_PEND]++; return 0; } memcpy(h.cam[0], m, 64); memcpy(h.cam[4], fb, 64); }
    for (uint32_t i = 0; i < b->ngs; i++) { mb_grow_read(g, &b->gs[i], rows[i]); if (sa2v_mbake_mut == 1 && i == 0) rows[0][0] ^= 1u; }   /* before the replayed writes */
    if (b->nd) {
        h.n = b->nd; h.pad[0] = h.pad[1] = 0; h.pad[2] = b->has_flush ? SA2V_V2H_MTX | (p24 ? SA2V_V2H_P24 : 0u) : 0u;   /* (no upload taken: rows 0..7 are GUEST rows, MB_GB) */
        for (uint32_t i = 0; i < b->nhr; i++) memcpy(h.cam[MB_GB(b) + i], rows[i], 16);
        if (!mb_chk) mbk_stamp++;
        for (uint32_t k = 0; k < b->nd; k++) {
            it[k] = b->it[k];
            if (mb_chk) { it[k].cb = (uint16_t)b->blk[k][0]; it[k].rsb = (uint16_t)b->blk[k][1]; it[k].ssb = (uint16_t)b->blk[k][2]; continue; }   /* (check: block ids, resolved there) */
            const int c0 = mb_slot(0, b->blk[k][0]), c1 = mb_slot(1, b->blk[k][1]), c2 = mb_slot(2, b->blk[k][2]);
            if (c0 < 0 || c1 < 0 || c2 < 0) { MS.fb[MBF_DEF]++; return 0; }
            it[k].cb = (uint16_t)c0; it[k].rsb = (uint16_t)c1; it[k].ssb = (uint16_t)c2;
        }
        if (mb_chk) { memcpy(&mb_ch, &h, sizeof h); memcpy(mb_cit, it, b->nd * sizeof it[0]); }
        else if (!sa2v_d3d9_mbk_batch(&h, it)) { MS.fb[MBF_BATCH]++; return 0; }
    }
    const int late = b->has_flush && sa2v_mbake_mut != 4;
    if (mb_chk) mb_clate = late;
    else if (late) sa2v_dlo_mbk(m, fb, &p24, 1);   /* the upload is taken: its late flush = the stock flush's registers */
#if !defined(__vita__)
    { static int lo = -2, hi; if (lo == -2) { const char *v = getenv("SA2V_MBK_TRACE"); lo = -1; if (v) sscanf(v, "%d-%d", &lo, &hi); }
      const uint32_t fc = rd32g(g, MB_FC); const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state();
      if (!mb_chk && lo >= 0 && (int)fc >= lo && (int)fc <= hi) { int has = -1; uint32_t v27 = 0; const mb_rsv *rv = mbk[1][b->blk[0][1]].p; for (uint32_t i = 0; i < mbk[1][b->blk[0][1]].bytes / sizeof *rv; i++) if (rv[i].r == 27u) { has = 1; v27 = rv[i].v; }
        fprintf(stderr, "MBKTRACE replay fc %u model %08x cls %u nd %u fe-rs27 %u rsb27 %d/%u xrs27", fc, e->model, e->cls, b->nd, fe ? fe->rs[27] : 9u, has, v27);
        for (uint32_t i = 0; i < b->nxrs; i++) if (b->xrs[i].r == 27u) fprintf(stderr, " %u", b->xrs[i].v);
        fprintf(stderr, "\n"); } }
#endif
    mb_ops(g, e, E);
    mb_exit(g, b, (const uint8_t (*)[16])rows);
#if !defined(__vita__)
    if (mb_trace_on(g)) { const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state(); fprintf(stderr, "MBKPOST fc %u model %08x fe27 %u cache27 %x\n", rd32g(g, MB_FC), e->model, fe ? fe->rs[27] : 9u, mb_rs_cache(g, 27)); }
#endif
#if !defined(__vita__)
    mb_incall = 0;
#endif
    rx[0] = e->regs[0]; rx[1] = e->regs[1]; rx[2] = e->regs[2];
    if (!mb_chk) { MS.replays++; MS.rdraws += b->nd; }
    return 1;
}
/* verify: the replay's predicted front end against the stock call's tapped state, its exit state, its guest writes and registers */
static unsigned mb_vshow;
static struct { uint32_t model, cls, n; char what[24]; } mb_vbad[64]; static unsigned mb_vbad_n;
static void mb_vnote2(const mb_ent *e, const char *what, unsigned k, unsigned r, uint32_t stock, uint32_t pred, uint32_t pre) {
    unsigned i; for (i = 0; i < mb_vbad_n; i++) if (mb_vbad[i].model == e->model && mb_vbad[i].cls == e->cls && !strcmp(mb_vbad[i].what, what)) break;
    if (i == mb_vbad_n && mb_vbad_n < 64u) { mb_vbad[i].model = e->model; mb_vbad[i].cls = e->cls; snprintf(mb_vbad[i].what, sizeof mb_vbad[i].what, "%s", what); mb_vbad_n++; }
    if (i < 64u) mb_vbad[i].n++;
    if (mb_vshow >= 40u || (i < 64u && mb_vbad[i].n > 2u)) return; mb_vshow++;
    fprintf(stderr, "MBAKE verify mismatch model %08x cls %u: %s draw %u item %u: stock %08x predicted %08x at the hook %08x\n", e->model, e->cls, what, k, r, stock, pred, pre);
}
static void mb_vnote(const mb_ent *e, const char *what, unsigned k, unsigned r) { mb_vnote2(e, what, k, r, 0, 0, 0); }
static void mb_verify_post(uint8_t *g, uint32_t eax, uint32_t ecx, uint32_t edx) {
    mb_ent *e = mb_vent; mb_vent = NULL; sa2v_d3d9_lbk_tap = NULL; mb_vcur = 0;
    if (!e || !e->bk) return;
#if !defined(__vita__)
    if (mb_trace_on(g)) { const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state(); fprintf(stderr, "MBKPOST fc %u model %08x fe27 %u cache27 %x\n", rd32g(g, MB_FC), e->model, fe ? fe->rs[27] : 9u, mb_rs_cache(g, 27)); }
#endif
    const mb_bake *b = e->bk; int bad = 0; MS.v_calls++;
    if (mb_tbad || mb_tn != b->nd) { MS.v_nd++; uint32_t kinds = 0; for (unsigned k = 0; k < mb_tn && k < 8u; k++) kinds |= (uint32_t)(mb_tkind[k] & 15) << (4u * k);
        uint32_t pr = 0; for (unsigned k = 0; k < mb_tn && k < 8u; k++) pr |= (mb_tdr[k].prim & 15u) << (4u * k);
        mb_vnote2(e, "draw count", mb_tn, b->nd, kinds, pr, cdw_map_epoch); bad = 1;
        { static unsigned nd_show; if (nd_show < 6u) { nd_show++; char l[900]; int o = snprintf(l, sizeof l, "MBAKE draw lists model %08x: baked", e->model);
            for (uint32_t k = 0; k < b->nd && o < 400; k++) o += snprintf(l + o, sizeof l - (size_t)o, " [vb %u st %u n %u decl %u t0 %u]", b->it[k].vb, b->it[k].start, b->it[k].count, b->it[k].decl, b->it[k].tex[0]);
            o += snprintf(l + o, sizeof l - (size_t)o, " | nd %u", e->nnd); for (uint32_t k = 0; k < e->nnd; k++) o += snprintf(l + o, sizeof l - (size_t)o, " %u:%08x/%08x", e->nd_i[k], e->nd_sig[k], sa2v_cdw_nd_sig_at(e->nd_i[k]));
            o += snprintf(l + o, sizeof l - (size_t)o, " | stock");
            for (uint32_t k = 0; k < mb_tn && k < MB_DR && o < 860; k++) { const sa2v_gfx_state *q = &mb_tst[k]; o += snprintf(l + o, sizeof l - (size_t)o, " [vb %u st %u n %u decl %u t0 %u vs %u]", q->stream[0].vb, mb_tdr[k].start_vertex + (q->stream[0].stride ? q->stream[0].offset / q->stream[0].stride : 0u), mb_tdr[k].prim_count, q->decl, q->tex[0], q->vs); }
            fprintf(stderr, "%s\n", l); } } }
    static sa2v_gfx_state x;
    for (uint32_t k = 0; !bad && k < b->nd; k++) {
        const sa2v_gfx_state *st = &mb_tst[k]; const sa2v_gfx_draw *dr = &mb_tdr[k]; const sa2v_v2_item *it = &b->it[k];
        /* predicted: the front end at the hook + the item */
        memcpy(&x, mb_pre, sizeof x);
#if !defined(__vita__)
        if (k == 0) { static int lo = -2, hi; if (lo == -2) { const char *v = getenv("SA2V_MBK_TRACE"); lo = -1; if (v) sscanf(v, "%d-%d", &lo, &hi); }
          const uint32_t fc = rd32g(g, MB_FC); if (lo >= 0 && (int)fc >= lo && (int)fc <= hi) fprintf(stderr, "MBKTRACE verify fc %u model %08x cls %u nd %u pre-rs27 %u stock-rs27 %u\n", fc, e->model, e->cls, b->nd, mb_pre->rs[27], st->rs[27]); }
#endif
        const sa2v_v2_cblk *cb = mbk[0][b->blk[k][0]].p; x.vs = cb->vs; x.ps = cb->ps;
        for (uint32_t c = 0; c < cb->n; c++) { const sa2v_v2_creg *q = &cb->r[c]; float v[4];
            if (!q->kind) memcpy(v, q->v, 16); else if (q->kind >= 1u + MB_GB(b)) memcpy(v, mb_vgr[q->kind - 1u - MB_GB(b)], 16); else if (q->kind <= 4u) memcpy(v, &mb_t1[4u * (q->kind - 1u)], 16); else memcpy(v, &mb_t2[4u * (q->kind - 5u)], 16);
            memcpy(q->ps ? x.psf[q->reg] : x.vsf[q->reg], v, 16); }
        const mb_rsv *rv = mbk[1][b->blk[k][1]].p; for (uint32_t i = 0; i < mbk[1][b->blk[k][1]].bytes / sizeof *rv; i++) x.rs[rv[i].r] = rv[i].v;
        const sa2v_v2_ssb *sb = mbk[2][b->blk[k][2]].p; for (unsigned s = 0; s < 4u; s++) for (unsigned q = 1; q < SA2V_GFX_SS_TYPES; q++) if (sb->m[s] >> q & 1u) x.ss[s][q] = sb->v[s][q];
        for (unsigned s = 0; s < 4u; s++) if (it->texm >> s & 1u) x.tex[s] = it->tex[s];
        x.decl = it->decl;
        if (mb_tkind[k] != 0 || dr->prim != it->prim || dr->prim_count != it->count || !st->stream[0].stride || st->stream[0].vb != it->vb || st->stream[0].stride != it->stride
            || dr->start_vertex + st->stream[0].offset / st->stream[0].stride != it->start) { MS.v_draw++; mb_vnote(e, "draw", k, 0); bad = 1; break; }
        if (st->vs != x.vs || st->ps != x.ps || st->decl != x.decl) { MS.v_misc++; mb_vnote(e, "shader / decl", k, 0); bad = 1; }
        for (unsigned r = 0; r < 256u; r++) if (memcmp(st->vsf[r], x.vsf[r], 16)) { MS.v_vsf++; mb_vnote(e, "VS constant", k, r); bad = 1; break; }
        for (unsigned r = 0; r < 224u; r++) if (memcmp(st->psf[r], x.psf[r], 16)) { MS.v_psf++; mb_vnote(e, "PS constant", k, r); bad = 1; break; }
        for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (st->rs[r] != x.rs[r]) { MS.v_rs++; mb_vnote2(e, "render state", k, r, st->rs[r], x.rs[r], mb_pre->rs[r]); bad = 1; break; }
        for (unsigned q = 0; q < SA2V_GFX_SAMPLERS * SA2V_GFX_SS_TYPES; q++) if (st->ss[q >> 4][q & 15u] != x.ss[q >> 4][q & 15u]) { MS.v_ss++; mb_vnote2(e, "sampler", k, q, st->ss[q >> 4][q & 15u], x.ss[q >> 4][q & 15u], mb_pre->ss[q >> 4][q & 15u]); bad = 1; break; }
        if (memcmp(st->tex, x.tex, sizeof x.tex)) { MS.v_tex++; mb_vnote(e, "texture", k, 0); bad = 1; }
    }
    /* exit */
    if (!bad) {
        const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
        memcpy(&x, mb_pre, sizeof x);
        if (b->has_flush) { for (unsigned r = 0; r < 4u; r++) { memcpy(x.vsf[r], &mb_t1[4u * r], 16); memcpy(x.psf[100u + r], &mb_t1[4u * r], 16); memcpy(x.vsf[12u + r], &mb_t2[4u * r], 16); } }
        if (b->xmisc & 1u) x.vs = b->xvs; if (b->xmisc & 2u) x.ps = b->xps; if (b->xmisc & 4u) x.decl = b->xdecl;
        if (b->xmisc & 8u) { x.stream[0].vb = b->xvb; x.stream[0].offset = b->xoff; x.stream[0].stride = b->xstride; }
        for (uint32_t i = 0; i < b->nxtex; i++) x.tex[b->xtex[i][0]] = b->xtex[i][1];
        for (uint32_t i = 0; i < b->nxrs; i++) x.rs[b->xrs[i].r] = b->xrs[i].v;
        for (uint32_t i = 0; i < b->nxss; i++) x.ss[b->xss[i].st][b->xss[i].ty] = b->xss[i].v;
        for (uint32_t i = 0; i < b->nxc; i++) { const mb_xc *c = &b->xc[i]; for (unsigned j = 0; j < c->n; j++) memcpy(c->ps ? x.psf[c->start + j] : x.vsf[c->start + j], c->kind ? (const void *)mb_vgr[c->vi + j] : (const void *)b->xf[c->vi + j], 16); }
        int xb = 0;
        if (st->vs != x.vs || st->ps != x.ps || st->decl != x.decl || memcmp(&st->stream[0], &x.stream[0], 12)) xb = 1;
        if (memcmp(st->vsf, x.vsf, sizeof x.vsf) || memcmp(st->psf[0], x.psf[0], 224u * 16u) || memcmp(st->rs, x.rs, sizeof x.rs) || memcmp(st->ss, x.ss, sizeof x.ss) || memcmp(st->tex, x.tex, sizeof x.tex)) xb = 1;
        if (xb) { MS.v_exit++; mb_vnote(e, "exit state", b->nd, 0); bad = 1; }
    }
    /* guest writes and registers */
    if (!bad) {
        if (!e->olast && (e->olast = malloc(e->nops + 1u)) != NULL)
            for (uint32_t i = 0; i < e->nops; i++) { e->olast[i] = 1; for (uint32_t j = i + 1u; j < e->nops; j++) if ((e->ops[j].a & PK_ADDR_MASK) == (e->ops[i].a & PK_ADDR_MASK)) { e->olast[i] = 0; break; } }
        for (uint32_t i = 0; e->olast && i < e->nops; i++) {
            const uint32_t a = dnrm(e->ops[i].a, mb_vE) & PK_ADDR_MASK, k = e->ops[i].a >> 28, v = e->ops[i].v;
            uint32_t want = v, n = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u;
            if (k == PK_STAMP) want = rd32g(g, MB_FC); else if (k == PK_COPY) { want = rd32g(g, dnrm(v, mb_vE) & PK_ADDR_MASK); n = 4u; }
            /* a later op may overwrite the same bytes: only the last write of an address is compared */
            const int later = !e->olast[i];
            if (!later && pk_rdn(g, a, n) != want) { MS.v_ops++; mb_vnote(e, "guest write", i, a); bad = 1; break; }
        }
        if (eax != e->regs[0]) { MS.v_regs++; mb_vnote(e, "exit registers", 0, 0); bad = 1; }   /* ECX/EDX are dead after 0x42BED0 (cdw_42bed0 does not reproduce them) */
    }
    if (bad) MS.v_bad++;
}

/* mbake=4: the stock call against what the replay path made at the hook (mb_chk) */
static void mb_check_post(uint8_t *g, uint32_t eax, uint32_t ecx, uint32_t edx) {
    mb_ent *e = mb_vent; mb_vent = NULL; sa2v_d3d9_lbk_tap = NULL; mb_vcur = 0;
    if (!e || !e->bk) return;
    const mb_bake *b = e->bk; int bad = 0; MS.v_calls++;
    static sa2v_gfx_state x; uint32_t t1[16], t2[16];
    if (b->nd && (mb_ch.pad[2] & SA2V_V2H_MTX)) { uint32_t m[16], fb[16]; memcpy(m, mb_ch.cam[0], 64); memcpy(fb, mb_ch.cam[4], 64); sa2v_dlo_regs(m, (mb_ch.pad[2] & SA2V_V2H_P24) != 0, fb, t1, t2); }
    if (mb_tbad || mb_tn != b->nd) { MS.v_nd++; mb_vnote(e, "check draw count", mb_tn, b->nd); bad = 1; }
    for (uint32_t k = 0; !bad && k < b->nd; k++) {   /* the worker's v2_exec on the replay's header + items: the state at the hook + blocks + item */
        const sa2v_gfx_state *st = &mb_tst[k]; const sa2v_gfx_draw *dr = &mb_tdr[k]; const sa2v_v2_item *it = &mb_cit[k];
        memcpy(&x, mb_pre, sizeof x);
        const sa2v_v2_cblk *cb = mbk[0][it->cb].p; x.vs = cb->vs; x.ps = cb->ps;
        for (uint32_t c = 0; c < cb->n; c++) { const sa2v_v2_creg *q = &cb->r[c]; float v[4];
            if (!q->kind) memcpy(v, q->v, 16); else if (q->kind >= 1u + MB_GB(b)) memcpy(v, mb_ch.cam[(q->kind - 1u) & 15u], 16); else if (q->kind <= 4u) memcpy(v, &t1[4u * (q->kind - 1u)], 16); else memcpy(v, &t2[4u * (q->kind - 5u)], 16);
            memcpy(q->ps ? x.psf[q->reg] : x.vsf[q->reg], v, 16); }
        const mb_rsv *rv = mbk[1][it->rsb].p; for (uint32_t i = 0; i < mbk[1][it->rsb].bytes / sizeof *rv; i++) x.rs[rv[i].r] = rv[i].v;
        const sa2v_v2_ssb *sb = mbk[2][it->ssb].p; for (unsigned t = 0; t < 4u; t++) for (unsigned q = 1; q < SA2V_GFX_SS_TYPES; q++) if (sb->m[t] >> q & 1u) x.ss[t][q] = sb->v[t][q];
        for (unsigned t = 0; t < 4u; t++) if (it->texm >> t & 1u) x.tex[t] = it->tex[t];
        x.decl = it->decl;
        if (mb_tkind[k] != 0 || dr->prim != it->prim || dr->prim_count != it->count || !st->stream[0].stride || st->stream[0].vb != it->vb || st->stream[0].stride != it->stride
            || dr->start_vertex + st->stream[0].offset / st->stream[0].stride != it->start) { MS.v_draw++; mb_vnote(e, "check draw", k, 0); bad = 1; break; }
        if (st->vs != x.vs || st->ps != x.ps || st->decl != x.decl) { MS.v_misc++; mb_vnote(e, "check shader / decl", k, 0); bad = 1; }
        for (unsigned r = 0; r < 256u; r++) if (memcmp(st->vsf[r], x.vsf[r], 16)) { MS.v_vsf++; mb_vnote(e, "check VS constant", k, r); bad = 1; break; }
        for (unsigned r = 0; r < 224u; r++) if (memcmp(st->psf[r], x.psf[r], 16)) { MS.v_psf++; mb_vnote(e, "check PS constant", k, r); bad = 1; break; }
        for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (st->rs[r] != x.rs[r]) { MS.v_rs++; mb_vnote2(e, "check render state", k, r, st->rs[r], x.rs[r], mb_pre->rs[r]); bad = 1; break; }
        if (memcmp(st->ss, x.ss, sizeof x.ss)) { MS.v_ss++; mb_vnote(e, "check sampler", k, 0); bad = 1; }
        if (memcmp(st->tex, x.tex, sizeof x.tex)) { MS.v_tex++; mb_vnote(e, "check texture", k, 0); bad = 1; }
    }
    /* the upload: the replay takes it exactly when the stock call flushed it */
    const int flushed = mb_cpend && !sa2v_dlo_pend;
    if (mb_clate != flushed) { MS.v_late++; mb_vnote2(e, "check upload take", 0, 0, (uint32_t)flushed, (uint32_t)mb_clate, (uint32_t)mb_cpend); bad = 1; }
    /* exit state: the shadow + the taken upload's late-flush registers */
    if (!bad) {
        const sa2v_gfx_state *st = sa2v_d3d9_lbk_state();
        if (mb_clate) { for (unsigned r = 0; r < 4u; r++) { memcpy(mb_cx->vsf[r], &mb_t1[4u * r], 16); memcpy(mb_cx->psf[100u + r], &mb_t1[4u * r], 16); memcpy(mb_cx->vsf[12u + r], &mb_t2[4u * r], 16); } }
        const sa2v_gfx_state *y = mb_cx; int xb = 0;
        if (st->vs != y->vs || st->ps != y->ps || st->decl != y->decl || memcmp(&st->stream[0], &y->stream[0], 12)) xb = 1;
        if (memcmp(st->vsf, y->vsf, sizeof y->vsf) || memcmp(st->psf[0], y->psf[0], 224u * 16u) || memcmp(st->rs, y->rs, sizeof y->rs) || memcmp(st->ss, y->ss, sizeof y->ss) || memcmp(st->tex, y->tex, sizeof y->tex)) xb = 1;
        if (xb) { MS.v_exit++; unsigned r = 0; while (r < SA2V_GFX_RS && st->rs[r] == y->rs[r]) r++; mb_vnote2(e, "check exit state", b->nd, r, r < SA2V_GFX_RS ? st->rs[r] : 0, r < SA2V_GFX_RS ? y->rs[r] : 0, r < SA2V_GFX_RS ? mb_pre->rs[r] : 0); bad = 1; }
    }
    /* guest words: every word the replay wrote holds, after the stock call, the replay's last value; every op address of the entry was written */
    if (!bad) {
        for (uint32_t i = 0; i < mb_cwn && !bad; i++) {
            uint32_t j = i + 1u; while (j < mb_cwn && !(mb_cw[j].a <= mb_cw[i].a + mb_cw[i].n - 1u && mb_cw[i].a <= mb_cw[j].a + mb_cw[j].n - 1u)) j++;
            if (j < mb_cwn) continue;   /* (a later write overlaps: that one is compared) */
            if (pk_rdn(g, mb_cw[i].a, mb_cw[i].n) != mb_cw[i].v) { MS.v_ops++; mb_vnote2(e, "check guest write", i, mb_cw[i].a, pk_rdn(g, mb_cw[i].a, mb_cw[i].n), mb_cw[i].v, 0); bad = 1; }
        }
        for (uint32_t i = 0; i < e->nops && !bad; i++) {
            const uint32_t k = e->ops[i].a >> 28; if (k == PK_CALL || k == PK_CREAD) continue;
            const uint32_t a = dnrm(e->ops[i].a, mb_vE) & PK_ADDR_MASK; uint32_t j = 0; while (j < mb_cwn && mb_cw[j].a != a) j++;
            if (j == mb_cwn) { MS.v_ops++; mb_vnote2(e, "check write missing", i, a, 0, 0, 0); bad = 1; }
        }
        if (eax != mb_crx[0]) { MS.v_regs++; mb_vnote(e, "check exit registers", 0, 0); bad = 1; }
    }
    if (bad) MS.v_bad++;
}

/* ---------------------------------------------------------------------------------------------- the hook */
/* body_42b5a0, 0x42B6E2, before push ebx / call 0x42BED0: 1 = replayed (skip the call; rx = eax, ecx, edx as 0x42BED0 leaves them) */
#if !defined(__vita__)
static void mb_trtap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {   /* trace: the front end's RS 27 at every tapped draw */
    if (mb_trg && mb_trace_on(mb_trg)) fprintf(stderr, "MBKDRAW fc %u k %d rs27 %u prim %u n %u vs %u\n", rd32g(mb_trg, MB_FC), kind, st->rs[27], g->prim, g->prim_count, st->vs);
}
#endif
#if !defined(__vita__)
extern void (*sa2v_d3d9_rs_trace)(uint32_t state, uint32_t value, int changed);
static void mb_rstr(uint32_t st, uint32_t v, int ch) { if (st == 27u && mb_trg && mb_trace_on(mb_trg)) fprintf(stderr, "MBKRS fc %u rs27 <- %u changed %d in-mbake-call %d cache27 %x\n", rd32g(mb_trg, MB_FC), v, ch, mb_incall, mb_rs_cache(mb_trg, 27)); }
#endif
static int mb_out;   /* the census outcome of this call: 0 skipped (class / tap / land), 1 sampling / no entry, 2 baked but fell back, 3 replayed, 4 verified, 5 rejected entry */
static int mb_pre_(uint8_t *s, uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp, uint32_t *rx) {
    (void)s;
    MS.calls++;
#if !defined(__vita__)
    sa2v_mbake_host_tick();
#endif
    mb_cur = NULL; mb_out = 0;
#if !defined(__vita__)
    mb_trg = g; if (!sa2v_d3d9_lbk_tap && mb_trace_on(g)) sa2v_d3d9_lbk_tap = mb_trtap;
    sa2v_d3d9_rs_trace = mb_trace_on(g) ? mb_rstr : NULL; mb_incall = 1;
    if (sa2v_d3d9_lbk_tap == mb_trtap && !mb_trace_on(g)) sa2v_d3d9_lbk_tap = NULL;
#endif
    if (cls == 2u) { MS.skip_cls++; return 0; }                   /* deformed queue: vertices per frame (ce60-skeljob) */
#if !defined(__vita__)
    if (sa2v_d3d9_lbk_tap == mb_trtap) sa2v_d3d9_lbk_tap = NULL;   /* (the trace tap: off during the call, back at the next one) */
#endif
    if (sa2v_d3d9_lbk_tap) { MS.skip_tap++; return 0; }           /* the land bake (or another tap) is capturing this call */
    if (cls == 3u && !(sa2v_mbake_land && (!sa2v_land_bake || sa2v_lbk_cur_st == 0xFEu || sa2v_lbk_cur_st == 4u /* LBS_REJ */))) { MS.skip_land++; return 0; }
    mb_out = 1;
    if (!mb_gen_check()) return 0;
    mb_ent *e = mb_find(model, cls); if (!e) return 0;
    e->calls++;
    const uint32_t E = esp - 8u;                                  /* 0x42BED0's ESP at entry (push ebx, then the return address) */
    if (e->state == MBS_OK) {
        MS.ok_calls++; mb_out = 2;
        if (!sa2v_d3d9_mbk_ok()) { MS.fb[MBF_V2]++; return 0; }
        if (sa2v_mbake == 1) {
            if (!mb_replay(s, g, e, E, rx)) return 0;
            mb_out = 3;
            memcpy(g + esp - 4u, &model, 4); { const uint32_t ra = (cls & MB_CLS_H2) ? MB_RA_H2 : 0x0042B6E8u; memcpy(g + esp - 8u, &ra, 4); }   /* the stack below ESP as the call leaves it */
            return 1;
        }
        if (sa2v_mbake == 4 && mb_tap_alloc() && (mb_cx || (mb_cx = malloc(sizeof *mb_cx)) != NULL)) {
            memcpy(mb_pre, sa2v_d3d9_lbk_state(), sizeof *mb_pre); memcpy(mb_cx, mb_pre, sizeof *mb_cx); mb_cwn = 0;
            { uint32_t m[16], fb[16]; int p24 = 0; mb_cpend = sa2v_dlo_mbk(m, fb, &p24, 0) && sa2v_dlo_pend; if (mb_cpend) { mb_pend = 1; mb_p24 = p24; memcpy(mb_m, m, 64); memcpy(mb_fb, fb, 64); sa2v_dlo_regs(mb_m, mb_p24, mb_fb, mb_t1, mb_t2); } }
            mb_chk = 1; const int ok = mb_replay(s, g, e, E, mb_crx); mb_chk = 0;
            if (!ok) return 0;
            mb_out = 4; mb_vent = e; mb_vE = E; mb_vcur = 2; mb_tn = 0; mb_tbad = 0; sa2v_d3d9_lbk_tap = mb_tap;
            return 0;
        }
        if (sa2v_mbake == 2 && mb_tap_alloc()) {
            int why = 0; if (!mb_ready(s, g, e, E, &why)) { MS.fb[why]++; return 0; }
            int p24 = 0; mb_pend = sa2v_dlo_mbk(mb_m, mb_fb, &p24, 0); mb_p24 = p24;
            if (e->bk->has_flush && !mb_pend) { MS.fb[MBF_PEND]++; return 0; }
            if (mb_pend) sa2v_dlo_regs(mb_m, mb_p24, mb_fb, mb_t1, mb_t2);
            for (uint32_t i = 0; i < e->bk->ngs; i++) mb_grow_read(g, &e->bk->gs[i], mb_vgr[i]);
            memcpy(mb_pre, sa2v_d3d9_lbk_state(), sizeof *mb_pre);
            mb_out = 4; mb_vent = e; mb_vE = E; mb_vcur = 1; mb_tn = 0; mb_tbad = 0; sa2v_d3d9_lbk_tap = mb_tap;
        }
        return 0;
    }
    if (e->state == MBS_REJ) { mb_out = 5; return 0; }
    if (e->calls < e->next) return 0;
    if (!sa2v_d3d9_mbk_ok() || !mb_tap_alloc()) return 0;
    { int p24 = 0; mb_pend = sa2v_dlo_mbk(mb_m, mb_fb, &p24, 0); mb_p24 = p24; }
    if (!mb_pend) { MS.nopend++; e->next = e->calls + MB_GAP; return 0; }
    sa2v_dlo_regs(mb_m, mb_p24, mb_fb, mb_t1, mb_t2);
    mb_cur = e; mb_E = E;
    mb_tn = 0; mb_tbad = 0; sa2v_d3d9_lbk_tap = mb_tap;
    sa2v_mbk_rec = 1;
    return 0;
}
/* per caller census (the return address of the 0x42B5A0 call: sa2v_mbake_ret, set by the hook): calls by outcome, reported at exit */
uint32_t sa2v_mbake_ret;
#define MB_CR 512u
static struct { uint32_t ret; uint32_t n[6]; } mb_cr[MB_CR];
static uint32_t mb_cr_over;
int sa2v_mbake_pre(uint8_t *s, uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp, uint32_t *rx) {
    const int r = mb_pre_(s, g, cls, model, esp, rx);
    const uint32_t ret = sa2v_mbake_ret;
    for (uint32_t k = 0, i = (ret * 2654435761u) >> 23; k < 16u; k++, i = (i + 1u) & (MB_CR - 1u)) {
        if (mb_cr[i].ret == ret) { mb_cr[i].n[mb_out]++; return r; }
        if (!mb_cr[i].ret) { mb_cr[i].ret = ret; mb_cr[i].n[mb_out]++; return r; }
    }
    mb_cr_over++;
    return r;
}
/* after the call: eax / ecx / edx as 0x42BED0 left them */
void sa2v_mbake_post(uint8_t *s, uint8_t *g, uint32_t eax, uint32_t ecx, uint32_t edx) {
#if !defined(__vita__)
    mb_incall = 0;
#endif
    (void)s;
    if (mb_vcur == 2) { mb_check_post(g, eax, ecx, edx); return; }
    if (mb_vcur) { mb_verify_post(g, eax, ecx, edx); return; }
    mb_ent *e = mb_cur; mb_cur = NULL;
    if (!e) return;
    sa2v_d3d9_lbk_tap = NULL;
    const pk_cap *c = sa2v_mbk_rec == 2 ? (const pk_cap *)sa2v_mbk_cap : NULL;
    sa2v_mbk_rec = 0;
    if (!c) return;
    if (sa2v_mbake_split) ms_rec_writes(c);   /* (every record, refused ones too: the call's own written words are per-call words) */
    MS.samples++;
    e->next = e->calls + MB_GAP;
    if (c->refused) { extern uint32_t sa2v_pkt_guest_va; MS.refused[c->refused < PKR_N ? c->refused : 0]++; if (c->refused == PKR_GUEST) mv_note(6, sa2v_pkt_guest_va);
                      if (++e->pad >= 6u) mb_reject(e, MBR_REFUSED); else e->next = e->calls + 40u * e->pad; return; }   /* (pad: refused records so far) */
    if (!e->warm) { e->warm = 1; return; }
    mb_dev = rd32g(g, 0x01A557C0u);
    if (c->has_cw && e->ns && (!e->has_cw || e->cw != c->cw)) { mb_reject(e, MBR_CW); return; }
    if (e->ns && mb_E != e->E) { mv_note(8, mb_E - e->E); mb_reject(e, MBR_E); return; }
    static pk_word fin[PK_MAXIN]; uint32_t nfin = 0;   /* the record's inputs without the wrapper-cache words and the call's own argument slots, stack-normalized */
    for (uint32_t i = 0; i < c->nin; i++) { const uint32_t a = c->in[i].a & PK_ADDR_MASK; if ((!mb_cachein && mb_cache_word(a & ~3u)) || a - mb_E < 8u) continue; fin[nfin].a = nrm(c->in[i].a); fin[nfin].v = c->in[i].v; nfin++; }
    static pk_word fop[PK_MAXOPS]; uint32_t nfop = 0;   /* the record's ops without COM calls (their effect is the front-end state) and without
                                                        * writes below 0x42BED0's entry ESP (its own dead frame after the return) */
    /* wrapper-cache words (mb_cache_word): the call's own writes to them are dropped, and every cache word it read (PK_CREAD) or wrote gets one W4
     * of its EXIT value at the end, in address order. The redundant-state wrapper writes a word only when it differs, so a sample that found the
     * word already set has no write for it, while a later call that enters with another value would write it: the final value is the same in both
     * (it is the state the call left set, = the bake's exit state), the writes are not. (CE route 3 rs 27 bug, 2026-12-05: the replay left the
     * cache at the entry value, so the game skipped its next SetRenderState(27).) */
    static uint32_t cwa[256]; uint32_t ncw = 0; int cw_over = 0;
    for (uint32_t i = 0; i < c->nops; i++) {
        const uint32_t k = c->ops[i].a >> 28, a = c->ops[i].a & PK_ADDR_MASK;
        if (k == PK_CALL) continue;
        if (k == PK_CREAD || ((k == PK_W1 || k == PK_W2 || k == PK_W4) && mb_cache_word(a & ~3u))) {
            const uint32_t sz = k == PK_W1 ? 1u : k == PK_W2 ? 2u : 4u;
            for (uint32_t b = a & ~3u; b < a + sz; b += 4u) { if (!mb_cache_word(b)) continue; uint32_t j = 0; while (j < ncw && cwa[j] != b) j++;
                if (j == ncw) { if (ncw < 256u) cwa[ncw++] = b; else cw_over = 1; } }
            if (k == PK_CREAD || mb_cache_word(a & ~3u)) continue;
        }
        if (!mb_deadw && a - (mb_E - 0x8000u) < 0x8000u) continue;
        fop[nfop].a = nrm(c->ops[i].a); fop[nfop].v = k == PK_COPY ? nrm(c->ops[i].v) : c->ops[i].v; nfop++;
    }
    if (cw_over || nfop + ncw > PK_MAXOPS) { mb_reject(e, MBR_NOPS); return; }
    for (uint32_t i = 1; i < ncw; i++) { const uint32_t x = cwa[i]; uint32_t j = i; while (j && cwa[j - 1u] > x) { cwa[j] = cwa[j - 1u]; j--; } cwa[j] = x; }
    for (uint32_t i = 0; i < ncw; i++) { fop[nfop].a = ((uint32_t)PK_W4 << 28) | cwa[i]; fop[nfop].v = rd32g(g, cwa[i]); nfop++; }
    qsort(fin, nfin, sizeof *fin, mb_cmp_in);
    /* classification of this sample (stage B) */
    if (!T) { T = malloc(sizeof *T); if (!T) { mb_reject(e, MBR_MEM); return; } }
    const uint32_t d3d = rd32g(g, mb_dev + 0x38u);
    uint64_t bh = 0; int why = mb_walk_rec(g, c, d3d);
    if (!why) why = mb_build(g, c, sa2v_d3d9_lbk_state(), &bh);
    if (why) { mb_reject(e, why); return; }
    if (e->ns == 0) {
        e->in = malloc(nfin * sizeof *e->in + 1); e->ops = malloc(nfop * sizeof *e->ops + 1); e->calls_ = malloc(c->ncalls * sizeof *e->calls_ + 1);
        if (!e->in || !e->ops || !e->calls_) { mb_reject(e, MBR_MEM); return; }
        memcpy(e->in, fin, nfin * sizeof *fin);
        memcpy(e->ops, fop, nfop * sizeof *fop);
        memcpy(e->calls_, c->calls, c->ncalls * sizeof *c->calls);
        e->nin = nfin; e->nops = nfop; e->ncalls = c->ncalls; e->regs[0] = eax; e->regs[1] = ecx; e->regs[2] = edx;
        e->nnd = c->nnd; memcpy(e->nd_i, c->nd_i, sizeof e->nd_i); memcpy(e->nd_sig, c->nd_sig, sizeof e->nd_sig);
        e->ns = 1; e->state = MBS_SAMP; e->epoch = cdw_map_epoch; e->E = mb_E; e->bh = bh; e->has_cw = (uint8_t)c->has_cw; e->cw = c->cw;
        return;
    }
    why = mb_merge(e, fin, nfin);
    if (!why && (c->nnd != e->nnd || memcmp(c->nd_i, e->nd_i, c->nnd * 4u) || memcmp(c->nd_sig, e->nd_sig, c->nnd * 4u))) why = MBR_ND;
    if (!why && nfop != e->nops) {
        why = MBR_NOPS;
        static unsigned nshow; if (nshow < 10u) { nshow++;   /* diagnostics: the first op position where the two records part */
            uint32_t i = 0; while (i < nfop && i < e->nops && fop[i].a == e->ops[i].a) i++;
            char b[700]; int o = snprintf(b, sizeof b, "MBAKE op lists differ (model %08x cls %u, %u vs %u ops) from op %u: ref", e->model, e->cls, e->nops, nfop, i);
            for (uint32_t k = i; k < e->nops && k < i + 6u; k++) o += snprintf(b + o, sizeof b - (size_t)o, " %08x=%x", e->ops[k].a, e->ops[k].v);
            o += snprintf(b + o, sizeof b - (size_t)o, " | new");
            for (uint32_t k = i; k < nfop && k < i + 6u; k++) o += snprintf(b + o, sizeof b - (size_t)o, " %08x=%x", fop[k].a, fop[k].v);
            fprintf(stderr, "%s\n", b); }
    }
    for (uint32_t i = 0; !why && i < nfop; i++) {
        const uint32_t k = fop[i].a >> 28;
        if (fop[i].a != e->ops[i].a) { why = MBR_OPADDR; mv_note(2, e->ops[i].a); }
        else if (k != PK_STAMP && fop[i].v != e->ops[i].v) { why = MBR_OPVAL; mv_note(3, e->ops[i].a); }
    }
    if (!why && (eax != e->regs[0] || ecx != e->regs[1] || edx != e->regs[2])) why = MBR_REGS;
    if (!why && bh != e->bh) why = MBR_BAKE;
    if (!why && e->epoch != cdw_map_epoch) { e->epoch = cdw_map_epoch; e->ns = 1; return; }   /* (a cache rebuild between samples: sample again) */
    if (why) { mb_reject(e, why); return; }
    if (++e->ns >= MB_NS) {
        if (sa2v_mbake == 3) { e->state = MBS_OK; MS.ok++; return; }   /* census: classified, never replayed */
        why = mb_commit(e); if (why) { mb_reject(e, why); return; }
        mb_ids_of(e->bk);
        e->state = MBS_OK; MS.ok++;
    }
}

void sa2v_mbake_report(void (*sink)(const char *));
void sa2v_mbake_report(void (*sink)(const char *)) {
    char b[1600]; int o;
    unsigned st[4] = {0, 0, 0, 0}; uint64_t cl[4] = {0, 0, 0, 0};
    for (unsigned i = 0; mbt && i < MB_ENT; i++) if (mbt[i].model) { st[mbt[i].state]++; cl[mbt[i].state] += mbt[i].calls; }
    o = snprintf(b, sizeof b, "MBAKE mode %d land %d | calls %llu, samples %llu; entries new %u sampling %u OK %u (calls %llu) rejected %u (calls %llu); reasons:", sa2v_mbake, sa2v_mbake_land,
                 (unsigned long long)MS.calls, (unsigned long long)MS.samples, st[0], st[1], st[2], (unsigned long long)cl[2], st[3], (unsigned long long)cl[3]);
    for (int k = 1; k < MBR_N; k++) if (MS.rej[k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s %llu", mbr_name[k], (unsigned long long)MS.rej[k]);
    o += snprintf(b + o, sizeof b - (size_t)o, "; refused:");
    for (int k = 1; k < PKR_N; k++) if (MS.refused[k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s %llu", pkr_name[k], (unsigned long long)MS.refused[k]);
    sink(b);
    o = snprintf(b, sizeof b, "MBAKE replays %llu (draws %llu) | skipped: deform %llu tap %llu land %llu no-upload %llu | blocks cb %u rs %u ss %u defs %llu | flushes %llu | fallbacks:",
                 (unsigned long long)MS.replays, (unsigned long long)MS.rdraws, (unsigned long long)MS.skip_cls, (unsigned long long)MS.skip_tap, (unsigned long long)MS.skip_land,
                 (unsigned long long)MS.nopend, mbk_n[0], mbk_n[1], mbk_n[2], (unsigned long long)MS.defs, (unsigned long long)MS.flushes);
    for (int k = 0; k < MBF_N; k++) if (MS.fb[k]) o += snprintf(b + o, sizeof b - (size_t)o, " %s %llu", mbf_name[k], (unsigned long long)MS.fb[k]);
    { extern uint32_t sa2v_d3d9_mbk_why[8]; o += snprintf(b + o, sizeof b - (size_t)o, " | v2 refusals dev %u backend %u nod3d %u cap %u tap %u trace %u job %u", sa2v_d3d9_mbk_why[0], sa2v_d3d9_mbk_why[1], sa2v_d3d9_mbk_why[2], sa2v_d3d9_mbk_why[3], sa2v_d3d9_mbk_why[4], sa2v_d3d9_mbk_why[5], sa2v_d3d9_mbk_why[6]); }
    o += snprintf(b + o, sizeof b - (size_t)o, " | draw-kind samples: tap %u up %u idx-up %u idx %u prim %u stream %u vbs %u vb-pool %u", mb_dk[0], mb_dk[1], mb_dk[2], mb_dk[3], mb_dk[4], mb_dk[5], mb_dk[6], mb_dk[7]);
    { extern uint32_t sa2v_pkt_nd_n[4]; o += snprintf(b + o, sizeof b - (size_t)o, " | node entries recorded %u open %u overflow %u (hook %u)", sa2v_pkt_nd_n[0], sa2v_pkt_nd_n[1], sa2v_pkt_nd_n[2], sa2v_pkt_nd_n[3]); }
    sink(b);
    {   /* callers with at least 0.5 % of the calls, by calls: ret calls | skipped sampling fellback replayed verified rejected */
        uint64_t tot = 0; for (uint32_t i = 0; i < MB_CR; i++) for (int k = 0; k < 6; k++) tot += mb_cr[i].n[k];
        o = snprintf(b, sizeof b, "MBAKE callers (ret: calls skip/samp/fb/replay/verif/rej), %llu calls, table overflow %u:", (unsigned long long)tot, mb_cr_over);
        static uint8_t done[MB_CR]; memset(done, 0, sizeof done);
        for (int r = 0; r < 24 && o < (int)sizeof b - 80; r++) {
            int best = -1; uint64_t bn = 0;
            for (uint32_t i = 0; i < MB_CR; i++) if (mb_cr[i].ret && !done[i]) { uint64_t n = 0; for (int k = 0; k < 6; k++) n += mb_cr[i].n[k]; if (n > bn) { bn = n; best = (int)i; } }
            if (best < 0 || bn * 200u < tot) break;
            done[best] = 1;
            o += snprintf(b + o, sizeof b - (size_t)o, " %06x: %llu %u/%u/%u/%u/%u/%u", mb_cr[best].ret, (unsigned long long)bn, mb_cr[best].n[0], mb_cr[best].n[1], mb_cr[best].n[2], mb_cr[best].n[3], mb_cr[best].n[4], mb_cr[best].n[5]);
        }
        sink(b);
#if !defined(__vita__)
        if (getenv("SA2V_MBK_CR_ALL")) for (uint32_t i = 0; i < MB_CR; i++) if (mb_cr[i].ret)   /* host: every caller (rv2fgap2 coverage) */
            fprintf(stderr, "MBKCR %06x %u %u %u %u %u %u\n", mb_cr[i].ret, mb_cr[i].n[0], mb_cr[i].n[1], mb_cr[i].n[2], mb_cr[i].n[3], mb_cr[i].n[4], mb_cr[i].n[5]);
#endif
    }
    if (sa2v_mbake == 4) {
        snprintf(b, sizeof b, "MBAKE replay-check calls %llu bad %llu | draw count %llu draw %llu shader/decl %llu VS %llu PS %llu rs %llu ss %llu tex %llu upload %llu exit %llu writes %llu regs %llu",
                 (unsigned long long)MS.v_calls, (unsigned long long)MS.v_bad, (unsigned long long)MS.v_nd, (unsigned long long)MS.v_draw, (unsigned long long)MS.v_misc,
                 (unsigned long long)MS.v_vsf, (unsigned long long)MS.v_psf, (unsigned long long)MS.v_rs, (unsigned long long)MS.v_ss, (unsigned long long)MS.v_tex,
                 (unsigned long long)MS.v_late, (unsigned long long)MS.v_exit, (unsigned long long)MS.v_ops, (unsigned long long)MS.v_regs);
        sink(b);
    }
    if (sa2v_mbake == 2) {
        snprintf(b, sizeof b, "MBAKE verify calls %llu bad %llu | draw count %llu draw %llu shader/decl %llu VS %llu PS %llu rs %llu ss %llu tex %llu exit %llu writes %llu regs %llu",
                 (unsigned long long)MS.v_calls, (unsigned long long)MS.v_bad, (unsigned long long)MS.v_nd, (unsigned long long)MS.v_draw, (unsigned long long)MS.v_misc,
                 (unsigned long long)MS.v_vsf, (unsigned long long)MS.v_psf, (unsigned long long)MS.v_rs, (unsigned long long)MS.v_ss, (unsigned long long)MS.v_tex,
                 (unsigned long long)MS.v_exit, (unsigned long long)MS.v_ops, (unsigned long long)MS.v_regs);
        sink(b);
    }
    if (sa2v_mbake_split) {
        uint32_t tin = 0, tl = 0; for (uint32_t i = 0; ms_t && i < MS_TN; i++) if (ms_t[i].w && (ms_t[i].f & MSF_IN)) { tin++; if (ms_isl(&ms_t[i])) tl++; }
        const uint64_t av10 = MSS.lchecks ? (MSS.lwords * 10u + MSS.lchecks / 2u) / MSS.lchecks : 0u;
        snprintf(b, sizeof b, "MBAKE split mode %d | checks %llu (split %llu, full %llu: probation %llu) | per-call words avg %llu.%llu | table words %u (S %u, L-class %u, slots %u) | audits %llu mismatches %llu | validations %llu (words %llu) | sgen %u bumps: validation %u conflict %u write %u learn %u free %u epoch %u flush %u%s",
                 sa2v_mbake_split, (unsigned long long)MSS.checks, (unsigned long long)MSS.lchecks, (unsigned long long)MSS.fchecks, (unsigned long long)MSS.prob,
                 (unsigned long long)(av10 / 10u), (unsigned long long)(av10 % 10u), tin, tin - tl, tl, ms_tn, (unsigned long long)MSS.audits, (unsigned long long)MSS.mism, (unsigned long long)MSS.vals, (unsigned long long)MSS.vwords,
                 mb_sgen, MSS.bump[0], MSS.bump[1], MSS.bump[2], MSS.bump[3], MSS.bump[4], MSS.bump[5], MSS.bump[6], ms_bad ? " | TABLE ALLOC FAILED (full checks)" : "");
        sink(b);
    }
#if !defined(__vita__)
    if (mb_rt_on > 0) { snprintf(b, sizeof b, "MBAKE ready-time calls %llu ticks %llu avg %llu | of which frame validation %llu, input checks %llu, frame step %llu", (unsigned long long)mb_rt_n, (unsigned long long)mb_rt_ns, (unsigned long long)(mb_rt_n ? mb_rt_ns / mb_rt_n : 0u), (unsigned long long)mb_rt_val, (unsigned long long)mb_rt_in, (unsigned long long)mb_rt_fr); sink(b); }
    { const char *dp = getenv("SA2V_MBK_SPLIT_DUMP"); FILE *f; if (dp && ms_t && (f = fopen(dp, "w")) != NULL) {   /* host: the table, for tools/mbake/split_check.py */
        for (uint32_t i = 0; i < MS_TN; i++) if (ms_t[i].w) fprintf(f, "T %08x %x %x %d %d\n", ms_t[i].w, ms_t[i].m, ms_t[i].f, ms_pg(ms_vpg, ms_t[i].w), ms_isl(&ms_t[i]));
        for (unsigned i = 0; mbt && i < MB_ENT; i++) { const mb_ent *e = &mbt[i]; if (e->model && e->state == MBS_OK && e->lw && e->sg) { fprintf(f, "E %08x %x %u %u %u", e->model, e->cls, e->nin, e->nl, e->sg == mb_sgen); for (uint32_t j = 0; j < e->nl; j++) fprintf(f, " %08x", e->lw[j].a); fputc('\n', f); } }
        fclose(f); } }
#endif
    static const char *const kn[9] = { "replay input failing", "input value", "op addr", "op value", "COM method", "constant source", "refusing guest callee", "wrapper cache offset", "stack depth delta" };
    for (int k = 0; k < 9; k++) {
        o = snprintf(b, sizeof b, "MBAKE varying %s:", kn[k]); int any = 0;
        for (unsigned i = 0; i < mv_n && o < 1500; i++) if (mv[i].k == k) { o += snprintf(b + o, sizeof b - (size_t)o, " %08x x%u", mv[i].a, mv[i].n); any = 1; }
        if (any) sink(b);
    }
}
/* the second hook (sa2v_chunkdraw.c's sub_42bed0, entry of a call from 0x42D8E0: [ESP] = MB_RA_H2): the same engine as body_42b5a0's hook, with
 * ESP + 8 as that hook's ESP (before push model / the return address), class MB_CLS_H2 and the census caller MB_RA_H2. Replayed: the call returns
 * here (ESP + 4, eax / ecx / edx as 0x42BED0 leaves them; the x87 state as the call leaves it: balanced, as at body_42b5a0's hook). Else the call
 * runs (sub_42bed0 again, h2_in set) and the post step follows. */
static int h2_in;
int sa2v_mbake_h2_skip(void) { return h2_in; }
void *sub_42bed0(void *state, uint32_t pc, void *memory);
void *sa2v_mbake_hook2(void *state, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp = rd32g(s, MB_ESP), model = rd32g(g, esp + 4u); uint32_t rx[3];
    sa2v_mbake_ret = MB_RA_H2;
    if (sa2v_mbake_pre(s, g, MB_CLS_H2 | esp, model, esp + 8u, rx)) {
        memcpy(s + MB_EAX, &rx[0], 4); memcpy(s + MB_ECX, &rx[1], 4); memcpy(s + MB_EDX, &rx[2], 4);
        const uint32_t e2 = esp + 4u; memcpy(s + MB_ESP, &e2, 4);
        return memory;
    }
    h2_in = 1; void *r = sub_42bed0(state, 0x0042BED0u, memory); h2_in = 0;
    sa2v_mbake_post(s, g, rd32g(s, MB_EAX), rd32g(s, MB_ECX), rd32g(s, MB_EDX));
    return r;
}
#if !defined(__vita__)
/* host harness: SA2V_MBAKE=n, SA2V_MBAKE_LAND, SA2V_MBAKE_MUT; the report every 40,000 calls (the harness exits without atexit) */
static void mb_sink(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((constructor)) static void mb_host_init(void) {
    const char *e = getenv("SA2V_MBAKE"); if (e) sa2v_mbake = atoi(e);
    e = getenv("SA2V_MBAKE_LAND"); if (e) sa2v_mbake_land = atoi(e);
    e = getenv("SA2V_MBAKE_H2"); if (e) sa2v_mbake_h2 = atoi(e);
    e = getenv("SA2V_MBAKE_MUT"); if (e) sa2v_mbake_mut = atoi(e);
    e = getenv("SA2V_MBAKE_SPLIT"); if (e) sa2v_mbake_split = atoi(e);
    e = getenv("SA2V_MBK_SPLIT_MUT"); if (e) ms_mut_w = (uint32_t)strtoul(e, NULL, 16) & ~3u;
    e = getenv("SA2V_MBK_CACHEIN"); if (e) mb_cachein = atoi(e);
    e = getenv("SA2V_MBK_DEADW"); if (e) mb_deadw = atoi(e);
}
void sa2v_mbake_host_tick(void) { static uint32_t ev; if (!ev) { const char *v = getenv("SA2V_MBK_REP_EVERY"); ev = v ? (uint32_t)atoi(v) : 40000u; if (!ev) ev = 40000u; } if (MS.calls % ev == 0u) sa2v_mbake_report(mb_sink); }
#endif
