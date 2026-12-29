/* sa2v_ws_overlay.c: full-width 2D overlays in the "pillarboxed" events when their 4:3 bars are removed (widescreen=1).
 *
 * Problem (user, Vita, evidence/user_shots/2026-10-24-133400.png and -133409.png): in the opening intro (event 0x169: Sonic,
 * Tails ... with big names, light flares, coloured washes) the flare / wash / streak layer covers only the 4:3 centre; the
 * 3D models are wide. Cause (VERIFIED on the Mac, build/ovl notes in PROJECT_STATUS): the 14 pillarboxed events draw their
 * screen effect as ONE 2D quad (stride 24, z = -1, 2D VS 67664a33293a) spanning u = 0..640, v = 0..480 (the 640x480 2D
 * layer = the 4:3 area), textured with a 320x240 A8R8G8B8 texture, additive (SRCALPHA, ONE), drawn at the end of the frame;
 * then the game draws the two black pillarbox bars (u -E..0 and 640..640+E) over the strips. sa2v_widescreen.c removes the
 * bars (the 3D projection of those events is already full-width), which uncovered the strips: the effect stops at the 4:3
 * edge. In host frames 300..3300 of the intro this is the only full-width 2D quad (2583 frames, texture tex475).
 *
 * Fix: while an event plays (GameState [0x174B040] == 8) whose id ([0x1DB0FCC]) is one of the 14 pillarboxed ids
 * (sa2v_widescreen.c ws_expect; that table is cleared at run time, so the ids are repeated here), a 2D quad whose u range is
 * exactly 0..640 is stretched to -E..640+E (E = (r-1)*320, r = 1/vsf[104].w, as sa2v_hud.c): the whole effect layer then
 * fills the wide screen (texture coordinates unchanged = the 4:3 effect image stretched by r horizontally). Text, logos
 * and other sprites (narrower than 640) keep their 4:3-centred places. Other events (natively wide, e.g. event 0) and all
 * gameplay/menus are untouched. The mapping is idempotent (a stretched quad no longer spans exactly 0..640), so the host
 * harness may apply it in place (tools/profile/prof_glue.c SA2V_WIDESCREEN=1).
 *
 * Switch: sa2v_ws_overlay (set by poc/sa2v-vita/src/main.c when the widescreen table patch is applied). */
#include <stdint.h>
#include <string.h>
#include "sa2v_d3d9.h"

int sa2v_ws_overlay;

static const uint32_t ws_pillar_ids[14] = {0x15, 0x18, 0x19, 0x64, 0x65, 0x7E, 0x80, 0x81, 0xCB, 0xCD, 0xCE, 0x168, 0x169, 0x199};

int sa2v_ws_overlay_event(uint32_t gamestate, uint32_t event_id) {
    if (gamestate != 8u) return 0;
    for (int i = 0; i < 14; i++) if (ws_pillar_ids[i] == event_id) return 1;
    return 0;
}

/* d must be an UP draw; returns v, or scratch holding the stretched copy (scratch may equal v: in place). */
const void *sa2v_ws_overlay_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes,
                                   void *scratch, uint32_t scratch_bytes) {
    if (!d->up || d->indexed || !v || d->stride != 24 || bytes > scratch_bytes) return v;
    const uint32_t n = bytes / 24u;
    if (n < 3 || n > 8) return v;
    const float w = st->vsf[104][3];
    if (!(w > 0.2f && w < 0.999f)) return v;                 /* 2D VS constant: 1/r; r = 1 means a 4:3 screen */
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -2.0f)) return v;
    float umin = 1e9f, umax = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
        float x, z; memcpy(&x, p + i * 24u, 4); memcpy(&z, p + i * 24u + 8, 4);
        if (z != z0) return v;
        const float u = x / z0;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax;
    }
    if (umin < -0.5f || umin > 0.5f || umax < 639.5f || umax > 640.5f) return v;   /* exactly the 4:3 width */
    const float extra = (1.0f / w - 1.0f) * 320.0f, k = (640.0f + 2.0f * extra) / 640.0f;
    if (scratch != v) memcpy(scratch, v, bytes);
    uint8_t *o = (uint8_t *)scratch;
    for (uint32_t i = 0; i < n; i++) {
        float x; memcpy(&x, o + i * 24u, 4);
        const float u = (x / z0) * k - extra;
        x = u * z0; memcpy(o + i * 24u, &x, 4);
    }
    return scratch;
}

