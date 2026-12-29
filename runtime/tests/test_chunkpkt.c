/* test_chunkpkt.c: host tests of the compact chunk-strip draw (runtime/native/sa2v_chunkpkt.c; stage 2c, helper H-D).
 * Build + run: cc -O2 -Wall -Wextra -Iruntime/native -o build/test_chunkpkt runtime/tests/test_chunkpkt.c \
 *              runtime/native/sa2v_chunkpkt.c && build/test_chunkpkt
 * T1 random strip lists (1..12 strips, both windings, uv16 on/off, repeated entries, UV seams):
 *    sa2v_cpk_expand(build) == a literal byte-level port of the native 0x42E1E0 + 0x41BCF0 + memcpy (ref_run below),
 *    and the final F04 / F08 / F0C / F10 / F14 / E-8 values agree.
 * T2 the compact form is smaller (unique <= expanded) and every index < unique; a second build of the same bytes is a
 *    topology-cache hit with identical output and follows a changed slot (slot contents are never cached).
 * T3-T7 the table V flip / refusal rows (sa2v_chunkpkt.h); T8-T9 the pending-draw hand-off.
 * The in-game check against the real native is CPK_VERIFY mode (sa2v_chunkpkt_hook.c). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_chunkpkt.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define GSIZE 0x01B00000u
#define LIST  0x01000000u
#define VARR  0x01100000u
#define BUF   0x01200000u
static uint8_t *g;
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static void w16(uint32_t a, int16_t v) { memcpy(g + a, &v, 2); }
static void w32(uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static int32_t r16s(const uint8_t *p) { int16_t v; memcpy(&v, p, 2); return v; }

/* literal port of sa2v_native_ninja2.c sub_42e1e0 / sub_41bcf0 on a byte buffer (globals as locals) */
typedef struct { uint32_t f04, f08, f0c, f10, f14, sv; } refg;
static void ref_run(uint32_t list, uint32_t nstrip, uint32_t varr, int uv16, uint8_t *buf, uint32_t off0, refg *o) {
    uint32_t F04 = 0, F08 = 0, F0C = off0, F10 = 0, F14 = 0, sv_last = 0;
    const uint32_t size = 32; const float K = 1.0f / 255.0f;
    uint32_t esi = list, strips = nstrip;
    do {
        uint32_t edi = (uint32_t)r16s(g + esi), eax = edi; esi += 2;
        /* 0x41BCF0(eax) */
        uint32_t ebx = eax, bedi;
        if ((int16_t)ebx > 0) bedi = 0; else { ebx = (0u - ebx) & 0xFFFFu; bedi = 1; }
        if (F04 == 0) { F14 = bedi; F10 = 0; F04 += (uint32_t)(int32_t)(int16_t)ebx; F08 = F0C; }
        else {
            const uint32_t a = F04 - 2;
            if ((int32_t)a > 0) {
                const int odd = (a & 1) != 0, two = odd ? bedi == 0 : bedi != 0;
                memcpy(buf + F0C, buf + F0C - size, size);
                if (two) { F04 += 1; F0C += size; memcpy(buf + F0C, buf + F0C - size, size); }
                F0C += size; F04 += 1;
            }
            F10 = F0C; F14 = bedi; F0C += size;
            F04 += 1 + (uint32_t)(int32_t)(int16_t)ebx;
        }
        uint32_t cnt = edi;
        if ((int32_t)edi < 0) cnt = 0u - edi;
        do {
            const uint8_t *e = g + esi;
            const uint32_t idx = (uint32_t)r16s(e);
            uint16_t u, v; memcpy(&u, e + 2, 2); memcpy(&v, e + 4, 2);
            const uint8_t *vs = g + (idx << 5) + varr;
            uint8_t *dst = buf + F0C;
            memcpy(dst, vs, 24);
            int32_t su, sv;
            if (uv16) { su = (int16_t)u >> 4; sv = (int16_t)v >> 4; } else { su = (int16_t)u; sv = (int16_t)v; }
            const float fu = (float)su * K, fv = (float)sv * K;
            memcpy(dst + 24, &fu, 4); memcpy(dst + 28, &fv, 4);
            F0C += 32; esi += 6; sv_last = (uint32_t)sv;
        } while (--cnt != 0);
        const uint32_t a = F04 ? F04 - 2 : 0;
        if ((int32_t)a > 0 && F10) memcpy(buf + F10, buf + F10 + size, size);
    } while (--strips != 0);
    o->f04 = F04; o->f08 = F08; o->f0c = F0C; o->f10 = F10; o->f14 = F14; o->sv = sv_last;
}

