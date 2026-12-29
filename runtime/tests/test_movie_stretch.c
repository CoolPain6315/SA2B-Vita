/* test_movie_stretch.c: host checks of the movie stretch (d3d9/sa2v_ws_overlay.c sa2v_movie_stretch_adjust).
 * Quads are stride 24 (x, y, z, colour, u, v), z = -1, as the host intro recording shows (2026-11-13: op360us quad u 0..640 v 0..480,
 * raw x 0..-640, vsf[104].w 0.755556 on 960x544). Checks: the exact 4:3 quad fills -E..640+E; a quad with the event system's +1 offsets
 * (1..641 x 1..481) does too; narrower sprites, world quads, w = 1 and a second pass are left alone; the decision lines reach the log. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include "sa2v_d3d9.h"

const void *sa2v_movie_stretch_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes);
void sa2v_movie_stretch_new_movie(const char *name);
extern const char *sa2v_movstretch_log_path;
extern int sa2v_movstretch_defer;
void sa2v_movstretch_flush(void);

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void quad(float *q, float u0, float u1, float v0, float v1, float z) {   /* triangle fan, 4 vertices, 6 floats each */
    const float us[4] = {u0, u1, u1, u0}, vs[4] = {v0, v0, v1, v1};
    for (int i = 0; i < 4; i++) { q[6 * i] = us[i] * z; q[6 * i + 1] = vs[i] * z; q[6 * i + 2] = z; q[6 * i + 3] = 0; q[6 * i + 4] = (float)(i == 1 || i == 2); q[6 * i + 5] = (float)(i >= 2); }
}
static void urange(const float *q, float z, float *lo, float *hi) {
    *lo = 1e9f; *hi = -1e9f;
    for (int i = 0; i < 4; i++) { const float u = q[6 * i] / z; *lo = u < *lo ? u : *lo; *hi = u > *hi ? u : *hi; }
}

