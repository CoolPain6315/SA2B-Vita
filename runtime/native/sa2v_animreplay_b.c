/* sa2v_animreplay_b.c: anim replay class B (branch ce60-animrpb, 2026-12-05; design docs/ANIMREPLAY_DESIGN_20261205.md s.8 and s.10).
 *
 * What it replaces: for an unflagged (CPU-transformed) 0x42D500 call that NCX does NOT serve (Sonic's body on City Escape: the polygon lists drawn on the
 * shared vertex slots that the weighted calls wrote this frame, "other-vtx" in the NCX census), the polygon-list walker 0x42CAD0 decodes the chunks and calls
 * its state leaves (0x42C4D0 / 0x42CA20 / 0x42C730 / 0x42C3F0 / 0x56E4D0 / 0x424480) every frame, only to set the same material state; its strips go to the
 * strip hook 0x42E1E0 (sa2v_chunkpkt_hook.c: cpk compact draw from this frame's slot bytes, nce_cup direct draw).
 *
 * A PROGRAM per (model, key) is learnt from stock walks, then served instead of the walker. Unlike class A (which reproduces NCX's strip draws itself), class B
 * keeps the strip hook: the replay calls 0x42E1E0 for each strip with the registers and stack arguments the walker gave it, so the strip's draw (the gather of
 * this frame's slot bytes with the sealed topology, every fallback) is the stock code. What the program replaces is the walk BETWEEN the strips:
 *   segment j (0 .. n) = what the walker and its leaves change from the end of strip j-1 (the walk's start for j = 0) to the start of strip j (the walk's end
 *   for j = n): the front end's material slots (sa2v_d1_slots words whose value changed, as sparse (word, value) lists), the dirty masks those writes set,
 *   and the guest words in D1G (sa2v_animreplay_core.h).
 * Recorded exactly by a wrapper around 0x42E1E0 (sa2v_arb_strip_fn: entry / exit of every strip call of the walk in flight): at each strip exit the slots,
 * the whole front-end state and the guest regions ARC_VR are copied; at the next strip entry (or the walk's end) the differences are the segment.
 * A walk is refused (stock forever for that key after 4 tries) if a segment changes anything else: a front-end field outside the material slots, a dirty bit
 * other than the ones its slot writes set, a guest dword in ARC_VR outside D1G; or if a strip of the list did not go through 0x42E1E0.
 *   key      = sa2v_animreplay_core.h arc_key (D1 walker inputs, plist material hash, texlist hash, fmt words; nst = the list's strip chunks);
 *   inputs   = the D1G words the walk does not write ("EQUAL": must equal the recorded value to serve; after two walks with different values and identical
 *              effects a word becomes PASS-THROUGH, except the light block, STRICT); the front end's material slots are NOT inputs: the leaves are guest code
 *              that only writes them (absolute Set* values), and both the stock walk and the replay start from the same live front-end state;
 *   strips   = per strip the 7 registers and 2 stack arguments the walker passes (equal in every walk of the key, else a conflict);
 *   end      = ECX / EDX and the x87 status the walker returns with (condition bits excluded).
 * A program serves after sa2v_arb_prob (default 3) further stock walks with the same key reproduced it exactly (garbage words excluded).
 *
 * run.cfg anim_replay_b= 0 off (default) / 1 serve / 2 verify (stock walks; every walk that would be served is recorded and compared with the program:
 * ANIMRPB line "verify ok N bad M") / 3 mutant (serve with one recorded slot word of the first non-empty segment flipped: the host draw hash must differ).
 * Host env SA2V_ANIM_REPLAY_B, SA2V_ARB_PROB, SA2V_ARB_MUT=1 (verify mutant: the comparison sees one program word flipped).
 * Vertex source / GXM run: the strips are the hook's own draws (front-end expansion); the v2 run through the placed UP ring is the next step.
 *
 * CLASS C (run.cfg anim_replay_c=, same modes; design s.11): walks whose strips also go to the walker's other drawers (0x42F2B0 / 42F3C0 / 42F0B0 /
 * 42E750 / 42E910: the mech enemies 0x5011B0) and the current-matrix groups of 40h-flagged strips (0x56E4D0 + the node matrix + 0x424480 [+ 0x41FCA0]).
 * They are live calls like the strips: cut out of the recording by wrappers in sa2v_native_ninja2.c (sa2v_arb_draw_fn), called again by the replay
 * with the recorded registers / stack (0x42E910 also gets its two walker-frame arrays back; a group runs sa2v_arb_mgroup on the live matrix).
 * ANIMRPC line: class C counters. Particle merge: a segment that closes the open batch must put a slot word (sa2v_d3d9_d1_putw closes it the same way). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_nce.h"
#include "sa2v_ncx.h"
#include "sa2v_animreplay_core.h"
#include "../d3d9/sa2v_d3d9.h"
#include "sa2v_vtxjob.h"
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#if defined(__arm__)
#include "offsets_vita.h"
#define B_SW VITA_FPU_SW
#define B_CW VITA_FPU_CW
#define N_EAX VITA_EAX
#define N_ECX VITA_ECX
#define N_EDX VITA_EDX
#define N_EBX VITA_EBX
#define N_EBP VITA_EBP
#define N_ESI VITA_ESI
#define N_EDI VITA_EDI
#define N_ESP VITA_ESP
#else
#include "offsets_host.h"
#define B_SW HOST_FPU_SW
#define B_CW HOST_FPU_CW
#define N_EAX HOST_EAX
#define N_ECX HOST_ECX
#define N_EDX HOST_EDX
#define N_EBX HOST_EBX
#define N_EBP HOST_EBP
#define N_ESI HOST_ESI
#define N_EDI HOST_EDI
#define N_ESP HOST_ESP
#endif
#define B_SWF (B_CW - 32)   /* x87 status flags (sa2v_native_sqrt.h N_SWF), 20 bytes */

typedef uint8_t u8;
#define rd32 arc_rd32
#define wr32 arc_wr32
typedef void *gfn(void *, uint32_t, void *);
gfn sub_42e1e0, sub_42f2b0, sub_42f3c0, sub_42f0b0, sub_42e750, sub_42e910;
extern void (*sa2v_arb_draw_fn)(void *state, void *memory, int phase, int id) __attribute__((weak));   /* sa2v_native_ninja2.c: the walker's other strip drawers (class C) */
static gfn *const s_drawer[6] = { sub_42e1e0, sub_42f2b0, sub_42f3c0, sub_42f0b0, sub_42e750, sub_42e910 };
static const uint32_t s_drawer_va[6] = { 0x42E1E0u, 0x42F2B0u, 0x42F3C0u, 0x42F0B0u, 0x42E750u, 0x42E910u };
extern uint32_t sa2v_arb_route; void sa2v_arb_ncx_route(uint32_t rt);   /* sa2v_native_ninja2.c: the NCX test at each strip (an engaged NCX call leaves the engine at another drawer) */
void sa2v_arb_mgroup(void *state, void *memory, int id);   /* sa2v_native_ninja2.c: the current-matrix group of a 40h-flagged strip (ids 6 / 7), live in the replay */
static int s_grp = 1;                                       /* (host diagnostic SA2V_ARB_GRP=0: the groups are not cut out, census only) */
extern int sa2v_d1_cap;
extern void (*sa2v_ar_cap_fn)(void);
extern void (*sa2v_arb_strip_fn)(void *state, void *memory, int phase);   /* sa2v_chunkpkt_hook.c */
extern int sa2v_chunk_merge;
extern volatile uint32_t sa2v_cur_fn;
void sa2v_nce_memos_reset(void);
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void);
extern void (*sa2v_cnk_strip_hook)(void *state, void *memory, unsigned type, unsigned flags, int phase) __attribute__((weak));
int  sa2v_skins_hook_idle(void *memory) __attribute__((weak));
__attribute__((weak)) int sa2v_skins_cull_match(void *memory, uint32_t tl) { (void)memory; (void)tl; return -1; }   /* sa2v_skins.c: 1 = the hook may act on texlist tl (-1 here: builds without skins, the idle test decides) */

int sa2v_anim_replay_b, sa2v_anim_replay_c, sa2v_arb_prob;
extern int sa2v_ar_in_skel __attribute__((weak));
extern int sa2v_d3d9_ar_chain_clean(void) __attribute__((weak));
extern uint32_t sa2v_d3d9_fe_epoch(void) __attribute__((weak));
extern const sa2v_d1_slots *sa2v_ar_ref_get(const sa2v_d1_slots *seed, uint32_t *out_gen) __attribute__((weak));
extern int sa2v_ar_eq_slots(uint32_t ref_gen, const uint32_t cm_ref[32], const uint16_t *eq_i, const uint32_t *eq_v, uint32_t eq_n) __attribute__((weak));

#define B_SWN ((unsigned)(sizeof(sa2v_d1_slots) / 4u))
#define B_MAXS 192u          /* strips per served call */
#define B_MAXW 8192u         /* slot / guest (word, value) pairs per walk */
#define B_SETS 128u
#define B_WAYS 4u
#define B_MAXP 256u          /* programs alive at once */
#define B_FX 16u              /* guest words outside D1G a walk writes between strips (e.g. the cache-list depth [25F0108h]): compared before serving, always */
#define B_GX (ARC_GW + B_FX)
enum { GC_EQ = 0, GC_LEAF = 1, GC_HOOK = 2, GC_PM = 4 };   /* D1G word classes (bits): compared / written by the walk between strips / written by the strip hook / pass-through */
typedef struct { uint32_t r[7], esp, ret, a1, a2, a3, id, pop, rt, x5[16]; } b_arg;   /* rt: 100h | the walker's NCX route bits (sa2v_arb_route) when the strip starts with this live call */
/* eax ecx edx ebx ebp esi edi and esp at the strip call, [esp] [esp+4] [esp+8], drawer id, exit ESP - entry ESP; drawer 5 (0x42E910, weighted strips) only:
 * [esp+12] and the two walker-frame arrays it reads (EDI + 1 dwords at ESI = S+20h, the list cursors it advances, and at [esp+12] = S+40h, the weight flags);
 * a matrix group (ids 6 / 7, esp = S-0Ch): x5[0..7] = the walker-frame words S-10h..S+0Ch at its start (0x56E4D0 and 0x41FCA0 upload the stale cell [S-8]
 * and the walker's cells S..S+8 with their constants: host CE showed VS c201 lane 1 = [S-8] = 0x42CCAA, the return address of the walk's 0x42CA20 call) */
typedef struct b_prog_s {
    uint32_t valid, stamp, prob, conflicts, dyn, n, served, learned;
    uint32_t cls;                                /* drawer ids other than 0x42E1E0 the walk calls (bit id; 6 / 7 = matrix groups): 0 = class B, else class C (anim_replay_c) */
    uint32_t nd;                                 /* of the n live calls, the drawers (= the list's strip chunks); the rest are matrix groups */
    arc_key k;
    b_arg *arg;                                  /* [n] */
    uint16_t *si; uint32_t *sv; uint32_t *sn;    /* slot puts: segment j = [sn[j], sn[j + 1]), j = 0 .. n */
    uint16_t *gi; uint32_t *gv; uint32_t *gn;    /* guest puts (index, value), same layout: index < 104 = D1G word, else fx[index - 104] */
    sa2v_d1_slots *pre, *cm;                     /* the slots at the recorded walk's start; cm ~0 = not compared before serving (garbage, written by the walk, pass-through) */
    uint32_t esp0;                               /* the walker's strip-call ESP of the recorded walk: part of the identity (the strip args and the strips' frames are at fixed addresses) */
    uint32_t *ra, *rv, nr; uint16_t *ro; uint32_t *rra, nrr; uint16_t *rrn;   /* (+ the same words as runs of consecutive addresses: rra[i], rrn[i] words, values in rv order) */
             /* region words compared before serving: address, start value, offset in the W.xg layout (every ARC_VR word but D1G words, words put before the first strip and learnt pass-through) */
    uint8_t *pt;                                 /* B_SWN: 1 = pass-through slot word (its start value varied between equal walks) */
    uint32_t gpre[B_GX]; uint8_t gcls[B_GX];
    uint32_t fx[B_FX], nfx;
    u8 reg[30];
    /* Wave 29C: shared s_arref/s_ardb O(1) FE check, NEON D1G masks, 72B uv_mtx/rs420 check, 4-entry consecutive-bone chain cache */
    uint32_t cm_ref[32], ref_gen, eq_n;
    uint16_t *eq_i; uint32_t *eq_v;
    uint32_t geq_m[ARC_GW];
    uint32_t uv_mtx[16], rs420[2];
    uint8_t  uv_mtx_pt, rs420_pt, has_rl, pad_b;
    struct { uint32_t model, tl, flags, b6dc, esp0, nst, gen; struct b_prog_s *next; } ch[4];
} b_prog;
static b_prog *s_set[B_SETS];
static uint8_t s_set_last[B_SETS];
static uint16_t s_arb_lv;
static b_prog *s_arb_last_prog;
static uint32_t s_arb_last_pass, s_arb_last_epoch, s_arb_last_w, s_arb_last_rs;
static uint32_t s_arb_last_wc[3], s_arb_last_acc[4], s_arb_last_w360, s_arb_last_w2e0, s_arb_last_f004, s_arb_last_ffd4;
static uint32_t s_arb_chain_gen = 1u;
void sa2v_arb_chain_invalidate(void) { s_arb_last_prog = NULL; }
static uint32_t s_nprog, s_stamp;
static sa2v_d1_slots s_garb; static int s_init;
static uint32_t s_ga[ARC_GW], s_ga_rs, s_ga_dev;
typedef struct { uint32_t plist, pass, ph; int16_t nst; uint8_t nc, pad; uint8_t cix[4]; uint32_t ctgt[4]; } arb_phc_t;
static arb_phc_t s_phc[256];
static struct { uint32_t tl, pass, h; } s_tlc[32];
void sa2v_animreplay_b_texl_forget(void) { memset(s_tlc, 0, sizeof s_tlc); s_arb_last_prog = NULL; s_arb_chain_gen++; }   /* sa2v_somersault.c: entries of a list change inside a pass */

