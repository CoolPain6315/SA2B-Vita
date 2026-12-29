/* sa2v_elrun_part.c (included by sa2v_elight.c, not compiled on its own; branch ce60-skelwalk, 2026-12-05): elight_run, the enemy-light batch 0x510A00 with its per-item
 * state block elided where it is a proven no-op.
 *
 * What 0x510A00 does per queued item (docs/SKELWALK_20261205.md s.elight_run): matrix push / translate / scale / billboard rotations, the matrix
 * upload 0x424350, then the STATE BLOCK 0x510D0A..0x510D62 (texture 0x41B1F0(1), 0x4293B0, [0x174F7E8] = [0x174F7FC], 0x429330 (0x4241E0 x2),
 * 0x429420 (+ tail 0x4291B0), VS c155 = 1.0 by COM, 0x41FC30(4, 0x3C, 0) -> 0x424480), then the quad 0x781370 -> draw 0x41C070, matrix pop.
 * The state block takes no item input (constant arguments, no item register is read; its stack slot [esp+0x10] gets 1.0 every time): its effect
 * is a function of render globals and the front end's state only. Between two items only the matrix natives, 0x424350 (VS c0-3 / c12-15,
 * PS c100-103, 0x1AF1160) and the quad (vertex block 0x1933EF0.., the stack, one DrawPrimitiveUP) run. So the block of item 2.. sets what is set
 * already: same front-end values, same guest words, same registers. elight_run runs the block for the first item of a call (and whenever the
 * guard below fails) and jumps from 0x510D0A to 0x510D62 for the others. Draws, their order and their vertex bytes are untouched.
 *
 * Key run.cfg elight_run= (host env SA2V_ELIGHT_RUN), default 0 = off (elight_nat decides). Non-zero always runs the native body (as elight_nat=1).
 *   1  elide (guarded).
 *   2  verify: where 1 would elide, the block runs anyway with its own stores journaled, and must leave the front end's state values (render /
 *      sampler states, textures, streams, declaration / shaders / FVF, VS / PS float, int and bool constants: dirty marks excluded), its own
 *      guest stores (outside its stack frame) and the callee-saved registers + ESP unchanged; ELRUN line counts bad.
 *   3  mutant of 1: the first item's block is elided too on every 4th call: the draw hash must change.
 *   4  mutant of 2: [0x174F7E8] (a word the block sets) disturbed before the checked block: verify must count bad.
 * Host census SA2V_ELRUN_CENSUS=1 (with 2): + every 32nd call the whole guest window before / after items 2 and 3's blocks (ELRUNMEM lines name
 * the changed bytes), + the union of what the FIRST block changes in the front end (ELRUNFE line).
 * Guard (every elided item): the render-global words the block reads directly and the front end's texture 0 / declaration / shaders / FVF equal
 * their values after the last block that ran; else the block runs (counted). */
#include "sa2v_d3d9.h"
int sa2v_elight_run;
static int er_census;
extern struct sa2v_d3d9 *sa2v_d3d9_nce_dev;
static struct { uint32_t calls, items, elided, checked, gfail, bad, bfe, bjr, breg, bmem, mut; uint32_t fkind, faddr, fa, fb; } er;
static unsigned er_k, er_chk;   /* item index of the current call; 1 = the running block is checked */
#define ER_NG 15
static uint32_t er_gw[ER_NG];
static int er_have; static uint32_t er_gf[ER_NG];
static sa2v_gfx_state er_st0, er_st1;
static uint32_t er_r0[6];
static void er_gsnap(const u8 *g, uint32_t *w) {
    const uint32_t fe = rd32(g + 0x2670544u), mb = rd32(g + 0x1A557BCu);
    w[0] = fe; w[1] = (fe >= 0x400000u && fe < 0x0A000000u - 0x40u) ? rd32(g + fe + 8u) : 0u; w[2] = (fe >= 0x400000u && fe < 0x0A000000u - 0x40u) ? rd32(g + fe + 0xCu) : 0u;
    w[3] = rd32(g + 0x174F7FCu); w[4] = rd32(g + 0x174F7E8u); w[5] = mb; w[6] = rd32(g + 0x1A557C0u); w[7] = rd32(g + 0x8AF004u);
    w[8] = (mb >= 0x400000u && mb < 0x0A000000u - 0x600u) ? rd32(g + mb + 0x5E8u) : 0u; w[9] = rd32(g + 0x25EFFCCu);
    const sa2v_gfx_state *st = sa2v_d3d9_nce_dev ? sa2v_d3d9_fe_job_state(sa2v_d3d9_nce_dev) : NULL;
    w[10] = st ? st->tex[0] : 0u; w[11] = st ? (st->decl * 31u + st->vs * 7u + st->ps * 3u + st->fvf) : 0u;
}
/* the COM call of the block uploads VS c155 from [esp+10h..1Fh]: lane 0 = 1.0f (stored by the block), lanes 1-3 = whatever the item's code left in
 * [esp+14h..1Fh] (the item's matrix is built at [esp+18h..]): they are part of the guard (VERIFIED: Metal Harbor... MS verify fe bad at c155 without them) */
