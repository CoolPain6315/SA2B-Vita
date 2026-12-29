/* sa2v_fe_poc.inc: go/no-go PoC for "pre-resolved static land draws" (fe-hotpath helper, 2026-10-28; HOST RESEARCH ONLY:
 * included by sa2v_chunkdraw.c under CDW_RESEARCH, never in a game build). env SA2V_FE_POC=1 wraps the front end's backend
 * (as SA2V_CHUNKDRAW_STAGES does) and, for every DrawPrimitive issued while 0x42BED0 runs for a caller listed in
 * SA2V_FE_POC_RET (hex return addresses; unset = every 0x42BED0 caller) and inside the land table display 0x492970 (unless
 * SA2V_FE_POC_ALLMODELS is set), keys the draw by its identity (stream 0 VB id +
 * offset, start vertex, primitive and count, occurrence in the frame) and hashes the RESOLVED inputs a backend uses: vs, ps,
 * decl, fvf, stream 0, textures 0-3 + their sampler states, all render states, PS c0-c31 and VS c0-c255 minus an excluded
 * set. A draw is "stable" when the same identity in the previous frame had the same hash. Frames SA2V_FE_POC_FROM..TO
 * (presents, default 300..900). Report at TO: stability with nothing excluded, without the matrix lanes, without the
 * per-frame lanes too, the per-register change rates (which lanes move), and the 0x42BED0 caller histogram. */
#define POC_MAXD 4096u
typedef struct { uint64_t key, h[3]; float vsf[256][4], psf[32][4]; } poc_draw;
static poc_draw *poc_cur, *poc_prev; static uint32_t poc_ncur, poc_nprev;
static int poc_on, poc_in, poc_lt_only = 1; static uint32_t poc_ret, poc_frame, poc_from = 300, poc_to = 900, poc_rets[16], poc_nrets;
static uint64_t poc_n, poc_matched, poc_stable[3], poc_vchg[256], poc_pchg[32], poc_other_chg, poc_draws_total;
static uint64_t poc_vuni[256], poc_frames_seen;   /* frames in which every land draw had the same value in VS register r */
static struct { uint32_t ret; uint64_t n; } poc_callers[32];
static uint8_t poc_xmat[256], poc_xframe[256];          /* excluded VS registers: matrix lanes / per-frame lanes */
static sa2v_gfx_backend poc_in_be;
static inline uint64_t poc_mix(uint64_t h, uint32_t v) { h ^= v; h *= 0x100000001B3ull; return h; }
static void poc_hash(const sa2v_gfx_state *st, poc_draw *e) {
    uint64_t b = 0xCBF29CE484222325ull;
    b = poc_mix(b, st->vs); b = poc_mix(b, st->ps); b = poc_mix(b, st->decl); b = poc_mix(b, st->fvf);
    b = poc_mix(b, st->stream[0].vb); b = poc_mix(b, st->stream[0].offset); b = poc_mix(b, st->stream[0].stride);
    for (int i = 0; i < 4; i++) { b = poc_mix(b, st->tex[i]); for (int k = 0; k < 16; k++) b = poc_mix(b, st->ss[i][k]); }
    for (int i = 0; i < 256; i++) b = poc_mix(b, st->rs[i]);
    const uint32_t *p = (const uint32_t *)(const void *)st->psf;
    for (int i = 0; i < 32 * 4; i++) b = poc_mix(b, p[i]);
    uint64_t h0 = b, h1 = b, h2 = b;
    for (int r = 0; r < 256; r++) {
        const uint32_t *q = (const uint32_t *)(const void *)st->vsf[r];
        for (int j = 0; j < 4; j++) { h0 = poc_mix(h0, q[j]); if (!poc_xmat[r]) h1 = poc_mix(h1, q[j]); if (!poc_xmat[r] && !poc_xframe[r]) h2 = poc_mix(h2, q[j]); }
    }
    e->h[0] = h0; e->h[1] = h1; e->h[2] = h2;
    memcpy(e->vsf, st->vsf, sizeof e->vsf); memcpy(e->psf, st->psf, sizeof e->psf);
}
static int poc_lt;                                      /* inside the land table display 0x492970 (research wrapper below) */
void *cdx_492970(void *state, uint32_t pc, void *memory);
extern int sa2v_cdw_land;                               /* chunkdraw bit CDW_LP (land-preres): the land pass marker */
static void lp_fehash(const u8 *g);                     /* land-preres verification (below) */
static void ln2_land_begin(u8 *, u8 *); static void ln2_land_end(void);   /* land-native2 (sa2v_ln2.inc) */
void sa2v_spike_frame(void); extern int sa2v_spike_on; extern uint64_t sa2v_sp_land_ns;
void *sub_492970(void *state, uint32_t pc, void *memory) {
    ln2_land_begin((u8 *)state, (u8 *)memory);
    sa2v_spike_frame();
    const uint64_t spt0 = sa2v_spike_on > 0 ? now_ns() : 0;
    poc_lt++; sa2v_cdw_land++; void *r = cdx_492970(state, pc, memory); sa2v_cdw_land--; { extern void sa2v_pkl_pass_leave(const void *) __attribute__((weak)); if (sa2v_pkl_pass_leave && sa2v_cdw_land <= 0) sa2v_pkl_pass_leave(memory); } poc_lt--;
    if (spt0) sa2v_sp_land_ns += now_ns() - spt0;
    ln2_land_end();
    lp_fehash((const u8 *)memory);
    return r;
}
/* SA2V_LP_FEHASH=1 (land-preres): after every land table display, one line with a hash of the whole front-end snapshot
 * (sa2v_fe_snap: state shadow incl. dirty masks and constants, statistics, res_gen, release queue, live / zombie flags,
 * refcounts: contract classes C1-C5) and of the guest's render-state memory, so two runs (chunkdraw bit 1048576 off / on)
 * can be compared pass by pass (tools/chunkdraw/lp_verify.sh) */
