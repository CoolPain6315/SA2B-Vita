/* sa2v_rpk_r3.c: HOST-ONLY probe for rule R3 of sa2v_rpk.h on the butterflies (0x647B30 -> 0x647CA0 per list node, cdecl(node), next node at +0x34).
 * SA2V_RPK_R3=1: every butterfly draw is SKIPPED except the last SA2V_RPK_R3_TAIL (default 1) of the list = exactly what the main thread still does when the other
 * entries go to a packet. If the tail leaves the stock exit state, every draw that is NOT a skipped butterfly keeps its resolved-state hash (tools/rpk/r3_cmp.py on two
 * SA2V_DRAW_LOG files). Built into the harness with NTICK_MODS="sa2v_rpk sa2v_rpk_r3" NTICK_TSX="647ca0" (tools/rpk/build_host.sh). Not part of the Vita build. */
#ifndef __vita__
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
void *tsx_647ca0(void *, uint32_t, void *);
uint32_t sa2v_d3d9_nce_draw_count(void);
/* Oracle (the capture code of a real group culls itself; this probe cannot, so it learns visibility from a stock run of the same boot family):
 * SA2V_RPK_R3_REC=file in a stock run writes one byte per 0x647CA0 call (1 = the call made a draw); SA2V_RPK_R3_ORA=file in the probe run reads it.
 * With the oracle the probe keeps, per list: the last node that DRAWS (R3's tail = the last entry of the packet's drawn set) and the list's last node (it draws nothing
 * when clipped, but it writes the current texlist word [[0x2670544]+0x20], which the capture code has to write too: rule R2). */
static int r3 = -1, r3_tail = 1; static unsigned long long r3_calls, r3_skipped, r3_ora_miss; static FILE *r3_rec; static uint8_t *r3_ora; static size_t r3_ora_n;
static void r3_exit(void) { if (r3_calls) fprintf(stderr, "RPKR3 mode %d tail %d oracle %zu | butterfly draws %llu, skipped %llu, oracle past its end %llu\n", r3, r3_tail, r3_ora_n, r3_calls, r3_skipped, r3_ora_miss); if (r3_rec) fflush(r3_rec); }
void *sub_647ca0(void *s, uint32_t pc, void *g) {
    if (r3 < 0) { const char *e = getenv("SA2V_RPK_R3"); r3 = e ? atoi(e) : 0; if ((e = getenv("SA2V_RPK_R3_TAIL"))) r3_tail = atoi(e); atexit(r3_exit);
        if ((e = getenv("SA2V_RPK_R3_REC"))) r3_rec = fopen(e, "wb");
        if ((e = getenv("SA2V_RPK_R3_ORA"))) { FILE *f = fopen(e, "rb"); if (f) { fseek(f, 0, SEEK_END); r3_ora_n = (size_t)ftell(f); fseek(f, 0, SEEK_SET); r3_ora = malloc(r3_ora_n + 1); r3_ora_n = fread(r3_ora, 1, r3_ora_n, f); fclose(f); } } }
    const unsigned long long k = r3_calls++;
    if (r3 == 1) {
        const uint8_t *m = (const uint8_t *)g; const uint32_t esp = gc_rd32((uint8_t *)s + GC_ESP); uint32_t node = gc_rd32(m + esp + 4u); int after = 0, later_draw = 0, me_draw = 1;
        for (uint32_t t = gc_rd32(m + node + 0x34u); t && after < 100000; t = gc_rd32(m + t + 0x34u)) { after++; if (r3_ora) { if (k + (unsigned)after < r3_ora_n) later_draw |= r3_ora[k + (unsigned)after]; else r3_ora_miss++; } }
        if (r3_ora) { if (k < r3_ora_n) me_draw = r3_ora[k]; else r3_ora_miss++; }
        const int keep = r3_ora ? (after == 0 || (r3_tail > 0 && me_draw && !later_draw)) : after < r3_tail;
        if (!keep) { r3_skipped++; if (!(r3_calls & 0xFFFu)) r3_exit(); return gc_return(s, g, 0); }
    }
    const uint32_t d0 = r3_rec ? sa2v_d3d9_nce_draw_count() : 0;
    void *r = tsx_647ca0(s, pc, g);
    if (r3_rec) { fputc(sa2v_d3d9_nce_draw_count() != d0, r3_rec); if (!(r3_calls & 0x3FFu)) fflush(r3_rec); }
    return r;
}

