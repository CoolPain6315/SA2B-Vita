/* test_cull.c: host test of runtime/native/sa2v_cull.c (Phase 2f exact frustum cull). A fake front end (one back
 * buffer, one vertex program assembled here, one declaration, one vertex buffer in a fake guest heap) is driven with
 * random cameras and random triangle batches. Every draw the cull reports as invisible is checked against a float32
 * evaluation of each of its vertices in the program's own operation order (mad, then the dp4 chains): all vertices must
 * lie strictly outside one clip plane. The refusals (other targets, viewports, primitives, layouts, programs that are not
 * affine in the position, NaN coordinates, out-of-range fetches) and the cache invalidations (constants, buffer Unlock
 * generation, res_gen) are checked one by one. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_cull.h"
#include "sa2v_d3d9.h"
#include "sa2v_rt.h"
/* dl_obj hooks (sa2v_d3d9.c defines them; this test links only sa2v_cull.c) */
int sa2v_dlo_pend;
void (*sa2v_dlo_flush_fn)(int why);

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static sa2v_d3d9 *d; static sa2v_rt *rt; static uint8_t *mem;
enum { ID_BB = 1, ID_VS = 2, ID_DECL = 3, ID_VB = 4, ID_RT2 = 5, ID_VS2 = 6 };
enum { A_VS = 0x1000, A_DECL = 0x3000, A_VB = 0x4000, A_VS2 = 0x2000, VB_BYTES = 0x20000 };

/* ---- a tiny vs_3_0 assembler (tokens as the D3D9 runtime stores them) */
static uint32_t tk[512]; static unsigned ntk;
static void T(uint32_t t) { tk[ntk++] = t; }
#define REG(type, n) ((((type) & 7u) << 28) | (((type) & 0x18u) << 8) | 0x80000000u | (n))
#define DST(type, n, mask) (REG(type, n) | ((uint32_t)(mask) << 16))
#define SRC(type, n, a, b, c_, e) (REG(type, n) | ((uint32_t)((a) | (b) << 2 | (c_) << 4 | (e) << 6) << 16))
#define SRCX(type, n) SRC(type, n, 0, 1, 2, 3)
static void ins(unsigned op, unsigned len) { T(op | len << 24); }
static void f4(float a, float b, float c, float e) { float v[4] = {a, b, c, e}; for (int i = 0; i < 4; i++) { uint32_t u; memcpy(&u, &v[i], 4); T(u); } }
/* variant: 0 = the land-table program's slice (5507-like), 1 relative c[a0] in the slice, 2 saturate on o0, 3 a
 * slice instruction inside rep, 4 non-affine (o0.x from r0 * r0), 5 flow control after the slice only (cullable),
 * 6 o0.y never written */