static struct {
    uint32_t calls, gate[12], rec, learn, confirm, conflict, dyn, miss_eq, miss_new, evict, pool, rec_fail[8], served, sdraws, vok, vbad, vbad_why[8], mut;
    uint64_t t_stock, n_stock, t_serve, n_serve, segw, segg, t_rl, n_rl; uint32_t miss_rl;
    uint32_t foreign_a[4], nforeign;
    /* class C (walks with another drawer): their own counters for the ANIMRPC line */
    uint32_t c_off, c_rec, c_learn, c_confirm, c_conflict, c_dyn, c_served, c_sdraws, c_vok, c_vbad, c_mut, c_rec_fail[8], c_walks, c_dcalls[8];
    uint64_t c_t_serve, c_n_serve, c_t_stock, c_n_stock;
} st;
static char s_vmsg[3][200]; static unsigned s_nvmsg;
#if !defined(__arm__) && !defined(__vita__)
/* host census per model: walks, fail bits, strips, verify ok, stock-walk time */
static struct { uint32_t model, walks, bad, badn, ok, strips, vok, nsrv; uint64_t t, tsrv; } s_pm[128]; static unsigned s_npm;
static void pm_note(uint32_t model, uint32_t bad, unsigned n, int ok, int vok, uint64_t t) {
    unsigned i = 0; while (i < s_npm && s_pm[i].model != model) i++;
    if (i == s_npm) { if (s_npm >= 128u) return; s_pm[s_npm++].model = model; }
    s_pm[i].walks++; s_pm[i].bad |= bad; s_pm[i].badn += (bad & 0xFFu) != 0; s_pm[i].ok += ok; s_pm[i].strips = n; s_pm[i].vok += vok; s_pm[i].t += t;
}
#define PM_NOTE(b_, ok_, vok_) pm_note(W.p->k.model, (b_), W.n, (ok_), (vok_), now_ns() - W.t0)
static void pm_srv(uint32_t model, uint64_t t) { for (unsigned i = 0; i < s_npm; i++) if (s_pm[i].model == model) { s_pm[i].nsrv++; s_pm[i].tsrv += t; return; } }
#else
#define PM_NOTE(b_, ok_, vok_) ((void)0)
#endif

/* ---- the walk in flight (record / verify) ---- */
static struct {
    int tok;                     /* 2 record, 3 verify */
    b_prog *p; int fresh;
    unsigned n;                  /* strip calls seen */
    uint32_t esp_call;           /* the ESP the walker calls 0x42E1E0 with (its [esp] = return address); a strip of a cached list (chunk 5: the walker calls itself) comes deeper */
    uint32_t bad;                /* rec_fail categories: 0 nested, 1 strips, 2 foreign front end, 3 dirty, 4 foreign guest, 5 too big, 6 a draw between strips */
    uint32_t draws;              /* front-end draw counter at the last strip exit */
    int in_strip;
    uint64_t t0;
    sa2v_d1_slots xs;            /* slots at the last strip exit (the walk's start for segment 0) */
    sa2v_gfx_state xf;           /* the whole front-end state, same moment */
    u8 *xg;                      /* ARC_VR copy, same moment */
    uint32_t eg[ARC_GW];         /* D1G at the strip entry (hook writes = entry vs exit) */
    uint32_t gpre[B_GX];
    uint8_t ghook[B_GX], gleaf[B_GX];
    uint32_t fx[B_FX], nfx;      /* guest words outside D1G written between strips */
    u8 *xg0;                     /* ARC_VR at the walk's start (their pre values) */
    uint32_t estrip;             /* ESP of the strip call in flight */
    uint32_t cur_id, cls, nd;    /* drawer id of the live call in flight; ids other than 0 seen (bit id); drawers among the live calls */
    int need_rt;                 /* the next live call starts a strip (it must carry the strip's NCX route bits) */
    int pm0;                     /* a particle-merge batch was open at the segment's start (its first changed state write draws it and clears the dirty masks) */
    b_arg arg[B_MAXS];
    uint16_t si[B_MAXW]; uint32_t sv[B_MAXW], sn[B_MAXS + 2u], ns;
    uint16_t gi[B_MAXW]; uint32_t gv[B_MAXW], gn[B_MAXS + 2u], ng;
    sa2v_d1_slots pre;           /* the slots at the walk's start */
    uint32_t uv_mtx[16], rs420[2];
} W;
static struct { uint32_t r[7], esp; } s_sv;   /* serve: the caller's state registers */

#if !defined(__arm__) && !defined(__vita__)
#include <time.h>
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static int s_mut = -1;
__attribute__((constructor)) static void arb_env(void) {
    const char *e;
    if ((e = getenv("SA2V_ANIM_REPLAY_B"))) sa2v_anim_replay_b = atoi(e);
    if ((e = getenv("SA2V_ANIM_REPLAY_C"))) sa2v_anim_replay_c = atoi(e);
    if ((e = getenv("SA2V_ARB_GRP"))) s_grp = atoi(e);
    if ((e = getenv("SA2V_ARB_PROB"))) sa2v_arb_prob = atoi(e);
    if ((e = getenv("SA2V_ARB_MUT"))) s_mut = atoi(e);
}
#else
uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
static uint64_t now_ns(void) { return sa2v_plat_mono_us ? sa2v_plat_mono_us() * 1000ull : 0ull; }
static const int s_mut = 0;
#endif

static int ga_fill(uint32_t rs, uint32_t dev) {
    if (rs == s_ga_rs && dev == s_ga_dev && s_ga_rs) return 1;
    if (!arc_ga_fill(s_ga, rs, dev)) return 0;
    s_ga_rs = rs; s_ga_dev = dev;
    return 1;
}
/* Wave 29C: combined single-pass polygon list walk (computes BOTH nst and ph) + 256-entry pass cache + 32-entry texlist hash cache */
static int plist_walk5(const u8 *g, uint32_t p, uint32_t *hp, int depth, arb_phc_t *cap) {
    uint32_t h = *hp;
    int ns = 0;
    for (unsigned n = 0; n < 256; n++) {
        if (!arc_in_guest(p)) return -1;
        const uint32_t hdr = arc_rd16(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu || t == 4u) { *hp = arc_hmix(h, hdr) | 1u; return ns; }
        if (t == 5u) {
            if (depth >= 3) return -1;
            const uint32_t idx5 = hdr >> 8;
            const uint32_t tgt = rd32(g + 0x02670340u + 4u * idx5);
            if (cap) {
                if (cap->nc < 4u) { cap->cix[cap->nc] = (uint8_t)idx5; cap->ctgt[cap->nc] = tgt; }
                cap->nc++;
            }
            h = arc_hmix(arc_hmix(h, hdr), tgt);
            const int k = plist_walk5(g, tgt, &h, depth + 1, cap);
            if (k < 0) return -1;
            ns += k; p += 2u;
        } else if (t < 8u) { h = arc_hmix(h, hdr); p += 2u; }
        else if (t < 0x10u) { h = arc_hmix(h, rd32(g + p)); p += 4u; }
        else {
            const int16_t sz = (int16_t)arc_rd16(g + p + 2u);
            if (sz < 0) return -1;
            h = arc_hmix(h, rd32(g + p));
            if (t < 0x40u) { for (uint32_t q = 0; q < 2u * (uint32_t)sz; q += 2u) h = arc_hmix(h, arc_rd16(g + p + 4u + q)); }
            else { h = arc_hmix(h, arc_rd16(g + p + 4u)); ns++; }
            p += 4u + 2u * (uint32_t)sz;
        }
    }
    return -1;
}
static inline int arb_plist_info(const u8 *g, uint32_t plist, uint32_t pass, uint32_t *out_ph) {
    arb_phc_t *e = &s_phc[((plist >> 2) * 2654435761u) >> 24];
    if (__builtin_expect(e->plist == plist && e->pass == pass && e->ph != 0u, 1)) {
        int ok = 1;
        for (unsigned i = 0; i < e->nc; i++)
            if (rd32(g + 0x02670340u + 4u * e->cix[i]) != e->ctgt[i]) { ok = 0; break; }
        if (__builtin_expect(ok, 1)) { *out_ph = e->ph; return (int)e->nst; }
    }
    arb_phc_t tmp; tmp.nc = 0;
    uint32_t h = 0x811C9DC5u;
    const int ns = plist_walk5(g, plist, &h, 0, &tmp);
    if (ns < 0) { *out_ph = 0u; return -1; }
    *out_ph = h;
    if (tmp.nc <= 4u) {
        e->plist = plist; e->pass = pass; e->ph = h; e->nst = (int16_t)ns; e->nc = tmp.nc;
        for (unsigned i = 0; i < tmp.nc; i++) { e->cix[i] = tmp.cix[i]; e->ctgt[i] = tmp.ctgt[i]; }
    }
    return ns;
}
static inline uint32_t arb_texl_hash(const u8 *g, uint32_t tl, uint32_t pass) {
#if !defined(__arm__) && !defined(__vita__)
    static int nm_ = -1; if (nm_ < 0) nm_ = getenv("SA2V_ARB_NOMEMO") != NULL;
#else
    const int nm_ = 0;
#endif
    const unsigned idx = ((tl >> 2) * 2654435761u) >> 27;
    if (!nm_ && __builtin_expect(s_tlc[idx].tl == tl && s_tlc[idx].pass == pass && tl != 0u, 1)) return s_tlc[idx].h;
    arc_texl_memo m = { 0, 0, 0 };
    const uint32_t h = arc_texl_hash(&m, g, tl, pass);
    if (!nm_ && h) { s_tlc[idx].tl = tl; s_tlc[idx].pass = pass; s_tlc[idx].h = h; }
    return h;
}
static int ga_index(uint32_t a) { for (unsigned w = 0; w < ARC_GW; w++) if (s_ga[w] == a) return (int)w; return -1; }

/* ---- the front end outside the material slots (sa2v_d1_slots covers rs 0..209, tex / samplers 1..15 of stages 0-1, decl / vs / ps, VS c4-11 / c16-163,
 * PS c0-31 / c160-163): a walk segment must leave it alone ---- */