/* ---- ws_overlay_fit (default on; run.cfg ws_overlay_fit=0 = the linear stretch above): the effect layer lines up with the 3D.
 *
 * Problem (Jast playtest 2026-11-13, issue I2 "overlaid effects do not line up with Sonic and Shadow"): the 3D of the pillarboxed
 * events is Hor+ (sa2v_widescreen.c: projection y/x = 960/544, the 4:3 centre is the original view, the sides are extra), but
 * the stretch above widens the effect picture by r = 1/w (1.32 on the Vita) about the centre: a glow drawn at 4:3 offset d from
 * the centre lands at 1.32 d, up to 103 px (640-space) beside the character it belongs to; only the exact centre lines up.
 * Fix: a blended exact 4:3 quad (u 0..640, v 0..480) is redrawn as an 8-vertex strip of three panels: the inner panel u M..640-M
 * keeps its texture 1:1 at its 4:3 place (lines up with the Hor+ 3D), the two outer panels map the outer M of the picture onto
 * -E..M and 640-M..640+E (continuous, no edge smear; washes still fill the wide screen). Opaque quads (real FMV pictures) keep
 * the linear stretch (movies fill the screen, Jast 2026-11-12). Returns NULL when the draw does not qualify. */
int sa2v_ws_overlay_fit = 1;
#define WSO_M 80.0f   /* 640-space margin: inner 480 of 640 (75 %) exact; outer bands stretched (80 + E) / 80 = 2.3x on the Vita */
const void *sa2v_ws_overlay_fit_quad(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes,
                                     void *scratch, uint32_t scratch_bytes, sa2v_gfx_draw *out) {
    if (!sa2v_ws_overlay_fit || !d->up || d->indexed || !v || d->stride != 24 || scratch_bytes < 8u * 24u || scratch == v) return NULL;
    const uint32_t n = bytes / 24u;
    if (n < 4 || n > 6 || (d->prim != 4u && d->prim != 5u && d->prim != 6u)) return NULL;   /* list / strip / fan */
    if (!st->rs[27] || st->rs[20] == 1u) return NULL;               /* ALPHABLENDENABLE off or DESTBLEND ZERO: an opaque picture */
    const float w = st->vsf[104][3];
    if (!(w > 0.2f && w < 0.999f)) return NULL;
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    if (!(z0 <= -0.5f && z0 >= -2.0f)) return NULL;
    int c[4] = {-1, -1, -1, -1};                                     /* corners: 0 left-top 1 left-bottom 2 right-top 3 right-bottom */
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * 24u, 4); memcpy(&y, p + i * 24u + 4, 4); memcpy(&z, p + i * 24u + 8, 4);
        if (z != z0) return NULL;
        const float u = x / z0, vv = y / z0;
        const int r = u > 639.5f && u < 640.5f, l = u > -0.5f && u < 0.5f, b = vv > 479.5f && vv < 480.5f, t = vv > -0.5f && vv < 0.5f;
        if (!(l || r) || !(t || b)) return NULL;                     /* not a corner of the exact 4:3 screen rectangle */
        const int k = (r ? 2 : 0) + (b ? 1 : 0);
        if (c[k] < 0) c[k] = (int)i;
    }
    if (c[0] < 0 || c[1] < 0 || c[2] < 0 || c[3] < 0) return NULL;
    float tu[4], tv[4];
    for (int k = 0; k < 4; k++) { memcpy(&tu[k], p + c[k] * 24u + 16, 4); memcpy(&tv[k], p + c[k] * 24u + 20, 4); }
    if (tu[0] != tu[1] || tu[2] != tu[3] || tv[0] != tv[2] || tv[1] != tv[3]) return NULL;   /* texture not axis-aligned: leave it */
    const float extra = (1.0f / w - 1.0f) * 320.0f;
    const float cu[4] = {-extra, WSO_M, 640.0f - WSO_M, 640.0f + extra};            /* screen columns (640 space) */
    const float cf[4] = {0.0f, WSO_M / 640.0f, 1.0f - WSO_M / 640.0f, 1.0f};        /* picture fraction shown at each column */
    /* winding: the first output triangle (col0 top, col0 bottom, col1 top) takes the sign of the game's first triangle */
    float ax, ay, bx, by, qx, qy;
    memcpy(&ax, p, 4); memcpy(&ay, p + 4, 4); memcpy(&bx, p + 24, 4); memcpy(&by, p + 28, 4); memcpy(&qx, p + 48, 4); memcpy(&qy, p + 52, 4);
    const float s_in = (bx - ax) * (qy - ay) - (by - ay) * (qx - ax);
    const float s_out = -(480.0f * z0) * ((WSO_M + extra) * z0);   /* (b-a) = (0, 480 z0), (q-a) = ((M+E) z0, 0): always < 0 */
    const int swap = (s_in > 0.0f) != (s_out > 0.0f);
    uint8_t *o = (uint8_t *)scratch;
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 2; row++) {
            const int bottom = swap ? !row : row;
            const uint8_t *L = p + c[bottom] * 24u, *R = p + c[2 + bottom] * 24u;
            uint8_t *q = o + (uint32_t)(col * 2 + row) * 24u;
            const float f = cf[col];
            memcpy(q, L, 24);
            const float x = cu[col] * z0; memcpy(q, &x, 4);
            const float u = tu[0] + (tu[2] - tu[0]) * f; memcpy(q + 16, &u, 4);
            for (int ch = 0; ch < 4; ch++)                           /* D3DCOLOR at +12, per channel */
                q[12 + ch] = (uint8_t)((float)L[12 + ch] + ((float)R[12 + ch] - (float)L[12 + ch]) * f + 0.5f);
        }
    }
    *out = *d; out->prim = 5u; out->prim_count = 6u; out->vertices = 8u;
    return scratch;
}