static void assemble(unsigned variant) {
    ntk = 0;
    T(0xFFFE0300u);
    ins(31, 2); T(0x80000000u); T(DST(1, 0, 15));                      /* dcl_position v0 */
    ins(31, 2); T(0x80000003u); T(DST(1, 1, 15));                      /* dcl_normal v1 */
    ins(31, 2); T(0x80000000u); T(DST(6, 0, 15));                      /* dcl_position o0 */
    ins(81, 5); T(DST(2, 4, 15)); f4(1.0f, 0.0f, 0.5f, 0.7f);           /* def c4 */
    ins(4, 4); T(DST(0, 0, 15)); T(SRC(1, 0, 0, 1, 2, 0)); T(SRC(2, 4, 0, 0, 0, 1)); T(SRC(2, 4, 1, 1, 1, 0));   /* mad r0, v0.xyzx, c4.xxxy, c4.yyyx */
    if (variant == 3) { ins(38, 1); T(SRCX(7, 0)); }               /* rep i0 */
    for (unsigned k = 0; k < 4; k++) {                                  /* dp4 r1.k, r0, c[k] */
        const int rel = variant == 1 && k == 2;                         /* c[a0.x + 2]: the address token follows */
        ins(9, rel ? 4 : 3); T(DST(0, 1, 1u << k)); T(SRCX(0, 0));
        T(SRCX(2, k) | (rel ? 1u << 13 : 0u));
        if (rel) T(SRC(3, 0, 0, 0, 0, 0));
    }
    if (variant == 3) ins(39, 0);                                       /* endrep */
    if (variant == 4) { ins(5, 3); T(DST(0, 2, 15)); T(SRCX(0, 0)); T(SRCX(0, 0)); }   /* mul r2, r0, r0 */
    const unsigned rows[4] = {8, 9, 10, 11};
    for (unsigned k = 0; k < 4; k++) {
        if (variant == 6 && k == 1) continue;
        ins(9, 3);
        T(DST(6, 0, 1u << k) | (variant == 2 && k == 0 ? 1u << 20 : 0u));
        T(variant == 4 && k == 0 ? SRCX(0, 2) : SRCX(0, 1)); T(SRCX(2, rows[k]));
    }
    ins(36, 2); T(DST(0, 3, 7)); T(SRCX(1, 1));                    /* nrm r3.xyz, v1 (not in the slice) */
    if (variant == 5) {                                                 /* loop + ifc after the slice, writing r1 and o1 */
        ins(27, 2); T(SRCX(15, 0)); T(SRCX(7, 0));
        ins(41, 2); T(SRC(0, 3, 0, 0, 0, 0)); T(SRC(0, 1, 1, 1, 1, 1));
        ins(1, 2); T(DST(0, 1, 15)); T(SRCX(0, 3));
        ins(43, 0); ins(29, 0);
    }
    ins(1, 2); T(DST(6, 1, 15)); T(SRCX(0, 3));                    /* mov o1, r3 */
    T(0x0000FFFFu);
}
static void set_vs(uint32_t id, uint32_t addr, unsigned variant) {
    assemble(variant);
    sa2v_d3d_res *r = &d->res[id - 1];
    r->live = 1; r->kind = SA2V_T_VS; r->store = addr; r->aux = 4 * ntk; r->store_bytes = r->aux;
    memcpy(mem + addr, tk, 4 * ntk);
}
static void set_decl(uint8_t pos_type, uint16_t stream) {
    uint8_t el[24] = {0};
    uint16_t off = 0;
    memcpy(el + 0, &stream, 2); memcpy(el + 2, &off, 2); el[4] = pos_type; el[5] = 0; el[6] = 0; el[7] = 0;   /* POSITION0 */
    const uint16_t s0 = 0, o12 = 12; memcpy(el + 8, &s0, 2); memcpy(el + 10, &o12, 2); el[12] = 2; el[14] = 3;   /* NORMAL */
    const uint16_t end = 0xFF; memcpy(el + 16, &end, 2); el[20] = 17;
    memcpy(mem + A_DECL, el, sizeof el);
    sa2v_d3d_res *r = &d->res[ID_DECL - 1];
    r->live = 1; r->kind = SA2V_T_DECL; r->store = A_DECL; r->aux = sizeof el; r->store_bytes = sizeof el;
    d->res_gen++;   /* a new declaration object in the game (destroy + create): the id cache must not hold */
}

static uint32_t rng = 12345;
static float frand(float lo, float hi) { rng = rng * 1664525u + 1013904223u; return lo + (hi - lo) * (float)(rng >> 8) / 16777216.0f; }