static int fe_other_eq(const sa2v_gfx_state *a, const sa2v_gfx_state *b) {
    if (memcmp(a->rs + D1_RS, b->rs + D1_RS, (SA2V_GFX_RS - D1_RS) * 4u)) return 0;
    for (unsigned t = 0; t < SA2V_GFX_SAMPLERS; t++) {
        if (t < D1_ST) { if (a->ss[t][0] != b->ss[t][0]) return 0; }
        else if (memcmp(a->ss[t], b->ss[t], sizeof a->ss[t]) || a->tex[t] != b->tex[t]) return 0;
    }
    if (memcmp(a->stream, b->stream, sizeof a->stream) || a->stream_dirty != b->stream_dirty || a->indices != b->indices || a->fvf != b->fvf) return 0;
    if (memcmp(a->rt, b->rt, sizeof a->rt) || a->ds != b->ds || memcmp(&a->vp, &b->vp, sizeof a->vp) || memcmp(&a->scissor, &b->scissor, sizeof a->scissor)) return 0;
    for (unsigned r = 0; r < SA2V_GFX_VS_F; r++) {
        if ((r >= D1_VA && r < D1_VA + D1_VAN) || (r >= D1_VB && r < D1_VB + D1_VBN)) continue;
        if (memcmp(a->vsf[r], b->vsf[r], 16)) return 0;
    }
    for (unsigned r = 0; r < SA2V_GFX_PS_F; r++) {
        if (r < D1_PN || (r >= D1_PG && r < D1_PG + D1_PGN)) continue;
        if (memcmp(a->psf[r], b->psf[r], 16)) return 0;
    }
    if (memcmp(a->vsi, b->vsi, sizeof a->vsi) || memcmp(a->psi, b->psi, sizeof a->psi) || memcmp(a->vsb, b->vsb, sizeof a->vsb) || memcmp(a->psb, b->psb, sizeof a->psb)) return 0;
    if (a->vsi_dirty != b->vsi_dirty || a->psi_dirty != b->psi_dirty || a->vsb_dirty != b->vsb_dirty || a->psb_dirty != b->psb_dirty) return 0;
    return 1;
}
/* the slot-word index layout (sa2v_d3d9.c D1W_*) */
#define W_TEX  ((unsigned)(__builtin_offsetof(sa2v_d1_slots, tex) / 4u))
#define W_SS   ((unsigned)(__builtin_offsetof(sa2v_d1_slots, ss) / 4u))
#define W_DECL ((unsigned)(__builtin_offsetof(sa2v_d1_slots, decl) / 4u))
#define W_VA   ((unsigned)(__builtin_offsetof(sa2v_d1_slots, va) / 4u))
#define W_VB   ((unsigned)(__builtin_offsetof(sa2v_d1_slots, vb) / 4u))
#define W_PF   ((unsigned)(__builtin_offsetof(sa2v_d1_slots, pf) / 4u))
#define W_PG   ((unsigned)(__builtin_offsetof(sa2v_d1_slots, pg) / 4u))
/* the dirty masks x would have after sa2v_d3d9_d1_putw of the changed words idx[0..n) (it sets them only for a changed value, as every front-end writer) */
static int dirty_eq(const sa2v_gfx_state *x, const sa2v_gfx_state *live, const uint16_t *idx, unsigned n) {
    uint32_t rsd[SA2V_GFX_RS / 32u], vsd[SA2V_GFX_VS_F / 32u], psd[SA2V_GFX_PS_F / 32u], dirty = x->dirty; uint16_t ssd[SA2V_GFX_SAMPLERS], texd = x->tex_dirty;
    memcpy(rsd, x->rs_dirty, sizeof rsd); memcpy(vsd, x->vsf_dirty, sizeof vsd); memcpy(psd, x->psf_dirty, sizeof psd); memcpy(ssd, x->ss_dirty, sizeof ssd);
    for (unsigned i = 0; i < n; i++) {
        const unsigned w = idx[i];
        if (w < W_TEX) { rsd[w >> 5] |= 1u << (w & 31u); dirty |= SA2V_DIRTY_RS; }
        else if (w < W_SS) { texd |= (uint16_t)(1u << (w - W_TEX)); dirty |= SA2V_DIRTY_TEXTURES; }
        else if (w < W_DECL) { const unsigned t = (w - W_SS) >> 4, k = (w - W_SS) & 15u; if (k) { ssd[t] |= (uint16_t)(1u << k); dirty |= SA2V_DIRTY_SAMPLERS; } }
        else if (w < W_VA) { if (w == W_DECL) dirty |= SA2V_DIRTY_DECL; else if (w == W_DECL + 1u) dirty |= SA2V_DIRTY_VS; else if (w == W_DECL + 2u) dirty |= SA2V_DIRTY_PS; }
        else {
            unsigned ps, r;
            if (w < W_VB) { ps = 0; r = D1_VA + ((w - W_VA) >> 2); } else if (w < W_PF) { ps = 0; r = D1_VB + ((w - W_VB) >> 2); }
            else if (w < W_PG) { ps = 1; r = (w - W_PF) >> 2; } else { ps = 1; r = D1_PG + ((w - W_PG) >> 2); }
            if (ps) { psd[r >> 5] |= 1u << (r & 31u); dirty |= SA2V_DIRTY_PSF; } else { vsd[r >> 5] |= 1u << (r & 31u); dirty |= SA2V_DIRTY_VSF; }
        }
    }
    return dirty == live->dirty && texd == live->tex_dirty && !memcmp(rsd, live->rs_dirty, sizeof rsd) && !memcmp(vsd, live->vsf_dirty, sizeof vsd) &&
           !memcmp(psd, live->psf_dirty, sizeof psd) && !memcmp(ssd, live->ss_dirty, sizeof ssd);
}

/* ---- capture: the walk between the previous strip's exit (or the start) and now ---- */
static void snap(const u8 *g) {   /* the moment a segment starts */
    sa2v_d3d9_d1_get(&W.xs);
    W.draws = sa2v_d3d9_nce_draw_count();
    W.xf = *sa2v_d3d9_lbk_state();
    W.pm0 = sa2v_d3d9_pm_pending();
    uint32_t o = 0; for (unsigned i = 0; i < ARC_VR_N; i++) { const uint32_t b = arc_vr_base(g, i); if (arc_in_guest(b)) memcpy(W.xg + o, g + b, ARC_VR[i].n); o += ARC_VR[i].n; }
}
static void seg_end(const u8 *g, unsigned j) {   /* segment j ends (strip j's entry, or the walk's end for j = n) */
    W.sn[j] = W.ns; W.gn[j] = W.ng;
    uint32_t bits[(B_SWN + 31u) / 32u];
    sa2v_d3d9_d1_diff(&W.xs, bits);
    const unsigned s0 = W.ns;
    for (unsigned q = 0; q < (B_SWN + 31u) / 32u; q++) for (uint32_t b = bits[q]; b; b &= b - 1u) {
        const unsigned w = q * 32u + (unsigned)__builtin_ctz(b);
        if (W.ns >= B_MAXW) { W.bad |= 1u << 5; return; }
        W.si[W.ns] = (uint16_t)w; W.sv[W.ns] = sa2v_d3d9_d1_getw(w); W.ns++;
    }
    if (sa2v_d3d9_nce_draw_count() != W.draws) W.bad |= 1u << 6;   /* (a nested model call drew between two strips: not reproducible) */
    const sa2v_gfx_state *fe = sa2v_d3d9_lbk_state();
    /* particle merge (run.cfg particle_merge=1): the strip's draw may still be in the open batch; the segment's first changed state write closes it
     * (the batch is drawn with the segment's start state, then every dirty mask is cleared). The replay's sa2v_d3d9_d1_putw closes it before its
     * first write: the same draw at the same state, when the segment puts anything. So: a segment that closed the batch must put a slot word, one that
     * did not must not have, and the dirty masks are then those of the cleared state plus the puts. */
    const int pm1 = sa2v_d3d9_pm_pending(), closed = W.pm0 && !pm1;
    if (closed != (W.pm0 && W.ns > s0) || (!W.pm0 && pm1)) W.bad |= 1u << 3;
    if (closed) {
        sa2v_gfx_state *x = &W.xf;
        x->dirty = 0; x->tex_dirty = 0; x->stream_dirty = 0; memset(x->rs_dirty, 0, sizeof x->rs_dirty); memset(x->ss_dirty, 0, sizeof x->ss_dirty);
        memset(x->vsf_dirty, 0, sizeof x->vsf_dirty); memset(x->psf_dirty, 0, sizeof x->psf_dirty); x->vsi_dirty = x->psi_dirty = x->vsb_dirty = x->psb_dirty = 0;
    }
    if (!fe_other_eq(&W.xf, fe)) W.bad |= 1u << 2;
    if (!dirty_eq(&W.xf, fe, W.si + s0, W.ns - s0)) {
        W.bad |= 1u << 3;
#if !defined(__arm__) && !defined(__vita__)
        {   /* (diagnostic SA2V_ARB_DDBG: which dirty masks the segment changed beyond its slot writes) */
            static int dd = -1; static unsigned nd; if (dd < 0) dd = getenv("SA2V_ARB_DDBG") != NULL;
            if (dd && nd < 40u) { nd++;
                fprintf(stderr, "ARBDDBG model %08x seg %u cls %x words %u dirty %08x>%08x tex %04x>%04x", W.p ? W.p->k.model : 0u, j, W.cls, W.ns - s0, W.xf.dirty, fe->dirty, W.xf.tex_dirty, fe->tex_dirty);
                for (unsigned q = 0; q < SA2V_GFX_RS / 32u; q++) if (W.xf.rs_dirty[q] != fe->rs_dirty[q]) fprintf(stderr, " rs%u %08x>%08x", q, W.xf.rs_dirty[q], fe->rs_dirty[q]);
                for (unsigned q = 0; q < SA2V_GFX_VS_F / 32u; q++) if (W.xf.vsf_dirty[q] != fe->vsf_dirty[q]) fprintf(stderr, " vs%u %08x>%08x", q, W.xf.vsf_dirty[q], fe->vsf_dirty[q]);
                for (unsigned q = 0; q < SA2V_GFX_PS_F / 32u; q++) if (W.xf.psf_dirty[q] != fe->psf_dirty[q]) fprintf(stderr, " ps%u %08x>%08x", q, W.xf.psf_dirty[q], fe->psf_dirty[q]);
                for (unsigned q = 0; q < SA2V_GFX_SAMPLERS; q++) if (W.xf.ss_dirty[q] != fe->ss_dirty[q]) fprintf(stderr, " ss%u %04x>%04x", q, W.xf.ss_dirty[q], fe->ss_dirty[q]);
                fprintf(stderr, " | puts"); for (unsigned q = s0; q < W.ns && q < s0 + 24u; q++) fprintf(stderr, " %u", W.si[q]);
                fprintf(stderr, "\n");
            }
        }
#endif
    }
    uint32_t o = 0;
    for (unsigned i = 0; i < ARC_VR_N; i++) {
        const uint32_t b = arc_vr_base(g, i);
        if (arc_in_guest(b) && memcmp(W.xg + o, g + b, ARC_VR[i].n)) for (uint32_t q = 0; q + 4u <= ARC_VR[i].n; q += 4u) if (memcmp(W.xg + o + q, g + b + q, 4)) {
            int w = ga_index(b + q);
            if (w < 0) {
                for (unsigned f = 0; f < W.nfx; f++) if (W.fx[f] == b + q) w = (int)(ARC_GW + f);
                if (w < 0 && W.nfx < B_FX) { w = (int)(ARC_GW + W.nfx); W.fx[W.nfx++] = b + q; W.gpre[w] = rd32(W.xg0 + o + q); if (st.nforeign < 4u) { unsigned d = 0; for (unsigned f = 0; f < st.nforeign; f++) d |= st.foreign_a[f] == b + q; if (!d) st.foreign_a[st.nforeign++] = b + q; } }
                if (w < 0) { W.bad |= 1u << 4; continue; }
            }
            if (W.ng >= B_MAXW) { W.bad |= 1u << 5; return; }
            W.gi[W.ng] = (uint16_t)w; W.gv[W.ng] = rd32(g + b + q); W.ng++; W.gleaf[w] = 1;
        }
        o += ARC_VR[i].n;
    }
}
static void draw_cap(void *state, void *memory, int phase, int id) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    if (id >= 6 && !s_grp) return;
    if (phase ? (W.cur_id != (uint32_t)id || (id == 0 ? E != W.estrip + 4u : id >= 6 ? E != W.estrip : (E < W.estrip + 4u || E > W.estrip + 16u))) : (E > W.esp_call || E + 0x4000u < W.esp_call)) { W.bad |= 1u << 0; return; }   /* (at the exit the call has popped its return address, a callee-pops drawer its arguments too) */
    if (phase == 0) {
        if (W.in_strip || W.n >= B_MAXS) { W.bad |= 1u << (W.in_strip ? 0 : 5); return; }
        seg_end(g, W.n);
        b_arg *a = &W.arg[W.n];
        a->r[0] = rd32(s + N_EAX); a->r[1] = rd32(s + N_ECX); a->r[2] = rd32(s + N_EDX); a->r[3] = rd32(s + N_EBX); a->r[4] = rd32(s + N_EBP); a->r[5] = rd32(s + N_ESI); a->r[6] = rd32(s + N_EDI);
        a->esp = E; W.estrip = E; a->ret = id < 6 ? rd32(g + E) : 0u; a->a1 = id < 6 ? rd32(g + E + 4u) : 0u; a->a2 = id < 6 ? rd32(g + E + 8u) : 0u; a->a3 = 0;   /* (a group: no call frame of its own) */ a->id = (uint32_t)id; a->pop = 0; memset(a->x5, 0, sizeof a->x5);
        a->rt = 0;
        if (W.need_rt) {   /* the strip's first live call: the walker passed its NCX test just before (a group's drawer follows without a new test) */
            if (!(sa2v_arb_route & 0x80u)) { W.bad |= 1u << 0; return; }
            a->rt = 0x100u | (sa2v_arb_route & 7u); sa2v_arb_route = 0; W.need_rt = 0;
        }
        if (id < 6) W.need_rt = 1;
        if (id >= 6) for (uint32_t q = 0; q < 8u; q++) a->x5[q] = rd32(g + E - 4u + 4u * q);   /* (a group: the walker-frame words S-10h..S+0Ch it reads, the stale cell [S-8] included) */
        if (id == 5) {
            a->a3 = rd32(g + E + 12u);
            const uint32_t ne = a->r[6] + 1u;
            if (ne > 8u || !arc_in_guest(a->r[5]) || !arc_in_guest(a->a3)) { W.bad |= 1u << 5; return; }
            for (uint32_t q = 0; q < ne; q++) { a->x5[q] = rd32(g + a->r[5] + 4u * q); a->x5[8u + q] = rd32(g + a->a3 + 4u * q); }
        }
        for (unsigned w = 0; w < ARC_GW; w++) W.eg[w] = rd32(g + s_ga[w]);
        W.in_strip = 1; W.cur_id = (uint32_t)id;
        if (id) W.cls |= 1u << id;
        if (id < 6) W.nd++;
        st.c_dcalls[id]++;
    } else {
        if (!W.in_strip) { W.bad |= 1u << 0; return; }
        W.arg[W.n].pop = E - W.estrip;
        for (unsigned w = 0; w < ARC_GW; w++) if (rd32(g + s_ga[w]) != W.eg[w]) W.ghook[w] = 1;
        W.in_strip = 0; W.n++;
        snap(g);
    }
}
static void strip_cap(void *state, void *memory, int phase) { draw_cap(state, memory, phase, 0); }
static void drawer_cap(void *state, void *memory, int phase, int id) { draw_cap(state, memory, phase, id); }