/* ---- plumbing self-test of the packet layer on the butterflies callback 0x647B30 (cdecl(task)); SA2V_RPK_SELFTEST=n with SA2V_RPK=1|2 and SA2V_GXT=1:
 * before the stock callback runs, one packet with one dummy entry is submitted (tail 0); its drawer makes 1 = nothing, 2 = state changes only (render state, sampler,
 * VS / PS constants: must not leak into the main stream), 3 = one junk UP triangle (a mutant: one extra draw per group at the splice position; under rpk=2 a verify
 * mismatch). The stock callback then draws every butterfly inline. Expected with 1 and 2: every draw of the frame keeps its resolved-state hash. */
#include "sa2v_rpk.h"
#include "sa2v_d3d9.h"
void *tsx_647b30(void *, uint32_t, void *);
static int st_mode = -1, st_gid = -1; static unsigned long long st_groups, st_spliced;
static int st_draw(struct sa2v_d3d9 *dev, const uint8_t *g, const sa2v_rpk_hdr *h, const void *entries) {
    (void)g; (void)h; (void)entries;
    if (st_mode >= 2) {
        static const float c[8] = { 11.f, 22.f, 33.f, 44.f, 55.f, 66.f, 77.f, 88.f };
        sa2v_d3d9_fe_set_rs(dev, 27u /* ALPHABLENDENABLE */, 1u); sa2v_d3d9_fe_set_rs(dev, 19u /* SRCBLEND */, 9u); sa2v_d3d9_fe_set_sampler(dev, 0u, 5u /* MAGFILTER */, 1u);
        sa2v_d3d9_fe_set_consts_host(dev, 0, 40u, c, 2u); sa2v_d3d9_fe_set_consts_host(dev, 1, 3u, c, 2u);
    }
    if (st_mode == 3) { static const float v[9] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f }; sa2v_d3d9_fe_draw_up(dev, 4u, 1u, v, 12u); }
    return 0;
}
static void st_exit(void) { if (st_groups) fprintf(stderr, "RPKSELF mode %d | groups %llu spliced %llu\n", st_mode, st_groups, st_spliced); { void st_sink(const char *); sa2v_rpk_report(st_sink); } }
void st_sink(const char *l) { fprintf(stderr, "%s\n", l); }
/* ---- SA2V_RPK_SELFTEST=4 (with SA2V_GXT=1): the CHUNK REPLAY hypothesis on the butterflies, with an oracle. The stock callback runs and every draw it makes is
 * recorded (resolved state, descriptor, UP bytes). Then, on the main thread bound to a job that is never spliced, every draw i is REPLAYED as: the recorded state of
 * a representative (the nearest earlier draw with the same vertex bytes, never the group's first draw) + draw i's own texture 0, VS c0-3 / c12-15 and PS c100-103
 * (the per-instance matrix registers; here taken from the recording = the oracle, later computed natively). The replayed draw's resolved-state hash must equal the
 * recorded one. Line RPKREPLAY: draws replayed with a representative, mismatches per component, draws without a representative. */
#define RP_MAX 256
typedef struct { sa2v_gfx_state st; sa2v_gfx_draw g; uint8_t v[1024], ix[256]; uint32_t vb, ib, h[7]; } rp_rec;
static rp_rec *rp; static unsigned rp_n, rp_jn; static uint32_t (*rp_jh)[7]; static sa2v_fe_job rp_job; static int rp_jinit;
static void (*rp_o_draw)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *); static void (*rp_o_up)(void *, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);
static unsigned long long rp_xdraws, rp_xbad, rp_xcomp[7];
static unsigned long long rp_groups, rp_draws, rp_bad, rp_norep, rp_comp[7], rp_big, rp_nopost, rp_first_ok, rp_first_bad;
void sa2v_rpk_vhash(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib, uint32_t out7[7]);
static void rp_note(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    if (rp_n >= RP_MAX || vb > sizeof rp[0].v || ib > sizeof rp[0].ix) { rp_big++; return; }
    rp_rec *r = &rp[rp_n++]; r->st = *st; r->g = *d; r->vb = v ? vb : 0; r->ib = ix ? ib : 0; if (r->vb) memcpy(r->v, v, vb); if (r->ib) memcpy(r->ix, ix, ib);
    sa2v_rpk_vhash(st, d, v, r->vb, ix, r->ib, r->h);
}
static void rp_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) { rp_note(st, d, NULL, 0, NULL, 0); if (rp_o_draw) rp_o_draw(c, st, d); }
static void rp_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { rp_note(st, d, v, vb, ix, ib); if (rp_o_up) rp_o_up(c, st, d, v, vb, ix, ib); }
static void rp_jobtap(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) { if (rp_jn < RP_MAX) sa2v_rpk_vhash(st, d, v, vb, ix, ib, rp_jh[rp_jn++]); }
static void rp_line(void) { fprintf(stderr, "RPKXREP draws replayed from an EARLIER callback of the frame %llu, MISMATCH %llu (geo %llu rs %llu ss %llu tex %llu bind %llu vsf %llu psf %llu)\n", rp_xdraws, rp_xbad, rp_xcomp[0], rp_xcomp[1], rp_xcomp[2], rp_xcomp[3], rp_xcomp[4], rp_xcomp[5], rp_xcomp[6]);
    fprintf(stderr, "RPKREPLAY groups %llu | draws replayed from a representative %llu, MISMATCH %llu (geo %llu rs %llu ss %llu tex %llu bind %llu vsf %llu psf %llu) | "
    "group-first draws replayed from a later representative: equal %llu differ %llu | no representative %llu | too big %llu, post refused %llu\n", rp_groups, rp_draws, rp_bad, rp_comp[0], rp_comp[1], rp_comp[2], rp_comp[3],
    rp_comp[4], rp_comp[5], rp_comp[6], rp_first_ok, rp_first_bad, rp_norep, rp_big, rp_nopost); }
