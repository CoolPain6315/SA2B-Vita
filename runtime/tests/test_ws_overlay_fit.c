/* test_ws_overlay_fit.c: host unit test of sa2v_ws_overlay_fit_quad (runtime/d3d9/sa2v_ws_overlay.c).
 * The intro effect quad (stride 24: x y z colour u v, x = u_screen * z) must become a 3-panel strip whose inner panel keeps the
 * picture 1:1 at its 4:3 place (a point of the picture at 4:3 position X lands at X, as the Hor+ 3D does), the outer panels
 * reach -E..640+E, winding kept, opaque / non-4:3 / rotated quads refused. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "sa2v_d3d9.h"

extern int sa2v_ws_overlay_fit;
const void *sa2v_ws_overlay_fit_quad(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes,
                                     void *scratch, uint32_t scratch_bytes, sa2v_gfx_draw *out);
const void *sa2v_ws_overlay_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes,
                                   void *scratch, uint32_t scratch_bytes);
static int failed, checks;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) (fabsf((float)(a) - (float)(b)) <= (e))

static void vtx(uint8_t *p, float u, float v, float z, uint32_t col, float tu, float tv) {
    const float x = u * z, y = v * z; memcpy(p, &x, 4); memcpy(p + 4, &y, 4); memcpy(p + 8, &z, 4); memcpy(p + 12, &col, 4);
    memcpy(p + 16, &tu, 4); memcpy(p + 20, &tv, 4);
}
static float rf(const uint8_t *p, int off) { float f; memcpy(&f, p + off, 4); return f; }
static float cross(const uint8_t *a, const uint8_t *b, const uint8_t *c) {
    return (rf(b, 0) - rf(a, 0)) * (rf(c, 4) - rf(a, 4)) - (rf(b, 4) - rf(a, 4)) * (rf(c, 0) - rf(a, 0));
}
/* where on screen (640 space) the picture fraction f is shown, from the output strip (top row vertices 0,2,4,6) */
static float screen_of(const uint8_t *o, float tu0, float tu1, float f) {
    const float t = tu0 + (tu1 - tu0) * f;
    for (int c = 0; c < 3; c++) {
        const float ta = rf(o + c * 48, 16), tb = rf(o + (c + 1) * 48, 16);
        if (t >= ta && t <= tb) {
            const float ua = rf(o + c * 48, 0) / rf(o + c * 48, 8), ub = rf(o + (c + 1) * 48, 0) / rf(o + (c + 1) * 48, 8);
            return ua + (ub - ua) * (t - ta) / (tb - ta);
        }
    }
    return -1e9f;
}