/* ---- movie_stretch (run.cfg movie_stretch=1; branch video-fix): the event / intro movie is drawn as one 4:3 quad (u 0..640, v 0..480 of the 2D layer) in the centre of the
 * 16:9 screen. While a movie plays (sa2v_d3d9.c: event movie task [0x1AEDE10], native player, or GameState 8) such a quad is widened to the whole screen width like the
 * effect quads above (E = (1/w - 1) * 320 per side; the picture is stretched horizontally by 1/w, no bars). Anything that is not the full 4:3 span is left alone.
 * 2026-11-13 (third report, rel43: e0411_m.sfd, the Dark story FMV, still pillarboxed although the gate passes; host intro quad VERIFIED exact 0..640 x 0..480 z -1):
 * the old diagnostics logged only the first 60 2D quads of a boot, which the boot intro (op360us) always used up, so the failing story-FMV quads were never seen.
 * Now (a) the edges may be off by up to 1.5 units (the event system's own 2D quads use +1 offsets: its pillar bars are u 641..744.5, v 1..481) and the quad's own
 * edges are mapped to -E..640+E, (b) the 2D depth window is -8..-0.01 (was -2..-0.5), and (c) every movie (sa2v_movie_stretch_new_movie, called at each native
 * movie start) gets its own log budget in ux0:data/sa2v/movstretch.txt with the decision for each candidate ("STRETCH" or the check that rejected it). */