#include "sa2v_gfx_tap.h"
static void lp_fehash(const u8 *g) {
    static int on = -1; static sa2v_fe_snap *sn; static uint32_t n;
    if (on < 0) on = getenv("SA2V_LP_FEHASH") && atoi(getenv("SA2V_LP_FEHASH"));
    if (!on || !g_rtp) return;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp);
    if (!d) return;
    if (!sn) sn = (sa2v_fe_snap *)calloc(1, sizeof *sn);
    sa2v_fe_snap_take(d, sn, NULL, 0);
    uint64_t h1 = 0xCBF29CE484222325ull, h2 = h1;
    const u8 *p = (const u8 *)&sn->st; for (size_t i = 0; i < sizeof sn->st; i++) h1 = (h1 ^ p[i]) * 0x100000001B3ull;
    p = (const u8 *)&sn->stats; for (size_t i = 0; i < sizeof sn->stats; i++) h2 = (h2 ^ p[i]) * 0x100000001B3ull;
    p = (const u8 *)&sn->res_gen; for (size_t i = 0; i < (size_t)((const u8 *)&sn->nextra - (const u8 *)&sn->res_gen); i++) h1 = (h1 ^ p[i]) * 0x100000001B3ull;
    { static int dp = -1; if (dp < 0) dp = getenv("SA2V_LP_FEDUMP") ? atoi(getenv("SA2V_LP_FEDUMP")) : 0;   /* land_mgr debug: raw st at pass N */
      if (dp && n + 1u == (uint32_t)dp && getenv("SA2V_LP_FEDUMP_OUT")) { FILE *f = fopen(getenv("SA2V_LP_FEDUMP_OUT"), "wb"); if (f) { fwrite(&sn->st, sizeof sn->st, 1, f); fclose(f); } } }
    uint64_t h3 = 0xCBF29CE484222325ull;   /* land_mgr: the state values without the dirty masks (they say what changed since the last draw) */
    { static sa2v_gfx_state v; v = sn->st; memset(v.rs_dirty, 0, sizeof v.rs_dirty); memset(v.ss_dirty, 0, sizeof v.ss_dirty); v.tex_dirty = 0; v.stream_dirty = 0;
      memset(v.vsf_dirty, 0, sizeof v.vsf_dirty); memset(v.psf_dirty, 0, sizeof v.psf_dirty); v.vsi_dirty = v.psi_dirty = v.vsb_dirty = v.psb_dirty = 0; v.dirty = 0;
      p = (const u8 *)&v; for (size_t i = 0; i < sizeof v; i++) h3 = (h3 ^ p[i]) * 0x100000001B3ull;
      p = (const u8 *)&sn->res_gen; for (size_t i = 0; i < (size_t)((const u8 *)&sn->nextra - (const u8 *)&sn->res_gen); i++) h3 = (h3 ^ p[i]) * 0x100000001B3ull; }
    fprintf(stderr, "CHUNKDRAW LPFE pass %u frame %u state+refs %016llx stats %016llx values+refs %016llx\n", ++n, rd32(g + CDW_FRAME_COUNTER),
            (unsigned long long)h1, (unsigned long long)h2, (unsigned long long)h3);
}
static int poc_land(void) {
    if (!poc_in || (poc_lt_only && !poc_lt)) return 0;
    if (!poc_nrets) return 1;
    for (uint32_t i = 0; i < poc_nrets; i++) if (poc_rets[i] == poc_ret) return 1;
    return 0;
}
static void poc_draw_fn(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    (void)c;
    if (poc_frame >= poc_from && poc_frame < poc_to) {
        poc_draws_total++;
        if (poc_land() && poc_ncur < POC_MAXD) {
            poc_draw *e = &poc_cur[poc_ncur];
            uint64_t k = poc_mix(poc_mix(poc_mix(poc_mix(poc_mix(0xCBF29CE484222325ull, st->stream[0].vb), st->stream[0].offset), d->start_vertex), d->prim), d->prim_count);
            uint32_t dup = 0; for (uint32_t i = poc_ncur; i-- > 0 && dup < 64;) if ((poc_cur[i].key >> 8) == (k >> 8)) { dup = (uint32_t)(poc_cur[i].key & 0xFFu) + 1u; break; }
            e->key = (k & ~0xFFull) | dup;
            poc_hash(st, e);
            poc_ncur++;
        }
    }
    if (poc_in_be.draw) poc_in_be.draw(poc_in_be.ctx, st, d);
}
static void poc_present_fn(void *c, const sa2v_gfx_state *st) {
    (void)c;
    if (poc_frame >= poc_from && poc_frame < poc_to) {
        /* match this frame's land draws against the previous frame's (linear probe on the key) */
        if (poc_nprev) {
            for (uint32_t i = 0; i < poc_ncur; i++) {
                poc_draw *e = &poc_cur[i]; poc_n++;
                const poc_draw *p = NULL;
                for (uint32_t j = 0; j < poc_nprev; j++) if (poc_prev[j].key == e->key) { p = &poc_prev[j]; break; }
                if (!p) continue;
                poc_matched++;
                for (int k = 0; k < 3; k++) poc_stable[k] += e->h[k] == p->h[k];
                for (int r = 0; r < 256; r++) poc_vchg[r] += memcmp(e->vsf[r], p->vsf[r], 16) != 0;
                for (int r = 0; r < 32; r++) poc_pchg[r] += memcmp(e->psf[r], p->psf[r], 16) != 0;
            }
        }
        if (poc_ncur) { poc_frames_seen++;
            for (int r = 0; r < 256; r++) { uint32_t i = 1; while (i < poc_ncur && !memcmp(poc_cur[i].vsf[r], poc_cur[0].vsf[r], 16)) i++; poc_vuni[r] += i == poc_ncur; } }
        poc_draw *t = poc_prev; poc_prev = poc_cur; poc_cur = t; poc_nprev = poc_ncur;
    }
    poc_ncur = 0;
    poc_frame++;
    if (poc_frame == poc_to) {
        const double m = poc_matched ? (double)poc_matched : 1.0;
        fprintf(stderr, "CHUNKDRAW FEPOC frames %u-%u: draws %.1f/frame, land-path draws %.1f/frame, matched to the previous frame %.1f %% | "
                "STABLE (same resolved-state hash): all lanes %.2f %%, without matrix lanes %.2f %%, without matrix + per-frame lanes %.2f %%\n",
                poc_from, poc_to, poc_draws_total / (double)(poc_to - poc_from), poc_n / (double)(poc_to - poc_from - 1),
                100.0 * poc_matched / (poc_n ? poc_n : 1), 100.0 * poc_stable[0] / m, 100.0 * poc_stable[1] / m, 100.0 * poc_stable[2] / m);
        fprintf(stderr, "CHUNKDRAW FEPOC VS registers changing frame to frame (%% of matched draws, > 1 %%; x = matrix lane, f = per-frame lane):");
        for (int r = 0; r < 256; r++) if (poc_vchg[r] * 100 > poc_matched) fprintf(stderr, " c%d%s %.1f", r, poc_xmat[r] ? "x" : poc_xframe[r] ? "f" : "", 100.0 * poc_vchg[r] / m);
        fprintf(stderr, "\nCHUNKDRAW FEPOC VS registers that change AND hold one value for every land draw of a frame (%% of frames):");
        for (int r = 0; r < 256; r++) if (poc_vchg[r] * 100 > poc_matched) fprintf(stderr, " c%d %.0f", r, 100.0 * poc_vuni[r] / (poc_frames_seen ? poc_frames_seen : 1));
        fprintf(stderr, "\nCHUNKDRAW FEPOC PS registers changing (> 1 %%):");
        for (int r = 0; r < 32; r++) if (poc_pchg[r] * 100 > poc_matched) fprintf(stderr, " c%d %.1f", r, 100.0 * poc_pchg[r] / m);
        fprintf(stderr, "\nCHUNKDRAW FEPOC 0x42BED0 callers (return address: calls/frame):");
        for (int i = 0; i < 32 && poc_callers[i].n; i++) fprintf(stderr, " %08x %.1f", poc_callers[i].ret, poc_callers[i].n / (double)(poc_to - poc_from));
        fprintf(stderr, "\n");
    }
    if (poc_in_be.present) poc_in_be.present(poc_in_be.ctx, st);
}
static void poc_note_call(uint32_t ret) {
    poc_ret = ret;
    if (poc_frame < poc_from || poc_frame >= poc_to) return;
    for (int i = 0; i < 32; i++) { if (poc_callers[i].ret == ret || !poc_callers[i].n) { poc_callers[i].ret = ret; poc_callers[i].n++; return; } }
}
static void poc_install(void) {
    sa2v_d3d9 *d = g_rtp ? sa2v_d3d9_of(g_rtp) : NULL;
    if (!d) { fprintf(stderr, "CHUNKDRAW FEPOC: no D3D9 front end\n"); return; }
    poc_cur = (poc_draw *)calloc(POC_MAXD, sizeof *poc_cur); poc_prev = (poc_draw *)calloc(POC_MAXD, sizeof *poc_prev);
    if (getenv("SA2V_FE_POC_ALLMODELS")) poc_lt_only = 0;     /* every 0x42BED0 model, not only the land table's */
    if (getenv("SA2V_FE_POC_FROM")) poc_from = (uint32_t)atoi(getenv("SA2V_FE_POC_FROM"));
    if (getenv("SA2V_FE_POC_TO")) poc_to = (uint32_t)atoi(getenv("SA2V_FE_POC_TO"));
    if (getenv("SA2V_FE_POC_RET")) { const char *p = getenv("SA2V_FE_POC_RET"); char *e;
        while (*p && poc_nrets < 16) { poc_rets[poc_nrets++] = (uint32_t)strtoul(p, &e, 16); if (e == p) break; p = *e ? e + 1 : e; } }
    /* "a-b,c-d": VS register ranges excluded as matrix lanes / per-frame lanes */
    static const struct { const char *env; uint8_t *x; } ex[2] = { {"SA2V_FE_POC_XMAT", poc_xmat}, {"SA2V_FE_POC_XFRAME", poc_xframe} };
    for (int k = 0; k < 2; k++) { const char *p = getenv(ex[k].env); char *e;
        while (p && *p) { long a = strtol(p, &e, 10), b = a; if (*e == '-') b = strtol(e + 1, &e, 10);
            for (long r = a; r <= b && r < 256; r++) if (r >= 0) ex[k].x[r] = 1; if (!*e) break; p = e + 1; } }
    poc_in_be = d->be;
    sa2v_gfx_backend sh = d->be; sh.draw = poc_draw_fn; sh.present = poc_present_fn; sh.ctx = NULL; sh.draw_packet = NULL;
    sh.resource_update_borrowed = NULL; sh.upload_wait = NULL;
    /* the other entries forward with the inner ctx: wrap them as sg_install does */
    sh.device_create = sg_dev_create; sh.device_reset = sg_dev_reset; sh.device_destroy = sg_dev_destroy; sh.begin_scene = sg_begin; sh.end_scene = sg_end;
    sh.clear = sg_clear; sh.draw_up = sg_draw_up; sh.resource_create = sg_res_create; sh.resource_update = sg_res_update; sh.resource_destroy = sg_res_destroy;
    sh.on_call = sg_on_call; sh.on_d3dx = sg_on_d3dx;
    sg_inner = poc_in_be; sg_rec = poc_in_be;
    sa2v_d3d9_set_backend(d, &sh);
    poc_on = 1;
    fprintf(stderr, "CHUNKDRAW FEPOC on: frames %u..%u, %u caller filter(s)\n", poc_from, poc_to, poc_nrets);
}