int main(void) {
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    const float w = (544.0f * 4.0f / 3.0f) / 960.0f, E = (1.0f / w - 1.0f) * 320.0f;   /* Vita 960x544: E = 103.5 */
    st.vsf[104][3] = w; st.rs[27] = 1; st.rs[19] = 5; st.rs[20] = 2;            /* additive: SRCALPHA, ONE */
    const float z = -1.0f, tu0 = 0.0f, tu1 = 320.0f / 512.0f;                     /* a 320-wide picture in a 512 texture */
    uint8_t q[4 * 24], o[8 * 24];
    vtx(q, 0, 0, z, 0x80FFFFFFu, tu0, 0); vtx(q + 24, 640, 0, z, 0x80FFFFFFu, tu1, 0);    /* strip: LT RT LB RB */
    vtx(q + 48, 0, 480, z, 0x80FFFFFFu, tu0, 0.9375f); vtx(q + 72, 640, 480, z, 0x80FFFFFFu, tu1, 0.9375f);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1; d.prim = 5; d.prim_count = 2; d.vertices = 4; d.stride = 24;
    sa2v_gfx_draw out;
    const void *r = sa2v_ws_overlay_fit_quad(&st, &d, q, sizeof q, o, sizeof o, &out);
    CHECK(r == o);
    CHECK(out.prim == 5 && out.prim_count == 6 && out.vertices == 8 && out.stride == 24);
    /* outer edges reach the wide screen */
    CHECK(NEAR(rf(o, 0) / rf(o, 8), -E, 0.01f)); CHECK(NEAR(rf(o + 7 * 24, 0) / rf(o + 7 * 24, 8), 640.0f + E, 0.01f));
    CHECK(NEAR(rf(o, 16), tu0, 1e-6f)); CHECK(NEAR(rf(o + 7 * 24, 16), tu1, 1e-6f));
    /* inner 75 %: the picture is 1:1 at its 4:3 place (lines up with the Hor+ 3D) */
    int inner_ok = 1;
    for (int i = 0; i <= 100; i++) {
        const float X = 80.0f + 480.0f * (float)i / 100.0f;
        if (!NEAR(screen_of(o, tu0, tu1, X / 640.0f), X, 0.02f)) inner_ok = 0;
    }
    CHECK(inner_ok);
    /* the old linear stretch put a glow at 4:3 x = 160 (Sonic's side) 52 px away; now 0 */
    CHECK(NEAR(screen_of(o, tu0, tu1, 160.0f / 640.0f), 160.0f, 0.02f));
    { uint8_t lin[4 * 24]; sa2v_ws_overlay_adjust(&st, &d, q, sizeof q, lin, sizeof lin);
      const float u160 = (rf(lin, 0) / z) + (rf(lin + 24, 0) / z - rf(lin, 0) / z) * 0.25f;
      CHECK(fabsf(u160 - 160.0f) > 40.0f); }
    /* continuous: the outer panels map monotonically, rows alternate top/bottom, v kept */
    CHECK(NEAR(screen_of(o, tu0, tu1, 0.0f), -E, 0.01f)); CHECK(NEAR(screen_of(o, tu0, tu1, 1.0f), 640.0f + E, 0.01f));
    { int rows_ok = 1;   /* each column: one top (v 0, tv 0) and one bottom (v 480, tv 0.9375) vertex, either order */
      for (int c = 0; c < 4; c++) {
          const uint8_t *a = o + c * 48, *b = a + 24;
          const float va = rf(a, 4) / z, vb = rf(b, 4) / z;
          if (!(NEAR(va + vb, 480.0f, 0.01f) && NEAR(fabsf(va - vb), 480.0f, 0.01f))) rows_ok = 0;
          if (!NEAR(rf(a, 20), va > 240.0f ? 0.9375f : 0.0f, 1e-6f) || !NEAR(rf(b, 20), vb > 240.0f ? 0.9375f : 0.0f, 1e-6f)) rows_ok = 0;
          if (c && (NEAR(rf(a, 4), rf(a - 48, 4), 0.01f) == 0)) rows_ok = 0;   /* same row order in every column */
      }
      CHECK(rows_ok); }
    /* winding of the first output triangle = the game's first triangle */
    CHECK((cross(q, q + 24, q + 48) > 0) == (cross(o, o + 24, o + 48) > 0));
    /* the other winding (strip LT LB RT RB) is matched too */
    { uint8_t q2[4 * 24]; memcpy(q2, q, 24); memcpy(q2 + 24, q + 48, 24); memcpy(q2 + 48, q + 24, 24); memcpy(q2 + 72, q + 72, 24);
      CHECK(sa2v_ws_overlay_fit_quad(&st, &d, q2, sizeof q2, o, sizeof o, &out) == o);
      CHECK((cross(q2, q2 + 24, q2 + 48) > 0) == (cross(o, o + 24, o + 48) > 0)); }
    /* colour gradient is interpolated per channel */
    { uint8_t q3[4 * 24]; memcpy(q3, q, sizeof q3); uint32_t black = 0xFF000000u, white = 0xFFFFFFFFu;
      memcpy(q3 + 12, &black, 4); memcpy(q3 + 48 + 12, &black, 4); memcpy(q3 + 24 + 12, &white, 4); memcpy(q3 + 72 + 12, &white, 4);
      CHECK(sa2v_ws_overlay_fit_quad(&st, &d, q3, sizeof q3, o, sizeof o, &out) == o);
      CHECK(o[12] == 0 && o[7 * 24 + 12] == 255 && o[2 * 24 + 12] >= 31 && o[2 * 24 + 12] <= 33); }
    /* refusals */
    { sa2v_gfx_state op = st; op.rs[27] = 0; CHECK(!sa2v_ws_overlay_fit_quad(&op, &d, q, sizeof q, o, sizeof o, &out)); }   /* opaque FMV */
    { sa2v_gfx_state op = st; op.rs[20] = 1; CHECK(!sa2v_ws_overlay_fit_quad(&op, &d, q, sizeof q, o, sizeof o, &out)); }   /* DESTBLEND ZERO */
    { sa2v_gfx_state s4 = st; s4.vsf[104][3] = 1.0f; CHECK(!sa2v_ws_overlay_fit_quad(&s4, &d, q, sizeof q, o, sizeof o, &out)); }   /* 4:3 screen */
    { uint8_t q4[4 * 24]; memcpy(q4, q, sizeof q4); vtx(q4 + 24, 600, 0, z, 0x80FFFFFFu, tu1, 0);                      /* sprite, not 4:3 span */
      CHECK(!sa2v_ws_overlay_fit_quad(&st, &d, q4, sizeof q4, o, sizeof o, &out)); }
    { uint8_t q5[4 * 24]; memcpy(q5, q, sizeof q5); vtx(q5 + 48, 0, 480, z, 0x80FFFFFFu, 0.1f, 0.9375f);               /* rotated texture */
      CHECK(!sa2v_ws_overlay_fit_quad(&st, &d, q5, sizeof q5, o, sizeof o, &out)); }
    { sa2v_gfx_draw di = d; di.indexed = 1; CHECK(!sa2v_ws_overlay_fit_quad(&st, &di, q, sizeof q, o, sizeof o, &out)); }
    CHECK(!sa2v_ws_overlay_fit_quad(&st, &d, q, sizeof q, (void *)q, sizeof q, &out));                                  /* no in-place */
    sa2v_ws_overlay_fit = 0; CHECK(!sa2v_ws_overlay_fit_quad(&st, &d, q, sizeof q, o, sizeof o, &out)); sa2v_ws_overlay_fit = 1;
    /* triangle list of 6 (two triangles) is accepted */
    { uint8_t q6[6 * 24]; memcpy(q6, q, 72); memcpy(q6 + 72, q + 24, 24); memcpy(q6 + 96, q + 72, 24); memcpy(q6 + 120, q + 48, 24);
      sa2v_gfx_draw dl = d; dl.prim = 4; dl.vertices = 6; CHECK(sa2v_ws_overlay_fit_quad(&st, &dl, q6, sizeof q6, o, sizeof o, &out) == o); }
    printf("test_ws_overlay_fit: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