static void *rp_run(void *s, uint32_t pc, void *g) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return tsx_647b30(s, pc, g);
    if (!rp) { rp = malloc(RP_MAX * sizeof *rp); rp_jh = malloc(RP_MAX * sizeof *rp_jh); atexit(rp_line); }
    rp_n = 0; rp_o_draw = d->be.draw; rp_o_up = d->be.draw_up; d->be.draw = rp_draw; d->be.draw_up = rp_up;
    void *r = tsx_647b30(s, pc, g);
    d->be.draw = rp_o_draw; d->be.draw_up = rp_o_up;
    if (rp_n < 2) return r;
    if (!rp_jinit) { rp_jinit = 1; sa2v_d3d9_fe_job_init(&rp_job, malloc(4u << 20), 4u << 20); }
    if (!sa2v_d3d9_fe_job_post(&rp_job)) { rp_nopost++; return r; }
    static sa2v_gfx_state want; int rep[RP_MAX];
    /* cross-group representatives (SA2V_RPK_XREP=1): one per distinct draw, kept from the EARLIER butterfly callbacks of the same frame counter [0x1A5578C] and pass */
    static int xmode; static unsigned xold; if (!xmode) xmode = getenv("SA2V_RPK_XREP") ? atoi(getenv("SA2V_RPK_XREP")) : -1;
    static rp_rec *xr; static unsigned xn; static uint32_t xfr = ~0u, xpass; static int xon = -1; const rp_rec *xrep[RP_MAX];
    if (xon < 0) { xon = getenv("SA2V_RPK_XREP") != NULL; xr = malloc(32 * sizeof *xr); }
    { const uint8_t *m = (const uint8_t *)g; uint32_t fr; memcpy(&fr, m + 0x01A5578Cu, 4); if (fr != xfr || m[0x025EFEE0u] != xpass) { xfr = fr; xpass = m[0x025EFEE0u]; if (xmode != 2) xn = 0; else xold = xn; } }
    rp_jn = 0; sa2v_d3d9_fe_job_tap = rp_jobtap; sa2v_d3d9_fe_job_bind(&rp_job);
    for (unsigned i = 0; i < rp_n; i++) {
        int j = -1;
        for (int k = (int)i - 1; k >= 1; k--) if (rp[k].vb == rp[i].vb && rp[k].g.up == rp[i].g.up && !memcmp(rp[k].v, rp[i].v, rp[i].vb) && !memcmp(&rp[k].g, &rp[i].g, sizeof rp[i].g)) { j = k; break; }
        if (j < 0) for (unsigned k = i + 1; k < rp_n; k++) if (rp[k].vb == rp[i].vb && rp[k].g.up == rp[i].g.up && !memcmp(rp[k].v, rp[i].v, rp[i].vb) && !memcmp(&rp[k].g, &rp[i].g, sizeof rp[i].g)) { j = (int)k; break; }
        rep[i] = j; xrep[i] = NULL;
        if (xon) for (unsigned k = 0; k < xn; k++) if (xr[k].vb == rp[i].vb && !memcmp(xr[k].v, rp[i].v, rp[i].vb) && !memcmp(&xr[k].g, &rp[i].g, sizeof rp[i].g)) { xrep[i] = &xr[k]; rep[i] = 0x10000; break; }
        want = xrep[i] ? xrep[i]->st : rp[j < 0 ? (int)i : j].st;
        if (xmode == 3 && xn) { want = xr[0].st; xrep[i] = &xr[0]; rep[i] = 0x10000; }   /* H2: the state of the frame's FIRST recorded butterfly (any pose, any callback) + this draw's own vertex bytes / descriptor / texture / matrix */
        want.tex[0] = rp[i].st.tex[0];
        memcpy(want.vsf[0], rp[i].st.vsf[0], 64); memcpy(want.vsf[12], rp[i].st.vsf[12], 64); memcpy(want.psf[100], rp[i].st.psf[100], 64);
        (void)sa2v_d3d9_fe_job_replay(&want, &rp[i].g, rp[i].v, rp[i].vb, rp[i].ib ? rp[i].ix : NULL, rp[i].ib);
    }
    sa2v_d3d9_fe_job_unbind(1); sa2v_d3d9_fe_job_tap = NULL;
    rp_groups++;
    if (xon) for (unsigned i = 1; i < rp_n; i++) {   /* this group's distinct draws (not its first) become representatives for the later groups of the frame */
        unsigned k; for (k = 0; k < xn; k++) if (xr[k].vb == rp[i].vb && !memcmp(xr[k].v, rp[i].v, rp[i].vb) && !memcmp(&xr[k].g, &rp[i].g, sizeof rp[i].g)) break;
        if (k == xn && xn < 32) xr[xn++] = rp[i]; else if (k < xn && xmode == 2) xr[k] = rp[i];
    }
    for (unsigned i = 0; i < rp_n && i < rp_jn; i++) {
        if (rep[i] < 0) { rp_norep++; continue; }
        unsigned m = 0; for (int k = 0; k < 7; k++) if (rp[i].h[k] != rp_jh[i][k]) m |= 1u << k;
        if (rep[i] == 0x10000 && m && xrep[i]) { static unsigned xv[256], xp[256], xl; for (unsigned r = 0; r < 256; r++) { if (r > 3 && (r < 12 || r > 15) && memcmp(xrep[i]->st.vsf[r], rp[i].st.vsf[r], 16)) xv[r]++; if ((r < 100 || r > 103) && memcmp(xrep[i]->st.psf[r], rp[i].st.psf[r], 16)) xp[r]++; }
            if (!(++xl & 63u)) { fprintf(stderr, "RPKXREG"); for (unsigned r = 0; r < 256; r++) if (xv[r]) fprintf(stderr, " vs%u:%u", r, xv[r]); for (unsigned r = 0; r < 256; r++) if (xp[r]) fprintf(stderr, " ps%u:%u", r, xp[r]); fprintf(stderr, "\n"); } }
        if (rep[i] == 0x10000) { rp_xdraws++; if (m) { rp_xbad++; for (int k = 0; k < 7; k++) if (m >> k & 1u) rp_xcomp[k]++; } continue; }
        if (i == 0) { if (m) rp_first_bad++; else rp_first_ok++; continue; }
        rp_draws++; if (m) { rp_bad++; for (int k = 0; k < 7; k++) if (m >> k & 1u) rp_comp[k]++; }
    }
    if (!(rp_groups & 0x1FFu)) rp_line();
    return r;
}
extern int sa2v_bfly_nat __attribute__((weak_import)); int sa2v_bfly_run(void *state, void *memory, uint32_t E0);
static void bf_rep_exit(void) { void sa2v_bfly_report(void (*)(const char *), double); void st_sink(const char *); sa2v_bfly_report(st_sink, 1.0); sa2v_rpk_report(st_sink); }
void *sub_647b30(void *s, uint32_t pc, void *g) {
    { static int dep, once; if (sa2v_bfly_nat) { if (!once) { once = 1; atexit(bf_rep_exit); }   /* the butterfly native (sa2v_bfly.c: 1 on main, 2 packet, 3 verify), as tools/bfly/probe_bfly.c */
        dep++; const int done = dep == 1 && pc == 0x647B30u && sa2v_bfly_run(s, g, gc_rd32((uint8_t *)s + GC_ESP)); dep--;
        static unsigned long long nb; if (done) { if (!(++nb & 0x3FFu)) bf_rep_exit(); return g; } } }
    if (st_mode < 0) { const char *e = getenv("SA2V_RPK_SELFTEST"); st_mode = e ? atoi(e) : 0;
        if (st_mode && st_mode != 4) { static const sa2v_rpk_desc d = { "selftest", st_draw, 4u, 4u, 65536u, 0u, NULL }; st_gid = sa2v_rpk_register(&d); atexit(st_exit); } }
    if (st_mode == 4) return rp_run(s, pc, g);
    if (st_mode && st_gid >= 0) {
        st_groups++;
        if (sa2v_rpk_begin(st_gid, (const uint8_t *)g)) { uint32_t *e = sa2v_rpk_add(st_gid); if (e) *e = 0; st_spliced += (unsigned)sa2v_rpk_submit(st_gid, (uint8_t *)g, 0u); }
        void *r = tsx_647b30(s, pc, g);
        sa2v_rpk_end(st_gid);
        if (!(st_groups & 0x3FFu)) st_exit();
        return r;
    }
    return tsx_647b30(s, pc, g);
}
#endif