/* a random strip list at LIST; returns nstrip */
static uint32_t make_list(int nslots, int maxstrips, int seams) {
    uint32_t p = LIST, ns = 1 + rnd() % (uint32_t)maxstrips;
    for (uint32_t k = 0; k < ns; k++) {
        int n = 1 + (int)(rnd() % 24u);
        w16(p, (int16_t)(rnd() & 1 ? -n : n)); p += 2;
        for (int j = 0; j < n; j++) {
            int16_t slot = (int16_t)(rnd() % (uint32_t)nslots);
            uint16_t u = (uint16_t)(slot * 37), v = (uint16_t)(slot * 11 + 5);
            if (seams && rnd() % 4 == 0) u = (uint16_t)rnd();
            w16(p, slot); memcpy(g + p + 2, &u, 2); memcpy(g + p + 4, &v, 2); p += 6;
        }
    }
    return ns;
}
static void fill_slots(int nslots) {
    for (int i = -nslots; i < nslots; i++) for (int k = 0; k < 8; k++) w32(VARR + (uint32_t)(i * 32 + k * 4), rnd() * 2654435761u);
}

/* ---- kind 1 (cpk_e750): literal port of sa2v_native_ninja2.c cdx_42e750's loop (strip750_ref) + 0x41BCF0 + the joint memcpy, vertex size 24 ---- */
static uint32_t x87q_(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
typedef struct { uint32_t f04, f08, f0c, f10, f14, sv, py; } refg750;
static void ref_run750(uint32_t list, uint32_t nstrip, uint32_t skip, uint32_t varr, int uv16, uint8_t *buf, uint32_t off0, refg750 *o) {
    uint32_t F04 = 0, F08 = 0, F0C = off0, F10 = 0, F14 = 0, sv_last = 0, py_last = 0;
    const uint32_t size = 24; const float K = 1.0f / 255.0f;
    uint32_t esi = list, strips = nstrip;
    do {
        uint32_t edi = (uint32_t)r16s(g + esi), eax = edi; esi += 2;
        uint32_t ebx = eax, bedi;
        if ((int16_t)ebx > 0) bedi = 0; else { ebx = (0u - ebx) & 0xFFFFu; bedi = 1; }
        if (F04 == 0) { F14 = bedi; F10 = 0; F04 += (uint32_t)(int32_t)(int16_t)ebx; F08 = F0C; }
        else {
            const uint32_t a = F04 - 2;
            if ((int32_t)a > 0) {
                const int odd = (a & 1) != 0, two = odd ? bedi == 0 : bedi != 0;
                memcpy(buf + F0C, buf + F0C - size, size);
                if (two) { F04 += 1; F0C += size; memcpy(buf + F0C, buf + F0C - size, size); }
                F0C += size; F04 += 1;
            }
            F10 = F0C; F14 = bedi; F0C += size;
            F04 += 1 + (uint32_t)(int32_t)(int16_t)ebx;
        }
        uint32_t cnt = edi;
        if ((int32_t)edi < 0) cnt = 0u - edi;
        do {
            const uint8_t *e = g + esi;
            const uint32_t idx = (uint32_t)r16s(e);
            uint16_t u, v; memcpy(&u, e + 2, 2); memcpy(&v, e + 4, 2);
            const uint8_t *vs = g + (idx << 5) + varr;
            uint8_t *dst = buf + F0C;
            uint32_t x, y, z, c; memcpy(&x, vs, 4); memcpy(&y, vs + 4, 4); memcpy(&z, vs + 8, 4); memcpy(&c, vs + 0x18, 4);
            x = x87q_(x); y = x87q_(y); z = x87q_(z);
            memcpy(dst, &x, 4); memcpy(dst + 4, &y, 4); memcpy(dst + 8, &z, 4); memcpy(dst + 12, &c, 4);
            int32_t su, sv;
            if (uv16) { su = (int16_t)u >> 4; sv = (int16_t)v >> 4; } else { su = (int16_t)u; sv = (int16_t)v; }
            const float fu = (float)su * K, fv = (float)sv * K;
            memcpy(dst + 16, &fu, 4); memcpy(dst + 20, &fv, 4);
            F0C += 24; esi += 6 + 2 * skip; sv_last = (uint32_t)sv; py_last = y;
        } while (--cnt != 0);
        const uint32_t a = F04 ? F04 - 2 : 0;
        if ((int32_t)a > 0 && F10) memcpy(buf + F10, buf + F10 + size, size);
    } while (--strips != 0);
    o->f04 = F04; o->f08 = F08; o->f0c = F0C; o->f10 = F10; o->f14 = F14; o->sv = sv_last; o->py = py_last;
}
static uint32_t make_list750(int nslots, int maxstrips, int seams, uint32_t skip) {
    uint32_t p = LIST, ns = 1 + rnd() % (uint32_t)maxstrips;
    for (uint32_t k = 0; k < ns; k++) {
        int n = 1 + (int)(rnd() % 24u);
        w16(p, (int16_t)(rnd() & 1 ? -n : n)); p += 2;
        for (int j = 0; j < n; j++) {
            int16_t slot = (int16_t)(rnd() % (uint32_t)nslots);
            uint16_t u = (uint16_t)(slot * 37), v = (uint16_t)(slot * 11 + 5);
            if (seams && rnd() % 4 == 0) u = (uint16_t)rnd();
            w16(p, slot); memcpy(g + p + 2, &u, 2); memcpy(g + p + 4, &v, 2);
            for (uint32_t q = 0; q < skip; q++) w16(p + 6 + 2 * q, (int16_t)rnd());
            p += 6 + 2 * skip;
        }
    }
    return ns;
}
static sa2v_cpk_in mkin(uint32_t nstrip, int uv16, uint32_t off) {
    sa2v_cpk_in in = {LIST, nstrip, VARR, (uint32_t)uv16, BUF, off, 0, 0};
    return in;
}

int main(void) {
    g = calloc(1, GSIZE);
    if (!g) { printf("no memory\n"); return 1; }
    static uint8_t refbuf[1u << 20], exp_[SA2V_CPK_MAXV * 32];
    /* T1 / T2 */
    unsigned built = 0, small = 0, total_exp = 0, total_uniq = 0;
    for (int t = 0; t < 4000; t++) {
        sa2v_cpk_nocache = t >= 3000;                  /* the last 1000 cases: full build every time */
        const int nslots = 4 + (int)(rnd() % 300u), uv16 = (int)(rnd() & 1);
        fill_slots(nslots);
        const uint32_t ns = make_list(nslots, 12, t & 1);
        const uint32_t off0 = 32u * (rnd() % 64u);
        sa2v_cpk_in in = mkin(ns, uv16, off0);
        sa2v_cpk_draw d; sa2v_cpk_globals gl;
        const int why = sa2v_cpk_build(g, &in, 32, &d, &gl);
        refg rg; memset(refbuf, 0xA5, sizeof refbuf);
        ref_run(LIST, ns, VARR, uv16, refbuf, off0, &rg);
        if (why == SA2V_CPK_R_SMALL) { CHECK(rg.f04 <= 8, "small refusal with %u vertices", rg.f04); small++; continue; }
        CHECK(why == 0, "case %d refused %d", t, why);
        if (why) continue;
        built++;
        sa2v_cpk_expand(&d, exp_);
        CHECK(memcmp(exp_, refbuf + rg.f08, d.nexp * 32u) == 0, "case %d: expanded bytes differ (nexp %u)", t, d.nexp);
        CHECK(d.nexp == rg.f04 && gl.f04 == rg.f04 && gl.f08 == rg.f08 && gl.f0c == rg.f0c && gl.f10 == rg.f10 &&
              gl.f14 == rg.f14 && gl.last_sv == rg.sv, "case %d: globals differ", t);
        CHECK(rg.f0c - off0 == d.nexp * 32u, "case %d: F0C advance != 32 * nexp", t);
        CHECK(d.guest_ptr == BUF + rg.f08 && d.prim_count == rg.f04 - 2, "case %d: key", t);
        /* the same bytes again: a topology-cache hit (unless disabled) with identical output; then a slot change is
         * followed on the hit path (slot contents are never cached) */
        const uint32_t h0 = sa2v_cpk_stats_g.cache_hit;
        sa2v_cpk_draw d2; sa2v_cpk_globals gl2;
        w32(VARR + 32u * (rnd() % (uint32_t)nslots), rnd());
        ref_run(LIST, ns, VARR, uv16, refbuf, off0, &rg);
        CHECK(sa2v_cpk_build(g, &in, 32, &d2, &gl2) == 0, "case %d: second build", t);
        CHECK(sa2v_cpk_stats_g.cache_hit == h0 + (sa2v_cpk_nocache ? 0u : 1u), "case %d: cache hit expected", t);
        sa2v_cpk_expand(&d2, exp_);
        CHECK(memcmp(exp_, refbuf + rg.f08, d2.nexp * 32u) == 0, "case %d: hit path bytes differ", t);
        CHECK(memcmp(&gl, &gl2, sizeof gl) == 0, "case %d: hit path globals differ", t);
        int idx_ok = d.nvtx <= d.nexp;
        for (uint32_t i = 0; i < d.nexp; i++) if (d.idx[i] >= d.nvtx) idx_ok = 0;
        CHECK(idx_ok, "case %d: index range", t);
        total_exp += d.nexp; total_uniq += d.nvtx;
    }
    sa2v_cpk_nocache = 0;
    printf("T1/T2: %u built, %u small (<= 8) refused; expanded %u -> unique %u vertices (%.2fx)\n", built, small, total_exp,
           total_uniq, total_uniq ? (double)total_exp / total_uniq : 0.0);
    /* a fixed list for the flip tests: 2 strips of 6 */
    fill_slots(64);
    uint32_t p = LIST; w16(p, 6); p += 2;
    for (int j = 0; j < 6; j++) { w16(p, (int16_t)j); w16(p + 2, (int16_t)(16 * j)); w16(p + 4, (int16_t)(32 * j)); p += 6; }
    w16(p, -6); p += 2;
    for (int j = 0; j < 6; j++) { w16(p, (int16_t)(j + 3)); w16(p + 2, (int16_t)(16 * j)); w16(p + 4, 7); p += 6; }
    sa2v_cpk_in in = mkin(2, 1, 0x40);
    sa2v_cpk_draw d; sa2v_cpk_globals gl;
    CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == 0, "fixed list");
    uint8_t a0[SA2V_CPK_MAXV * 32]; const uint32_t n0 = d.nexp; sa2v_cpk_expand(&d, a0);
    /* T3 strip bytes flip: an entry's u changes -> the output follows (no cache) */
    w16(LIST + 2 + 6 * 2 + 2, 999);
    CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == 0, "T3 build");
    sa2v_cpk_expand(&d, exp_);
    CHECK(d.nexp == n0 && memcmp(exp_, a0, n0 * 32u) != 0, "T3 output did not follow the strip bytes");
    refg rg; ref_run(LIST, 2, VARR, 1, refbuf, 0x40, &rg);
    CHECK(memcmp(exp_, refbuf + rg.f08, d.nexp * 32u) == 0, "T3 vs reference");
    /* T4 slot contents change */
    w32(VARR + 32 * 4, 0x3F800000u);
    CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == 0, "T4 build");
    sa2v_cpk_expand(&d, exp_); ref_run(LIST, 2, VARR, 1, refbuf, 0x40, &rg);
    CHECK(memcmp(exp_, refbuf + rg.f08, d.nexp * 32u) == 0, "T4 slot change not followed");
    /* T5 uv16 off; vertex size 24 refused */
    in.uv16 = 0;
    CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == 0, "T5 build");
    sa2v_cpk_expand(&d, exp_); ref_run(LIST, 2, VARR, 0, refbuf, 0x40, &rg);
    CHECK(memcmp(exp_, refbuf + rg.f08, d.nexp * 32u) == 0, "T5 uv16 off");
    CHECK(sa2v_cpk_build(g, &in, 24, &d, &gl) == SA2V_CPK_R_VSIZE, "T5 size 24 not refused");
    /* T6 offsets follow */
    in.off = 0x1000; CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == 0 && d.guest_ptr == BUF + 0x1000 && gl.f0c == 0x1000 + 32 * d.nexp, "T6");
    /* T7 refusals */
    w32(0x01933F04u, 3); CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == SA2V_CPK_R_OPEN, "T7 open strip"); w32(0x01933F04u, 0);
    g[0x01A5570Au] = 1; CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == SA2V_CPK_R_DLFLAG, "T7 dl flag"); g[0x01A5570Au] = 0;
    w16(LIST + 2, -1); CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == SA2V_CPK_R_NEG, "T7 negative slot"); w16(LIST + 2, 0);
    in.nstrip = 0; CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == SA2V_CPK_R_NOSTRIP, "T7 no strip"); in.nstrip = 2;
    w16(LIST, 0); CHECK(sa2v_cpk_build(g, &in, 32, &d, &gl) == SA2V_CPK_R_NOSTRIP, "T7 count 0"); w16(LIST, 6);
    { uint32_t q = LIST; w16(q, 9000); q += 2; for (int j = 0; j < 9000; j++, q += 6) { w16(q, (int16_t)(j & 63)); w16(q + 2, 0); w16(q + 4, 0); }
      sa2v_cpk_in big = mkin(1, 0, 0); CHECK(sa2v_cpk_build(g, &big, 32, &d, &gl) == SA2V_CPK_R_BIG, "T7 too big"); }
    { w16(LIST, 3); for (int j = 0; j < 3; j++) w16(LIST + 2 + 6 * j, (int16_t)j);
      sa2v_cpk_in sm = mkin(1, 0, 0); CHECK(sa2v_cpk_build(g, &sm, 32, &d, &gl) == SA2V_CPK_R_SMALL, "T7 small"); }
    /* T8 / T9 pending hand-off */
    { w16(LIST, 12); for (int j = 0; j < 12; j++) { w16(LIST + 2 + 6 * j, (int16_t)j); w16(LIST + 4 + 6 * j, 0); w16(LIST + 6 + 6 * j, 0); }
      sa2v_cpk_in one = mkin(1, 0, 0x80);
      CHECK(sa2v_cpk_build(g, &one, 32, &d, &gl) == 0, "T8 build");
      sa2v_cpk_draw got;
      sa2v_chunkpkt_set_pending(&d);
      CHECK(sa2v_cpk_pending, "T8 pending flag");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr + 32, 5, d.prim_count, 32, &got), "T8 wrong pointer taken");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr, 4, d.prim_count, 32, &got), "T8 wrong type taken");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr, 5, d.prim_count + 1, 32, &got), "T8 wrong count taken");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr, 5, d.prim_count, 24, &got), "T8 wrong stride taken");
      const uint32_t t0 = sa2v_cpk_stats_g.taken, l0 = sa2v_cpk_stats_g.lost;
      CHECK(sa2v_chunkpkt_take(d.guest_ptr, 5, d.prim_count, 32, &got) && got.nexp == d.nexp && got.vtx == d.vtx, "T8 exact match not taken");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr, 5, d.prim_count, 32, &got), "T8 taken twice");
      CHECK(sa2v_chunkpkt_clear_pending() == 0 && !sa2v_cpk_pending && sa2v_cpk_stats_g.taken == t0 + 1, "T8 clear after take");
      sa2v_chunkpkt_set_pending(&d);
      CHECK(sa2v_chunkpkt_clear_pending() == 1 && sa2v_cpk_stats_g.lost == l0 + 1, "T9 lost not counted");
      CHECK(!sa2v_chunkpkt_take(d.guest_ptr, 5, d.prim_count, 32, &got), "T9 taken after clear"); }

    /* T10 kind 1 (cpk_e750): random lists, skip 0..3, both windings, uv16 on/off, signalling-NaN positions, cache hits, a slot change followed on the hit path */
    { unsigned b1 = 0, sm1 = 0;
      for (int t = 0; t < 4000; t++) {
        sa2v_cpk_nocache = t >= 3000;
        const int nslots = 4 + (int)(rnd() % 300u), uv16 = (int)(rnd() & 1); const uint32_t skip = rnd() & 3u;
        fill_slots(nslots);
        if (t % 3 == 0) for (int i = 0; i < nslots; i++) { uint32_t sn = 0x7F800001u + (rnd() & 0x3FFFFFu); w32(VARR + (uint32_t)(i * 32 + 4 * (int)(rnd() % 3u)), sn); }
        const uint32_t ns = make_list750(nslots, 12, t & 1, skip);
        const uint32_t off0 = 24u * (rnd() % 64u);
        sa2v_cpk_in in1 = mkin(ns, uv16, off0); in1.kind = 1; in1.skip = skip;
        sa2v_cpk_draw d1; sa2v_cpk_globals g1;
        const int why = sa2v_cpk_build(g, &in1, 24, &d1, &g1);
        refg750 rg1; memset(refbuf, 0xA5, sizeof refbuf);
        ref_run750(LIST, ns, skip, VARR, uv16, refbuf, off0, &rg1);
        if (why == SA2V_CPK_R_SMALL) { CHECK(rg1.f04 <= 8, "T10 small refusal with %u vertices", rg1.f04); sm1++; continue; }
        CHECK(why == 0, "T10 case %d refused %d", t, why);
        if (why) continue;
        b1++;
        CHECK(d1.stride == 24, "T10 stride");
        sa2v_cpk_expand(&d1, exp_);
        CHECK(memcmp(exp_, refbuf + rg1.f08, d1.nexp * 24u) == 0, "T10 case %d: expanded bytes differ (nexp %u skip %u)", t, d1.nexp, skip);
        CHECK(d1.nexp == rg1.f04 && g1.f04 == rg1.f04 && g1.f08 == rg1.f08 && g1.f0c == rg1.f0c && g1.f10 == rg1.f10 && g1.f14 == rg1.f14 && g1.last_sv == rg1.sv, "T10 case %d: globals differ", t);
        CHECK(rg1.f0c - off0 == d1.nexp * 24u, "T10 case %d: F0C advance", t);
        CHECK(x87q_(*(const uint32_t *)(const void *)(g + VARR + ((uint32_t)g1.last_slot << 5) + 4)) == rg1.py, "T10 case %d: last y", t);
        const uint32_t h0 = sa2v_cpk_stats_g.cache_hit;
        sa2v_cpk_draw d2; sa2v_cpk_globals g2;
        w32(VARR + 32u * (rnd() % (uint32_t)nslots) + 4u * (rnd() % 8u), rnd());
        ref_run750(LIST, ns, skip, VARR, uv16, refbuf, off0, &rg1);
        CHECK(sa2v_cpk_build(g, &in1, 24, &d2, &g2) == 0, "T10 case %d: second build", t);
        CHECK(sa2v_cpk_stats_g.cache_hit == h0 + (sa2v_cpk_nocache ? 0u : 1u), "T10 case %d: cache hit expected", t);
        sa2v_cpk_expand(&d2, exp_);
        CHECK(memcmp(exp_, refbuf + rg1.f08, d2.nexp * 24u) == 0, "T10 case %d: hit path bytes differ", t);
        CHECK(memcmp(&g1, &g2, sizeof g1) == 0, "T10 case %d: hit path globals differ", t);
        /* the same list bytes read with another skip are another draw (the skip is part of the cache key) */
        if (!sa2v_cpk_nocache) { sa2v_cpk_in in2 = in1; in2.skip = (skip + 1u) & 3u; sa2v_cpk_draw d4; sa2v_cpk_globals g4;
            const int w4 = sa2v_cpk_build(g, &in2, 24, &d4, &g4);
            if (w4 == 0) { refg750 r4; ref_run750(LIST, ns, in2.skip, VARR, uv16, refbuf, off0, &r4); sa2v_cpk_expand(&d4, exp_);
                CHECK(memcmp(exp_, refbuf + r4.f08, d4.nexp * 24u) == 0 && g4.f0c == r4.f0c, "T10 case %d: other skip %u not followed", t, in2.skip); } }
        /* a kind-0 build of the same bytes must not alias the kind-1 cache entry */
        if (!sa2v_cpk_nocache && skip == 0) { sa2v_cpk_in k0 = in1; k0.kind = 0; sa2v_cpk_draw d3; sa2v_cpk_globals g3; const int w0 = sa2v_cpk_build(g, &k0, 32, &d3, &g3); CHECK(w0 == 0 && d3.stride == 32, "T10 case %d: kind 0 after kind 1", t); }
      }
      sa2v_cpk_nocache = 0;
      printf("T10 (kind 1): %u built, %u small refused\n", b1, sm1);
      { sa2v_cpk_in in1 = mkin(1, 0, 0); in1.kind = 1; sa2v_cpk_draw d1; sa2v_cpk_globals g1;
        CHECK(sa2v_cpk_build(g, &in1, 32, &d1, &g1) == SA2V_CPK_R_VSIZE, "T10 vsize 32 refused for kind 1"); }
      /* take with stride 24 only */
      w16(LIST, 12); for (int j = 0; j < 12; j++) { w16(LIST + 2 + 6 * j, (int16_t)j); w16(LIST + 4 + 6 * j, 0); w16(LIST + 6 + 6 * j, 0); }
      sa2v_cpk_in on = mkin(1, 0, 0x80); on.kind = 1; sa2v_cpk_draw dd; sa2v_cpk_globals gg; sa2v_cpk_draw got;
      CHECK(sa2v_cpk_build(g, &on, 24, &dd, &gg) == 0, "T10 take build");
      sa2v_chunkpkt_set_pending(&dd);
      CHECK(!sa2v_chunkpkt_take(dd.guest_ptr, 5, dd.prim_count, 32, &got), "T10 stride 32 taken for a 24-byte draw");
      CHECK(sa2v_chunkpkt_take(dd.guest_ptr, 5, dd.prim_count, 24, &got) && got.stride == 24, "T10 stride 24 not taken");
      sa2v_chunkpkt_clear_pending(); }
    printf("test_chunkpkt: %d checks, %d failed\n", checks, fails);
    free(g);
    return fails != 0;
}