#include <stdio.h>
int sa2v_movie_stretch = 1;   /* always on (Jast 2026-11-12): movies fill the 16:9 screen; not configurable */
static void movstretch_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
const char *sa2v_movstretch_log_path = "ux0:data/sa2v/movstretch.txt";   /* host tests point it elsewhere (NULL: no log) */
/* Movie-start stutter (Jast 2026-11-13, "can stutter a tiny bit at the start"): this log used to fopen/append/fclose the SD card for each of up to 34 lines per
 * movie, on the render path, in the first frames of the movie. VERIFIED (playtest-1113g/f TICK frame counts): the game thread stalls right at every movie start
 * (e0411: 5 and 7 frames in the 0.5 s interval of the start instead of 30, then 12 and 10-20 frames in the next two intervals; intro: 2). On the Vita the lines
 * are now queued in memory (sa2v_movstretch_defer, default on there) and written by the app's tick thread (sa2v_movstretch_flush); the host keeps writing at once. */
#if defined(__arm__)
int sa2v_movstretch_defer = 1;
#else
int sa2v_movstretch_defer = 0;
#endif
#define MS_QBYTES 8192u
static char ms_q[MS_QBYTES]; static uint32_t ms_qn, ms_qdrop; static volatile int ms_qlock;
/* try-lock only (a spinning waiter of a higher priority could starve the holder on the same core): a busy lock drops the line / retries the flush at the next tick */
static int ms_qtry(void) { return !__atomic_exchange_n(&ms_qlock, 1, __ATOMIC_ACQUIRE); }
static void ms_qrelease(void) { __atomic_store_n(&ms_qlock, 0, __ATOMIC_RELEASE); }
void sa2v_movstretch_flush(void) {   /* any thread except the one drawing: appends the queued lines to the log file */
    static char tmp[MS_QBYTES + 64]; uint32_t n, dropped;
    if (!ms_qtry()) return;
    n = ms_qn; dropped = ms_qdrop; memcpy(tmp, ms_q, n); ms_qn = 0; ms_qdrop = 0; ms_qrelease();
    if (!n && !dropped) return;
    if (dropped) n += (uint32_t)snprintf(tmp + n, 64, "(%u log lines did not fit the queue)\n", dropped);
    if (!sa2v_movstretch_log_path) return;
    FILE *f = fopen(sa2v_movstretch_log_path, "a"); if (!f) return;
    fwrite(tmp, 1, n, f); fclose(f);
}
static void movstretch_log(const char *fmt, ...) {
    if (!sa2v_movstretch_log_path) return;
    char line[320]; va_list ap; va_start(ap, fmt); int n = vsnprintf(line, sizeof line - 1, fmt, ap); va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    if (sa2v_movstretch_defer) {
        if (!ms_qtry()) { __atomic_add_fetch(&ms_qdrop, 1, __ATOMIC_RELAXED); return; }
        if (ms_qn + (uint32_t)n <= MS_QBYTES) { memcpy(ms_q + ms_qn, line, (size_t)n); ms_qn += (uint32_t)n; } else ms_qdrop++;
        ms_qrelease(); return;
    }
    FILE *f = fopen(sa2v_movstretch_log_path, "a"); if (!f) return;
    fwrite(line, 1, (size_t)n, f); fclose(f);
}
static unsigned ms_movie, ms_lines, ms_vb_lines, ms_calls, ms_done, ms_vb;          /* movie number (one per native movie start) and log lines used for it */
#define MS_LINES_PER_MOVIE 24u
void sa2v_movie_stretch_new_movie(const char *name) {
    if (ms_movie && ms_movie <= 64u) movstretch_log("movie %u end: UP candidates %u, stretched %u, small VB draws %u", ms_movie, ms_calls, ms_done, ms_vb);
    ms_movie++; ms_lines = 0; ms_vb_lines = 0; ms_calls = ms_done = ms_vb = 0;
    if (ms_movie <= 64u) movstretch_log("movie %u start %s", ms_movie, name ? name : "?");
}
/* the 2D-layer depth window (constant z): movie / fade / effect quads are at -1; world quads seen while movies play were at +34..+2487 and -1105..-2301 */
/* e0411 (the Dark story FMV) draws its exact 640x480 frame at z -10000 (Vita log 2026-11-13: 'z outside the 2D window'); the full-layer check keeps world quads out */
static int ms_2d_depth(float z) { return z <= -0.01f && z >= -10001.0f; }
const void *sa2v_movie_stretch_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes) {
    if (!d->up || d->indexed || !v || d->stride < 12 || bytes > scratch_bytes) return v;
    const uint32_t stride = d->stride, n = bytes / stride;
    if (n < 3 || n > 8) return v;
    ms_calls++;
    if (ms_calls == 300u || ms_calls == 3000u) movstretch_log("movie %u: %u UP candidates so far, stretched %u, small VB draws %u", ms_movie, ms_calls, ms_done, ms_vb);
    const uint8_t *p = (const uint8_t *)v;
    float z0; memcpy(&z0, p + 8, 4);
    float umin = 1e9f, umax = -1e9f, vmin = 1e9f, vmax = -1e9f; int constz = 1;
    for (uint32_t i = 0; i < n; i++) {
        float x, y, z; memcpy(&x, p + i * stride, 4); memcpy(&y, p + i * stride + 4, 4); memcpy(&z, p + i * stride + 8, 4);
        if (z != z0) constz = 0;
        const float zz = (z0 != 0.0f) ? z0 : 1.0f, u = x / zz, vv = y / zz;
        umin = u < umin ? u : umin; umax = u > umax ? u : umax; vmin = vv < vmin ? vv : vmin; vmax = vv > vmax ? vv : vmax;
    }
    const float w = st->vsf[104][3];
    const char *why = NULL;
    if (!constz) why = "z not constant";
    else if (!ms_2d_depth(z0)) why = "z outside the 2D window";
    else if (!(w > 0.2f && w < 0.999f)) why = "vsf104.w not a 16:9 2D scale";
    else if (umin < -1.5f || umin > 1.5f || umax < 638.5f || umax > 641.5f || vmin < -1.5f || vmin > 1.5f || vmax < 478.5f || vmax > 481.5f) why = "not the full 640x480 layer";
    /* log only quads that could be the picture (u span > 300, or at a 2D depth), per movie */
    if (ms_lines < MS_LINES_PER_MOVIE && (umax - umin > 300.0f || (constz && ms_2d_depth(z0)))) {
        ms_lines++;
        movstretch_log("movie %u: quad prim %u stride %u n %u z0 %g%s u %g..%g v %g..%g vsf104.w %g tex0 %#x -> %s", ms_movie, d->prim, stride, n, z0,
                       constz ? "" : " (varies)", umin, umax, vmin, vmax, w, st->tex[0], why ? why : "STRETCH");
    }
    if (why) return v;
    /* the quad's own edges -> -E .. 640+E (an exact 0..640 quad: the old mapping u * k - E) */
    const float extra = (1.0f / w - 1.0f) * 320.0f, k = (640.0f + 2.0f * extra) / (umax - umin);
    ms_done++;
    if (scratch != v) memcpy(scratch, v, bytes);
    uint8_t *o = (uint8_t *)scratch;
    for (uint32_t i = 0; i < n; i++) { float x; memcpy(&x, o + i * stride, 4); const float u = (x / z0 - umin) * k - extra; x = u * z0; memcpy(o + i * stride, &x, 4); }
    return scratch;
}
/* diagnostics for the case the UP path never sees: a small vertex-buffer draw while a native movie plays (sa2v_d3d9.c m_DrawPrimitive) */
void sa2v_movie_stretch_note_vb(uint32_t prim, uint32_t start, uint32_t count, uint32_t stride, uint32_t tex0) {
    ms_vb++;
    if (ms_vb_lines < 8u) {   /* its own budget: 3D events draw many small vertex-buffer quads */
        ms_vb_lines++;
        movstretch_log("movie %u: VB draw prim %u start %u count %u stride %u tex0 %#x (vertex-buffer path: not stretched)", ms_movie, prim, start, count, stride, tex0);
    }
}