/* camera: world = rotation about y + translation; view-projection = perspective looking down +z */
static float W[4][4], VP[4][4];
static void camera(void) {
    const float a = frand(0, 6.283f), c = cosf(a), s = sinf(a);
    const float tx = frand(-50, 50), ty = frand(-50, 50), tz = frand(-50, 50);
    const float w[4][4] = {{c, 0, s, tx}, {0, 1, 0, ty}, {-s, 0, c, tz}, {0, 0, 0, 1}};
    memcpy(W, w, sizeof W);
    const float f = 1.0f / tanf(frand(0.4f, 0.8f)), asp = 960.0f / 544.0f, zn = 1, zf = 3000;
    const float ex = frand(-20, 20), ey = frand(-20, 20), ez = frand(-200, -50);
    const float p[4][4] = {{f / asp, 0, 0, -ex * f / asp}, {0, f, 0, -ey * f}, {0, 0, zf / (zf - zn), -ez * zf / (zf - zn) - zn * zf / (zf - zn)}, {0, 0, 1, -ez}};
    memcpy(VP, p, sizeof VP);
    for (int r = 0; r < 4; r++) { memcpy(d->st.vsf[r], W[r], 16); memcpy(d->st.vsf[8 + r], VP[r], 16); }
}
/* the program's position in float32, in its operation order */
static void clip_pos(const float v[3], float o[4]) {
    const float r0[4] = {v[0] * 1.0f + 0.0f, v[1] * 1.0f + 0.0f, v[2] * 1.0f + 0.0f, v[0] * 0.0f + 1.0f};
    float r1[4];
    for (int k = 0; k < 4; k++) { float acc = r0[0] * W[k][0]; acc += r0[1] * W[k][1]; acc += r0[2] * W[k][2]; acc += r0[3] * W[k][3]; r1[k] = acc; }
    for (int k = 0; k < 4; k++) { float acc = r1[0] * VP[k][0]; acc += r1[1] * VP[k][1]; acc += r1[2] * VP[k][2]; acc += r1[3] * VP[k][3]; o[k] = acc; }
}
static int outside_one_plane(uint32_t nv, uint32_t first) {
    int all[5] = {1, 1, 1, 1, 1};
    for (uint32_t i = 0; i < nv; i++) {
        float v[3]; memcpy(v, mem + A_VB + 24u * (first + i), 12);
        float o[4]; clip_pos(v, o);
        if (!(o[3] + o[0] < 0)) all[0] = 0;
        if (!(o[3] - o[0] < 0)) all[1] = 0;
        if (!(o[3] + o[1] < 0)) all[2] = 0;
        if (!(o[3] - o[1] < 0)) all[3] = 0;
        if (!(o[3] < 0)) all[4] = 0;
    }
    return all[0] | all[1] | all[2] | all[3] | all[4];
}
static void put_tris(uint32_t first, uint32_t nv, const float c[3], float ext) {
    for (uint32_t i = 0; i < nv; i++) {
        const float v[3] = {c[0] + frand(-ext, ext), c[1] + frand(-ext, ext), c[2] + frand(-ext, ext)};
        memcpy(mem + A_VB + 24u * (first + i), v, 12);
    }
    d->res[ID_VB - 1].wgen++;   /* as m_BufUnlock does */
}
static void sink(const char *l) { printf("%s\n", l); }
static void reset_state(void) {
    d->st.rt[0] = ID_BB; d->st.vp.x = 0; d->st.vp.y = 0; d->st.vp.w = 960; d->st.vp.h = 544;
    d->st.vs = ID_VS; d->st.decl = ID_DECL;
    d->st.stream[0].vb = ID_VB; d->st.stream[0].offset = 0; d->st.stream[0].stride = 24; d->st.stream[0].freq = 1;
}