/* ---- programs ---- */
static void prog_free(b_prog *p) { free(p->eq_i); free(p->eq_v); p->eq_i = NULL; p->eq_v = NULL; p->eq_n = 0; p->ref_gen = 0; free(p->rra); free(p->rrn); p->rra = NULL; p->rrn = NULL; p->nrr = 0; free(p->ra); free(p->rv); free(p->ro); p->ra = p->rv = NULL; p->ro = NULL; p->nr = 0; p->has_rl = 0; free(p->pre); free(p->cm); free(p->pt); p->pre = NULL; p->cm = NULL; p->pt = NULL; free(p->arg); free(p->si); free(p->sv); free(p->sn); free(p->gi); free(p->gv); free(p->gn); p->arg = NULL; p->si = NULL; p->sv = NULL; p->sn = NULL; p->gi = NULL; p->gv = NULL; p->gn = NULL; }
static void arb_level_reset(void) {
    if (sa2v_arb_strip_fn || (&sa2v_arb_draw_fn && sa2v_arb_draw_fn)) return;
    for (unsigned i = 0; i < B_SETS; i++) {
        if (!s_set[i]) continue;
        for (unsigned w = 0; w < B_WAYS; w++) prog_free(&s_set[i][w]);
        free(s_set[i]);
        s_set[i] = NULL;
    }
    free(W.xg); W.xg = NULL;
    free(W.xg0); W.xg0 = NULL;
    W.p = NULL;
    s_nprog = 0;
    memset(s_set_last, 0, sizeof s_set_last);
    memset(s_phc, 0, sizeof s_phc);
    memset(s_tlc, 0, sizeof s_tlc);
    s_arb_last_prog = NULL;
    s_arb_chain_gen++;
}
/* Release all Class-B anim-replay programs on real stage unload (0x41C150) so menus don't hold stage C-heap. */
void sa2v_arb_release_level(void) {
    if (!s_init) return;
    arb_level_reset();
    s_arb_lv = 0xFFFFu;
}
static void cm_build(b_prog *p);
/* ---- the ARC_VR regions' start values (2026-12-05, coordinator: no unseen foreign word). A write of the value already there leaves no trace in a
 * recording, so a foreign word a walk writes may be missing from every program of its model; serving with a different start value would then miss the
 * write. Every region word is therefore compared before serving, except D1G words (their own rules), words the program puts before the first strip
 * and words learnt pass-through (start value differed between two walks found equal: a walk that wrote it would show the write in one of them). ---- */
static uint8_t s_rx[4096];   /* per region word (W.xg layout): 1 = not compared */
static int vr_off(const u8 *g, uint32_t a) {
    uint32_t o = 0;
    for (unsigned i = 0; i < ARC_VR_N; i++) { const uint32_t b = arc_vr_base(g, i); if (arc_in_guest(b) && a >= b && a < b + ARC_VR[i].n && !((a - b) & 3u)) return (int)((o + a - b) >> 2); o += ARC_VR[i].n; }
    return -1;
}
static int gaddr(const b_prog *p, unsigned w) { return (int)(w < ARC_GW ? s_ga[w] : p->fx[w - ARC_GW]); }
static void rx_fill(const b_prog *p, const u8 *g) {   /* the words not compared: D1G, the program's puts before the first strip */
    memset(s_rx, 0, sizeof s_rx);
    for (unsigned w = 0; w < ARC_GW; w++) { const int o = vr_off(g, s_ga[w]); if (o >= 0) s_rx[o] = 1; }
    for (uint32_t q = p->gn[0]; q < p->gn[1]; q++) { const int o = vr_off(g, (uint32_t)gaddr(p, p->gi[q])); if (o >= 0) s_rx[o] = 1; }
}
static int rl_runs(b_prog *p);
static int rl_store(b_prog *p, const u8 *g, const u8 *xg0) {   /* from the walk's start snapshot */
    rx_fill(p, g);
    const unsigned nw = arc_vr_total() / 4u; unsigned n = 0;
    for (unsigned k = 0; k < nw; k++) n += !s_rx[k];
    free(p->ra); free(p->rv); free(p->ro);
    p->ra = (uint32_t *)malloc(n * 4u + 4u); p->rv = (uint32_t *)malloc(n * 4u + 4u); p->ro = (uint16_t *)malloc(n * 2u + 2u); p->nr = 0;
    if (!p->ra || !p->rv || !p->ro) return 0;
    uint32_t o = 0;
    for (unsigned i = 0; i < ARC_VR_N; i++) {
        const uint32_t b = arc_vr_base(g, i);
        for (uint32_t q = 0; q + 4u <= ARC_VR[i].n; q += 4u) { const unsigned k = (o + q) >> 2; if (s_rx[k] || !arc_in_guest(b)) continue; p->ra[p->nr] = b + q; p->rv[p->nr] = rd32(xg0 + o + q); p->ro[p->nr] = (uint16_t)k; p->nr++; }
        o += ARC_VR[i].n;
    }
    return rl_runs(p);
}
static int rl_runs(b_prog *p) {
    free(p->rra); free(p->rrn); p->nrr = 0;
    unsigned n = 0; for (uint32_t i = 0; i < p->nr; i++) n += !i || p->ra[i] != p->ra[i - 1u] + 4u;
    p->rra = (uint32_t *)malloc(n * 4u + 4u); p->rrn = (uint16_t *)malloc(n * 2u + 2u);
    if (!p->rra || !p->rrn) return 0;
    for (uint32_t i = 0; i < p->nr; i++) { if (!i || p->ra[i] != p->ra[i - 1u] + 4u) { p->rra[p->nrr] = p->ra[i]; p->rrn[p->nrr++] = 0; } p->rrn[p->nrr - 1u]++; }
    return 1;
}
static int rl_learn(b_prog *p, const u8 *g, const u8 *xg0) {   /* merge: drop pass-through words and new pre-first-strip puts; 1 = changed */
    rx_fill(p, g);
    uint32_t n = 0; int ch = 0;
    for (uint32_t i = 0; i < p->nr; i++) {
        const unsigned k = p->ro[i];
        if (s_rx[k]) { ch = 1; continue; }
        if (rd32(xg0 + 4u * k) != p->rv[i]) {
            unsigned put = 0; for (unsigned f = 0; f < p->nfx; f++) put |= p->fx[f] == p->ra[i];   /* (a foreign word the program writes stays compared) */
            if (!put) { ch = 1; continue; }
        }
        p->ra[n] = p->ra[i]; p->rv[n] = p->rv[i]; p->ro[n] = p->ro[i]; n++;
    }
    p->nr = n;
    if (ch && !rl_runs(p)) { p->nr = 0; p->valid = 0; }
    return ch;
}
static int prog_store(b_prog *p, const arc_key *k, const u8 *rg, const u8 *g) {   /* the walk in W becomes the program */
    const unsigned n = W.n;
    if (!p->arg) { if (s_nprog >= B_MAXP) return 0; s_nprog++; } else prog_free(p);
    p->arg = (b_arg *)malloc(n * sizeof(b_arg) + 1u); p->sn = (uint32_t *)malloc((n + 2u) * 4u); p->gn = (uint32_t *)malloc((n + 2u) * 4u);
    p->si = (uint16_t *)malloc(W.ns * 2u + 2u); p->sv = (uint32_t *)malloc(W.ns * 4u + 4u); p->gi = (uint16_t *)malloc(W.ng * 2u + 2u); p->gv = (uint32_t *)malloc(W.ng * 4u + 4u);
    p->pre = (sa2v_d1_slots *)malloc(sizeof(sa2v_d1_slots)); p->cm = (sa2v_d1_slots *)calloc(1, sizeof(sa2v_d1_slots)); p->pt = (uint8_t *)calloc(B_SWN, 1);
    if (!p->arg || !p->sn || !p->gn || !p->si || !p->sv || !p->gi || !p->gv || !p->pre || !p->cm || !p->pt) { prog_free(p); s_nprog--; return 0; }
    *p->pre = W.pre;
    memcpy(p->arg, W.arg, n * sizeof(b_arg)); memcpy(p->sn, W.sn, (n + 2u) * 4u); memcpy(p->gn, W.gn, (n + 2u) * 4u);
    memcpy(p->si, W.si, W.ns * 2u); memcpy(p->sv, W.sv, W.ns * 4u); memcpy(p->gi, W.gi, W.ng * 2u); memcpy(p->gv, W.gv, W.ng * 4u);
    p->k = *k; p->n = n; p->nd = W.nd; p->valid = 1; p->prob = 0; p->served = 0; p->learned = 0; p->dyn = 0; p->cls = W.cls;
    memcpy(p->gpre, W.gpre, sizeof p->gpre);
    for (unsigned w = 0; w < B_GX; w++) p->gcls[w] = (uint8_t)((W.gleaf[w] ? GC_LEAF : 0) | (W.ghook[w] ? GC_HOOK : 0));
    memcpy(p->fx, W.fx, sizeof p->fx); p->nfx = W.nfx;
    memcpy(p->reg, rg, 30);
    memcpy(p->uv_mtx, W.uv_mtx, 64); p->uv_mtx_pt = 0;
    memcpy(p->rs420, W.rs420, 8);    p->rs420_pt = 0;
    memset(p->ch, 0, sizeof p->ch);
    cm_build(p);
    if (W.cls == 0u && &sa2v_ar_in_skel && sa2v_ar_in_skel > 0) {
        p->has_rl = 0; p->nr = 0; p->nrr = 0;
    } else {
        if (!rl_store(p, g, W.xg0)) { prog_free(p); s_nprog--; return 0; }
        p->has_rl = 1;
    }
    return 1;
}
/* ---- comparing two walks: A (the program's puts on base A) and B (the walk in W on base B). A write that does not change a value is invisible in a
 * recording (the lists hold changed words only), so two walks with different start values can show different lists for the same writes. They are the
 * same walk when, in every segment, every word either side puts ends with the same value on both sides (garbage words skipped). The union of the two
 * lists (B's values) is then the merged program: each of its puts is a write both walks made (on one side to a value the word already held). ---- */