static inline void er_gstk(const u8 *g, uint32_t esp, uint32_t *w) { w[12] = rd32(g + esp + 0x14u); w[13] = rd32(g + esp + 0x18u); w[14] = rd32(g + esp + 0x1Cu); }
static void er_norm(const sa2v_gfx_state *in, sa2v_gfx_state *o) {
    memcpy(o, in, sizeof *o);
    memset(o->rs_dirty, 0, sizeof o->rs_dirty); memset(o->ss_dirty, 0, sizeof o->ss_dirty); o->tex_dirty = 0; o->stream_dirty = 0;
    memset(o->vsf_dirty, 0, sizeof o->vsf_dirty); memset(o->psf_dirty, 0, sizeof o->psf_dirty);
    o->vsi_dirty = o->psi_dirty = o->vsb_dirty = o->psb_dirty = 0; o->dirty = 0;
    /* dl_obj (sa2v_dlobj.c) may hold the item's 0x424350 upload (VS c0-3, c12-15, PS c100-103) deferred: whether a call inside the block resolves it
     * is not the block's effect (the draw resolves it either way): those registers are left out (no flush here: a flush would change the run) */
    memset(o->vsf[0], 0, 4 * 16); memset(o->vsf[12], 0, 4 * 16); memset(o->psf[100], 0, 4 * 16);
}
static void er_note(unsigned kind, uint32_t a, uint32_t va, uint32_t vb) { if (!er.fkind) { er.fkind = kind; er.faddr = a; er.fa = va; er.fb = vb; } }
#ifndef __arm__
#define ER_GM_LO 0x00400000u
#define ER_GM_SIZE (0x0A000000u - ER_GM_LO)
static u8 *er_gm; static int er_gm_on; static uint32_t er_gm_esp, er_gm_lines;
/* census: the union of front-end fields the FIRST block of a call changes */
static uint32_t er_fe_rs[8], er_fe_vsf[8], er_fe_psf[8], er_fe_misc;   /* misc: 1 tex 2 ss 4 stream 8 decl 16 vs 32 ps 64 fvf 128 int/bool */
static void er_fe_union(const sa2v_gfx_state *a, const sa2v_gfx_state *b) {
    for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (a->rs[i] != b->rs[i]) er_fe_rs[i >> 5] |= 1u << (i & 31);
    for (unsigned i = 0; i < SA2V_GFX_VS_F; i++) if (memcmp(a->vsf[i], b->vsf[i], 16)) er_fe_vsf[i >> 5] |= 1u << (i & 31);
    for (unsigned i = 0; i < SA2V_GFX_PS_F; i++) if (memcmp(a->psf[i], b->psf[i], 16)) er_fe_psf[i >> 5] |= 1u << (i & 31);
    if (memcmp(a->tex, b->tex, sizeof a->tex)) er_fe_misc |= 1; if (memcmp(a->ss, b->ss, sizeof a->ss)) er_fe_misc |= 2;
    if (memcmp(a->stream, b->stream, sizeof a->stream)) er_fe_misc |= 4; if (a->decl != b->decl) er_fe_misc |= 8; if (a->vs != b->vs) er_fe_misc |= 16;
    if (a->ps != b->ps) er_fe_misc |= 32; if (a->fvf != b->fvf) er_fe_misc |= 64;
    if (memcmp(a->vsi, b->vsi, sizeof a->vsi) || memcmp(a->psi, b->psi, sizeof a->psi) || memcmp(a->vsb, b->vsb, sizeof a->vsb) || memcmp(a->psb, b->psb, sizeof a->psb)) er_fe_misc |= 128;
}
#endif
static unsigned er_mode(void) { return (unsigned)sa2v_elight_run; }
/* PRE (at 0x510D0A): 1 = elide (jump to 0x510D62) */
static __attribute__((noinline)) int er_pre(u8 *s, u8 *g, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi, uint32_t esp) {
    (void)s;
    const unsigned k = er_k++, m = er_mode();
    er.items++; er_chk = 0;
    const sa2v_gfx_state *st = sa2v_d3d9_nce_dev ? sa2v_d3d9_fe_job_state(sa2v_d3d9_nce_dev) : NULL;
    if (k == 0) {
        if (m == 3 && !(er.calls & 3u)) { er.mut++; return 1; }   /* mutant: the first block elided too */
#ifndef __arm__
        if (er_census && st) { er_norm(st, &er_st0); er_chk = 2; }
#endif
        return 0;
    }
    uint32_t w[ER_NG]; er_gsnap(g, w); er_gstk(g, esp, w);
    if (!er_have || memcmp(w, er_gw, sizeof w)) { er.gfail++; for (unsigned i = 0; i < ER_NG; i++) if (!er_have || w[i] != er_gw[i]) { er_gf[i]++; break; } return 0; }
    wr32(g + esp + 0x10u, 0x3F800000u);   /* the block's one store into 0x510A00's frame: [esp+10h] = 1.0f (the COM argument of VS c155) */
    if (m == 1 || m == 3) { er.elided++; return 1; }
#ifndef __arm__
    if (er_census == 2 && (k == 1 || k == 2) && !(er.calls & 31u)) {   /* control: the same snapshot around an ELIDED block (what other host threads change meanwhile) */
        if (!er_gm) er_gm = malloc(ER_GM_SIZE);
        if (er_gm) { memcpy(er_gm, g + ER_GM_LO, ER_GM_SIZE); er_gm_on = 1; er_gm_esp = esp; er_chk = 1; jr_g = g; jr_n = 0; er_norm(sa2v_d3d9_fe_job_state(sa2v_d3d9_nce_dev), &er_st0);
            er_r0[0] = ebx; er_r0[1] = ebp; er_r0[2] = esi; er_r0[3] = edi; er_r0[4] = esp; er.elided++; return 1; }
    }
#endif
    /* verify: run it, checked */
    if (!st) return 0;
    er_norm(st, &er_st0);
    er_r0[0] = ebx; er_r0[1] = ebp; er_r0[2] = esi; er_r0[3] = edi; er_r0[4] = esp;
    if (m == 4) { swr32(g + 0x174F7E8u, rd32(g + 0x174F7E8u) ^ 1u); er.mut++; }   /* mutant: a guest word the block sets ([0x174F7E8] = [0x174F7FC]), disturbed between items */
    jr_g = g; jr_n = 0; jr_over = 0; jr_on = 1; er_chk = 1; er.checked++;
#ifndef __arm__
    if (er_census && (k == 1 || k == 2) && !(er.calls & 31u)) {
        if (!er_gm) er_gm = malloc(ER_GM_SIZE);
        if (er_gm) { memcpy(er_gm, g + ER_GM_LO, ER_GM_SIZE); er_gm_on = 1; er_gm_esp = esp; }
    }
#endif
    return 0;
}
static __attribute__((noinline)) void er_post(u8 *s, u8 *g, uint32_t ebx, uint32_t ebp, uint32_t esi, uint32_t edi, uint32_t esp) {
    (void)s;
    const sa2v_gfx_state *st = sa2v_d3d9_nce_dev ? sa2v_d3d9_fe_job_state(sa2v_d3d9_nce_dev) : NULL;
    if (er_chk == 1) {
        jr_on = 0; int bad = 0;
        if (st) { er_norm(st, &er_st1); if (memcmp(&er_st0, &er_st1, sizeof er_st1)) {
            const uint8_t *a = (const uint8_t *)&er_st0, *b = (const uint8_t *)&er_st1; uint32_t o = 0; while (o < sizeof er_st1 && a[o] == b[o]) o++;
            er_note(1, o, a[o], b[o]); er.bfe++; bad = 1; } }
        const uint32_t lo = esp - 0x4000u, hi = esp;   /* the callees' frames below ESP: scratch */
        for (unsigned i = 0; i < jr_n; i++) { const uint32_t a = jr_buf[i].addr; if (a >= lo && a < hi) continue;
            uint64_t cur = 0; memcpy(&cur, g + a, jr_buf[i].len); if (cur != jr_buf[i].old) { er_note(2, a, (uint32_t)jr_buf[i].old, (uint32_t)cur); er.bjr++; bad = 1; break; } }
        const uint32_t r1[5] = { ebx, ebp, esi, edi, esp };
        for (unsigned i = 0; i < 5; i++) if (r1[i] != er_r0[i]) { er_note(3, i, er_r0[i], r1[i]); er.breg++; bad = 1; break; }
#ifndef __arm__
        if (er_gm_on) {
            er_gm_on = 0; int mb = 0;
            for (uint32_t o = 0; o < ER_GM_SIZE; o += 4096) {
                if (!memcmp(er_gm + o, g + ER_GM_LO + o, 4096)) continue;
                const uint32_t pg = ER_GM_LO + o;
                if (pg == 0x01752000u || pg == 0x01769000u || pg == 0x01AFE000u) continue;   /* time / frame counters other host threads advance (sa2v_colljob.c, VERIFIED there) */
                for (uint32_t q = 0; q < 4096; q += 4) { const uint32_t a = pg + q;
                    if (!memcmp(er_gm + o + q, g + a, 4) || (a >= er_gm_esp - 0x4000u && a < er_gm_esp)) continue;
                    mb = 1; if (er_gm_lines < 80) { er_gm_lines++; fprintf(stderr, "ELRUNMEM call %u item %u addr %08x before %08x after %08x esp %08x\n", er.calls, er_k - 1, a, rd32(er_gm + o + q), rd32(g + a), er_gm_esp); } }
            }
            if (mb) { er.bmem++; er_note(4, 0, 0, 0); }   /* information: counted apart (runtime counters may change); not in bad */
        }
#endif
        if (bad) er.bad++;
    }
#ifndef __arm__
    else if (er_chk == 2 && st) { er_norm(st, &er_st1); er_fe_union(&er_st0, &er_st1); }
#endif
    er_chk = 0;
    er_gsnap(g, er_gw); er_gstk(g, esp, er_gw); er_have = 1;
}
#ifndef __arm__
/* census: which call of the block writes the watched words (SA2V_ELRUN_WATCH=a,b,c hex) */
static uint32_t er_wa[8], er_wv[8]; static int er_wn = -1; static unsigned er_wlines;
static void er_watch(const u8 *g, uint32_t va, int init) {
    if (er_wn < 0) { er_wn = 0; const char *e = getenv("SA2V_ELRUN_WATCH"); while (e && *e && er_wn < 8) { char *q; er_wa[er_wn++] = (uint32_t)strtoul(e, &q, 16); e = *q ? q + 1 : q; } }
    for (int i = 0; i < er_wn; i++) { const uint32_t v = rd32(g + er_wa[i]);
        if (!init && v != er_wv[i] && er_wlines < 60) { er_wlines++; fprintf(stderr, "ELRUNW call %u item %u after call %08x: %08x %08x -> %08x\n", er.calls, er_k - 1, va, er_wa[i], er_wv[i], v); }
        er_wv[i] = v; }
}
#undef CALL
#undef CALLI
#define CALL(fn, va, ret, d0, d1) do { if (er_chk == 1 && er_census) er_watch(g, 0, 1); CALLX(fn(s, (va), g), va, ret, d0, d1); if (er_chk == 1 && er_census) er_watch(g, (va), 0); } while (0)
#define CALLI(tv, ret, d0, d1) do { const uint32_t tgt_ = (tv); if (er_chk == 1 && er_census) er_watch(g, 0, 1); CALLX(__remill_function_call(s, tgt_, g), tgt_, ret, d0, d1); if (er_chk == 1 && er_census) er_watch(g, tgt_ | 0x80000000u, 0); } while (0)
#endif
extern int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) __attribute__((weak));
extern void (*sa2v_d3d9_lbk_tap)(const void *) __attribute__((weak));
static uint32_t er_batch_calls, er_batch_items;
static inline float el_sin(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000: a = ldf(g + 0x008ACF88u + 4u * idx); b = fr ? ldf(g + 0x008ACF8Cu + 4u * idx) : 0.0f; break;
    case 0x400: a = ldf(g + 0x008AEF88u - 4u * idx); b = fr ? ldf(g + 0x008AEF84u - 4u * idx) : 0.0f; break;
    case 0x800: a = -ldf(g + 0x008AAF88u + 4u * idx); b = fr ? -ldf(g + 0x008AAF8Cu + 4u * idx) : 0.0f; break;
    default: a = -ldf(g + 0x008B0F88u - 4u * idx); b = fr ? -ldf(g + 0x008B0F84u - 4u * idx) : 0.0f; break;
    }
    return fr ? ((b - a) * ((float)fr * 0.0625f) + a) : a;
}
static inline float el_cos(const u8 *g, uint32_t ang) {
    const uint32_t idx = ((uint32_t)((int32_t)ang >> 4)) & 0xFFFu, q = idx & 0xC00u, fr = ang & 0xFu;
    float a, b;
    switch (q) {
    case 0x000: a = ldf(g + 0x008ADF88u - 4u * idx); b = fr ? ldf(g + 0x008ADF84u - 4u * idx) : 0.0f; break;
    case 0x400: a = -ldf(g + 0x008ABF88u + 4u * idx); b = fr ? -ldf(g + 0x008ABF8Cu + 4u * idx) : 0.0f; break;
    case 0x800: a = -ldf(g + 0x008AFF88u - 4u * idx); b = fr ? -ldf(g + 0x008AFF84u - 4u * idx) : 0.0f; break;
    default: a = ldf(g + 0x008A9F88u + 4u * idx); b = fr ? ldf(g + 0x008A9F8Cu + 4u * idx) : 0.0f; break;
    }
    return fr ? ((b - a) * ((float)fr * 0.0625f) + a) : a;
}
static inline void el_rotz(const u8 *g, float *m, uint32_t ang) {
    const float sn = el_sin(g, ang), cs = el_cos(g, ang), ns = -sn;
    const float m00 = m[0], m01 = m[1], m10 = m[4], m11 = m[5], m20 = m[8], m21 = m[9];
    m[0] = m01 * sn + m00 * cs; m[1] = m01 * cs + m00 * ns;
    m[4] = m10 * cs + m11 * sn; m[5] = m10 * ns + m11 * cs;
    m[8] = sn * m21 + m20 * cs; m[9] = ns * m20 + m21 * cs;
}
static inline void el_roty(const u8 *g, float *m, uint32_t ang) {
    const float sn = el_sin(g, ang), cs = el_cos(g, ang), ns = -sn;
    const float m00 = m[0], m02 = m[2], m10 = m[4], m12 = m[6], m20 = m[8], m22 = m[10];
    m[0] = m00 * cs + ns * m02; m[2] = m02 * cs + m00 * sn;
    m[4] = ns * m12 + m10 * cs; m[6] = m10 * sn + m12 * cs;
    m[8] = ns * m22 + m20 * cs; m[10] = sn * m20 + cs * m22;
}
static inline void el_rotx(const u8 *g, float *m, uint32_t ang) {
    const float sn = el_sin(g, ang), cs = el_cos(g, ang), ns = -sn;
    const float m01 = m[1], m02 = m[2], m11 = m[5], m12 = m[6], m21 = m[9], m22 = m[10];
    m[1] = m02 * sn + m01 * cs; m[2] = m02 * cs + m01 * ns;
    m[5] = m11 * cs + m12 * sn; m[6] = m11 * ns + m12 * cs;
    m[9] = sn * m22 + m21 * cs; m[10] = ns * m21 + m22 * cs;
}
typedef struct { float x, y, z; uint32_t col; float u, v; } el_vtx24;
static el_vtx24 er_vbuf[512 * 6];
static __attribute__((noinline)) int er_batch_prep_mtx(u8 *g, uint32_t *out_mcur) {
    if (er_k != 1u || sa2v_elight_run != 1 || !&sa2v_d3d9_up_trilist || !sa2v_d3d9_up_trilist) return 0;
    if (&sa2v_d3d9_lbk_tap && sa2v_d3d9_lbk_tap) return 0;
    const uint32_t cnt = rd32(g + 0x01A5AD90u);
    if (cnt < 2u || cnt > 512u) return 0;
    const uint32_t mtop = rd32(g + 0x01A557FCu), mlo = rd32(g + 0x0267053Cu);
    if (mtop < mlo + 0x30u) return 0;
    const uint32_t mcur = mtop - 0x30u;
    const uint32_t fmt = rd32(g + 0x0174F7FCu);
    if (fmt < 0x00400000u || fmt >= 0x0A000000u) return 0;
    const uint32_t decl = rd32(g + fmt + 0x1Cu);
    if (!decl) return 0;
    /* Transpose base 3x4 view matrix M_cur into 0x1AF1160 (4x4 column-major) for sub_424350 */
    const u8 *m = g + mcur;
    u8 *dst = g + 0x01AF1160u;
    stf(dst + 0x00u, ldf(m + 0x00u)); stf(dst + 0x10u, ldf(m + 0x04u)); stf(dst + 0x20u, ldf(m + 0x08u)); stf(dst + 0x30u, ldf(m + 0x0Cu));
    stf(dst + 0x04u, ldf(m + 0x10u)); stf(dst + 0x14u, ldf(m + 0x14u)); stf(dst + 0x24u, ldf(m + 0x18u)); stf(dst + 0x34u, ldf(m + 0x1Cu));
    stf(dst + 0x08u, ldf(m + 0x20u)); stf(dst + 0x18u, ldf(m + 0x24u)); stf(dst + 0x28u, ldf(m + 0x28u)); stf(dst + 0x38u, ldf(m + 0x2Cu));
    stf(dst + 0x0Cu, 0.0f);           stf(dst + 0x1Cu, 0.0f);           stf(dst + 0x2Cu, 0.0f);           stf(dst + 0x3Cu, 1.0f);
    *out_mcur = mcur;
    return 1;
}
static __attribute__((noinline)) int er_batch_draw(u8 *g, uint32_t mcur) {
    const uint32_t cnt = rd32(g + 0x01A5AD90u);
    const uint32_t fmt = rd32(g + 0x0174F7FCu);
    const uint32_t decl = rd32(g + fmt + 0x1Cu);
    const uint32_t cam = rd32(g + 0x01DD92B0u + 4u * rd32(g + 0x01DD92A0u));
    float B[12] = { 1.0f, 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f, 0.0f };
    if (cam >= 0x00400000u && cam < 0x0A000000u) {
        const uint32_t rz = rd32(g + cam + 0x14u), ry = rd32(g + cam + 0x10u), rx = rd32(g + cam + 0x0Cu);
        if (rz) el_rotz(g, B, rz);
        if (ry) el_roty(g, B, ry);
        if (rx) el_rotx(g, B, rx);
    }
    const float r0x = B[0], r0y = B[4], r0z = B[8];
    const float r1x = B[1], r1y = B[5], r1z = B[9];
    const float lo = ldf(g + 0x00B087CCu);
    const float s01 = ldf(g + 0x00907570u), s2 = ldf(g + 0x012B9F34u), s3 = ldf(g + 0x0127B274u), sdef = ldf(g + 0x0090610Cu);
    el_vtx24 *out = er_vbuf;
    for (uint32_t i = 0; i < cnt; i++) {
        const u8 *it = g + 0x019F3E98u + 16u * i;
        const uint32_t fl = rd32(it);
        const uint32_t ty = (fl & 0xFFu) - 1u;
        const float sc = (ty <= 1u) ? s01 : (ty == 2u) ? s2 : (ty == 3u) ? s3 : sdef;
        const uint32_t col = fl | 0x00FFFFFFu;
        const float px = ldf(it + 4u), py = ldf(it + 8u), pz = ldf(it + 12u);
        const float ux = r0x * sc, uy = r0y * sc, uz = r0z * sc;
        const float vx = r1x * sc, vy = r1y * sc, vz = r1z * sc;
        const el_vtx24 v0 = { px + lo * ux + vx,      py + lo * uy + vy,      pz + lo * uz + vz,      col, 0.0f, 0.0f };
        const el_vtx24 v1 = { px + lo * ux + lo * vx, py + lo * uy + lo * vy, pz + lo * uz + lo * vz, col, 0.0f, 1.0f };
        const el_vtx24 v2 = { px + ux + vx,           py + uy + vy,           pz + uz + vz,           col, 1.0f, 0.0f };
        const el_vtx24 v3 = { px + ux + lo * vx,      py + uy + lo * vy,      pz + uz + lo * vz,      col, 1.0f, 1.0f };
        out[0] = v0; out[1] = v1; out[2] = v2;
        out[3] = v2; out[4] = v1; out[5] = v3;
        out += 6;
    }
    if (!sa2v_d3d9_up_trilist((const uint8_t *)er_vbuf, cnt * 2u, 24u, decl)) return 0;
    const uint32_t w = rd32(g + 0x01A557C0u);
    if (w >= 0x00400000u && w < 0x0A000000u) { wr32(g + w + 0x60u, decl); wr32(g + w + 0x64u, 0u); }
    wr32(g + 0x01A557FCu, mcur);
    wr32(g + 0x01A5AD90u, 0u);
    er_batch_calls++; er_batch_items += cnt;
    return 1;
}
#define ELRUN_PRE() do { if (er_pre(s, g, ebx, ebp, esi, edi, esp)) goto L_510d62_0; } while (0)
#define ELRUN_POST() do { \
    er_post(s, g, ebx, ebp, esi, edi, esp); \
    uint32_t mcur_ = 0; \
    if (er_batch_prep_mtx(g, &mcur_)) { \
        esp -= 4u; wr32(g + esp, rd32(g + 0x01A557BCu)); \
        eax = 0x01AF1160u; \
        CALL(sub_424350, 0x424350u, 0x510d0au, 0, 0); \
        if (er_batch_draw(g, mcur_)) { eax = rd32(g + 0x02670544u); goto L_510d9e_0; } \
    } \
} while (0)
static __attribute__((noinline)) void body_elrun(u8 *s, u8 *g, const uint32_t SELF) {
    mut_g = g; mut_n = 0; mut_hi = rd32(s + N_ESP) + 8u; mut_lo = mut_hi - 0x4008u;
    X86C_PROLOGUE
#include "sa2v_elight_body.inc"
out:
    X86C_EPILOGUE
}
#undef ELRUN_PRE
#undef ELRUN_POST
static void elrun_call(u8 *s, u8 *g) {
    er.calls++; er_k = 0; er_have = 0;
    body_elrun(s, g, 0x510A00u);
}
static void elrun_dump(void (*emit)(const char *)) {
    if (!er.calls) return;
    char b[420];
    snprintf(b, sizeof b, "ELRUN key %d: calls %u items %u elided %u batch %u/%u guard-fail %u | verify checked %u bad %u (fe %u journal %u registers %u; census memory %u) mutant %u | first kind %u at %08x %08x -> %08x",
             sa2v_elight_run, er.calls, er.items, er.elided, er_batch_calls, er_batch_items, er.gfail, er.checked, er.bad, er.bfe, er.bjr, er.breg, er.bmem, er.mut, er.fkind, er.faddr, er.fa, er.fb);
    emit(b);
    {   /* also on the Vita (ef10 IG question): which guard word failed first, per item */
        snprintf(b, sizeof b, "ELRUNGF guard fails by word: fe %u fe+8 %u fe+C %u 174F7FC %u 174F7E8 %u 1A557BC %u 1A557C0 %u 8AF004 %u mb+5E8 %u 25EFFCC %u tex0 %u decl/vs/ps/fvf %u c155 lanes %u %u %u",
                 er_gf[0], er_gf[1], er_gf[2], er_gf[3], er_gf[4], er_gf[5], er_gf[6], er_gf[7], er_gf[8], er_gf[9], er_gf[10], er_gf[11], er_gf[12], er_gf[13], er_gf[14]);
        emit(b);
    }
#ifndef __arm__
    if (er_census) {
        char rs[200] = "", *p = rs; for (unsigned i = 0; i < 256 && p < rs + 180; i++) if (er_fe_rs[i >> 5] >> (i & 31) & 1u) p += snprintf(p, 8, "%u,", i);
        char vf[200] = "", *q = vf; for (unsigned i = 0; i < 256 && q < vf + 180; i++) if (er_fe_vsf[i >> 5] >> (i & 31) & 1u) q += snprintf(q, 8, "%u,", i);
        char pf[200] = "", *r = pf; for (unsigned i = 0; i < 256 && r < pf + 180; i++) if (er_fe_psf[i >> 5] >> (i & 31) & 1u) r += snprintf(r, 8, "%u,", i);
        snprintf(b, sizeof b, "ELRUNFE first block changes: rs %s vsf %s psf %s misc %x", rs, vf, pf, er_fe_misc);
        emit(b);
    }
#endif
}