int main(void) {
    char logp[] = "/tmp/test_movie_stretch_XXXXXX"; int fd = mkstemp(logp); CHECK(fd >= 0); sa2v_movstretch_log_path = logp;
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    const float w = 0.755556f, E = (1.0f / w - 1.0f) * 320.0f;   /* 103.53 */
    st.vsf[104][3] = w; st.tex[0] = 0x1db;
    sa2v_gfx_draw d; memset(&d, 0, sizeof d); d.up = 1; d.stride = 24; d.prim = 6; d.vertices = 4; d.prim_count = 2;
    float q[24], s[24]; float lo, hi; const void *r;

    sa2v_movie_stretch_new_movie("e0411_m.sfd");
    quad(q, 0, 640, 0, 480, -1.0f);                                     /* the exact 4:3 picture */
    r = sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s);
    CHECK(r == s); urange(s, -1.0f, &lo, &hi); CHECK(fabsf(lo + E) < 0.01f && fabsf(hi - (640.0f + E)) < 0.01f);
    CHECK(s[2] == -1.0f && s[1] == q[1] && s[4] == q[4]);              /* z, y and texture coordinates unchanged */
    memcpy(q, s, sizeof q);                                              /* a second pass (the effect-quad mover runs after it) leaves it alone */
    CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q);

    quad(q, 1, 641, 1, 481, -1.0f);                                     /* the event system's +1 offsets (its pillar bars are 641..744.5 x 1..481) */
    r = sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s);
    CHECK(r == s); urange(s, -1.0f, &lo, &hi); CHECK(fabsf(lo + E) < 0.01f && fabsf(hi - (640.0f + E)) < 0.01f);

    quad(q, 0, 640, 0, 480, -0.25f);                                    /* the same picture at another 2D depth */
    r = sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s);
    CHECK(r == s); urange(s, -0.25f, &lo, &hi); CHECK(fabsf(lo + E) < 0.01f && fabsf(hi - (640.0f + E)) < 0.01f);

    quad(q, 0, 640, 0, 480, -10000.0f);                                 /* e0411 (Dark story FMV): the frame is drawn at z -10000 */
    r = sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s);
    CHECK(r == s); urange(s, -10000.0f, &lo, &hi); CHECK(fabsf(lo + E) < 0.01f && fabsf(hi - (640.0f + E)) < 0.01f);

    quad(q, 37.6667f, 631, 222.667f, 262.667f, -1.0f);                  /* a subtitle / logo strip: untouched */
    CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q);
    quad(q, 0, 640, 0, 480, 34.0f);                                     /* a world quad (positive depth): untouched */
    CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q);
    quad(q, 0, 640, 0, 470, -1.0f);                                     /* not the full height: untouched */
    CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q);
    st.vsf[104][3] = 1.0f; quad(q, 0, 640, 0, 480, -1.0f);              /* a 4:3 screen: nothing to widen */
    CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q);
    st.vsf[104][3] = w;
    d.indexed = 1; CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == q); d.indexed = 0;   /* indexed: the caller passes a non-indexed copy */

    /* the log: one start line and a decision per candidate, a fresh budget per movie */
    FILE *f = fopen(logp, "r"); char buf[8192]; size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0; buf[n] = 0; if (f) fclose(f);
    CHECK(strstr(buf, "movie 1 start e0411_m.sfd") != NULL);
    CHECK(strstr(buf, "-> STRETCH") != NULL);
    CHECK(strstr(buf, "-> z outside the 2D window") != NULL);
    CHECK(strstr(buf, "-> not the full 640x480 layer") != NULL);
    CHECK(strstr(buf, "-> vsf104.w not a 16:9 2D scale") != NULL);
    /* Deferred log (the Vita default; the movie start used to stall the render path on one SD open/append/close per line): nothing reaches the file
     * until sa2v_movstretch_flush, then every queued line arrives once and in order; overflow is counted, not written one by one */
    unlink(logp);
    sa2v_movstretch_defer = 1;
    sa2v_movie_stretch_new_movie("e0420_m.sfd");
    quad(q, 0, 640, 0, 480, -1.0f); CHECK(sa2v_movie_stretch_adjust(&st, &d, q, sizeof q, s, sizeof s) == s);
    CHECK(access(logp, F_OK) != 0);                                      /* not even created yet: no SD access on the drawing thread */
    sa2v_movstretch_flush();
    f = fopen(logp, "r"); n = f ? fread(buf, 1, sizeof buf - 1, f) : 0; buf[n] = 0; if (f) fclose(f);
    CHECK(strstr(buf, "movie 1 end:") != NULL);                          /* the end line of the previous movie, then ... */
    CHECK(strstr(buf, "movie 2 start e0420_m.sfd") != NULL);
    CHECK(strstr(buf, "movie 2: quad") != NULL && strstr(buf, "-> STRETCH") != NULL);
    CHECK(strstr(buf, "movie 1 end:") < strstr(buf, "movie 2 start"));
    sa2v_movstretch_flush();                                             /* a second flush with nothing queued writes nothing */
    f = fopen(logp, "r"); const size_t n2 = f ? fread(buf, 1, sizeof buf - 1, f) : 0; if (f) fclose(f);
    CHECK(n2 == n);
    { char longname[201]; memset(longname, 'x', 200); longname[200] = 0;
      for (int i = 0; i < 60; i++) sa2v_movie_stretch_new_movie(longname); }   /* ~14 KB of lines: more than the 8 KB queue holds */
    sa2v_movstretch_flush();
    { static char big[20000]; f = fopen(logp, "r"); const size_t nb = f ? fread(big, 1, sizeof big - 1, f) : 0; big[nb] = 0; if (f) fclose(f);
      CHECK(strstr(big, "log lines did not fit the queue") != NULL); }
    sa2v_movstretch_defer = 0;
    unlink(logp);
    if (fails) { fprintf(stderr, "test_movie_stretch: %d FAILED\n", fails); return 1; }
    printf("test_movie_stretch: all checks passed\n");
    return 0;
}