#define B_SCR (B_SWN > B_GX ? B_SWN : B_GX)
static uint32_t s_va[B_SCR], s_vb[B_SCR], s_mk[B_SCR], s_mkgen;
static uint16_t s_mi[B_MAXW]; static uint32_t s_mv[B_MAXW], s_mn[B_MAXS + 2u], s_mnn;
static uint32_t s_badw, s_bv[4], s_bm;   /* (diagnostic: segment << 16 | word of the first difference) */
static int seq_merge(const uint16_t *ai, const uint32_t *av, const uint32_t *an, const uint32_t *baseA, const uint16_t *bi, const uint32_t *bv, const uint32_t *bn, const uint32_t *baseB,
                     unsigned nw, unsigned nseg, const uint32_t *garb, int mut) {
    memcpy(s_va, baseA, nw * 4u); memcpy(s_vb, baseB, nw * 4u);
    s_mnn = 0; int flip = mut;
    for (unsigned j = 0; j < nseg; j++) {
        s_mn[j] = s_mnn; const uint32_t gen = ++s_mkgen;
        for (uint32_t q = an[j]; q < an[j + 1u]; q++) { const unsigned w = ai[q]; uint32_t v = av[q]; if (flip && !(garb && garb[w])) { v ^= 1u; flip = 0; st.mut++; } s_va[w] = v; s_mk[w] = gen; }
        for (uint32_t q = bn[j]; q < bn[j + 1u]; q++) s_vb[bi[q]] = bv[q];
        for (unsigned side = 0; side < 2u; side++) {
            const uint16_t *li = side ? bi : ai; const uint32_t q0 = side ? bn[j] : an[j], q1 = side ? bn[j + 1u] : an[j + 1u];
            for (uint32_t q = q0; q < q1; q++) {
                const unsigned w = li[q];
                if (side && s_mk[w] == gen) continue;   /* (A put it too: done) */
                if (!(garb && garb[w]) && s_va[w] != s_vb[w]) { s_badw = j << 16 | w; s_bv[0] = s_va[w]; s_bv[1] = s_vb[w]; return 1; }
                if (s_mnn >= B_MAXW) return 1;
                s_mi[s_mnn] = (uint16_t)w; s_mv[s_mnn] = s_vb[w]; s_mnn++;
            }
        }
    }
    s_mn[nseg] = s_mnn;
    return 0;
}
static int lists_same(const uint16_t *ai, const uint32_t *av, const uint32_t *an, unsigned nseg) {   /* the merged lists (s_m*) = A's? */
    if (s_mn[nseg] != an[nseg]) return 0;
    for (unsigned j = 0; j <= nseg; j++) if (s_mn[j] != an[j]) return 0;
    return !memcmp(s_mi, ai, an[nseg] * 2u) && !memcmp(s_mv, av, an[nseg] * 4u);
}
/* cm: compare every slot word before serving, except garbage words, words the program puts, and pass-through words (p->pt) */
static void cm_build(b_prog *p) {
    const uint32_t *gb = (const uint32_t *)(const void *)&s_garb; uint32_t *cm = (uint32_t *)(void *)p->cm;
    for (unsigned w = 0; w < B_SWN; w++) cm[w] = gb[w] || p->pt[w] ? 0xFFFFFFFFu : 0u;
    /* only words the program puts before the first strip: a word first put later is in effect (strips, the walk's own reads of the render caches)
     * with its start value until then, and a recording does not show a write that left the value unchanged */
    for (uint32_t q = p->sn[0]; q < p->sn[1]; q++) cm[p->si[q]] = 0xFFFFFFFFu;
    for (unsigned w = 0; w < B_GX; w++) p->gcls[w] &= (uint8_t)~GC_LEAF;
    for (uint32_t q = p->gn[0]; q < p->gn[1]; q++) p->gcls[p->gi[q]] |= GC_LEAF;
    for (unsigned w = 0; w < ARC_GW; w++) p->geq_m[w] = (p->gcls[w] & (GC_LEAF | GC_PM)) ? 0u : 0xFFFFFFFFu;
    /* Wave 29C: build shared s_arref bitmask cm_ref[32] + sparse (eq_i, eq_v) list for O(1) FE slot check */
    memset(p->cm_ref, 0, sizeof p->cm_ref);
    free(p->eq_i); free(p->eq_v); p->eq_i = NULL; p->eq_v = NULL; p->eq_n = 0; p->ref_gen = 0;
    const sa2v_d1_slots *rf = (&sa2v_ar_ref_get) ? sa2v_ar_ref_get(p->pre, &p->ref_gen) : NULL;
    if (rf) {
        const uint32_t *pr = (const uint32_t *)(const void *)p->pre;
        const uint32_t *rw = (const uint32_t *)(const void *)rf;
        uint32_t neq = 0;
        for (unsigned w = 0; w < B_SWN; w++) if (!cm[w] && pr[w] != rw[w]) neq++;
        if (neq) {
            p->eq_i = (uint16_t *)malloc(neq * 2u);
            p->eq_v = (uint32_t *)malloc(neq * 4u);
            if (!p->eq_i || !p->eq_v) { free(p->eq_i); free(p->eq_v); p->eq_i = NULL; p->eq_v = NULL; p->ref_gen = 0; return; }
        }
        uint32_t idx = 0;
        for (unsigned w = 0; w < B_SWN; w++) {
            if (cm[w]) continue;
            if (pr[w] == rw[w]) p->cm_ref[w >> 5] |= 1u << (w & 31u);
            else { p->eq_i[idx] = (uint16_t)w; p->eq_v[idx] = pr[w]; idx++; }
        }
        p->eq_n = idx;
    }
}
/* the walk in W against the program on the bases (verify: both the walk's start; merge: the program's recorded start): 0 = the same walk, else the
 * first category that differs (1 strips / args, 2 slots, 3 guest, 4 registers) */
static uint32_t s_wgpre[B_GX]; static uint16_t s_wgi[B_MAXW];   /* the walk's guest start values / list in the program's foreign-word index space */
static int prog_cmp(const b_prog *p, const u8 *g, const u8 *rg, int mut, const sa2v_d1_slots *sbase, const uint32_t *gbase) {
    if (W.n != p->n) return 1;
    s_bm = 0;
    for (unsigned i = 0; i < p->n; i++) if (memcmp(&W.arg[i], &p->arg[i], sizeof(b_arg))) { s_badw = i << 16 | 0xFFFFu; for (unsigned f = 0; f < sizeof(b_arg) / 4u; f++) if (((const uint32_t *)(const void *)&W.arg[i])[f] != ((const uint32_t *)(const void *)&p->arg[i])[f]) { if (!s_bm) { s_badw = i << 16 | f; s_bv[0] = ((const uint32_t *)(const void *)&p->arg[i])[f]; s_bv[1] = ((const uint32_t *)(const void *)&W.arg[i])[f]; s_bv[2] = p->arg[i].esp; s_bv[3] = W.arg[i].esp; } s_bm |= 1u << f; } return 1; }
    if (seq_merge(p->si, p->sv, p->sn, (const uint32_t *)(const void *)sbase, W.si, W.sv, W.sn, (const uint32_t *)(const void *)&W.pre, B_SWN, p->n + 1u, (const uint32_t *)(const void *)&s_garb, mut)) return 2;
    /* foreign words: the walk's into the program's index space (a word this walk changed that the program does not know: not the same walk); a program
     * word this walk left alone had its current value all along */
    uint32_t wmap[B_FX];
    for (unsigned f = 0; f < W.nfx; f++) { unsigned k = 0; while (k < p->nfx && p->fx[k] != W.fx[f]) k++; if (k == p->nfx) return 3; wmap[f] = k; }
    memcpy(s_wgpre, W.gpre, ARC_GW * 4u);
    for (unsigned k = 0; k < p->nfx; k++) s_wgpre[ARC_GW + k] = rd32(g + p->fx[k]);
    for (unsigned f = 0; f < W.nfx; f++) s_wgpre[ARC_GW + wmap[f]] = W.gpre[ARC_GW + f];
    for (unsigned k = 0; k < p->nfx; k++) if (s_wgpre[ARC_GW + k] != p->gpre[ARC_GW + k]) return 3;   /* (outside D1G: no pass-through) */
    for (uint32_t q = 0; q < W.ng; q++) s_wgi[q] = W.gi[q] < ARC_GW ? W.gi[q] : (uint16_t)(ARC_GW + wmap[W.gi[q] - ARC_GW]);
    if (seq_merge(p->gi, p->gv, p->gn, gbase ? gbase : s_wgpre, s_wgi, W.gv, W.gn, s_wgpre, B_GX, p->n + 1u, NULL, 0)) return 3;
    if (!arc_reg_eq(rg, p->reg)) return 4;
    return 0;
}
/* merge: the union lists replace the program's (1 = they changed) */
static int take_union(uint16_t **ii, uint32_t **vv, uint32_t *nn, unsigned nseg) {
    uint16_t *i2 = (uint16_t *)malloc(s_mnn * 2u + 2u); uint32_t *v2 = (uint32_t *)malloc(s_mnn * 4u + 4u);
    if (!i2 || !v2) { free(i2); free(v2); return -1; }
    memcpy(i2, s_mi, s_mnn * 2u); memcpy(v2, s_mv, s_mnn * 4u); memcpy(nn, s_mn, (nseg + 1u) * 4u);
    free(*ii); free(*vv); *ii = i2; *vv = v2;
    return 1;
}
static void garb_take(b_prog *p) {   /* the program puts the latest walk's garbage-word values (they are stack bytes; the record's are as good as any) */
    if (p->sn[p->n + 1u] != W.sn[W.n + 1u]) return;
    for (uint32_t a = 0; a < p->sn[p->n + 1u]; a++) if (p->si[a] == W.si[a]) p->sv[a] = W.sv[a];
}
static __attribute__((hot)) inline int arb_eq_u32(const void *a_, const void *b_, unsigned nw) {
    typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
    const u32u *a = (const u32u *)a_, *b = (const u32u *)b_;
    unsigned i = 0;
    for (; i + 4u <= nw; i += 4u)
        if (__builtin_expect(((a[i] ^ b[i]) | (a[i+1u] ^ b[i+1u]) | (a[i+2u] ^ b[i+2u]) | (a[i+3u] ^ b[i+3u])) != 0u, 0)) return 0;
    for (; i < nw; i++) if (a[i] != b[i]) return 0;
    return 1;
}
static inline int arb_geq_run(const u8 *live_b, const uint32_t *exp, const uint32_t *msk, unsigned nw) {
#if defined(__ARM_NEON)
    uint32x4_t acc = vdupq_n_u32(0u);
    unsigned i = 0;
    for (; i + 4u <= nw; i += 4u) {
        const uint32x4_t lv = vld1q_u32((const uint32_t *)(live_b + 4u * i));
        const uint32x4_t ev = vld1q_u32(exp + i);
        const uint32x4_t mv = vld1q_u32(msk + i);
        acc = vorrq_u32(acc, vandq_u32(veorq_u32(lv, ev), mv));
    }
    const uint32x2_t a2 = vorr_u32(vget_low_u32(acc), vget_high_u32(acc));
    uint32_t r = vget_lane_u32(a2, 0) | vget_lane_u32(a2, 1);
    for (; i < nw; i++) r |= (rd32(live_b + 4u * i) ^ exp[i]) & msk[i];
    return r == 0u;
#else
    uint32_t r = 0u;
    for (unsigned i = 0; i < nw; i++) r |= (rd32(live_b + 4u * i) ^ exp[i]) & msk[i];
    return r == 0u;
#endif
}
static inline int arb_geq_check(const b_prog *p, const u8 *g, int skip_strict) {
    if (!arb_geq_run(g + s_ga[0],  p->gpre + 0,  p->geq_m + 0,  4u)) return 0;
    if (!arb_geq_run(g + s_ga[4],  p->gpre + 4,  p->geq_m + 4,  4u)) return 0;
    if (!arb_geq_run(g + s_ga[8],  p->gpre + 8,  p->geq_m + 8,  4u)) return 0;
    if (!arb_geq_run(g + s_ga[12], p->gpre + 12, p->geq_m + 12, 8u)) return 0;
    if (skip_strict) {
        if (!arb_geq_run(g + s_ga[59], p->gpre + 59, p->geq_m + 59, 9u)) return 0;
    } else {
        if (!arb_geq_run(g + s_ga[20], p->gpre + 20, p->geq_m + 20, 48u)) return 0;
    }
    if (!arb_geq_run(g + s_ga[68], p->gpre + 68, p->geq_m + 68, 8u))  return 0;
    if (!arb_geq_run(g + s_ga[76], p->gpre + 76, p->geq_m + 76, 16u)) return 0;
    if (!arb_geq_run(g + s_ga[92], p->gpre + 92, p->geq_m + 92, 8u))  return 0;
    if (((rd32(g + s_ga[100]) ^ p->gpre[100]) & p->geq_m[100]) != 0u) return 0;
    return 1;
}
static inline int way_gstrict_ok(const b_prog *t, const u8 *g) {
    uint32_t any_skip = 0u;
    for (unsigned q = ARC_GSTRICT0; q < ARC_GSTRICT0 + ARC_GSTRICTN; q++) any_skip |= (t->gcls[q] & (GC_LEAF | GC_HOOK));
    if (__builtin_expect(!any_skip, 1)) return arb_eq_u32(g + s_ga[ARC_GSTRICT0], &t->gpre[ARC_GSTRICT0], ARC_GSTRICTN);
    uint32_t sg = 0;
    for (unsigned q = ARC_GSTRICT0; q < ARC_GSTRICT0 + ARC_GSTRICTN; q++) if (!(t->gcls[q] & (GC_LEAF | GC_HOOK))) sg |= rd32(g + s_ga[q]) ^ t->gpre[q];
    return sg == 0u;
}
static b_prog *find_way(b_prog *set, uint32_t si, const arc_key *k, const u8 *g, b_prog **lru) {
    const unsigned mru = s_set_last[si] & (B_WAYS - 1u);
    {
        b_prog *t = &set[mru];
        if (t->valid && t->k.model == k->model && t->esp0 == W.esp_call &&
            arb_eq_u32(&t->k, k, (unsigned)(sizeof(*k) / 4u)) && way_gstrict_ok(t, g)) {
            *lru = t;
            return t;
        }
    }
    b_prog *e = NULL; *lru = &set[0];
    for (unsigned w = 0; w < B_WAYS; w++) {
        b_prog *t = &set[w];
        if (!t->valid) { if ((*lru)->valid) *lru = t; continue; }
        if ((*lru)->valid && t->stamp < (*lru)->stamp) *lru = t;
        if (w == mru) continue;
        if (t->k.model != k->model || t->esp0 != W.esp_call) continue;
        if (!arb_eq_u32(&t->k, k, (unsigned)(sizeof(*k) / 4u))) continue;
        if (!way_gstrict_ok(t, g)) continue;
        s_set_last[si] = (uint8_t)w;
        e = t; break;
    }
    return e;
}
/* the region words, only when the call would be served or verified (the most expensive test: ~3,200 words) */
static int rl_eq(const b_prog *p, const u8 *g) {
    {   /* the region words (runs of consecutive words, one memcmp each) */
#if !defined(__arm__) && !defined(__vita__)
        const uint64_t t0_ = now_ns();
#endif
        const uint32_t *v_ = p->rv; int ne_ = 0;
        for (uint32_t i = 0; i < p->nrr && !ne_; i++) { ne_ = memcmp(g + p->rra[i], v_, 4u * p->rrn[i]) != 0; v_ += p->rrn[i]; }
#if !defined(__arm__) && !defined(__vita__)
        st.t_rl += now_ns() - t0_; st.n_rl++;
#endif
        return !ne_;
    }
}
static __attribute__((hot)) int eq_ok(const b_prog *p, const u8 *g, int skip_strict) {
    const int sr = (&sa2v_ar_eq_slots && p->ref_gen) ? sa2v_ar_eq_slots(p->ref_gen, p->cm_ref, p->eq_i, p->eq_v, p->eq_n) : -1;
    if (sr == 0) return 0;
    if (sr < 0 && !sa2v_d3d9_d1_same(p->pre, p->cm)) return 0;
    if (!arb_geq_check(p, g, skip_strict)) return 0;
    uint32_t r = 0u;
    for (unsigned f = 0; f < p->nfx; f++) r |= rd32(g + p->fx[f]) ^ p->gpre[ARC_GW + f];
    if (r) return 0;
    if (!p->uv_mtx_pt && !arb_eq_u32(g + 0x01AF1A10u, p->uv_mtx, 16u)) return 0;
    if (!p->rs420_pt && (rd32(g + p->k.rs + 0x420u) != p->rs420[0] || rd32(g + p->k.rs + 0x424u) != p->rs420[1])) return 0;
    return 1;
}