int main(void) {
    d = calloc(1, sizeof *d); rt = calloc(1, sizeof *rt); mem = calloc(1, 1u << 20);
    d->rt = rt; rt->mem = mem;
    sa2v_d3d_res *bb = &d->res[ID_BB - 1]; bb->live = 1; bb->kind = SA2V_T_SURFACE; bb->implicit = 1; bb->usage = 1; bb->w = 960; bb->h = 544;
    sa2v_d3d_res *r2 = &d->res[ID_RT2 - 1]; r2->live = 1; r2->kind = SA2V_T_SURFACE; r2->usage = 1; r2->w = 960; r2->h = 544;
    sa2v_d3d_res *vb = &d->res[ID_VB - 1]; vb->live = 1; vb->kind = SA2V_T_VB; vb->store = A_VB; vb->w = VB_BYTES; vb->store_bytes = VB_BYTES;
    set_vs(ID_VS, A_VS, 0); set_decl(2, 0); reset_state();

    /* 1. random cameras x random batches: every cull must be a float32 all-outside-one-plane batch */
    unsigned culled = 0, outside = 0, draws = 0, wrong = 0;
    for (int cam = 0; cam < 400; cam++) {
        camera();
        for (int b = 0; b < 50; b++) {
            const uint32_t first = (uint32_t)(b * 64), ntri = 1 + (uint32_t)(frand(0, 1) * 6);
            const float c[3] = {frand(-400, 400), frand(-400, 400), frand(-400, 400)};
            const int strip = b & 1;
            const uint32_t nv = strip ? ntri + 2 : 3 * ntri;
            put_tris(first, nv, c, frand(0.5f, 40.0f));
            const int cu = sa2v_cull_test(d, strip ? 5u : 4u, first, ntri);
            const int out = outside_one_plane(nv, first);
            draws++; culled += (unsigned)cu; outside += (unsigned)out;
            if (cu && !out) wrong++;
        }
    }
    CHECK(wrong == 0, "%u culled draws have a vertex inside every plane (float32)", wrong);
    CHECK(culled > draws / 10, "the cull found %u of %u draws (float32 all-outside: %u)", culled, draws, outside);
    CHECK(culled * 100u >= outside * 95u, "the cull is too conservative: %u culled of %u provably outside", culled, outside);
    printf("random: %u draws, %u culled, %u all-outside one plane in float32, %u wrong\n", draws, culled, outside, wrong);

    /* a batch far behind / above the camera, used for the refusal checks below (culled in the base state) */
    camera();
    float cam_far[3];
    { /* a point far behind the camera (the most negative clip w of 2000 random points) */
        float bw = 1e30f;
        for (int k = 0; k < 2000; k++) { float v[3] = {frand(-3000, 3000), frand(-3000, 3000), frand(-3000, 3000)}, o[4]; clip_pos(v, o); if (o[3] < bw) { bw = o[3]; memcpy(cam_far, v, 12); } }
    }
    put_tris(0, 6, cam_far, 1.0f);
    CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "the base far batch is culled");
    /* 2. refusals */
    CHECK(sa2v_cull_test(d, 1, 0, 6) == 0, "points are not culled");
    CHECK(sa2v_cull_test(d, 2, 0, 3) == 0, "lines are not culled");
    d->st.vp.w = 959; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "viewport narrower than the target"); reset_state();
    d->st.vp.x = 1; d->st.vp.w = 959; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "viewport offset"); reset_state();
    d->st.rt[0] = ID_RT2; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "a render-target texture surface"); reset_state();
    d->st.stream[0].freq = 2; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "instanced stream"); reset_state();
    d->st.vs = 0; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "no vertex shader"); reset_state();
    d->st.decl = 0; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "no declaration (FVF)"); reset_state();
    CHECK(sa2v_cull_test(d, 4, (VB_BYTES / 24) - 3, 2) == 0, "fetch past the buffer end");
    set_decl(1, 0); CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "FLOAT2 position");
    set_decl(2, 1); CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "position on stream 1");
    set_decl(2, 0); CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "back to culled");
    { float nanv = NAN; memcpy(mem + A_VB + 24 * 3 + 4, &nanv, 4); vb->wgen++; }
    CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "a NaN coordinate");
    put_tris(0, 6, cam_far, 1.0f); CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "re-culled after the Unlock generation");
    const char *vname[7] = {"base", "relative constant", "saturate", "inside rep", "non-affine", "flow control after", "o0.y unwritten"};
    for (unsigned v = 1; v <= 6; v++) {
        set_vs(ID_VS2, A_VS2, v); d->st.vs = ID_VS2; d->res_gen++;   /* a new program object under the id (the front end bumps res_gen at the destroy) */
        const int expect = v == 5;
        CHECK(sa2v_cull_test(d, 4, 0, 2) == expect, "program variant %s: %s", vname[v], expect ? "cullable" : "refused");
        reset_state();
    }
    /* 3. caches: the planes follow the constants, the box follows wgen, everything follows res_gen */
    CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "culled before the camera move");
    { float v[3]; memcpy(v, mem + A_VB, 12);
      /* move the world so the batch lands in front of the camera: translate it to the point that maps to the screen centre */
      float best[3] = {0}; float bd = 1e30f;
      for (int k = 0; k < 4000; k++) { float p[3] = {frand(-300, 300), frand(-300, 300), frand(-300, 300)}, q[4]; clip_pos(p, q);
        if (q[3] > 50 && fabsf(q[0]) < 0.1f * q[3] && fabsf(q[1]) < 0.1f * q[3] && q[3] < bd) { bd = q[3]; memcpy(best, p, 12); } }
      const float dx = best[0] - v[0], dy = best[1] - v[1], dz = best[2] - v[2];
      /* the constants move: the world translation by W * delta */
      for (int r = 0; r < 3; r++) d->st.vsf[r][3] += W[r][0] * dx + W[r][1] * dy + W[r][2] * dz;
      for (int r = 0; r < 3; r++) W[r][3] = d->st.vsf[r][3];
    }
    CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "drawn after the constants put it on screen");
    CHECK(!outside_one_plane(6, 0), "(the batch is on screen in float32)");
    for (int r = 0; r < 3; r++) d->st.vsf[r][3] = W[r][3] = 0;   /* world translation 0 */
    camera();
    put_tris(0, 6, cam_far, 1.0f);
    const int before = sa2v_cull_test(d, 4, 0, 2);
    CHECK(before == 1, "culled with the new camera");
    /* bytes changed without an Unlock must not be seen (the backend has the old ones); after an Unlock they are */
    { float best[3] = {0}; float bd = 1e30f;
      for (int k = 0; k < 4000; k++) { float p[3] = {frand(-300, 300), frand(-300, 300), frand(-300, 300)}, q[4]; clip_pos(p, q);
        if (q[3] > 50 && fabsf(q[0]) < 0.1f * q[3] && fabsf(q[1]) < 0.1f * q[3] && q[3] < bd) { bd = q[3]; memcpy(best, p, 12); } }
      const uint32_t g = vb->wgen;
      put_tris(0, 6, best, 1.0f); vb->wgen = g;   /* bytes written, no Unlock */
      CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "no Unlock: the box of the uploaded bytes is kept");
      vb->wgen++;
      CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "after the Unlock: drawn");
    }
    /* a program destroyed and another created under the same id: res_gen */
    put_tris(0, 6, cam_far, 1.0f);
    CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "culled (program 0)");
    set_vs(ID_VS, A_VS, 4); CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "stale analysis while res_gen holds (as the front end guarantees ids)");
    d->res_gen++; CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "re-analysed after res_gen: refused");
    set_vs(ID_VS, A_VS, 0); d->res_gen++;
    /* 4. verify mode (mdraw 12-12, cdw_cull=2): a would-cull draw is re-checked per vertex from the bytes and constants
     * as they are now and drawn anyway (test returns 0); correct culls count checked, not BAD; a box that no longer
     * matches the bytes (written without an Unlock) is reported BAD */
    {
        put_tris(0, 6, cam_far, 1.0f);
        CHECK(sa2v_cull_test(d, 4, 0, 2) == 1, "verify: culled with verify off");
        const uint32_t c0 = sa2v_cull_counts[9], b0 = sa2v_cull_counts[10];
        sa2v_cull_verify = 1;
        CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "verify: a would-cull draw is drawn");
        CHECK(sa2v_cull_counts[9] == c0 + 1 && sa2v_cull_counts[10] == b0, "verify: checked +1, BAD +0 (%u %u)", sa2v_cull_counts[9] - c0, sa2v_cull_counts[10] - b0);
        unsigned vchk = 0, vbad0 = sa2v_cull_counts[10];
        for (int cam = 0; cam < 100; cam++) {   /* random scenes: no correct cull is BAD */
            camera();
            for (int b = 0; b < 30; b++) {
                const uint32_t first = (uint32_t)(b * 64), ntri = 1 + (uint32_t)(frand(0, 1) * 6);
                const float c[3] = {frand(-400, 400), frand(-400, 400), frand(-400, 400)};
                put_tris(first, 3 * ntri, c, frand(0.5f, 40.0f));
                const uint32_t k0 = sa2v_cull_counts[9];
                CHECK(sa2v_cull_test(d, 4u, first, ntri) == 0, "verify: never skips");
                vchk += sa2v_cull_counts[9] - k0;
            }
        }
        CHECK(vchk > 100 && sa2v_cull_counts[10] == vbad0, "verify random: %u checked, %u BAD", vchk, sa2v_cull_counts[10] - vbad0);
        camera(); put_tris(0, 6, cam_far, 1.0f);
        float best[3] = {0}; float bd = 1e30f;
        for (int k = 0; k < 4000; k++) { float pp[3] = {frand(-300, 300), frand(-300, 300), frand(-300, 300)}, q[4]; clip_pos(pp, q);
          if (q[3] > 50 && fabsf(q[0]) < 0.1f * q[3] && fabsf(q[1]) < 0.1f * q[3] && q[3] < bd) { bd = q[3]; memcpy(best, pp, 12); } }
        CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "verify: far batch checked");
        const uint32_t g = vb->wgen, b1 = sa2v_cull_counts[10];
        put_tris(0, 6, best, 1.0f); vb->wgen = g;   /* bytes on screen, no Unlock: the cached box says outside */
        CHECK(sa2v_cull_test(d, 4, 0, 2) == 0, "verify: stale box drawn");
        CHECK(sa2v_cull_counts[10] == b1 + 1, "verify: a stale box is reported BAD (%u)", sa2v_cull_counts[10] - b1);
        vb->wgen++;
        sa2v_cull_verify = 0;
    }
    sa2v_cull_report(sink);
    printf("test_cull: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