/* ---- serve ---- */
static __attribute__((hot)) void put_seg(const b_prog *p, u8 *g, unsigned j, int *mut) {
    const uint32_t a = p->sn[j], n = p->sn[j + 1u] - a;
    if (n) {
        if (__builtin_expect(*mut, 0)) {   /* mutant: the first non-garbage word one bit off */
            const uint32_t *gb = (const uint32_t *)(const void *)&s_garb; uint32_t q = a; while (q < a + n && gb[p->si[q]]) q++;
            if (q < a + n) { sa2v_d3d9_d1_putw(p->si + a, p->sv + a, n); uint32_t v = p->sv[q] ^ 1u; sa2v_d3d9_d1_putw(p->si + q, &v, 1); st.mut++; *mut = 0; }
            else sa2v_d3d9_d1_putw(p->si + a, p->sv + a, n);
        } else {
            /* sa2v_d3d9_d1_putw already skips unchanged words before calling PMF(d, PMR_STATE) */
            sa2v_d3d9_d1_putw(p->si + a, p->sv + a, n);
        }
    }
    for (uint32_t q = p->gn[j]; q < p->gn[j + 1u]; q++) { const unsigned w = p->gi[q]; wr32(g + (w < ARC_GW ? s_ga[w] : p->fx[w - ARC_GW]), p->gv[q]); }
}
static __attribute__((hot)) void replay(const b_prog *p, u8 *s, u8 *g, int mut) {
    int m = mut;
    if (__builtin_expect(p->cls == 0u, 1)) {
        for (unsigned i = 0; i < p->n; i++) {
            put_seg(p, g, i, &m);
            const b_arg *a = &p->arg[i];
            if (__builtin_expect(a->rt != 0u && sa2v_ncx_top != NULL, 0)) sa2v_arb_ncx_route(a->rt & 7u);
            const uint32_t X = a->esp + 4u;
            wr32(g + X, a->a1); wr32(g + X + 4u, a->a2); wr32(g + X - 4u, a->ret);
            wr32(s + N_EAX, a->r[0]); wr32(s + N_ECX, a->r[1]); wr32(s + N_EDX, a->r[2]); wr32(s + N_EBX, a->r[3]); wr32(s + N_EBP, a->r[4]); wr32(s + N_ESI, a->r[5]); wr32(s + N_EDI, a->r[6]);
            wr32(s + N_ESP, X - 4u);
            sub_42e1e0(s, 0x42E1E0u, g);
        }
        put_seg(p, g, p->n, &m);
        sa2v_nce_memos_reset();
        return;
    }
    for (unsigned i = 0; i < p->n; i++) {
        put_seg(p, g, i, &m);
        const b_arg *a = &p->arg[i];
        if (a->rt) sa2v_arb_ncx_route(a->rt & 7u);
        if (a->id >= 6u) {   /* a current-matrix group: live */
            wr32(s + N_EAX, a->r[0]); wr32(s + N_ECX, a->r[1]); wr32(s + N_EDX, a->r[2]); wr32(s + N_EBX, a->r[3]); wr32(s + N_EBP, a->r[4]); wr32(s + N_ESI, a->r[5]); wr32(s + N_EDI, a->r[6]);
            wr32(s + N_ESP, a->esp);
            for (uint32_t q = 0; q < 8u; q++) wr32(g + a->esp - 4u + 4u * q, a->x5[q]);
            sa2v_arb_mgroup(s, g, (int)a->id);
            continue;
        }
        const uint32_t X = a->esp + 4u;   /* the walker's ESP at this strip call: [X - 4] = return address, [X] = arg 1, [X + 4] = arg 2 */
        wr32(g + X, a->a1); wr32(g + X + 4u, a->a2); wr32(g + X - 4u, a->ret);
        if (a->id == 5u) { wr32(g + X + 8u, a->a3); for (uint32_t q = 0; q <= a->r[6]; q++) { wr32(g + a->r[5] + 4u * q, a->x5[q]); wr32(g + a->a3 + 4u * q, a->x5[8u + q]); } }
        wr32(s + N_EAX, a->r[0]); wr32(s + N_ECX, a->r[1]); wr32(s + N_EDX, a->r[2]); wr32(s + N_EBX, a->r[3]); wr32(s + N_EBP, a->r[4]); wr32(s + N_ESI, a->r[5]); wr32(s + N_EDI, a->r[6]);
        wr32(s + N_ESP, X - 4u);
        { extern int sa2v_cpk_e750 __attribute__((weak));
          if (a->id == 2u || a->id == 5u || (a->id == 4u && (!&sa2v_cpk_e750 || !sa2v_cpk_e750))) { const sa2v_vj_hooks *vj = sa2v_vj_hooks_p; if (vj) vj->sync(); } }   /* (ids 0/1/3 defer to Core 1; id 4 defers iff cpk_e750!=0; ids 2=42F3C0 & 5=42E910 read slots inline) */
        s_drawer[a->id](s, s_drawer_va[a->id], g);
    }
    put_seg(p, g, p->n, &m);
    sa2v_nce_memos_reset();
}

/* ---- the walker site (sa2v_native_ninja2.c n2_42d500_body, 0x42D624, unflagged non-DL calls NCX does not serve): 0 stock, 1 served, 2 record, 3 verify ---- */
__attribute__((hot))
int sa2v_arb_begin(void *state, uint8_t *g, uint32_t model, uint32_t esp, uint32_t *ecx, uint32_t *edx) {
    u8 *s = (u8 *)state;
    st.calls++;
    if (!s_init) { arc_garb_fill(&s_garb); s_init = 1; }
    if (!sa2v_arb_prob) sa2v_arb_prob = 3;
    const uint16_t cur_lv = (uint16_t)arc_rd16(g + 0x01934B70u);
    if (__builtin_expect(cur_lv != s_arb_lv, 0)) { arb_level_reset(); s_arb_lv = cur_lv; }
    if (sa2v_nce_top) { st.gate[0]++; return 0; }
    if (sa2v_chunk_merge) { st.gate[1]++; return 0; }
    if (g[0x01A5570Au] || rd32(g + 0x01933F04u)) { st.gate[2]++; return 0; }
    if (sa2v_arb_strip_fn) { W.bad |= 1u << 0; st.gate[3]++; return 0; }   /* (a 0x42D500 call inside a recorded walk: that walk is refused) */
    if (sa2v_d1_cap || sa2v_ar_cap_fn) { st.gate[3]++; return 0; }
    { extern uint32_t sa2v_fr_anim_cur __attribute__((weak)); if (&sa2v_fr_anim_cur && sa2v_fr_anim_cur) { st.gate[3]++; return 0; } }
    const uint32_t ts_ = rd32(g + 0x02670544u), tl = arc_in_guest(ts_) ? rd32(g + ts_ + 0x20u) : 0u;
    if (&sa2v_cnk_strip_hook && sa2v_cnk_strip_hook) {   /* skins backface culling: the walk is refused only when the hook may act on its texlist (a culled costume's player) */
        const int cm_ = sa2v_skins_cull_match(g, tl);
        if (cm_ > 0 || (cm_ < 0 && (!sa2v_skins_hook_idle || !sa2v_skins_hook_idle(g)))) { st.gate[4]++; return 0; }
    }
    const uint32_t w = rd32(g + 0x01A557C0u), rs = rd32(g + 0x01A557BCu);
    if (!arc_in_guest(w) || rd32(g + rd32(g + w) + 0x54u) != 0x867D60u || !ga_fill(rs, w)) { st.gate[5]++; return 0; }
    const uint32_t pass = rd32(g + 0x0174B03Cu);
    uint32_t ph = 0u;
    const int nst = arb_plist_info(g, rd32(g + model + 4u), pass, &ph);
    if (nst <= 0) { st.gate[6]++;
#if !defined(__arm__) && !defined(__vita__)
        { static int dbg = -1; static unsigned nd; if (dbg < 0) dbg = getenv("SA2V_ARB_DBG") != NULL; static uint32_t seen[256]; int fresh_ = 1; for (unsigned q = 0; q < nd && q < 256u; q++) if (seen[q] == model) fresh_ = 0; if (dbg && fresh_ && nd < 256u) { seen[nd++] = model; const uint32_t pl = rd32(g + model + 4u); fprintf(stderr, "ARBDBG nostrip model %08x plist %08x nst %d:", model, pl, nst); for (unsigned q = 0; q < 12 && arc_in_guest(pl); q++) fprintf(stderr, " %04x", arc_rd16(g + pl + 2u * q)); fprintf(stderr, "\n"); } }
#endif
        return 0; }
    if ((unsigned)nst > B_MAXS) { st.gate[7]++; return 0; }
    const uint32_t th = arb_texl_hash(g, tl, pass);
    const uint32_t fmt0 = rd32(g + 0x0174F80Cu), fmt1 = rd32(g + 0x0174F810u);
    if (!ph || !th || !arc_in_guest(fmt0) || !arc_in_guest(fmt1)) { st.gate[8]++; return 0; }
    {   /* the walker's frame (0x42CAD0 prologue: E = esp - 4, B = E - 4, S = (B & ~7) - E0h) and its strip-call ESP (args at S - 8, the call pushes the return) */
        const uint32_t B = esp - 8u, S = (B & ~7u) - 0xE0u;
        W.esp_call = S - 8u - 4u;
    }
    const uint32_t flags = rd32(g + 0x025F02D8u), b6dc = rd32(g + 0x019346DCu);
    const uint32_t w360 = rd32(g + 0x0174B360u), w2e0 = rd32(g + 0x026702E0u);
    const uint32_t f004 = rd32(g + 0x008AF004u), ffd4 = rd32(g + 0x0165DFD4u);
    const uint32_t in_skel = (&sa2v_ar_in_skel && sa2v_ar_in_skel > 0) ? 1u : 0u;
    const uint32_t cur_epoch = (&sa2v_d3d9_fe_epoch) ? sa2v_d3d9_fe_epoch() : 0u;
    const int can_chain = (sa2v_anim_replay_b == 1 && !sa2v_anim_replay_c && s_arb_last_prog != NULL &&
                           in_skel && cur_epoch == s_arb_last_epoch && !sa2v_d3d9_pm_pending() &&
                           w == s_arb_last_w && rs == s_arb_last_rs && pass == s_arb_last_pass &&
                           w360 == s_arb_last_w360 && w2e0 == s_arb_last_w2e0 && f004 == s_arb_last_f004 && ffd4 == s_arb_last_ffd4 &&
                           arb_eq_u32(g + 0x01A55838u, s_arb_last_wc, 3u) && arb_eq_u32(g + 0x025EFFD0u, s_arb_last_acc, 4u));
    if (__builtin_expect(can_chain, 0)) {
        for (unsigned ci = 0; ci < 4u; ci++) {
            if (s_arb_last_prog->ch[ci].gen != s_arb_chain_gen) continue;
            if (s_arb_last_prog->ch[ci].model == model && s_arb_last_prog->ch[ci].tl == tl &&
                s_arb_last_prog->ch[ci].flags == flags && s_arb_last_prog->ch[ci].b6dc == b6dc &&
                s_arb_last_prog->ch[ci].esp0 == W.esp_call && s_arb_last_prog->ch[ci].nst == (uint32_t)nst) {
                b_prog *cp = s_arb_last_prog->ch[ci].next;
                if (cp && cp->cls == 0u && cp->valid && !cp->dyn && cp->prob >= (uint32_t)sa2v_arb_prob &&
                    cp->nd == (unsigned)nst && cp->k.ph == ph && cp->k.th == th &&
                    cp->k.fmt0 == fmt0 && cp->k.fmt1 == fmt1 && eq_ok(cp, g, 0)) {
#if defined(__arm__)
                    const uint64_t t0 = 0ull;
#else
                    const uint64_t t0 = now_ns();
#endif
                    s_sv.r[0] = rd32(s + N_EAX); s_sv.r[1] = rd32(s + N_ECX); s_sv.r[2] = rd32(s + N_EDX); s_sv.r[3] = rd32(s + N_EBX); s_sv.r[4] = rd32(s + N_EBP); s_sv.r[5] = rd32(s + N_ESI); s_sv.r[6] = rd32(s + N_EDI); s_sv.esp = rd32(s + N_ESP);
                    replay(cp, s, g, 0);
                    wr32(s + N_EAX, s_sv.r[0]); wr32(s + N_ECX, s_sv.r[1]); wr32(s + N_EDX, s_sv.r[2]); wr32(s + N_EBX, s_sv.r[3]); wr32(s + N_EBP, s_sv.r[4]); wr32(s + N_ESI, s_sv.r[5]); wr32(s + N_EDI, s_sv.r[6]); wr32(s + N_ESP, s_sv.esp);
                    sa2v_cur_fn = 0x42D500u;
                    *ecx = rd32(cp->reg); *edx = rd32(cp->reg + 4); memcpy(s + B_SW, cp->reg + 8, 2); memcpy(s + B_SWF, cp->reg + 10, 20);
                    st.served++; st.sdraws += cp->n; cp->served++; cp->stamp = ++s_stamp;
                    s_arb_last_prog = cp;
                    s_arb_last_epoch = (&sa2v_d3d9_fe_epoch) ? sa2v_d3d9_fe_epoch() : 0u;
                    if (t0) { st.t_serve += now_ns() - t0; st.n_serve++; }
                    return 1;
                }
                break;
            }
        }
    }
    arc_key k;
    k.model = model; k.texl = tl; k.flags = flags; memcpy(k.acc, g + 0x025EFFD0u, 16);
    k.b6dc = b6dc; k.w360 = w360; k.w2e0 = w2e0; k.f004 = f004; k.ffd4 = ffd4;
    memcpy(k.wc, g + 0x01A55838u, 12); k.rs = rs; k.dev = w;
    k.ph = ph; k.th = th; k.fmt0 = fmt0; k.fmt1 = fmt1; k.nst = (uint32_t)nst;
    const uint32_t si = (model * 2654435761u) >> 25;
    if (!s_set[si]) { s_set[si] = (b_prog *)calloc(B_WAYS, sizeof(b_prog)); if (!s_set[si]) { st.pool++; return 0; } }
    b_prog *lru, *p = find_way(s_set[si], si, &k, g, &lru);
    if (p && p->dyn) { st.gate[9]++; return 0; }
    const int md = p && p->valid && p->arg ? (p->cls ? sa2v_anim_replay_c : sa2v_anim_replay_b) : 1;   /* the key of the program's class (class C: a walk with another drawer) */
    if (!md) { if (p->cls) st.c_off++; else st.gate[10]++; return 0; }   /* (that class is off: stock, not recorded) */
    W.fresh = 0;
    if (!p) { st.miss_new++; p = lru; if (p->valid) st.evict++; p->valid = 0; W.fresh = 1; if (memcmp(&p->k, &k, sizeof k) || p->esp0 != W.esp_call) p->conflicts = 0; p->k = k; p->esp0 = W.esp_call; }
    p->stamp = ++s_stamp;
    int tok = 2;
    if (!W.fresh) {
        int eq = eq_ok(p, g, 1);
        const int rl_o1 = (p->cls == 0u) &&
            (in_skel ||
             (&sa2v_d3d9_ar_chain_clean && sa2v_d3d9_ar_chain_clean()) ||
             (s_arb_last_prog != NULL && cur_epoch == s_arb_last_epoch && !sa2v_d3d9_pm_pending()));
        if (eq && p->prob >= (uint32_t)sa2v_arb_prob && p->nd == (unsigned)nst && !rl_o1) {
            if (!p->has_rl || !rl_eq(p, g)) { eq = 0; st.miss_rl++; }
        }
        if (!eq) st.miss_eq++;
        if (eq && p->prob >= (uint32_t)sa2v_arb_prob && p->nd == (unsigned)nst) {
            if (md == 1 || md == 3) {
#if defined(__arm__)
                const uint64_t t0 = 0ull;
#else
                const uint64_t t0 = now_ns();
#endif
                s_sv.r[0] = rd32(s + N_EAX); s_sv.r[1] = rd32(s + N_ECX); s_sv.r[2] = rd32(s + N_EDX); s_sv.r[3] = rd32(s + N_EBX); s_sv.r[4] = rd32(s + N_EBP); s_sv.r[5] = rd32(s + N_ESI); s_sv.r[6] = rd32(s + N_EDI); s_sv.esp = rd32(s + N_ESP);
                replay(p, s, g, md == 3);
                wr32(s + N_EAX, s_sv.r[0]); wr32(s + N_ECX, s_sv.r[1]); wr32(s + N_EDX, s_sv.r[2]); wr32(s + N_EBX, s_sv.r[3]); wr32(s + N_EBP, s_sv.r[4]); wr32(s + N_ESI, s_sv.r[5]); wr32(s + N_EDI, s_sv.r[6]); wr32(s + N_ESP, s_sv.esp);
                sa2v_cur_fn = 0x42D500u;
                *ecx = rd32(p->reg); *edx = rd32(p->reg + 4); memcpy(s + B_SW, p->reg + 8, 2); memcpy(s + B_SWF, p->reg + 10, 20);
                st.served++; st.sdraws += p->n; p->served++;
                if (p->cls) { st.c_served++; st.c_sdraws += p->n; if (md == 3) st.c_mut++; }
                else if (md == 1) {
                    if (can_chain) {
                        for (int ci = 3; ci > 0; ci--) s_arb_last_prog->ch[ci] = s_arb_last_prog->ch[ci - 1];
                        s_arb_last_prog->ch[0].model = model; s_arb_last_prog->ch[0].tl = tl;
                        s_arb_last_prog->ch[0].flags = flags; s_arb_last_prog->ch[0].b6dc = b6dc;
                        s_arb_last_prog->ch[0].esp0 = W.esp_call; s_arb_last_prog->ch[0].nst = (uint32_t)nst;
                        s_arb_last_prog->ch[0].gen = s_arb_chain_gen; s_arb_last_prog->ch[0].next = p;
                    }
                    s_arb_last_prog = p;
                    s_arb_last_pass = pass;
                    s_arb_last_epoch = (&sa2v_d3d9_fe_epoch) ? sa2v_d3d9_fe_epoch() : 0u;
                    s_arb_last_w = w; s_arb_last_rs = rs;
                    memcpy(s_arb_last_wc, k.wc, 12); memcpy(s_arb_last_acc, k.acc, 16);
                    s_arb_last_w360 = w360; s_arb_last_w2e0 = w2e0; s_arb_last_f004 = f004; s_arb_last_ffd4 = ffd4;
                }
                if (t0) { st.t_serve += now_ns() - t0; st.n_serve++; if (p->cls) { st.c_t_serve += now_ns() - t0; st.c_n_serve++; }
#if !defined(__arm__) && !defined(__vita__)
                    pm_srv(p->k.model, now_ns() - t0);
#endif
                }
                return 1;
            }
            if (md == 2) tok = 3;
#if !defined(__arm__) && !defined(__vita__)
            if (md == 4) { W.p = p; W.t0 = now_ns(); return 4; }   /* host timing: the stock walk of a call that would be served, no capture */
#endif
        }
        if (p->nd != (unsigned)nst) { W.fresh = 1; p->valid = 0; }
    }
    /* stock walk, recorded (tok 2) or verified (tok 3) */
    if (!W.xg) W.xg = (u8 *)malloc(arc_vr_total());
    if (!W.xg) { st.pool++; return 0; }
    W.tok = tok; W.p = p; W.n = 0; W.ns = 0; W.ng = 0; W.bad = 0; W.in_strip = 0; W.cls = 0; W.cur_id = 0; W.nd = 0; W.need_rt = 1; sa2v_arb_route = 0;
    memset(W.ghook, 0, sizeof W.ghook); memset(W.gleaf, 0, sizeof W.gleaf); W.nfx = 0;
    for (unsigned q = 0; q < ARC_GW; q++) W.gpre[q] = rd32(g + s_ga[q]);
    memcpy(W.uv_mtx, g + 0x01AF1A10u, 64);
    memcpy(W.rs420, g + rs + 0x420u, 8);
    snap(g);
    W.pre = W.xs;
    if (!W.xg0) W.xg0 = (u8 *)malloc(arc_vr_total());
    if (!W.xg0) { st.pool++; return 0; }
    memcpy(W.xg0, W.xg, arc_vr_total());
    sa2v_arb_strip_fn = strip_cap;
    if (&sa2v_arb_draw_fn) sa2v_arb_draw_fn = drawer_cap;
    W.t0 = now_ns();
    return tok;
}
__attribute__((hot))
void sa2v_arb_end(void *state, uint8_t *g, int tok, uint32_t ecx, uint32_t edx) {
#if !defined(__arm__) && !defined(__vita__)
    if (tok == 4) { pm_srv(W.p->k.model, now_ns() - W.t0); (void)state; (void)g; (void)ecx; (void)edx; return; }   /* (us/serve = the clean stock walk in mode 4) */
#endif
    sa2v_arb_strip_fn = NULL;
    if (&sa2v_arb_draw_fn) sa2v_arb_draw_fn = NULL;
    st.t_stock += now_ns() - W.t0; st.n_stock++;
    b_prog *p = W.p;
    const int cc = W.cls != 0;   /* class C walk (another drawer) */
    if (cc) { st.c_walks++; st.c_t_stock += now_ns() - W.t0; st.c_n_stock++; }
    const unsigned n = W.n;
    if (!W.bad && W.in_strip) W.bad |= 1u << 0;
    if (!W.bad) { seg_end(g, n); W.sn[n + 1u] = W.ns; W.gn[n + 1u] = W.ng; st.segw += W.ns; st.segg += W.ng; }
    if (!W.bad && W.nd != p->k.nst) W.bad |= 1u << 1;
    PM_NOTE(W.bad | W.cls << 8, !W.bad, tok == 3 && !W.bad);   /* (bits 8..13: the drawers) */
    u8 rg[30]; wr32(rg, ecx); wr32(rg + 4, edx); memcpy(rg + 8, (const u8 *)state + B_SW, 2); memcpy(rg + 10, (const u8 *)state + B_SWF, 20);
    if (tok == 3) {
        if (W.bad) { st.vbad++; st.vbad_why[0]++; if (cc || p->cls) st.c_vbad++; p->prob = 0; if (s_nvmsg < 3) snprintf(s_vmsg[s_nvmsg++], sizeof s_vmsg[0], "model %08x strips %u walk refused in verify, bits %02x (0 nested 1 strips 2 fe 3 dirty 4 guest 5 big 6 draw)", p->k.model, n, W.bad); return; }
        const int c = prog_cmp(p, g, rg, s_mut > 0, &W.pre, NULL);
        if (c) {
            st.vbad++; st.vbad_why[c]++; p->prob = 0; p->valid = 0; if (cc || p->cls) st.c_vbad++;
#if !defined(__arm__) && !defined(__vita__)
            if (c == 2 || c == 3) {   /* (diagnostic: the start values that differ from the recorded walk's) */
                static unsigned nd_; if (nd_++ < 6) {
                    fprintf(stderr, "ARBDIFF model %08x cat %d: D1G", p->k.model, c);
                    for (unsigned w = 0; w < B_GX; w++) if (W.gpre[w] != p->gpre[w]) fprintf(stderr, " %u:%08x>%08x/c%x", w, p->gpre[w], W.gpre[w], p->gcls[w]);
                    fprintf(stderr, " | slots");
                    const uint32_t *a_ = (const uint32_t *)(const void *)p->pre, *b_ = (const uint32_t *)(const void *)&W.pre, *m_ = (const uint32_t *)(const void *)p->cm;
                    for (unsigned w = 0; w < B_SWN; w++) if (a_[w] != b_[w]) fprintf(stderr, " %u:%08x>%08x/%s", w, a_[w], b_[w], p->pt[w] ? "pt" : m_[w] ? "x" : "c");
                    fprintf(stderr, " | prog seg0:"); for (uint32_t q = p->sn[0]; q < p->sn[1]; q++) fprintf(stderr, " %u=%08x", p->si[q], p->sv[q]);
                    fprintf(stderr, " | walk seg0:"); for (uint32_t q = W.sn[0]; q < W.sn[1]; q++) fprintf(stderr, " %u=%08x", W.si[q], W.sv[q]);
                    fprintf(stderr, " | learned %u served %u prob %u\n", p->learned, p->served, p->prob);
                }
            }
#endif
            if (s_nvmsg < 3) snprintf(s_vmsg[s_nvmsg++], sizeof s_vmsg[0], "model %08x strips %u category %d (1 args 2 slots 3 guest 4 registers) at segment %u word %u (args: recorded %08x now %08x, fields %03x, esp %08x / %08x)", p->k.model, n, c, s_badw >> 16, s_badw & 0xFFFFu, s_bv[0], s_bv[1], s_bm, s_bv[2], s_bv[3]);
        } else { st.vok++; if (cc) st.c_vok++; garb_take(p); }
        return;
    }
    if (W.bad) {
        for (unsigned b = 0; b < 8; b++) if (W.bad >> b & 1u) { st.rec_fail[b]++; if (cc) st.c_rec_fail[b]++; }
        if (++p->conflicts >= 4u) { p->dyn = 1; p->valid = 1; st.dyn++; if (cc) st.c_dyn++; } else if (W.fresh) p->valid = 0;
        return;
    }
    if (W.fresh || !p->valid) {
        const arc_key k = p->k;
        if (!prog_store(p, &k, rg, g)) { st.pool++; p->valid = 0; return; }
        st.rec++; if (cc) st.c_rec++;
        return;
    }
    const int c = prog_cmp(p, g, rg, 0, p->pre, p->gpre);
    if (!c) {   /* the same walk: the union lists become the program; an EQUAL word with a new start value is pass-through (the walk did not depend on it), except the light block */
        int learnt = 0;
        seq_merge(p->si, p->sv, p->sn, (const uint32_t *)(const void *)p->pre, W.si, W.sv, W.sn, (const uint32_t *)(const void *)&W.pre, B_SWN, p->n + 1u, (const uint32_t *)(const void *)&s_garb, 0);
        if (!lists_same(p->si, p->sv, p->sn, p->n + 1u)) { if (take_union(&p->si, &p->sv, p->sn, p->n + 1u) < 0) { st.pool++; p->valid = 0; return; } learnt = 1; }
        seq_merge(p->gi, p->gv, p->gn, p->gpre, s_wgi, W.gv, W.gn, s_wgpre, B_GX, p->n + 1u, NULL, 0);
        if (!lists_same(p->gi, p->gv, p->gn, p->n + 1u)) { if (take_union(&p->gi, &p->gv, p->gn, p->n + 1u) < 0) { st.pool++; p->valid = 0; return; } learnt = 1; }
        cm_build(p);
        {   /* slot words compared before serving whose start value differs in this walk: pass-through */
            uint32_t *cm = (uint32_t *)(void *)p->cm; const uint32_t *a = (const uint32_t *)(const void *)p->pre, *b = (const uint32_t *)(const void *)&W.pre;
            for (unsigned w = 0; w < B_SWN; w++) if (!cm[w] && a[w] != b[w]) { cm[w] = 0xFFFFFFFFu; p->pt[w] = 1; learnt = 1; }
        }
        for (unsigned w = 0; w < ARC_GW; w++) {
            if (W.ghook[w] && !(p->gcls[w] & GC_HOOK)) { p->gcls[w] |= GC_HOOK; learnt = 1; }
            if (!(p->gcls[w] & (GC_LEAF | GC_PM)) && W.gpre[w] != p->gpre[w]) { if (arc_gstrict(w)) continue; p->gcls[w] |= GC_PM; learnt = 1; }
        }
        if (!p->uv_mtx_pt && memcmp(W.uv_mtx, p->uv_mtx, 64) != 0) { p->uv_mtx_pt = 1; learnt = 1; }
        if (!p->rs420_pt && (W.rs420[0] != p->rs420[0] || W.rs420[1] != p->rs420[1])) { p->rs420_pt = 1; learnt = 1; }
        cm_build(p);
        if (p->has_rl) { if (rl_learn(p, g, W.xg0)) learnt = 1; }
        else if (!(&sa2v_ar_in_skel && sa2v_ar_in_skel > 0)) { if (rl_store(p, g, W.xg0)) { p->has_rl = 1; learnt = 1; } }
        garb_take(p);
        if (learnt) { st.learn++; p->prob = 0; p->learned++; if (cc) st.c_learn++; } else { st.confirm++; p->prob++; if (cc) st.c_confirm++; }
        return;
    }
    st.conflict++; if (cc) st.c_conflict++;
    if (++p->conflicts >= 4u) { p->dyn = 1; st.dyn++; if (cc) st.c_dyn++; return; }
    const arc_key k = p->k;
    if (!prog_store(p, &k, rg, g)) { st.pool++; p->valid = 0; return; }
    st.rec++; if (cc) st.c_rec++;
}
static double rl_avg(int served) { double t = 0; unsigned n = 0; for (unsigned i = 0; i < B_SETS; i++) if (s_set[i]) for (unsigned w = 0; w < B_WAYS; w++) { const b_prog *p = &s_set[i][w]; if (p->valid && p->arg && (served != 1 || p->served)) { t += served == 2 ? p->nrr : p->nr; n++; } } return n ? t / n : 0.0; }
void sa2v_arb_dump(void (*sink)(const char *)) {
    if (!sa2v_anim_replay_b && !sa2v_anim_replay_c && !st.calls) return;
    char b[1000];
    const double us_stock = st.n_stock ? (double)st.t_stock / 1000.0 / (double)st.n_stock : 0.0, us_serve = st.n_serve ? (double)st.t_serve / 1000.0 / (double)st.n_serve : 0.0;
    snprintf(b, sizeof b, "ANIMRPB mode %d prob %d: calls %u gates [ncx/nce %u merge %u dlcache %u cap %u skinhook %u dev %u nostrip %u big %u key %u dyn %u] | programs %u rec %u learn %u confirm %u conflict %u dyn %u"
             " | miss new %u eq %u evict %u pool %u rec_fail [nested %u strips %u fe %u dirty %u guest %u big %u draw %u] | served %u strips %u | verify ok %u bad %u [walk %u args %u slots %u guest %u reg %u] mut %u"
             " | seg words/walk %.1f guest %.1f | us/call stock-walk %.2f replay %.2f | foreign %08x %08x | region words/program %.0f (served programs %.0f) runs %.0f, compare us/lookup %.2f, region misses %u",
             sa2v_anim_replay_b, sa2v_arb_prob, st.calls, st.gate[0], st.gate[1], st.gate[2], st.gate[3], st.gate[4], st.gate[5], st.gate[6], st.gate[7], st.gate[8], st.gate[9],
             s_nprog, st.rec, st.learn, st.confirm, st.conflict, st.dyn, st.miss_new, st.miss_eq, st.evict, st.pool, st.rec_fail[0], st.rec_fail[1], st.rec_fail[2], st.rec_fail[3], st.rec_fail[4], st.rec_fail[5], st.rec_fail[6],
             st.served, st.sdraws, st.vok, st.vbad, st.vbad_why[0], st.vbad_why[1], st.vbad_why[2], st.vbad_why[3], st.vbad_why[4], st.mut,
             st.n_stock ? (double)st.segw / (double)st.n_stock : 0.0, st.n_stock ? (double)st.segg / (double)st.n_stock : 0.0, us_stock, us_serve, st.foreign_a[0], st.foreign_a[1], rl_avg(0), rl_avg(1), rl_avg(2), st.n_rl ? (double)st.t_rl / 1000.0 / (double)st.n_rl : 0.0, st.miss_rl);
    if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    {   /* class C (walks with another strip drawer: the mech enemies 0x5011B0) */
        unsigned np = 0, ns = 0; for (unsigned i = 0; i < B_SETS; i++) if (s_set[i]) for (unsigned w = 0; w < B_WAYS; w++) { const b_prog *q = &s_set[i][w]; if (q->valid && q->arg && q->cls && !q->dyn) { np++; ns += q->served != 0; } }
        snprintf(b, sizeof b, "ANIMRPC mode %d: walks %u drawer calls [42E1E0 %u 42F2B0 %u 42F3C0 %u 42F0B0 %u 42E750 %u 42E910 %u, matrix groups %u %u] | programs %u (served %u) rec %u learn %u confirm %u conflict %u dyn %u off %u"
                 " | rec_fail [nested %u strips %u fe %u dirty %u guest %u big %u draw %u] | served %u strips %u | verify ok %u bad %u mut %u | us/call stock-walk %.2f replay %.2f",
                 sa2v_anim_replay_c, st.c_walks, st.c_dcalls[0], st.c_dcalls[1], st.c_dcalls[2], st.c_dcalls[3], st.c_dcalls[4], st.c_dcalls[5], st.c_dcalls[6], st.c_dcalls[7], np, ns, st.c_rec, st.c_learn, st.c_confirm, st.c_conflict, st.c_dyn, st.c_off,
                 st.c_rec_fail[0], st.c_rec_fail[1], st.c_rec_fail[2], st.c_rec_fail[3], st.c_rec_fail[4], st.c_rec_fail[5], st.c_rec_fail[6], st.c_served, st.c_sdraws, st.c_vok, st.c_vbad, st.c_mut,
                 st.c_n_stock ? (double)st.c_t_stock / 1000.0 / (double)st.c_n_stock : 0.0, st.c_n_serve ? (double)st.c_t_serve / 1000.0 / (double)st.c_n_serve : 0.0);
        if (sink) sink(b); else fprintf(stderr, "%s\n", b);
    }
    for (unsigned i = 0; i < s_nvmsg; i++) { snprintf(b, sizeof b, "ANIMRPBV %s", s_vmsg[i]); if (sink) sink(b); else fprintf(stderr, "%s\n", b); }
#if !defined(__arm__) && !defined(__vita__)
    if (!sink) for (unsigned i = 0; i < s_npm; i++) fprintf(stderr, "ARBPM model %08x walks %u ok %u bad %u bits %04x strips %u vok %u us/walk %.2f served %u us/serve %.2f\n", s_pm[i].model, s_pm[i].walks, s_pm[i].ok, s_pm[i].badn, s_pm[i].bad, s_pm[i].strips, s_pm[i].vok,
                                             s_pm[i].walks ? (double)s_pm[i].t / 1000.0 / s_pm[i].walks : 0.0, s_pm[i].nsrv, s_pm[i].nsrv ? (double)s_pm[i].tsrv / 1000.0 / s_pm[i].nsrv : 0.0);
#endif
}
