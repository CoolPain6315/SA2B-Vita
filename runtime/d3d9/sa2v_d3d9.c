/* Direct3D 9 front end: COM objects, state shadow, resources. See sa2v_d3d9.h.
 *
 * Method tables (slot, argument count, name) and the resource/lock/reference rules follow OpenSA2's runtime/sa2_d3d9.c
 * (GPL-3.0, (C) 2026 kittycache), whose argument counts were checked against the image's call sites. Every slot of every
 * table is named with its count; a slot without a handler traps by name (a guessed pop would drift the guest stack).
 *
 * Reference model (Direct3D 9's): a returned resource has one reference; the device holds a reference on every bound
 * resource (SetTexture, SetStreamSource, ...), so a Release of a bound resource does not free it; a texture level's
 * surface forwards AddRef/Release to its texture; the device's implicit render target and depth buffer start at zero and
 * are never freed by a Release.
 */
#include "sa2v_d3d9.h"
extern void sa2v_vj_flush_pub(void) __attribute__((weak));
static inline void sa2v_d3d9_fill_wait(const sa2v_gfx_fill *f, uint32_t tk) {
    if (f->wait) {
        if (&sa2v_vj_flush_pub) sa2v_vj_flush_pub();
        f->wait(tk);
    }
}
extern int sa2v_hud_corners;
/* G1 City Escape posters (27 Oct 2026): POSTERM quads are 4-vertex stride-24 UP quads at local z -0.5, which the HUD
 * mover's 2D test (z in -2..-0.5, all equal) took for screen sprites: u = x/z put a 9x12 poster at u +-18, v +-24 = the
 * top-left HUD band, so every poster smaller than ~60 half-width slid one HUD delta along its wall (dx = du*z0 = +18,
 * dy = +11 local units) and stuck out past wall ends (user shots 2026-10-27-063226 / 063102). The host harness runs
 * with hud_corners=0, so only the Vita showed it. Real 2D sprites are drawn with the game's 2D matrix, which has no
 * translation (host frame 439: c0 (-0.002,0,0.7,0) c1 (0,0.002,-0.525,0) c2 (0,0,1,0)); world quads carry the
 * modelview's translation (posters: 507 / 64 / -568). 1 = move only quads whose c0-c2 have no translation; 0 = old. */
int sa2v_hud_need_2d = 1;
static inline int d3d9_2d_matrix(const sa2v_gfx_state *s) {
    return !(__builtin_fabsf(s->vsf[0][3]) > 1e-3f || __builtin_fabsf(s->vsf[1][3]) > 1e-3f || __builtin_fabsf(s->vsf[2][3]) > 1e-3f);
}
int sa2v_hud_gameplay(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture);
int sa2v_hud_gameplay_draw(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture, uint32_t stride, uint32_t bytes, float z);
const void *sa2v_hud_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame, void *scratch, uint32_t scratch_bytes);
int sa2v_hud_row_candidate_state(const void *v, uint32_t stride, uint32_t bytes, uint16_t state);
const void *sa2v_hud_adjust_state(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame, uint16_t state, void *scratch, uint32_t scratch_bytes);
const void *sa2v_hud_chao(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int32_t area, uint16_t state, void *scratch, uint32_t scratch_bytes);
const void *sa2v_hud_chao_race_block(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int per_vertex, void *scratch, uint32_t scratch_bytes);   /* H1 bit 2 (sa2v_hud.c) */
void sa2v_hud_chao_race_probe2(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int path, int m2d, int moved);   /* TEST ONLY */
extern int sa2v_hud_chao_race;
const void *sa2v_hud_chao_menu(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes);
int sa2v_hud_row_candidate(const void *v, uint32_t stride, uint32_t bytes);   /* pickup row sprite whatever the matrix */
extern int sa2v_hud_dump;   /* run.cfg hud_dump=1 (TEST ONLY): sa2v_hud.c diagnostics */
void sa2v_hud_dump_gate_miss(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes);
extern int sa2v_ws_overlay;   /* sa2v_ws_overlay.c: full-width effect layer in pillarboxed events (widescreen=1) */
extern int sa2v_movie_stretch;   /* movie_stretch=1: the movie quad fills the screen width (sa2v_ws_overlay.c) */
const void *sa2v_movie_stretch_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes);
int sa2v_ws_overlay_event(uint32_t gamestate, uint32_t event_id);
const void *sa2v_ws_overlay_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes);
extern int sa2v_ws_overlay_fit;   /* 1 = blended 4:3 effect quad as 3 panels, inner 1:1 lines up with the Hor+ 3D (sa2v_ws_overlay.c) */
const void *sa2v_ws_overlay_fit_quad(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, void *scratch, uint32_t scratch_bytes, sa2v_gfx_draw *out);
#include "../crt/sa2v_hc.h"
#include "sa2v_d3d9_int.h"
#include "sa2v_state.h"
#include "sa2v_plat.h"
#include "sa2v_tp.h"
#include "sa2v_gfx_tap.h"
#include "sa2v_nce.h"        /* NCE section timers (NCE_T0 / NCE_T1) */
#include "sa2v_fet.h"
#include "sa2v_chunkpkt.h"   /* Phase 2 stage 2c: the compact chunk-strip draw (chunkdraw bit 131072), m_DrawPrimitiveUP */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#if defined(__vita__)
#include <psp2/kernel/sysmem.h>
#endif

/* ----------------------------------------------------------------------------------------- small helpers */
sa2v_d3d9 *sa2v_d3d9_of(sa2v_rt *rt) { return rt->com ? (sa2v_d3d9 *)((sa2v_com *)rt->com)->d3d9 : NULL; }
#define DEV sa2v_d3d9 *d = sa2v_d3d9_of(rt)
struct sa2v_fe_cap_s sa2v_fe_cap;   /* chao-draw verify: see sa2v_d3d9.h */
/* ---- front-end job context (native-mt L2 piece A; sa2v_d3d9.h "front-end job context", the code is before the fe_* setters).
 * fj_nbound = threads bound to a job: the ONE word the default path of every fe_* call loads. fj_nopen = jobs posted and
 * possibly still building (core 0 only): FJ_SYNC() closes them before the resource table changes. */
static volatile uint32_t fj_nbound;
static uint32_t fj_nopen, fj_creates;
static void fj_sync_slow(void);
static sa2v_fe_job *fj_cur(void);
static void fj_foreign(sa2v_fe_job *fj);
#define FJ_SYNC() do { if (__builtin_expect(fj_nopen != 0u, 0)) fj_sync_slow(); } while (0)
#define FJ_ON() __builtin_expect(__atomic_load_n(&fj_nbound, __ATOMIC_RELAXED) != 0u, 0)
/* the fe_* seam: a bound thread's call goes to its job */
#define FJ_ROUTE(call) do { if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_) return call; } } while (0)
#define FJ_ROUTE_V(call) do { if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_) { call; return; } } } while (0)
/* every other mutating entry: a bound thread's call fails its job and does nothing */
#define FJ_FOREIGN(ret) do { if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_) { fj_foreign(fj_); return ret; } } } while (0)
#define FJ_FOREIGN_V() do { if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_) { fj_foreign(fj_); return; } } } while (0)
#define sa2v_com_lookup sa2v_com_lookup_inline   /* ~10 % of all COM calls look an object up (SetStreamSource, SetTexture) */
#define UNU __attribute__((unused))
/* gp_peek: a game-global read that is optional for the draw (GameMode, event id, level...): NULL when the address is outside the guest
 * window, WITHOUT the trap sa2v_gp raises (a trap aborts the whole COM call: the host suites map a small window, and a 640x480 UP quad
 * with movie_stretch on (always, 2026-11-12) read GameMode through sa2v_gp and returned with EAX untouched). Same window test, same pointer in range. */
static inline uint8_t *gp_peek(sa2v_rt *rt, uint32_t addr, uint32_t len) { return (addr < rt->lo || addr >= rt->hi || len > rt->hi - addr) ? NULL : rt->mem + addr; }
/* M: a COM method; it first resolves a pending dl_obj upload (sa2v_dlobj.c) -- every method but the pure binds (MN), which
 * only write their own fields of the state (D3D9 constants are independent of them) */
int sa2v_dlo_pend;
static void dlo_noflush(int why) { (void)why; sa2v_dlo_pend = 0; }
void (*sa2v_dlo_flush_fn)(int why) = dlo_noflush;
int sa2v_dlo_chk; void (*sa2v_dlo_chk_fn)(sa2v_d3d9 *d); void (*sa2v_dlo_wr_fn)(int ps, uint32_t start, const uint8_t *src, uint32_t n);
#define DLO_CHK(d) do { if (__builtin_expect(sa2v_dlo_chk, 0)) sa2v_dlo_chk_fn(d); } while (0)
#define M(name) static uint32_t name##_m(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a); \
    static uint32_t name(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { SA2V_DLO_FLUSH(__LINE__); return name##_m(rt, o, a); } \
    static inline __attribute__((always_inline)) uint32_t name##_m(sa2v_rt *rt UNU, sa2v_com_obj *o UNU, const uint32_t *a UNU)
#define MN(name) static uint32_t name(sa2v_rt *rt UNU, sa2v_com_obj *o UNU, const uint32_t *a UNU)
#define UNUSED_ALL (void)rt; (void)o; (void)a
static uint32_t s_vsconst_writer[69];
static int d3d9_dark_red(uint32_t c) {
    const unsigned b = c & 255u, g = (c >> 8) & 255u, r = (c >> 16) & 255u, a = c >> 24;
    return a >= 240u && r >= 24u && r <= 96u && g <= 24u && b <= 24u && r >= 2u * g && r >= 2u * b;
}
/* This pixel shader discards the green/blue channels with PS c1=(1,0,0,0), so
 * a packed magenta-looking D3DCOLOR such as FF0C030C produces a dark-red line. */
static int d3d9_mech_red_output(uint32_t c) {
    const unsigned g = (c >> 8) & 255u, r = (c >> 16) & 255u, a = c >> 24;
    return a >= 240u && r >= 1u && r <= 96u && g <= 24u;
}
static float mech_line_clip_z(const sa2v_gfx_state *st, const float p[3]) {
    float view[3];
    for (unsigned r = 0; r < 3; r++)
        view[r] = p[0]*st->vsf[r][0] + p[1]*st->vsf[r][1] + p[2]*st->vsf[r][2] + st->vsf[r][3];
    return view[0]*st->vsf[10][0] + view[1]*st->vsf[10][1] +
           view[2]*st->vsf[10][2] + st->vsf[10][3];
}

/* QUADDIAG (2026-10-27; set by the GXM backend from log_ui_draws, host: SA2V_QUADDIAG=1; off by default). Bounded log
 * lines (log.txt on the Vita via sa2v_d3d9_diag_log, the import trace on the host) for draws the Vita shows wrong:
 *   - "trail": a Chaos Drive draw: guest callers include 0x48F603 / 0x48F728 (display 0x48F0E0 after the kousai sprite /
 *     after the light module 0x6BBBD0 flat, 0x6BBFB0 textured), or the vertex colours carry
 *     a drive colour (RGB FFFF00 / 33FF33 / FF3333 / C02222, alpha <= 0x30: 0x48F6B6..0x48F702; the module lerps alpha
 *     only, so every vertex keeps the RGB). Any prim, any vertex count (the ribbon is a TRIANGLESTRIP of 2N vertices,
 *     stride 16; host: thin ribbons ~1 x 9 units). Host run (build/glow-host, Radical Highway, SA2V_CALL_AT drives):
 *     the kousai sprite (0x77D690, caller 0x48F603) is a 4-vertex strip through the 2D program (vs 67664a33293a /
 *     ps 01e8e2a2fc22, c0.x 0 = texture x colour), blend 5/2, coloured with the drive colour (97FFFF00 yellow,
 *     97FF0000 red, alpha fading), turned by the display's angle, ~150 of the 640 u wide (~200 px for a near drive),
 *     texture 128x128 DXT1: the Vita's flat coloured diamonds are this quad with its texture's shape lost (HYPOTHESIS:
 *     ps 01e8e2a2fc22 gives vertex colour only for c0.x >= 3, so a stale c0.x 5 from the trail, or a lost texture).
 *     Its first sighting opens an "fx" capture. For the 2D program the "screen" field is meaningless: read x/z,y/z
 *     (640 x 480 space, widened by E = (1/c104.w - 1) * 320).
 *   - "fx": every alpha-blended UP draw (any prim/stride, not the 2D layer) and every blended vertex-buffer draw for the
 *     rest of that frame and the next two drawn frames (<= 100 lines per capture, 3 captures >= 300 frames apart): whatever
 *     draws the flat diamonds next to a drive (user shots s_2026-10-27-132753 / -154407 / -163545) is in one of them.
 *   - "light": the light module (callers 0x6BBED6 / 0x6BC36F) for another object (8 lines; no capture).
 *   - "diamond": a 4-vertex strip/fan quad whose screen shape is a 12..400 px square turned 30..60 degrees;
 *   - "pickup": a stride-16 quad on the HUD layer (every z in -1.12..-1.08), the square drawn with each collected icon.
 * Screen positions: the world programs (5507882cdba5, ecaefd6a57a1) compute r = (p,1).c0..c3 and clip = r.c8, c9, c11
 * (D3D registers; the Cg uC[4..7] are c8..c11 through the .vs.map). Sink: on the Vita rt->trace_fn is main.c's
 * trace_line, which keeps lines in the crash ring only, so the first version (trace_fn first) wrote 0 lines to log.txt
 * (evidence/user-run-20261027-1650, VERIFIED from main.c:226/654); sa2v_d3d9_diag_log (log.txt) now comes first. */
int sa2v_diag_quads;
/* TEST ONLY (run.cfg diag_nod3d=, default 0 = off, one load per call): 1 = every draw submission (draw, draw_up, draw_up_fill,
 * draw_packet) is dropped in the thread wrapper before it is recorded; 2 = also the D3D state setters and draw methods return at
 * once (front end shadow state, dirty bits and COM refcounts of the bindings are not updated); 3 = the wrapper records everything
 * but the worker discards every draw after applying its state delta (sa2v_gfx_thread.c, decomposition arm). Game logic is untouched;
 * the picture is not drawn. */
int sa2v_diag_nod3d;
#define NOD3D2() __builtin_expect(sa2v_diag_nod3d == 2, 0)
void (*sa2v_present_trace)(int phase);   /* frametrace (runtime/native/sa2v_frametrace.c): 0 = Present entry, 1 = Present exit */
unsigned sa2v_glowtest_epoch __attribute__((weak)); /* bootstage supplies the strong TEST-ONLY fixture counter */
void (*sa2v_d3d9_diag_log)(const char *line);   /* QUADDIAG sink, first choice (Vita: set by main.c to log.txt); NULL on the host */
static void qd_emit(sa2v_rt *rt, const char *m) {
    if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(m);        /* Vita: the app's log.txt (main.c; its trace_fn only fills the crash ring) */
    else if (rt->trace_fn) rt->trace_fn(rt->trace_ctx, m);
#ifndef __vita__
    else fprintf(stderr, "%s\n", m);
#endif
}
/* Combined manual title-card trace: scalar state and a bounded summary of
 * planar UI draws. No screenshots, extra GPU waits or game-state changes. */
static void titletrace(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *draw, const uint8_t *v) {
    static uint32_t last_card, until, stages, lines, frame = UINT32_MAX;
    static unsigned n;
    static struct { uint32_t id, count, color, w, h; float z; } tex[16];
    if (!sa2v_diag_quads || rt->lo > 0x174B040u || rt->hi < 0x1A5A3F8u) return;
    uint32_t card, mode, phase = 0, snapshot = 0, box;
    uint16_t state;
    memcpy(&card, rt->mem + 0x1A5A284u, 4); memcpy(&mode, rt->mem + 0x174B040u, 4);
    memcpy(&state, rt->mem + 0x1934BE0u, 2); memcpy(&phase, rt->mem + 0x1A558A4u, 2);
    memcpy(&box, rt->mem + 0x1A5A3F4u, 4);
    if (card && !last_card) ++stages;
    if (card) until = d->frames + 90u;
    last_card = card;
    if (!stages || d->frames > until || lines >= 1400u) return;
    if (frame != d->frames) { frame = d->frames; n = 0; }
    if (card >= rt->lo && card <= rt->hi - 4u) memcpy(&snapshot, rt->mem + card, 4);
    if (draw) {
        if (!v || draw->vertices != 4u || (draw->stride != 16u && draw->stride != 24u)) return;
        float z; memcpy(&z, v + 8, 4);
        if (!(z > -2.01f && z < -0.9f)) return;
        for (unsigned k = 1; k < 4; ++k) { float zz; memcpy(&zz, v + k * draw->stride + 8, 4); if (zz != z) return; }
        unsigned j = 0; while (j < n && tex[j].id != d->st.tex[0]) ++j;
        if (j == n) {
            if (n == 16u) return;
            memset(&tex[n], 0, sizeof tex[n]); tex[n].id = d->st.tex[0]; tex[n].z = z;
            memcpy(&tex[n].color, v + 12, 4);
            if (tex[n].id && tex[n].id <= SA2V_COM_MAX_OBJ) { tex[n].w = d->res[tex[n].id-1].w; tex[n].h = d->res[tex[n].id-1].h; }
            ++n;
        }
        ++tex[j].count; return;
    }
    char line[1024];
    int pos = snprintf(line, sizeof line, "TITLEFRAME frame %u mode %u state %u phase %u card %08x snapshot %08x box %08x resgen %u UI", d->frames, mode, state, phase, card, snapshot, box, d->res_gen);
    for (unsigned j = 0; j < n && pos > 0 && (unsigned)pos < sizeof line; ++j)
        pos += snprintf(line+pos, sizeof line-(unsigned)pos, " %u/%ux%u:n%u:z%.3f:c%08x", tex[j].id, tex[j].w, tex[j].h, tex[j].count, tex[j].z, tex[j].color);
    qd_emit(rt, line); ++lines;
}
static int qd_project(const sa2v_gfx_state *st, const float p[3], float *sx, float *sy) {
    float r[4];
    for (unsigned k = 0; k < 4; k++) r[k] = p[0] * st->vsf[k][0] + p[1] * st->vsf[k][1] + p[2] * st->vsf[k][2] + st->vsf[k][3];
    const float cx = r[0] * st->vsf[8][0] + r[1] * st->vsf[8][1] + r[2] * st->vsf[8][2] + r[3] * st->vsf[8][3];
    const float cy = r[0] * st->vsf[9][0] + r[1] * st->vsf[9][1] + r[2] * st->vsf[9][2] + r[3] * st->vsf[9][3];
    const float cw = r[0] * st->vsf[11][0] + r[1] * st->vsf[11][1] + r[2] * st->vsf[11][2] + r[3] * st->vsf[11][3];
    if (!(cw > 0.01f)) return 0;
    const float vw = st->vp.w ? (float)st->vp.w : 960.0f, vh = st->vp.h ? (float)st->vp.h : 544.0f;
    *sx = (float)st->vp.x + (cx / cw * 0.5f + 0.5f) * vw; *sy = (float)st->vp.y + (0.5f - cy / cw * 0.5f) * vh;
    return 1;
}
static int qd_drive_colour(uint32_t c) {
    const uint32_t rgb = c & 0x00FFFFFFu;
    return (c >> 24) <= 0x30u && (rgb == 0xFFFF00u || rgb == 0x33FF33u || rgb == 0xFF3333u || rgb == 0xC02222u);
}
static int qd_callers(sa2v_rt *rt, uint32_t guest_ret, uint32_t guest_stack, char *out, size_t cap, int *light) {
    int k = snprintf(out, cap, "%08x", guest_ret); unsigned nc = 0;
    if (!guest_stack && rt->state) guest_stack = sa2v_state_get(rt->state, SA2V_OFF_ESP);   /* host / slow COM path: the call in flight */
    *light = 0;
    if (guest_stack >= rt->lo && guest_stack + 384u <= rt->hi)
        for (unsigned w = 0; w < 96 && nc < 8; w++) {
            uint32_t a; memcpy(&a, rt->mem + guest_stack + 4u * w, 4);
            if (a == 0x006BBED6u || a == 0x006BC36Fu) *light |= 1;      /* light module (any object) */
            if (a == 0x0048F603u || a == 0x0048F728u) *light |= 2;      /* Chaos Drive display: kousai sprite / light module */
            if (a >= 0x00401000u && a < 0x008B0000u && k > 0 && (size_t)k < cap) { k += snprintf(out + k, cap - (size_t)k, ",%08x", a); nc++; }
        }
    return k;
}
static int qd_plane2d(const sa2v_gfx_state *st, const float p[4][3]) {   /* 4 vertices on one z plane, 2D constant set */
    if (!(st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f) || !(p[0][2] <= -0.5f)) return 0;
    for (unsigned i = 1; i < 4; i++) if (p[i][2] != p[0][2]) return 0;
    return 1;
}
static void qd_project2d(const sa2v_gfx_state *st, const float p[4][3], float sx[4], float sy[4]) {
    const float e = (1.0f / st->vsf[104][3] - 1.0f) * 320.0f;
    const float vw = st->vp.w ? (float)st->vp.w : 960.0f, vh = st->vp.h ? (float)st->vp.h : 544.0f;
    for (unsigned i = 0; i < 4; i++) {
        sx[i] = (float)st->vp.x + (p[i][0] / p[i][2] + e) / (640.0f + 2.0f * e) * vw;
        sy[i] = (float)st->vp.y + p[i][1] / p[i][2] / 480.0f * vh;
    }
}
static int qd_turned_square(const sa2v_gfx_state *st, const float sx[4], const float sy[4], unsigned j) {
    const float vw = st->vp.w ? (float)st->vp.w : 960.0f, vh = st->vp.h ? (float)st->vp.h : 544.0f;
    int on = 0;
    for (unsigned i = 0; i < 4; i++) on |= sx[i] >= (float)st->vp.x && sx[i] <= (float)st->vp.x + vw && sy[i] >= (float)st->vp.y && sy[i] <= (float)st->vp.y + vh;
    const float e1x = sx[1] - sx[0], e1y = sy[1] - sy[0], e2x = sx[j] - sx[0], e2y = sy[j] - sy[0];
    const float l1 = sqrtf(e1x * e1x + e1y * e1y), l2 = sqrtf(e2x * e2x + e2y * e2y);
    if (!on || !(l1 >= 12.0f && l2 >= 12.0f && l1 <= 400.0f && l2 <= 400.0f) || l1 > 1.43f * l2 || l2 > 1.43f * l1) return 0;
    if (fabsf(e1x * e2x + e1y * e2y) > 0.3f * l1 * l2) return 0;                 /* not a rectangle */
    const float ang = atan2f(fabsf(e1y), fabsf(e1x)) * 57.29578f;
    return ang >= 30.0f && ang <= 60.0f;                                           /* turned like a diamond */
}
static unsigned qd_cap_left, qd_cap_until, qd_cap_n, qd_cap_last;   /* the open "fx" capture */
static void qd_state(sa2v_d3d9 *d, char *m, size_t cap, int *n) {
    const sa2v_gfx_state *st = &d->st;
    const sa2v_d3d_res *tr = st->tex[0] && st->tex[0] <= SA2V_COM_MAX_OBJ ? &d->res[st->tex[0] - 1u] : NULL;
    if (*n < 0 || (size_t)*n >= cap) return;
    *n += snprintf(m + *n, cap - (size_t)*n, " tex %u %ux%u fmt %x lv %u vs %u ps %u decl %u fvf %x | blend %u %u/%u atest %u %u/%u z %u/%u/%u cull %u | c0.x %g c140.x %g",
                   st->tex[0], tr ? tr->w : 0, tr ? tr->h : 0, tr ? tr->fmt : 0, tr ? tr->levels : 0, st->vs, st->ps, st->decl, st->fvf,
                   st->rs[27], st->rs[19], st->rs[20], st->rs[15], st->rs[25], st->rs[24], st->rs[7], st->rs[14], st->rs[23], st->rs[22],
                   st->psf[0][0], st->vsf[140][0]);
}
/* vertex-buffer draws while an "fx" capture is open (no vertex data here: state and caller only) */
static void quaddiag_vb(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *g) {
    if (!qd_cap_left || d->frames > qd_cap_until || !d->st.rs[27]) return;
    qd_cap_left--;
    char callers[120]; int light = 0;
    qd_callers(rt, rt->cur_caller, 0, callers, sizeof callers, &light);
    char m[700]; int n = snprintf(m, sizeof m, "QUADDIAG fxvb frame %u cap %u callers %s prim %u count %u verts %u idx %u stride %u |",
                                  d->frames, qd_cap_n, callers, g->prim, g->prim_count, g->vertices, g->indexed, d->st.stream[0].stride);
    qd_state(d, m, sizeof m, &n);
    if (n > 0) qd_emit(rt, m);
}
static uint32_t qd_chain_total(const sa2v_d3d_res *r);
static void quaddiag(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *g, const uint8_t *v, uint32_t guest_ret, uint32_t guest_stack, int moved) {
    titletrace(d, rt, g, v);
    static unsigned n_diamond, n_pickup, n_trail; static uint32_t seen_sig[48]; static uint8_t seen_n[48]; static unsigned nseen;
    /* A reload must get its own diagnostic budget; otherwise a good first drive consumes
     * all 24 lines and hides the failing draw after a restart in this same process. */
    static uint32_t last_stage_frame, stage_epoch;
    uint32_t stage_frame = 0;
    if (rt->hi > 0x0174B040u && rt->lo <= 0x0174B03Cu) memcpy(&stage_frame, rt->mem + 0x0174B03Cu, 4);
    const uint32_t fixture_epoch = sa2v_glowtest_epoch;
    if ((fixture_epoch && fixture_epoch != stage_epoch) || stage_frame < last_stage_frame) {
        stage_epoch = fixture_epoch ? fixture_epoch : stage_epoch + 1u;
        n_trail = n_diamond = n_pickup = nseen = 0;
        qd_cap_left = qd_cap_until = qd_cap_n = qd_cap_last = 0;
        memset(seen_n, 0, sizeof seen_n);
    }
    last_stage_frame = stage_frame;
    if (g->stride < 16u || g->vertices < 3u) return;
    const sa2v_gfx_state *st = &d->st;
    const unsigned nv = g->vertices;
    float p[4][3] = {{0}}; uint32_t col[4] = {0}; float uv[4][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}};
    for (unsigned i = 0; i < 4 && i < nv; i++) {
        memcpy(p[i], v + i * g->stride, 12); memcpy(&col[i], v + i * g->stride + 12, 4);
        if (g->stride >= 24u) memcpy(uv[i], v + i * g->stride + 16, 8);
    }
    /* which kind: trail (callers / colours), fx (inside an open capture), diamond, pickup */
    char callers[120]; int light = 0;
    qd_callers(rt, guest_ret, guest_stack, callers, sizeof callers, &light);
    int drive_col = 0;
    for (unsigned i = 0; i < nv && i < 64 && !drive_col; i++) { uint32_t c; memcpy(&c, v + i * g->stride + 12, 4); drive_col = qd_drive_colour(c); }
    const int flat2d = st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f && p[0][2] <= -0.5f && p[0][2] >= -2.0f;   /* the 2D layer (HUD, fades) */
    const char *kind = NULL;
    static unsigned n_light;
    if ((light & 1) && !(light & 2) && !drive_col && n_light < 8) { n_light++; kind = "light"; }   /* another object's light */
    if ((light & 2) || drive_col) {   /* the kousai sprite, the light module's ribbon */
        if (n_trail < 24) { n_trail++; kind = "trail"; }
        if (qd_cap_n < 3 && !qd_cap_left && (!qd_cap_n || d->frames >= qd_cap_last + 300u)) {   /* open an fx capture */
            qd_cap_n++; qd_cap_left = 100; qd_cap_until = d->frames + 2u; qd_cap_last = d->frames;
        }
    }
    if (!kind && qd_cap_left && d->frames <= qd_cap_until && st->rs[27] && !flat2d) { qd_cap_left--; kind = "fx"; }
    float sx[4] = {0, 0, 0, 0}, sy[4] = {0, 0, 0, 0};
    if (!kind && nv == 4u && (g->prim == 5u || g->prim == 6u)) {
        int pickup = g->stride == 16u;
        for (unsigned i = 0; i < 4 && pickup; i++) if (!(p[i][2] > -1.12f && p[i][2] < -1.08f)) pickup = 0;
        if (pickup) { if (n_pickup < 12) { n_pickup++; kind = "pickup"; } }
        else if (n_diamond < 48 && !flat2d) {
            /* the world programs' projection first; a sprite on a z plane through the 2D program (67664a33293a: u = x/z,
             * v = y/z in the 640x480 space widened by E; the Chaos Drive's kousai sprite is one, z ~ -40) second */
            const unsigned j = g->prim == 6u ? 3u : 2u;   /* strip 0,1,2,3: edges 0-1, 0-2; fan: 0-1, 0-3 */
            int ok = 1;
            for (unsigned i = 0; i < 4 && ok; i++) ok = qd_project(st, p[i], &sx[i], &sy[i]);
            int hit = ok && qd_turned_square(st, sx, sy, j);
            if (!hit && qd_plane2d(st, p)) { qd_project2d(st, p, sx, sy); hit = qd_turned_square(st, sx, sy, j); }
            if (hit) {
                /* one signature = texture, programs, blend, PS mode, first colour (the stage's own turned glows would
                 * otherwise use up the lines before the first Chaos Drive) */
                uint32_t c0x; memcpy(&c0x, &st->psf[0][0], 4);
                const uint32_t sig = st->tex[0] * 2654435761u ^ (st->vs << 24 | st->ps << 16) ^ (st->rs[27] << 15 | st->rs[19] << 10 | st->rs[20] << 5) ^ c0x ^ col[0] * 40503u;
                unsigned i; for (i = 0; i < nseen && seen_sig[i] != sig; i++) {}
                if (i < nseen ? seen_n[i] < 2 : nseen < 48) {
                    if (i == nseen) { seen_sig[nseen] = sig; seen_n[nseen] = 0; nseen++; }
                    seen_n[i]++; n_diamond++; kind = "diamond";
                }
            }
        }
    }
    if (!kind) return;
    /* screen box of all vertices (up to 64) through the world programs' matrices; "-" when a vertex is behind the eye */
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f; int behind = 0;
    for (unsigned i = 0; i < nv && i < 64; i++) {
        float q[3], x, y; memcpy(q, v + i * g->stride, 12);
        if (!qd_project(st, q, &x, &y)) { behind = 1; continue; }
        if (i < 4) { sx[i] = x; sy[i] = y; }
        bx0 = x < bx0 ? x : bx0; bx1 = x > bx1 ? x : bx1; by0 = y < by0 ? y : by0; by1 = y > by1 ? y : by1;
    }
    char m[1100];
    int n = snprintf(m, sizeof m, "QUADDIAG %s frame %u cap %u callers %s moved %d prim %u count %u verts %u stride %u |",
                     kind, d->frames, qd_cap_n, callers, moved, g->prim, g->prim_count, nv, g->stride);
    qd_state(d, m, sizeof m, &n);
    if (n > 0 && (size_t)n < sizeof m)
        n += snprintf(m + n, sizeof m - (size_t)n, " | col %08x %08x %08x %08x | v %.4g,%.4g,%.4g %.4g,%.4g,%.4g %.4g,%.4g,%.4g %.4g,%.4g,%.4g",
                      col[0], col[1], col[2], col[3], p[0][0], p[0][1], p[0][2], p[1][0], p[1][1], p[1][2], p[2][0], p[2][1], p[2][2], p[3][0], p[3][1], p[3][2]);
    if (n > 0 && (size_t)n < sizeof m && g->stride >= 24u)
        n += snprintf(m + n, sizeof m - (size_t)n, " | uv %g,%g %g,%g %g,%g %g,%g", uv[0][0], uv[0][1], uv[1][0], uv[1][1], uv[2][0], uv[2][1], uv[3][0], uv[3][1]);
    if (n > 0 && (size_t)n < sizeof m && p[0][2] != 0.0f && nv >= 4u)
        n += snprintf(m + n, sizeof m - (size_t)n, " | x/z,y/z %.0f,%.0f %.0f,%.0f %.0f,%.0f %.0f,%.0f c104.w %g",
                      p[0][0] / p[0][2], p[0][1] / p[0][2], p[1][0] / p[1][2], p[1][1] / p[1][2], p[2][0] / p[2][2], p[2][1] / p[2][2],
                      p[3][0] / p[3][2], p[3][1] / p[3][2], st->vsf[104][3]);
    if (n > 0 && (size_t)n < sizeof m)
        n += snprintf(m + n, sizeof m - (size_t)n, " | screen %.0f,%.0f %.0f,%.0f %.0f,%.0f %.0f,%.0f box %.0f,%.0f..%.0f,%.0f%s",
                      sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], sx[3], sy[3], bx0, by0, bx1, by1, behind ? " behind" : "");
    if (n > 0) qd_emit(rt, m);
    /* The kousai descriptor supplies its OWN texlist (77D6B8..77D6F4), so record both that
     * chain and the current Ninja state. A correct descriptor resolving to a different bound
     * COM object distinguishes a skipped bind from a texlist whose entry itself went stale.
     * Diagnostic only: this runs under log_ui_draws, within QUADDIAG's bounded capture. */
    if (!strcmp(kind, "trail") && strstr(callers, "0048f603")) {
        const uint32_t desc = 0x0171A274u;
        uint32_t tl = 0, names = 0, frames = 0, idx = 0, entry = 0, tx = 0, wrap = 0, com = 0, ctx = 0;
#define QD_R32(dst, addr) do { uint32_t qa_ = (addr); if (qa_ >= rt->lo && (uint64_t)qa_ + 4u <= rt->hi) memcpy(&(dst), rt->mem + qa_, 4); } while (0)
        QD_R32(tl, desc + 0x18u); QD_R32(frames, desc + 0x1Cu);
        if (frames >= rt->lo && (uint64_t)frames + 0x12u <= rt->hi) {
            int16_t ti; memcpy(&ti, rt->mem + frames + 0x10u, 2); idx = (uint32_t)(int32_t)ti;
        }
        QD_R32(names, tl); if (idx < 65536u) { QD_R32(entry, names + idx * 12u + 8u); }
        QD_R32(tx, entry + 0x0Cu); QD_R32(wrap, tx + 0x20u); QD_R32(com, wrap + 0x0Cu);
        QD_R32(ctx, 0x02670544u);
        uint32_t ctl = 0, cidx = 0, caddr = 0, cgbix = 0, gbix = 0, refs = 0;
        QD_R32(ctl, ctx + 0x20u); QD_R32(cidx, ctx + 0x28u); QD_R32(caddr, ctx + 8u);
        QD_R32(cgbix, ctx + 0x14u); QD_R32(gbix, tx); QD_R32(refs, tx + 0x24u);
#undef QD_R32
        char h[512];
        const uint32_t off = com - d->com->obj_base, ci = off / SA2V_COM_OBJ_STRIDE;
        const uint32_t resolved = !(off % SA2V_COM_OBJ_STRIDE) && ci < d->com->nobjs && d->com->objs[ci].live ? ci + 1u : 0u;
        snprintf(h, sizeof h, "GLOWBIND frame %u epoch %u tick %u desc %08x tl %08x names %08x idx %u texaddr %08x tx %08x gbix %08x refs %u wrap %08x com %08x resolved %u bound %u resgen %u | ctx %08x tl %08x idx %u texaddr %08x gbix %08x",
                 d->frames, stage_epoch, stage_frame, desc, tl, names, idx, entry, tx, gbix, refs, wrap, com, resolved, st->tex[0], d->res_gen,
                 ctx, ctl, cidx, caddr, cgbix);
        qd_emit(rt, h);
    }
    /* texdump (2026-11-01, Chaos Drive block): the first kousai sprite (caller 0x48F603) also logs its bound texture's
     * whole mip chain as the front end stores it (the bytes the game wrote, before the GXM upload), 128 bytes per line,
     * for a host compare with the DDS decode. Once per boot, only under log_ui_draws (QUADDIAG). */
    static int td_done;
    if (!td_done && !strcmp(kind, "trail") && strstr(callers, "0048f603")) {
        td_done = 1;
        const sa2v_d3d_res *tr = st->tex[0] && st->tex[0] <= SA2V_COM_MAX_OBJ ? &d->res[st->tex[0] - 1u] : NULL;
        const uint32_t tot = tr && tr->store ? qd_chain_total(tr) : 0u;
        char h[300];
        snprintf(h, sizeof h, "QUADDIAG texdump tex %u %ux%u fmt %x lv %u kind %u store %08x bytes %u",
                 st->tex[0], tr ? tr->w : 0, tr ? tr->h : 0, tr ? tr->fmt : 0, tr ? tr->levels : 0, tr ? (unsigned)tr->kind : 0, tr ? tr->store : 0, tot);
        qd_emit(rt, h);
        for (uint32_t o = 0; o < tot && o < 8192u; o += 128u) {
            int k = snprintf(h, sizeof h, "QUADDIAG texdump %05x ", o);
            for (uint32_t b = o; b < o + 128u && b < tot; b++) k += snprintf(h + k, sizeof h - (size_t)k, "%02x", d->rt->mem[tr->store + b]);
            qd_emit(rt, h);
        }
    }
    /* the whole ribbon (stride 16: x y z colour), up to 24 vertices, for the first trail lines */
    if (!strcmp(kind, "trail") && n_trail <= 8 && nv > 4u) {
        int k = snprintf(m, sizeof m, "QUADDIAG trailv frame %u", d->frames);
        for (unsigned i = 4; i < nv && i < 24 && k > 0 && (size_t)k < sizeof m - 48u; i++) {
            float q[3]; uint32_t c; memcpy(q, v + i * g->stride, 12); memcpy(&c, v + i * g->stride + 12, 4);
            k += snprintf(m + k, sizeof m - (size_t)k, " %u:%.4g,%.4g,%.4g/%08x", i, q[0], q[1], q[2], c);
        }
        if (k > 0) qd_emit(rt, m);
    }
}

/* LONGTRI (2026-11-14, Big Foot intro streak; run.cfg shot_longtri=N, host env SA2V_SHOT_LONGTRI=N; 0 = off, the default).
 * Logs up to N in-stage (GameMode 5) small alpha-blended draws whose worst triangle is long and thin on screen AND in world space: a
 * stretched sprite, a quad with a vertex from elsewhere, a trail ribbon to a stale point. One line per draw: FrameCount, front-end
 * frame, path (UP / UP moved / VB), callers (return address + guest stack scan), screen length / width / aspect, state (texture,
 * programs, blend, z), then per vertex position, colour, uv and screen point. Keys (env SA2V_SHOT_LONGTRI_<KEY>):
 *   shot_longtri_px=120      screen length floor (viewport pixels)       shot_longtri_aspect=10  screen length / width floor
 *   shot_longtri_world=1     also require world length / width >= aspect / 2 (0: screen only; a ground decal seen edge-on is thin
 *                            on screen but not in the world)
 *   shot_longtri_verts=0     0: 4-vertex strips / fans only (sprite quads); 3..6: any triangle draw of up to that many vertices
 *   shot_longtri_blend=1     alpha-blended draws only (0: opaque too)    shot_longtri_2d=0  1: also the 2D layer (HUD bars, fades)
 *   shot_longtri_frame=8     lines per frame at most
 * sa2v_longtri_near(fc) (the last 8 FrameCounts) lets the STAGESHOT line of that FrameCount say "longtri=K" (sa2v_stageshot.c). */
int sa2v_longtri_n, sa2v_longtri_px = 120, sa2v_longtri_aspect = 10, sa2v_longtri_2d, sa2v_longtri_verts, sa2v_longtri_blend = 1, sa2v_longtri_frame = 8, sa2v_longtri_world = 1;
unsigned sa2v_longtri_hits;
uint32_t sa2v_longtri_fc[8];    /* FrameCount of the last 8 flagged draws (ring, index sa2v_longtri_hits & 7) */
unsigned sa2v_longtri_near(uint32_t fc) {   /* flagged draws (of the last 8) at FrameCount fc or fc - 1: sa2v_stageshot.c */
    const unsigned m = sa2v_longtri_hits < 8u ? sa2v_longtri_hits : 8u;
    unsigned n = 0;
    for (unsigned i = 0; i < m; i++) if (sa2v_longtri_fc[i] == fc || sa2v_longtri_fc[i] + 1u == fc) n++;
    return n;
}
/* world-space length / width of triangle t (same triangulation as sa2v_longtri_measure) */
float sa2v_longtri_world_aspect(uint32_t prim, unsigned t, const float (*p)[3]) {
    unsigned i0, i1, i2;
    if (prim == 4u) { i0 = 3u * t; i1 = i0 + 1u; i2 = i0 + 2u; }
    else if (prim == 5u) { i0 = t; i1 = t + 1u; i2 = t + 2u; }
    else { i0 = 0u; i1 = t + 1u; i2 = t + 2u; }
    float a[3], b[3], c[3];
    for (unsigned k = 0; k < 3; k++) { a[k] = p[i1][k] - p[i0][k]; b[k] = p[i2][k] - p[i0][k]; c[k] = p[i2][k] - p[i1][k]; }
    const float la = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), lb = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]), lc = sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    const float l = la > lb ? (la > lc ? la : lc) : (lb > lc ? lb : lc);
    const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    const float w = l > 0.0f ? sqrtf(x * x + y * y + z * z) / l : 0.0f;
    return w > l * 1e-6f ? l / w : 1e6f;
}
/* the worst triangle of up to 6 projected points for the D3D primitive type: returns its longest edge, *w = 2 * area / edge */
float sa2v_longtri_measure(uint32_t prim, uint32_t nv, const float *sx, const float *sy, float *w_out, unsigned *tri_out) {
    float best = 0.0f, bw = 0.0f; unsigned bt = 0;
    const unsigned nt = prim == 4u ? nv / 3u : (prim == 5u || prim == 6u) && nv >= 3u ? nv - 2u : 0u;
    for (unsigned t = 0; t < nt; t++) {
        unsigned i0, i1, i2;
        if (prim == 4u) { i0 = 3u * t; i1 = i0 + 1u; i2 = i0 + 2u; }
        else if (prim == 5u) { i0 = t; i1 = t + 1u; i2 = t + 2u; }
        else { i0 = 0u; i1 = t + 1u; i2 = t + 2u; }
        const float ax = sx[i1] - sx[i0], ay = sy[i1] - sy[i0], bx = sx[i2] - sx[i0], by = sy[i2] - sy[i0], cx = sx[i2] - sx[i1], cy = sy[i2] - sy[i1];
        const float la = sqrtf(ax * ax + ay * ay), lb = sqrtf(bx * bx + by * by), lc = sqrtf(cx * cx + cy * cy);
        const float l = la > lb ? (la > lc ? la : lc) : (lb > lc ? lb : lc);
        const float area2 = fabsf(ax * by - ay * bx);
        const float w = l > 0.0f ? area2 / l : 0.0f;
        /* the thinnest long triangle wins: compare length / width (a degenerate one, w ~ 0, counts as very thin) */
        const float asp = l / (w > 0.25f ? w : 0.25f), basp = best / (bw > 0.25f ? bw : 0.25f);
        if (l > 0.0f && (best == 0.0f || asp * l > basp * best)) { best = l; bw = w; bt = t; }
    }
    if (w_out) *w_out = bw;
    if (tri_out) *tri_out = bt;
    return best;
}
static void longtri(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *g, const uint8_t *v, uint32_t stride, const char *path, uint32_t guest_ret, uint32_t guest_stack) {
    static uint32_t lt_frame = UINT32_MAX; static unsigned lt_in_frame;
    const unsigned nv = g->vertices;
    /* default (shot_longtri_verts=0): a 4-vertex strip / fan = one sprite quad; 3..6: any triangle draw of up to that many vertices */
    const int quad_only = !(sa2v_longtri_verts >= 3 && sa2v_longtri_verts <= 6);
    if (sa2v_longtri_n <= 0 || !v || stride < 12u || nv < 3u || g->prim < 4u || g->prim > 6u) return;
    if (quad_only ? nv != 4u || g->prim == 4u : nv > (unsigned)sa2v_longtri_verts) return;
    if (sa2v_longtri_blend && !d->st.rs[27]) return;   /* default: alpha-blended draws only (sprites, effects; ground triangles seen edge-on are opaque) */
    if (lt_frame != d->frames) { lt_frame = d->frames; lt_in_frame = 0; }
    if (lt_in_frame >= (unsigned)(sa2v_longtri_frame > 0 ? sa2v_longtri_frame : 8)) return;
    uint32_t mode = 0;
    if (rt->hi > 0x0174B044u && rt->lo <= 0x0174B040u) memcpy(&mode, rt->mem + 0x0174B040u, 4);
    if (mode != 5u) return;   /* in a stage only (GameMode 5): the title / menu scenes have long legitimate strips */
    const sa2v_gfx_state *st = &d->st;
    float p[6][3], sx[6], sy[6];
    for (unsigned i = 0; i < nv; i++) memcpy(p[i], v + i * stride, 12);
    int plane = st->vsf[104][3] > 0.2f && st->vsf[104][3] <= 1.0f && p[0][2] <= -0.5f;
    for (unsigned i = 1; i < nv && plane; i++) if (p[i][2] != p[0][2]) plane = 0;
    if (plane) {   /* the 2D program (u = x/z, v = y/z in the 640x480 space widened by E: qd_project2d) */
        if (!sa2v_longtri_2d) return;
        const float e = (1.0f / st->vsf[104][3] - 1.0f) * 320.0f;
        const float vw = st->vp.w ? (float)st->vp.w : 960.0f, vh = st->vp.h ? (float)st->vp.h : 544.0f;
        for (unsigned i = 0; i < nv; i++) { sx[i] = (float)st->vp.x + (p[i][0] / p[i][2] + e) / (640.0f + 2.0f * e) * vw; sy[i] = (float)st->vp.y + p[i][1] / p[i][2] / 480.0f * vh; }
    } else {
        for (unsigned i = 0; i < nv; i++) if (!qd_project(st, p[i], &sx[i], &sy[i])) return;   /* behind the eye: not measurable */
    }
    for (unsigned i = 0; i < nv; i++) if (sx[i] != sx[i] || sy[i] != sy[i] || fabsf(sx[i]) > 1e6f || fabsf(sy[i]) > 1e6f) return;
    float w; unsigned tri;
    const float len = sa2v_longtri_measure(g->prim, nv, sx, sy, &w, &tri);
    const float asp = len / (w > 0.25f ? w : 0.25f);
    const float amin = (float)(sa2v_longtri_aspect > 0 ? sa2v_longtri_aspect : 1);
    if (len < (float)sa2v_longtri_px || asp < amin) return;
    const float wasp = sa2v_longtri_world_aspect(g->prim, tri, (const float (*)[3])p);
    if (sa2v_longtri_world && !plane && wasp < amin * 0.5f) return;   /* thin only through perspective (a flat quad seen edge-on) */
    uint32_t fc = 0;
    if (rt->hi > 0x0174B040u && rt->lo <= 0x0174B03Cu) memcpy(&fc, rt->mem + 0x0174B03Cu, 4);
    sa2v_longtri_fc[sa2v_longtri_hits & 7u] = fc; sa2v_longtri_hits++;
    lt_in_frame++; sa2v_longtri_n--;
    char callers[120]; int light = 0;
    qd_callers(rt, guest_ret, guest_stack, callers, sizeof callers, &light);
    char m[1200];
    int n = snprintf(m, sizeof m, "LONGTRI fc %u frame %u %s callers %s prim %u count %u verts %u stride %u len %.0f width %.1f aspect %.0f world %.0f tri %u%s |",
                     fc, d->frames, path, callers, g->prim, g->prim_count, nv, stride, len, w, asp, wasp, tri, plane ? " 2d" : "");
    qd_state(d, m, sizeof m, &n);
    for (unsigned i = 0; i < nv && n > 0 && (size_t)n < sizeof m; i++) {
        uint32_t c = 0; float uv[2] = {0, 0};
        if (stride >= 16u) memcpy(&c, v + i * stride + 12, 4);
        if (stride >= 24u) memcpy(uv, v + i * stride + 16, 8);
        n += snprintf(m + n, sizeof m - (size_t)n, " | %u: v %.4g,%.4g,%.4g c %08x uv %.3g,%.3g s %.0f,%.0f", i, p[i][0], p[i][1], p[i][2], c, uv[0], uv[1], sx[i], sy[i]);
    }
    if (n > 0) qd_emit(rt, m);
}
/* the same for a non-indexed vertex-buffer draw (its bytes from the buffer's guest store) */
static void longtri_vb(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *g) {
    const sa2v_gfx_stream *s = &d->st.stream[0];
    if (!s->vb || s->vb > SA2V_COM_MAX_OBJ || s->stride < 12u) return;
    const sa2v_d3d_res *r = &d->res[s->vb - 1u];
    const uint64_t off = (uint64_t)s->offset + (uint64_t)g->start_vertex * s->stride, need = (uint64_t)g->vertices * s->stride;
    if (!r->store || off + need > r->store_bytes || r->store < rt->lo || (uint64_t)r->store + r->store_bytes > rt->hi) return;
    extern __thread uint32_t sa2v_com_guest_return;
    extern __thread uint32_t sa2v_com_guest_stack;
    longtri(d, rt, g, rt->mem + r->store + off, s->stride, "VB", sa2v_com_guest_return ? sa2v_com_guest_return : rt->cur_caller, sa2v_com_guest_stack);
}

/* GXM accepts line-list draws but thin native lines have disappeared on the Vita. For the
 * mech shader's 16-byte position/color UP lines, expand each original segment to a 2.5 px
 * camera-facing quad. Endpoints, colors, blending, shader and depth remain the game's.
 *
 * 2026-11-12 (mech laser "out of position / clips through the player"): the quad's width axis was
 * dir x (camera forward). For a beam that runs away from the camera (the lock-on laser, camera behind the
 * mech) dir is almost parallel to forward, so that axis came from the beam's tiny sideways component: the
 * quad turned edge-on or flipped sides as the mech turned, and its width used only the diagonal of the
 * projection. Now the width axis is dir x (eye - endpoint), i.e. perpendicular to the beam AND to the line
 * of sight at each end (a true camera-facing ribbon), and the pixel width is measured by projecting a short
 * step along that axis through the full c8/c9/c11 rows. The eye is the view origin mapped back to object space
 * (c0..c2 inverted). A draw is expanded when any vertex is the mech red (was: every vertex), so a fading or
 * brighter tip no longer drops the whole beam back to the hardware line. */
static int mech_line_eye(const sa2v_gfx_state *st, float eye[3]) {
    const float a = st->vsf[0][0], b = st->vsf[0][1], c = st->vsf[0][2];
    const float d = st->vsf[1][0], e = st->vsf[1][1], f = st->vsf[1][2];
    const float g = st->vsf[2][0], h = st->vsf[2][1], i = st->vsf[2][2];
    const float A = e*i - f*h, B = -(d*i - f*g), C = d*h - e*g;
    const float det = a*A + b*B + c*C;
    if (!(fabsf(det) > 1.0e-12f)) return 0;
    const float inv[3][3] = {
        { A / det, -(b*i - c*h) / det,  (b*f - c*e) / det },
        { B / det,  (a*i - c*g) / det, -(a*f - c*d) / det },
        { C / det, -(a*h - b*g) / det,  (a*e - b*d) / det } };
    const float t[3] = { -st->vsf[0][3], -st->vsf[1][3], -st->vsf[2][3] };
    for (unsigned r = 0; r < 3; r++) eye[r] = inv[r][0]*t[0] + inv[r][1]*t[1] + inv[r][2]*t[2];
    return 1;
}
/* screen position (pixels) of object-space p; 0 when behind the eye */
static int mech_line_screen(const sa2v_gfx_state *st, const float p[3], float out[2]) {
    float view[3];
    for (unsigned r = 0; r < 3; r++)
        view[r] = p[0]*st->vsf[r][0] + p[1]*st->vsf[r][1] + p[2]*st->vsf[r][2] + st->vsf[r][3];
    float clip[3];
    const unsigned rows[3] = {8u, 9u, 11u};
    for (unsigned k = 0; k < 3; k++) {
        const float *m = st->vsf[rows[k]];
        clip[k] = view[0]*m[0] + view[1]*m[1] + view[2]*m[2] + m[3];
    }
    if (!(clip[2] > 1.0e-5f)) return 0;
    out[0] = clip[0] / clip[2] * ((float)st->vp.w * 0.5f);
    out[1] = clip[1] / clip[2] * ((float)st->vp.h * 0.5f);
    return 1;
}
/* Gun board sparks (runtime/native/sa2v_gunsparks.c, playtest 2026-12-04 #20): the spark module pushes its dots / streaks as line-queue
 * lines whose colour carries alpha SA2V_SPARK_ALPHA_TAG. GXM hardware lines are not visible on the Vita (Oct 2026 device reports: 2 px
 * line lists / strips did not bring back the mech beam; only this triangle expansion did), so a line-list UP draw holding a tagged
 * vertex is expanded to camera-facing quads like the mech beam, alpha restored to 0xFF. Counter: sa2v_d3d9_spark_segs. */
#define SA2V_SPARK_ALPHA_TAG 0xFEu
unsigned long sa2v_d3d9_spark_segs, sa2v_d3d9_spark_draws, sa2v_d3d9_spark_refused;
static int mech_line_expand(const sa2v_gfx_state *st, const sa2v_gfx_draw *g,
                            const uint8_t *src, uint32_t src_bytes,
                            uint8_t *dst, uint32_t dst_cap,
                            uint32_t *out_bytes, uint32_t *out_segments) {
#ifndef __vita__
    { static int diag = -1; static unsigned nd; if (diag < 0) { const char *e = getenv("SA2V_SPARK_DIAG"); diag = e && *e == '1'; }   /* host: the line draws' state */
      if (diag && g && src && g->prim == 2u && g->stride == 16u && nd < 40u) { uint32_t c; memcpy(&c, src + 12u, 4u); nd++;
        fprintf(stderr, "SPARKDIAG vs %u ps %u decl %u verts %u c0 %08x vp %ux%u psf0 %g,%g | so far segs %lu draws %lu refused %lu\n", st->vs, st->ps, st->decl, g->vertices, c, st->vp.w, st->vp.h, st->psf[0][0], st->psf[0][1], sa2v_d3d9_spark_segs, sa2v_d3d9_spark_draws, sa2v_d3d9_spark_refused); } }
#endif
    if (!st || !g || !src || !dst || g->prim != 2u || g->stride != 16u ||
        !g->vertices || (g->vertices & 1u) || src_bytes < g->vertices * 16u ||
        st->vs != 14u || st->decl != 69u || !st->vp.w || !st->vp.h)
        return 0;
    int spark = 0;
    for (uint32_t v = 0; v < g->vertices && !spark; v++) spark = src[v * 16u + 15u] == SA2V_SPARK_ALPHA_TAG;
    if (!spark && (st->ps != 16u || fabsf(st->psf[0][0] - 5.0f) > 0.001f || fabsf(st->psf[0][1] - 5.0f) > 0.001f))
        return 0;
    const uint32_t segments = g->vertices / 2u;
    if (segments > UINT32_MAX / 96u || segments * 96u > dst_cap) { if (spark) sa2v_d3d9_spark_refused++; return 0; }
    int any_red = spark;
    for (uint32_t v = 0; v < g->vertices && !any_red; v++) {
        uint32_t c; memcpy(&c, src + v * 16u + 12u, 4u);
        any_red = d3d9_mech_red_output(c);
    }
    if (!any_red) return 0;
    float eye[3];
    if (!mech_line_eye(st, eye)) return 0;
    uint32_t written = 0, output_segments = 0;
    for (uint32_t i = 0; i < segments; i++) {
        float p[2][3], dir[3]; uint32_t color[2];
        for (unsigned j = 0; j < 2; j++) {
            memcpy(p[j], src + (i * 2u + j) * 16u, 12u);
            memcpy(&color[j], src + (i * 2u + j) * 16u + 12u, 4u);
        }
        /* The D3D line clip volume starts at clip Z = 0. Clip a segment crossing that
         * plane instead of rejecting it when one endpoint is behind the camera. */
        const float near_z = 1.0e-4f, z0 = mech_line_clip_z(st, p[0]), z1 = mech_line_clip_z(st, p[1]);
        if (z0 < near_z && z1 < near_z) continue;
        if ((z0 < near_z) != (z1 < near_z)) {
            float t = (near_z - z0) / (z1 - z0);
            if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
            const unsigned clipped = z0 < near_z ? 0u : 1u;
            float q[3];
            for (unsigned k = 0; k < 3; k++) q[k] = p[0][k] + t * (p[1][k] - p[0][k]);
            if (clipped == 0u) memcpy(p[0], q, sizeof q); else memcpy(p[1], q, sizeof q);
            uint32_t interpolated = 0;
            for (unsigned k = 0; k < 4; k++) {
                float a = (float)((color[0] >> (8u*k)) & 255u);
                float b = (float)((color[1] >> (8u*k)) & 255u);
                uint32_t c = (uint32_t)(a + t * (b - a) + 0.5f);
                interpolated |= (c & 255u) << (8u*k);
            }
            if (clipped == 0u) color[0] = interpolated; else color[1] = interpolated;
        }
        for (unsigned k = 0; k < 3; k++) dir[k] = p[1][k] - p[0][k];
        float off[2][3];
        int ok = 1;
        for (unsigned j = 0; j < 2 && ok; j++) {
            float to_eye[3], perp[3];
            for (unsigned k = 0; k < 3; k++) to_eye[k] = eye[k] - p[j][k];
            perp[0] = dir[1] * to_eye[2] - dir[2] * to_eye[1];
            perp[1] = dir[2] * to_eye[0] - dir[0] * to_eye[2];
            perp[2] = dir[0] * to_eye[1] - dir[1] * to_eye[0];
            float n = sqrtf(perp[0]*perp[0] + perp[1]*perp[1] + perp[2]*perp[2]);
            /* A beam aimed straight at the eye projects to a point: keep a tiny quad along the
             * camera's right axis instead of falling back to the unreliable hardware line. */
            if (!(n > 1.0e-6f)) {
                perp[0] = st->vsf[0][0]; perp[1] = st->vsf[0][1]; perp[2] = st->vsf[0][2];
                n = sqrtf(perp[0]*perp[0] + perp[1]*perp[1] + perp[2]*perp[2]);
                if (!(n > 1.0e-6f)) { ok = 0; break; }
            }
            for (unsigned k = 0; k < 3; k++) perp[k] /= n;
            const float dist = sqrtf(to_eye[0]*to_eye[0] + to_eye[1]*to_eye[1] + to_eye[2]*to_eye[2]);
            const float step = dist > 1.0e-3f ? dist * 1.0e-3f : 1.0e-6f;
            float q[3], s0[2], s1[2];
            for (unsigned k = 0; k < 3; k++) q[k] = p[j][k] + perp[k] * step;
            if (!mech_line_screen(st, p[j], s0) || !mech_line_screen(st, q, s1)) { ok = 0; break; }
            const float px = sqrtf((s1[0]-s0[0])*(s1[0]-s0[0]) + (s1[1]-s0[1])*(s1[1]-s0[1])) / step;
            if (!(px > 1.0e-6f)) { ok = 0; break; }
            const float half_width = (spark ? 1.0f : 1.25f) / px;   /* sparks: 2 px wide (the DC/GC 2x2 px speck); the mech beam 2.5 px */
            for (unsigned k = 0; k < 3; k++) off[j][k] = perp[k] * half_width;
        }
        if (!ok) { if (spark) sa2v_d3d9_spark_refused++; return 0; }
        if (spark) { color[0] |= 0xFF000000u; color[1] |= 0xFF000000u; }   /* the tag alpha back to opaque */
        const unsigned order[6] = {0,1,0, 0,1,1};
        const int side[6] = {1,1,-1, -1,1,-1};
        for (unsigned vtx = 0; vtx < 6; vtx++) {
            const unsigned endpoint = order[vtx];
            float q[3];
            for (unsigned k = 0; k < 3; k++) q[k] = p[endpoint][k] + side[vtx] * off[endpoint][k];
            memcpy(dst + written, q, 12u);
            memcpy(dst + written + 12u, &color[endpoint], 4u);
            written += 16u;
        }
        output_segments++;
    }
    if (!output_segments) return 0;
    if (spark) { sa2v_d3d9_spark_segs += output_segments; sa2v_d3d9_spark_draws++; }
    *out_bytes = written; *out_segments = output_segments;
    return 1;
}

static uint32_t oidx(const sa2v_d3d9 *d, const sa2v_com_obj *o) { return (uint32_t)(o - d->com->objs); }
sa2v_d3d_res *sa2v_d3d9_resof(sa2v_d3d9 *d, sa2v_com_obj *o) { return &d->res[oidx(d, o)]; }
#define RES(o) (&d->res[oidx(d, (o))])
sa2v_com_obj *sa2v_d3d9_obj(sa2v_d3d9 *d, uint32_t addr) { return sa2v_com_lookup(d->com, addr); }
uint32_t sa2v_d3d9_idx(const sa2v_d3d9 *d, uint32_t addr) {
    sa2v_com_obj *o = sa2v_com_lookup(d->com, addr);
    return o ? oidx(d, o) + 1u : 0u;
}
sa2v_d3d_res *sa2v_d3d9_res(sa2v_d3d9 *d, uint32_t addr) {
    sa2v_com_obj *o = sa2v_com_lookup(d->com, addr);
    return o ? RES(o) : NULL;
}
static sa2v_com_obj *obj_of_id(sa2v_d3d9 *d, uint32_t id) { return id && id <= d->com->nobjs ? &d->com->objs[id - 1u] : NULL; }
static int is_kind(sa2v_d3d9 *d, uint32_t addr, unsigned kind) {
    sa2v_com_obj *o = sa2v_com_lookup(d->com, addr);
    return o && RES(o)->live && RES(o)->kind == kind;
}
/* an object address the guest passed where a resource of one of two kinds is expected: its id, 0 for NULL, -1 invalid */
static int64_t res_id(sa2v_d3d9 *d, uint32_t addr, unsigned k1, unsigned k2) {
    if (!addr) return 0;
    sa2v_com_obj *o = sa2v_com_lookup(d->com, addr);
    if (!o || !RES(o)->live || (RES(o)->kind != k1 && RES(o)->kind != k2)) return -1;
    return (int64_t)oidx(d, o) + 1;
}
static uint32_t fail(sa2v_d3d9 *d, uint32_t hr) { d->stats.refused++; return hr; }

/* ----------------------------------------------------------------------------------------- particle_merge (docs/PMERGE.md)
 * run.cfg particle_merge= (sa2v_d3d9_pmerge): consecutive DrawPrimitiveUP calls go to the backend as ONE draw_up when
 * nothing the backend could see happened between them. Rule: a batch is open from its first draw until the first of
 *   (a) a device state change: every setter's "changed" branch, unbind_stream0, state_defaults / teardown / Reset (PMF before
 *       the new value is written, so the batch is drawn with exactly the state its draws had);
 *   (b) any other backend call made by this file (BE / BE0, resource_update_borrowed, draw_up_fill) or by the packet path
 *       (sa2v_d3d9_pm_flush): resource uploads, destroys, clears, other draws, scenes, Present;
 *   (c) a draw it cannot take (another primitive type or stride, not a list / strip, batch full).
 * The pending draws' dirty bits are kept until the batch is drawn (clear_dirty runs then), so the backend gets the same
 * state and the same dirty masks as for the first original draw; the absorbed draws would have had no dirty bit at all.
 * Lists are concatenated. Strips are stitched: last vertex repeated once (twice when the batch has an odd vertex count),
 * then the next strip's first vertex once more, so every bridge triangle repeats a vertex (zero area: no pixel) and every
 * original triangle keeps its vertices, their order and its strip parity (an even start) = same triangles, same order.
 * Only the thread that opened the first batch ever merges (pm_owner_tp); a backend call from another thread does not close it.
 * 2 = verify: draws go to the backend one by one as with 0, a shadow batch is built as with 1 and checked at every append
 * (full device state unchanged since the batch began) and close (the stitched vertices expand to the original triangles). */
int sa2v_d3d9_pmerge;
#define PM_MAX_BYTES 65536u
#define PM_MAX_VERTS 8192u
#define PM_MAX_DRAWS 1024u
enum { PMR_STATE, PMR_BE, PMR_PRIM, PMR_FULL, PMR_EXT, PMR_NR };
/* rv2i (rv2j fix 1): the dirty marks a DEFERRED strip would have sent with its D2 item are carried here (and the accumulators folded as clear_dirty does),
 * so the next serve's take reports only what was written after it, as with items; they go back into the state before the next record of any kind. */
static sa2v_gfx_state rv2i_carry; int sa2v_rv2i_carry_on;
static uint32_t ar_non_ar_gen, ar_expect_gen; static int ar_last_clean_post, ar_last_was_mtx;   /* Wave 15/23 R_AR_BATCH state-epoch tracker */
static __attribute__((noinline)) void rv2i_carry_merge(sa2v_d3d9 *d) {
    sa2v_gfx_state *s = &d->st, *c = &rv2i_carry; const uint32_t k = c->dirty;
    sa2v_rv2i_carry_on = 0; if (!k) return;
    ar_non_ar_gen++;
    s->dirty |= k; c->dirty = 0;
    if (k & SA2V_DIRTY_RS) for (unsigned i = 0; i < SA2V_GFX_RS / 32u; i++) { s->rs_dirty[i] |= c->rs_dirty[i]; c->rs_dirty[i] = 0; }
    if (k & SA2V_DIRTY_SAMPLERS) for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) { s->ss_dirty[i] |= c->ss_dirty[i]; c->ss_dirty[i] = 0; }
    if (k & SA2V_DIRTY_TEXTURES) { s->tex_dirty |= c->tex_dirty; c->tex_dirty = 0; }
    if (k & SA2V_DIRTY_STREAMS) { s->stream_dirty |= c->stream_dirty; c->stream_dirty = 0; }
    if (k & SA2V_DIRTY_VSF) for (unsigned i = 0; i < SA2V_GFX_VS_F / 32u; i++) { s->vsf_dirty[i] |= c->vsf_dirty[i]; c->vsf_dirty[i] = 0; }
    if (k & SA2V_DIRTY_PSF) for (unsigned i = 0; i < SA2V_GFX_PS_F / 32u; i++) { s->psf_dirty[i] |= c->psf_dirty[i]; c->psf_dirty[i] = 0; }
    if (k & SA2V_DIRTY_INTBOOL) { s->vsi_dirty |= c->vsi_dirty; s->psi_dirty |= c->psi_dirty; s->vsb_dirty |= c->vsb_dirty; s->psb_dirty |= c->psb_dirty; c->vsi_dirty = c->psi_dirty = c->vsb_dirty = c->psb_dirty = 0; }
}
#define RV2I_CARRY(d) do { if (__builtin_expect(sa2v_rv2i_carry_on, 0)) rv2i_carry_merge(d); } while (0)
void sa2v_d3d9_rv2i_carry(void) { RV2I_CARRY(sa2v_d3d9_nce_dev); }   /* (other files' records: sa2v_packet.c) */
static struct { uint32_t n, bytes; sa2v_gfx_draw g; const uint8_t *ref; } pm;   /* n = original draws in the open batch (0 = none); ref (native-mt F): a one-draw batch whose bytes stay where the caller placed them (the UP ring) */
static int pm_ref_ok;            /* set by m_DrawPrimitiveUP around pm_take: the vertices are an alias that stays valid until Present (sa2v_d3d9_ptcl_draw_up) */
static const uint8_t *fe_up_src;     /* native-mt J (mt_ptcl=5): the next m_DrawPrimitiveUP reads its vertices HERE (a host copy of the bytes the caller did not write to the game's buffer) */
static const uint8_t *fe_up_alias;   /* the alias of the next m_DrawPrimitiveUP's vertices (same bytes, already in the backend's UP ring), or NULL */
static uint8_t pm_buf[PM_MAX_BYTES] __attribute__((aligned(16)));
static uintptr_t pm_owner_tp;      /* the merging thread (sa2v_self_tp(), 0 = none yet): was a __thread flag, an __emutls_get_address call on every UP draw */
static int pm_owner_set;
static struct { uint32_t eligible, other, batches, absorbed, singles, maxn, close[PMR_NR], foreign, vchecks, vstate_bad, vtri_bad, vappends; } pm_c;
/* verify mode: the originals as they came, and the state the batch began with */
static uint8_t pm_obuf[PM_MAX_BYTES] __attribute__((aligned(16)));
static uint32_t pm_onv[PM_MAX_DRAWS], pm_obytes;
static sa2v_gfx_state pm_snap;
#ifndef __vita__
static int pm_mutant;     /* host only (env SA2V_PMERGE_MUTANT): 1 = constant changes do not close, 2 = strip parity inverted,
                                * 3 = texture changes do not close; the host stream comparison must catch each */
#define PM_MUT(k) (pm_mutant == (k))
#else
#define PM_MUT(k) 0
#endif
static void clear_dirty(sa2v_d3d9 *d);
static void pm_verify_close(uint32_t n);
#ifndef __vita__
static int pm_host_report;
static void pm_atexit(void);
#endif
static __attribute__((noinline)) void pm_close(sa2v_d3d9 *d, unsigned why) {
    if (pm_owner_tp != sa2v_self_tp()) { pm_c.foreign++; return; }
    const uint32_t n = pm.n; pm.n = 0;
    pm_c.close[why]++;
    if (n > 1) { pm_c.batches++; pm_c.absorbed += n - 1u; if (n > pm_c.maxn) pm_c.maxn = n; } else pm_c.singles++;
    if (sa2v_d3d9_pmerge == 2) { pm_verify_close(n); return; }      /* the originals were drawn already */
    if (!sa2v_dlo_pend) DLO_CHK(d);   /* rc29: with an upload still pending the front end lags on purpose; this batch holds only draws made before it */
    const uint8_t *pv = pm.ref ? pm.ref : pm_buf; pm.ref = NULL;
    RV2I_CARRY(d);
    if (d->be.draw_up) d->be.draw_up(d->be.ctx, &d->st, &pm.g, pv, pm.bytes, NULL, 0);
    clear_dirty(d);
}
#define PMF(d, why) do { ar_non_ar_gen++; if (__builtin_expect(pm.n != 0u, 0)) pm_close((d), (why)); } while (0)
void sa2v_d3d9_pm_flush(sa2v_d3d9 *d) { FJ_FOREIGN_V(); PMF(d, PMR_EXT); }
int sa2v_d3d9_pm_pending(void) { return pm.n != 0u && pm_owner_tp == sa2v_self_tp(); }   /* anim replay class B/C: a particle-merge batch is open (the next state change closes it) */

#define BE(d, fn, ...) do { PMF(d, PMR_BE); DLO_CHK(d); RV2I_CARRY(d); if ((d)->be.fn) (d)->be.fn((d)->be.ctx, __VA_ARGS__); } while (0)
#define BE0(d, fn) do { PMF(d, PMR_BE); if ((d)->be.fn) (d)->be.fn((d)->be.ctx); } while (0)
extern int sa2v_rv2n_gc, sa2v_rv2n_gc_prof; int sa2v_d3d9_gc_line(char *b, int n), sa2v_d3d9_gcp_line(char *b, int n, int part);   /* rv2n_gc (stagec-pr1): defined before sa2v_d3d9_fe_draw */

/* ----------------------------------------------------------------------------------------- D3DFORMAT helpers */
uint32_t sa2v_fmt_block(uint32_t f) {
    switch (f) { case 0x31545844u: return 8; case 0x32545844u: case 0x33545844u: case 0x34545844u: case 0x35545844u: return 16; default: return 0; }
}
uint32_t sa2v_fmt_bpp(uint32_t f) {
    switch (f) {
    case 20: return 3;
    case 21: case 22: case 31: case 32: case 33: case 34: case 35: case 62: case 63: case 64: case 67: case 71: case 75: case 77:
    case 79: case 82: case 83: case 102: case 112: case 114: return 4;
    case 23: case 24: case 25: case 26: case 29: case 30: case 40: case 51: case 60: case 61: case 70: case 73: case 80: case 81:
    case 101: case 111: return 2;
    case 27: case 28: case 41: case 50: case 52: return 1;
    case 36: case 110: case 113: case 115: return 8;
    case 116: return 16;
    default: return 0;
    }
}
uint32_t sa2v_level_dim(uint32_t v, uint32_t level) { while (level-- && v > 1u) v >>= 1; return v ? v : 1u; }
uint32_t sa2v_full_chain(uint32_t w, uint32_t h) {
    uint32_t n = 1;
    while (w > 1u || h > 1u) { if (w > 1u) w >>= 1; if (h > 1u) h >>= 1; n++; }
    return n;
}
uint32_t sa2v_fmt_pitch(uint32_t f, uint32_t w) {
    uint32_t b = sa2v_fmt_block(f);
    if (b) return ((w + 3u) / 4u) * b;
    return w * sa2v_fmt_bpp(f);
}
uint32_t sa2v_fmt_rows(uint32_t f, uint32_t h) { return sa2v_fmt_block(f) ? (h + 3u) / 4u : h; }
static uint32_t level_bytes(uint32_t w, uint32_t h, uint32_t f) { return sa2v_fmt_pitch(f, w) * sa2v_fmt_rows(f, h); }
uint32_t sa2v_chain_bytes(uint32_t w, uint32_t h, uint32_t f, uint32_t levels) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < (levels ? levels : 1u); i++) n += level_bytes(sa2v_level_dim(w, i), sa2v_level_dim(h, i), f);
    return n;
}
uint32_t sa2v_chain_offset(uint32_t w, uint32_t h, uint32_t f, uint32_t level) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < level; i++) n += level_bytes(sa2v_level_dim(w, i), sa2v_level_dim(h, i), f);
    return n;
}
static uint32_t prim_verts(uint32_t t, uint32_t n) {
    switch (t) { case 1: return n; case 2: return 2u * n; case 3: return n + 1u; case 4: return 3u * n; case 5: case 6: return n + 2u; default: return 0; }
}
#define AUTOGEN 0x400u
#define LOCK_READONLY 0x10u

/* ----------------------------------------------------------------------------------------- stores (guest heap) */
uint32_t sa2v_d3d9_store(sa2v_d3d9 *d, sa2v_d3d_res *r, uint32_t bytes) {
    if (r->store) return r->store;
    if (!bytes) return 0;
    r->store = sa2v_heap_alloc(d->rt, 0, bytes, 1);
    if (!r->store) { d->stats.refused++; return 0; }
    r->store_bytes = bytes;
    return r->store;
}
/* a lent upload (resource_update_borrowed) may still be read by the backend: wait before the store is written or freed */
static void upload_settle(sa2v_d3d9 *d, sa2v_d3d_res *r) {
    if (!r->upload_ticket) return;
    if (d->be.upload_wait) d->be.upload_wait(d->be.ctx, r->upload_ticket);
    r->upload_ticket = 0; d->stats.borrow_waits++;
}
static void store_free(sa2v_d3d9 *d, sa2v_d3d_res *r) {
    upload_settle(d, r);
    if (r->store) { sa2v_heap_free(d->rt, 0, r->store); r->store = 0; r->store_bytes = 0; }
}

/* Texture stores are transient (unless cfg.keep_stores): the backend copies a level's bytes at every upload
 * (resource_update), so once a lock or a D3DX load has handed them over the guest-heap copy is only dead weight. */
int sa2v_d3d9_free_stores = 1;
unsigned sa2v_d3d9_stores_freed, sa2v_d3d9_store_relocks;
static int is_texture_kind(unsigned k) { return k == SA2V_T_TEXTURE || k == SA2V_T_CUBETEX || k == SA2V_T_VOLTEX; }
/* The bytes of texture `o` are with the backend now. Its store is not freed at once: the game fills level 0 of a new
 * texture (a surface lock) and then calls D3DXFilterTexture, which builds the mips from the store. So the store waits
 * in a short queue and is freed when pushed out by later ones, at Present, or right after D3DXFilterTexture
 * (`now`). Freeing later also lets the recorder copy the locked bytes in the `after` hook of the unlock first. */
static void drop_now(sa2v_d3d9 *d, uint32_t i) {
    sa2v_d3d_res *r = &d->res[i];
    if (!r->live || !r->store || r->locked || !is_texture_kind(r->kind)) return;
    store_free(d, r); r->store_dropped = 1; sa2v_d3d9_stores_freed++;
}
static void pend_remove(sa2v_d3d9 *d, uint32_t i) {
    for (unsigned k = 0; k < SA2V_D3D9_PEND; k++) if (d->pend[k] == i + 1u) d->pend[k] = 0;
}
void sa2v_d3d9_flush_stores(sa2v_d3d9 *d) {
    for (unsigned k = 0; k < SA2V_D3D9_PEND; k++) if (d->pend[k]) { uint32_t i = d->pend[k] - 1u; d->pend[k] = 0; drop_now(d, i); }
}
unsigned sa2v_d3d9_sticky_stores;                   /* textures whose store is kept for good (counted once each) */
void sa2v_d3d9_store_done(sa2v_d3d9 *d, sa2v_com_obj *o, int now) {
    sa2v_d3d_res *r = RES(o); uint32_t i = oidx(d, o);
    if (d->cfg.keep_stores || !sa2v_d3d9_free_stores || !is_texture_kind(r->kind) || !r->store) return;
    /* a texture the game locks again and again (Chao World Black Market shop: six 512x512 A8R8G8B8 textures every frame,
     * 2026-10-27) keeps its store: freeing it at every Present made each next LockRect allocate and zero 1 MB of guest
     * heap and hand the game zeros instead of its last contents (D3D keeps a managed texture's bytes). */
    if (r->relocks >= SA2V_D3D9_STICKY && !now) { pend_remove(d, i); return; }
    pend_remove(d, i);
    if (now) { drop_now(d, i); return; }
    unsigned k = d->pend_next++ % SA2V_D3D9_PEND;
    if (d->pend[k]) { uint32_t old = d->pend[k] - 1u; d->pend[k] = 0; drop_now(d, old); }
    d->pend[k] = i + 1u;
}
/* a texture is being filled again although its store was freed: the earlier bytes are not there (the caller decides
 * whether that matters); counted, and the first few are named in the import trace */
void sa2v_d3d9_store_refill(sa2v_d3d9 *d, sa2v_com_obj *o, const char *how, uint32_t level, uint32_t flags) {
    sa2v_d3d_res *r = RES(o);
    if (!r->store_dropped || r->store) return;       /* the store is still there (queued): nothing lost */
    sa2v_d3d9_store_relocks++;
    if (sa2v_d3d9_store_relocks <= 20 && d->rt->trace_fn) {
        char m[200]; snprintf(m, sizeof m, "d3d9: texture %#x (%ux%u fmt %#x pool %u) %s level %u flags %#x after its store was freed (from %#x)",
                              o->addr, r->w, r->h, r->fmt, r->pool, how, level, flags, d->rt->cur_caller);
        d->rt->trace_fn(d->rt->trace_ctx, m);
    }
}

/* ----------------------------------------------------------------------------------------- state shadow */
static void st_mark_all(sa2v_gfx_state *s) {   /* (shared with the job contexts: C-J1) */
    s->dirty = SA2V_DIRTY_TARGETS | SA2V_DIRTY_VIEWPORT | SA2V_DIRTY_SCISSOR | SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS |
               SA2V_DIRTY_INDICES | SA2V_DIRTY_STREAMS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_RS | SA2V_DIRTY_SAMPLERS |
               SA2V_DIRTY_VSF | SA2V_DIRTY_PSF | SA2V_DIRTY_INTBOOL;
    memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty);
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) s->ss_dirty[i] = 0xFFFEu;
    s->tex_dirty = 0xFFFFu; s->stream_dirty = 0xFFFFu;
    memset(s->vsf_dirty, 0xFF, sizeof s->vsf_dirty); memset(s->psf_dirty, 0xFF, sizeof s->psf_dirty);
    s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0xFFFFu;
}
static void mark_all_dirty(sa2v_d3d9 *d) {
    st_mark_all(&d->st);
    for (unsigned k = 0; k < 2; k++) for (unsigned j = 0; j < 256; j++) d->cgen[k][j] += 0x10000u;   /* rq_const: every memo of the old state is stale */
}
/* the 32-byte mask arrays as NEON zero stores (2 insns on ARM) or eight word stores */
#if defined(__ARM_NEON)
#define Z8(a) do { uint32_t *z_ = (uint32_t *)(void *)(a); const uint32x4_t zv_ = vdupq_n_u32(0u); vst1q_u32(z_, zv_); vst1q_u32(z_ + 4, zv_); } while (0)
#else
#define Z8(a) do { uint32_t *z_ = (uint32_t *)(void *)(a); z_[0] = 0; z_[1] = 0; z_[2] = 0; z_[3] = 0; z_[4] = 0; z_[5] = 0; z_[6] = 0; z_[7] = 0; } while (0)
#endif
_Static_assert(sizeof(((sa2v_gfx_state *)0)->rs_dirty) == 32 && sizeof(((sa2v_gfx_state *)0)->ss_dirty) == 32 &&
               sizeof(((sa2v_gfx_state *)0)->vsf_dirty) == 32 && sizeof(((sa2v_gfx_state *)0)->psf_dirty) == 32, "Z8 clears 32 bytes");
/* NATIVE_S2 s.14d (D1 d1_sparse bit 4): the dirty masks a draw is about to clear are kept in a second, sticky set, so D1 knows which material slots changed since it last looked
 * and re-compares only those against its reference block (the full 1,016-word pass cost ~14 us a replay on the Vita). Off (one load + branch per draw) unless D1 asks. */
#define D1_ACC_CAT_MASK (SA2V_DIRTY_RS | SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF)
static inline void acc_or8(uint32_t dst[8], const uint32_t src[8]) {
#if defined(__ARM_NEON)
    vst1q_u32(dst,     vorrq_u32(vld1q_u32(dst),     vld1q_u32(src)));
    vst1q_u32(dst + 4, vorrq_u32(vld1q_u32(dst + 4), vld1q_u32(src + 4)));
#else
    for (unsigned i = 0; i < 8; i++) dst[i] |= src[i];
#endif
}
int sa2v_d1_acc_on;
static struct { uint32_t cat, rs[8], vsf[8], psf[8]; uint16_t ss[16], tex; } d1_acc;
void sa2v_d3d9_d1_acc(const sa2v_gfx_state *s) {
    const uint32_t c = s->dirty & D1_ACC_CAT_MASK;
    if (!c) return;
    d1_acc.cat |= c;
    if (c & SA2V_DIRTY_RS) acc_or8(d1_acc.rs, s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) { d1_acc.ss[0] |= s->ss_dirty[0]; d1_acc.ss[1] |= s->ss_dirty[1]; }
    if (c & SA2V_DIRTY_TEXTURES) d1_acc.tex |= s->tex_dirty;
    if (c & SA2V_DIRTY_VSF) acc_or8(d1_acc.vsf, s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) { d1_acc.psf[0] |= s->psf_dirty[0]; d1_acc.psf[5] |= s->psf_dirty[5]; }
}
/* renderer v2 Stage 1 (runtime/native/sa2v_nce.c "RV2 serve"): its own sticky set of the same kind, so a serve knows which material slots anyone wrote since its last put */
int sa2v_rv2_acc_on;
static struct { uint32_t cat, rs[8], vsf[8], psf[8]; uint16_t ss[2], tex; } rv2_acc;
static void sa2v_d3d9_rv2_acc(const sa2v_gfx_state *s) {
    const uint32_t c = s->dirty & D1_ACC_CAT_MASK;
    if (!c) return;
    rv2_acc.cat |= c;
    if (c & SA2V_DIRTY_RS) acc_or8(rv2_acc.rs, s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) { rv2_acc.ss[0] |= s->ss_dirty[0]; rv2_acc.ss[1] |= s->ss_dirty[1]; }
    if (c & SA2V_DIRTY_TEXTURES) rv2_acc.tex |= s->tex_dirty;
    if (c & SA2V_DIRTY_VSF) acc_or8(rv2_acc.vsf, s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) { rv2_acc.psf[0] |= s->psf_dirty[0]; rv2_acc.psf[5] |= s->psf_dirty[5]; }
}
/* anim replay class A (sa2v_animreplay.c): sticky dirty accumulator for sparse eq_ok (rv1214v + Wave 21B O(1) delta) */
int sa2v_ar_acc_on;
static uint32_t ar_v2_gen = 0xFFFFFFFFu;
static struct { uint32_t cat, rs[8], vsf[8], psf[8]; uint16_t ss[2], tex; } ar_acc;
static void sa2v_d3d9_ar_acc(const sa2v_gfx_state *s) {
    const uint32_t c = s->dirty & D1_ACC_CAT_MASK;
    if (!c) return;
    ar_acc.cat |= c;
    if (c & SA2V_DIRTY_RS) acc_or8(ar_acc.rs, s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) { ar_acc.ss[0] |= s->ss_dirty[0]; ar_acc.ss[1] |= s->ss_dirty[1]; }
    if (c & SA2V_DIRTY_TEXTURES) ar_acc.tex |= s->tex_dirty;
    if (c & SA2V_DIRTY_VSF) {
        /* Wave 21B: skip dead c0..3 & c12..15 in vsf[0], >c163 in vsf[5], and vsf[6..7] (never in sa2v_d1_slots) */
        ar_acc.vsf[0] |= s->vsf_dirty[0] & 0xFFFF0FF0u;
        ar_acc.vsf[1] |= s->vsf_dirty[1];
        ar_acc.vsf[2] |= s->vsf_dirty[2];
        ar_acc.vsf[3] |= s->vsf_dirty[3];
        ar_acc.vsf[4] |= s->vsf_dirty[4];
        ar_acc.vsf[5] |= s->vsf_dirty[5] & 0x0000000Fu;
    }
    if (c & SA2V_DIRTY_PSF) { ar_acc.psf[0] |= s->psf_dirty[0]; ar_acc.psf[5] |= s->psf_dirty[5]; }
}
static void sa2v_d3d9_acc_fold(const sa2v_gfx_state *s) {
    const int d1_on = sa2v_d1_acc_on, rv2_on = sa2v_rv2_acc_on, ar_on = sa2v_ar_acc_on;
    if (__builtin_expect(!(d1_on | rv2_on | ar_on), 0)) return;
    const uint32_t c = s->dirty & D1_ACC_CAT_MASK;
    if (!c) return;
    if (__builtin_expect(!d1_on && rv2_on && ar_on, 1)) {
        /* Wave 33/34A: exact-slot-masked single-pass rv2_acc + ar_acc fold (never falsely dirties on dl_obj c0..3/c12..15/ps100..103!) */
        uint32_t cat_rv2 = c & (SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS);
        uint32_t cat_ar  = cat_rv2;
        if (c & SA2V_DIRTY_RS) {
            const uint32_t r0 = s->rs_dirty[0], r1 = s->rs_dirty[1], r2 = s->rs_dirty[2], r3 = s->rs_dirty[3];
            const uint32_t r4 = s->rs_dirty[4], r5 = s->rs_dirty[5], r6 = s->rs_dirty[6] & 0x3FFFFu;
            if ((r0 | r1 | r2 | r3 | r4 | r5 | r6) != 0u) {
                cat_rv2 |= SA2V_DIRTY_RS; cat_ar |= SA2V_DIRTY_RS;
                rv2_acc.rs[0] |= r0; rv2_acc.rs[1] |= r1; rv2_acc.rs[2] |= r2; rv2_acc.rs[3] |= r3;
                rv2_acc.rs[4] |= r4; rv2_acc.rs[5] |= r5; rv2_acc.rs[6] |= r6;
                ar_acc.rs[0]  |= r0; ar_acc.rs[1]  |= r1; ar_acc.rs[2]  |= r2; ar_acc.rs[3]  |= r3;
                ar_acc.rs[4]  |= r4; ar_acc.rs[5]  |= r5; ar_acc.rs[6]  |= r6;
            }
        }
        if (c & SA2V_DIRTY_SAMPLERS) {
            const uint16_t s0 = s->ss_dirty[0], s1 = s->ss_dirty[1];
            if ((s0 | s1) != 0u) {
                cat_rv2 |= SA2V_DIRTY_SAMPLERS; cat_ar |= SA2V_DIRTY_SAMPLERS;
                rv2_acc.ss[0] |= s0; rv2_acc.ss[1] |= s1;
                ar_acc.ss[0]  |= s0; ar_acc.ss[1]  |= s1;
            }
        }
        if (c & SA2V_DIRTY_TEXTURES) {
            const uint16_t td = s->tex_dirty & 3u;
            if (td != 0u) {
                cat_rv2 |= SA2V_DIRTY_TEXTURES; cat_ar |= SA2V_DIRTY_TEXTURES;
                rv2_acc.tex |= td; ar_acc.tex |= td;
            }
        }
        if (c & SA2V_DIRTY_VSF) {
            const uint32_t v0 = s->vsf_dirty[0] & 0xFFFF0FF0u, v1 = s->vsf_dirty[1], v2 = s->vsf_dirty[2];
            const uint32_t v3 = s->vsf_dirty[3], v4 = s->vsf_dirty[4], v5 = s->vsf_dirty[5] & 0x0000000Fu;
            if ((v0 | v1 | v2 | v3 | v4 | v5) != 0u) {
                cat_rv2 |= SA2V_DIRTY_VSF; cat_ar |= SA2V_DIRTY_VSF;
                rv2_acc.vsf[0] |= v0; rv2_acc.vsf[1] |= v1; rv2_acc.vsf[2] |= v2;
                rv2_acc.vsf[3] |= v3; rv2_acc.vsf[4] |= v4; rv2_acc.vsf[5] |= v5;
                ar_acc.vsf[0]  |= v0; ar_acc.vsf[1]  |= v1; ar_acc.vsf[2]  |= v2;
                ar_acc.vsf[3]  |= v3; ar_acc.vsf[4]  |= v4; ar_acc.vsf[5]  |= v5;
            }
        }
        if (c & SA2V_DIRTY_PSF) {
            const uint32_t p0 = s->psf_dirty[0], p5 = s->psf_dirty[5] & 0x0000000Fu;
            if ((p0 | p5) != 0u) {
                cat_rv2 |= SA2V_DIRTY_PSF; cat_ar |= SA2V_DIRTY_PSF;
                rv2_acc.psf[0] |= p0; rv2_acc.psf[5] |= p5;
                ar_acc.psf[0]  |= p0; ar_acc.psf[5]  |= p5;
            }
        }
        if (cat_rv2) { rv2_acc.cat |= cat_rv2; ar_acc.cat |= cat_ar; }
        return;
    }
    if (d1_on)  sa2v_d3d9_d1_acc(s);
    if (rv2_on) sa2v_d3d9_rv2_acc(s);
    if (ar_on)  sa2v_d3d9_ar_acc(s);
}
static __attribute__((noinline)) void clear_dirty_slow(sa2v_d3d9 *d) {
    FET_SUB(FET_SUB_CLEAR_DIRTY);   /* one shared copy (inlined it doubled m_DrawPrimitive) */
    /* after every draw: only the masks whose category is set can be non-zero (every writer sets both), so clear just
     * those (the full clear wrote ~200 bytes per draw) */
    sa2v_gfx_state *s = &d->st;
    const uint32_t c = s->dirty;
    if (!c) return;
    sa2v_d3d9_acc_fold(s);
    ar_v2_gen = ar_non_ar_gen - 1u;
    s->dirty = 0;
    if (__builtin_expect(c == SA2V_DIRTY_TEXTURES, 0)) { s->tex_dirty = 0; return; }
    if (c & SA2V_DIRTY_RS) Z8(s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) Z8(s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) Z8(s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) Z8(s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
static inline void clear_dirty(sa2v_d3d9 *d) {
    if (__builtin_expect(d->st.dirty != 0u, 0)) clear_dirty_slow(d);
}
static void state_defaults(sa2v_d3d9 *d, int depth, uint32_t w, uint32_t h) {
    sa2v_gfx_state *s = &d->st;
    static const struct { uint16_t rs; uint32_t v; } k[] = {
        {7, 0}, {8, 3}, {9, 2}, {14, 1}, {15, 0}, {16, 1}, {19, 1}, {20, 0}, {22, 3}, {23, 4}, {24, 0}, {25, 8}, {26, 0}, {27, 0},
        {28, 0}, {29, 0}, {34, 0}, {35, 0}, {36, 0}, {37, 0x3F800000u}, {38, 0x3F800000u}, {48, 0}, {52, 0}, {53, 1}, {54, 1}, {55, 1},
        {56, 8}, {57, 0}, {58, 0xFFFFFFFFu}, {59, 0xFFFFFFFFu}, {60, 0xFFFFFFFFu}, {136, 1}, {137, 1}, {139, 0}, {141, 1},
        {148, 0}, {154, 0x3F800000u}, {155, 0x3F800000u}, {161, 1}, {162, 0xFFFFFFFFu}, {166, 0x42800000u}, {168, 0xF},
        {171, 1}, {174, 0}, {175, 0}, {185, 0}, {186, 1}, {187, 1}, {188, 1}, {189, 8}, {193, 0xFFFFFFFFu}, {194, 0}, {195, 0},
        {206, 0}, {207, 1}, {208, 0}, {209, 1}
    };
    PMF(d, PMR_STATE);
    memset(s, 0, sizeof *s);
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) s->rs[k[i].rs] = k[i].v;
    s->rs[7] = depth ? 1u : 0u;
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) {
        s->ss[i][1] = s->ss[i][2] = s->ss[i][3] = 1;       /* ADDRESS U/V/W = WRAP */
        s->ss[i][5] = s->ss[i][6] = 1;                     /* MAG/MIN = POINT */
        s->ss[i][10] = 1;                                  /* MAXANISOTROPY */
        s->ss[i][13] = 256;
    }
    for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) s->stream[i].freq = 1;
    s->vp.x = 0; s->vp.y = 0; s->vp.w = w; s->vp.h = h; s->vp.minz = 0.0f; s->vp.maxz = 1.0f;
    s->scissor.left = 0; s->scissor.top = 0; s->scissor.right = (int32_t)w; s->scissor.bottom = (int32_t)h;
    mark_all_dirty(d);
}

/* ----------------------------------------------------------------------------------------- object lifetime */
static sa2v_com_obj *owner_of(sa2v_d3d9 *d, sa2v_com_obj *o) {
    sa2v_d3d_res *r = RES(o);
    return r->parent ? obj_of_id(d, r->parent) : o;
}
static void res_desc(sa2v_d3d9 *d, sa2v_com_obj *o, sa2v_gfx_resource *g) {
    sa2v_d3d_res *r = RES(o);
    memset(g, 0, sizeof *g);
    g->id = oidx(d, o) + 1u; g->guest_addr = o->addr;
    switch (r->kind) {
    case SA2V_T_TEXTURE: g->kind = SA2V_RES_TEXTURE; break;
    case SA2V_T_CUBETEX: g->kind = SA2V_RES_CUBE; break;
    case SA2V_T_VOLTEX: g->kind = SA2V_RES_VOLUME; break;
    case SA2V_T_SURFACE: g->kind = SA2V_RES_SURFACE; break;
    case SA2V_T_VB: g->kind = SA2V_RES_VB; break;
    case SA2V_T_IB: g->kind = SA2V_RES_IB; break;
    case SA2V_T_DECL: g->kind = SA2V_RES_DECL; break;
    case SA2V_T_VS: g->kind = SA2V_RES_VS; break;
    case SA2V_T_PS: g->kind = SA2V_RES_PS; break;
    default: g->kind = 0; break;
    }
    g->width = r->w; g->height = r->h; g->depth = r->d; g->levels = r->levels; g->format = r->fmt; g->usage = r->usage; g->pool = r->pool;
    g->parent_id = r->parent; g->level = r->level; g->face = r->face;
    if ((r->kind == SA2V_T_DECL || r->kind == SA2V_T_VS || r->kind == SA2V_T_PS) && r->store) {
        g->code = d->rt->mem + r->store; g->code_bytes = r->aux;
    }
}
extern unsigned sa2v_d3dx_lazy_live; int sa2v_d3dx_realise(sa2v_d3d9 *d, sa2v_com_obj *t); void sa2v_d3dx_lazy_drop(sa2v_d3d_res *r);   /* sa2v_d3dx.c: lazy PNG textures */
static void destroy_obj(sa2v_d3d9 *d, sa2v_com_obj *o);
static uint32_t release_owner(sa2v_d3d9 *d, sa2v_com_obj *own) {
    if (!own->refs) return 0;
    own->refs--;
    if (own->refs == 0 && !RES(own)->implicit) { destroy_obj(d, own); return 0; }
    return own->refs;
}
static void addref_id(sa2v_d3d9 *d, uint32_t id) {
    sa2v_com_obj *o = obj_of_id(d, id);
    if (o && o->live) owner_of(d, o)->refs++;
}
static void release_id(sa2v_d3d9 *d, uint32_t id) {
    sa2v_com_obj *o = obj_of_id(d, id);
    if (o && o->live) release_owner(d, owner_of(d, o));
}
static void bind_swap(sa2v_d3d9 *d, uint32_t *slot, uint32_t id) {
    uint32_t old = *slot;
    if (old == id) return;
    if (id) addref_id(d, id);
    *slot = id;
    if (old) release_id(d, old);
}
/* Deferred release (sa2v_d3d9_defer_release): the bind methods below that may run without the runtime lock never destroy;
 * a resource whose last reference they drop waits in d->zq until sa2v_d3d9_drain_releases, called only from methods that
 * always hold the lock. A queued resource is destroyed only if it is still live, still marked (new_obj clears the mark
 * of a reused slot) and still has no reference (a stale pointer may have bound it again meanwhile). */
int sa2v_d3d9_defer_release;
static void release_id_deferred(sa2v_d3d9 *d, uint32_t id) {
    sa2v_com_obj *o = obj_of_id(d, id);
    if (!o || !o->live) return;
    sa2v_com_obj *own = owner_of(d, o);
    if (!own->refs) return;                            /* as release_owner */
    own->refs--;
    if (own->refs == 0 && !RES(own)->implicit) {
        sa2v_d3d_res *r = RES(own);
        if (!r->zombie) { r->zombie = 1; d->zq[d->nzq++] = (uint16_t)oidx(d, own); d->stats.deferred_destroys++; }
    }
}
/* bind_swap for the methods that may run unlocked */
static void bind_swap_u(sa2v_d3d9 *d, uint32_t *slot, uint32_t id) {
    if (!sa2v_d3d9_defer_release) { bind_swap(d, slot, id); return; }
    uint32_t old = *slot;
    if (old == id) return;
    if (id) addref_id(d, id);
    *slot = id;
    if (old) release_id_deferred(d, old);
}
static void device_teardown(sa2v_d3d9 *d);
static void destroy_obj(sa2v_d3d9 *d, sa2v_com_obj *o);
void sa2v_d3d9_drain_releases(sa2v_d3d9 *d) {
    for (uint32_t k = 0; k < d->nzq; k++) {        /* destroy_obj never queues, so the queue cannot grow while draining */
        uint32_t i = d->zq[k];
        sa2v_d3d_res *r = &d->res[i];
        if (!r->zombie) continue;
        r->zombie = 0;
        sa2v_com_obj *o = &d->com->objs[i];
        if (r->live && o->live && o->refs == 0 && !r->implicit) destroy_obj(d, o);
    }
    d->nzq = 0;
}
#define DRAIN(d) do { if ((d)->nzq) sa2v_d3d9_drain_releases(d); } while (0)
/* Phase 2 packets V5 (contract P-C1): rt_epoch = the identity of the bound targets, a hash of st.rt[0..3], st.ds and the
 * count of device resets / teardowns; recomputed where those change (a BeginScene does not change it) */
static uint32_t s_rt_resets;
static void rt_epoch_update(sa2v_d3d9 *d) {
    uint32_t h = 2166136261u ^ s_rt_resets;
    for (unsigned i = 0; i < SA2V_GFX_RTS; i++) h = (h ^ d->st.rt[i]) * 16777619u;
    d->rt_epoch = (h ^ d->st.ds) * 16777619u;
}
void (*sa2v_d3d9_lbk_destroy_hook)(uint32_t id);   /* land bake (sa2v_landbake.c): an id a baked draw may name is being destroyed */
void (*sa2v_d3d9_mbk_destroy_hook)(uint32_t id);   /* model bake (sa2v_mbake.c): the same for its baked calls */
static void destroy_obj(sa2v_d3d9 *d, sa2v_com_obj *o) {
    sa2v_d3d_res *r = RES(o);
    if (!r->live) return;
    FJ_SYNC();                                         /* no job reads the resource table while it changes */
    if (r->kind == SA2V_T_TEXTURE || r->kind == SA2V_T_CUBETEX || r->kind == SA2V_T_VOLTEX || r->kind == SA2V_T_VB || r->kind == SA2V_T_DECL
        || r->kind == SA2V_T_IB || r->kind == SA2V_T_VS || r->kind == SA2V_T_PS) {
        d->res_gen++;
        const uint32_t did = oidx(d, o) + 1u;
        { extern void sa2v_d3d9_cui_snap_destroy(const sa2v_d3d9 *dev, uint32_t id); sa2v_d3d9_cui_snap_destroy(d, did); }
        if (__builtin_expect(sa2v_d3d9_lbk_destroy_hook != NULL, 0)) sa2v_d3d9_lbk_destroy_hook(did);
        { extern void sa2v_ow_destroy(uint32_t id) __attribute__((weak)); if (&sa2v_ow_destroy) sa2v_ow_destroy(did); }
        if (__builtin_expect(sa2v_d3d9_mbk_destroy_hook != NULL, 0)) sa2v_d3d9_mbk_destroy_hook(did); }                                  /* ids resolved by sa2v_d3d9_fe_*_id or held by a Phase 2 packet (sa2v_packet.h V1)
                                                        * may name this one: stale (IB / VS / PS added for the packets, 2026-10-28) */
    if (r->kind == SA2V_T_DEVICE) { device_teardown(d); }
    /* level surfaces first */
    if (r->kind == SA2V_T_TEXTURE || r->kind == SA2V_T_CUBETEX) {
        uint32_t id = oidx(d, o) + 1u;
        for (uint32_t i = 0; i < d->com->nobjs; i++)
            if (d->res[i].live && d->res[i].parent == id) {
                sa2v_com_obj *c = &d->com->objs[i];
                sa2v_gfx_resource g; res_desc(d, c, &g);
                BE(d, resource_destroy, &g);
                d->stats.destroyed[d->res[i].kind]++;
                d->res[i].live = 0;
                sa2v_com_free(d->com, c);
            }
    }
    if (r->kind >= SA2V_T_TEXTURE && r->kind <= SA2V_T_PS && r->kind != SA2V_T_VOLUME) {
        sa2v_gfx_resource g; res_desc(d, o, &g);
        BE(d, resource_destroy, &g);
    }
    pend_remove(d, oidx(d, o));
    store_free(d, r);
    if (r->lazy_src) sa2v_d3dx_lazy_drop(r);      /* a lazy PNG texture that was never used */
    d->stats.destroyed[r->kind]++;
    r->live = 0;
    sa2v_com_free(d->com, o);
}

static sa2v_com_obj *new_obj_body(sa2v_d3d9 *d, unsigned kind);
static sa2v_com_obj *new_obj(sa2v_d3d9 *d, unsigned kind) { HC_T0(t_); sa2v_com_obj *o = new_obj_body(d, kind); HC_T1(t_, HC_NEWOBJ, 0); return o; }
static sa2v_com_obj *new_obj_body(sa2v_d3d9 *d, unsigned kind) {
    FJ_SYNC();                                         /* no job reads the resource table while it changes */
    if (kind == SA2V_T_TEXTURE || kind == SA2V_T_CUBETEX || kind == SA2V_T_VOLTEX || kind == SA2V_T_VB || kind == SA2V_T_DECL
        || kind == SA2V_T_IB || kind == SA2V_T_VS || kind == SA2V_T_PS) fj_creates++;   /* job resource generation (with res_gen) */
    DRAIN(d);                                          /* creation runs locked: free the deferred slots first */
    int t = d->ty[kind];
    if (t < 0) { sa2v_trap(d->rt, "d3d9: no COM type for interface kind %u", kind); return NULL; }
    HC_T0(tc_); sa2v_com_obj *o = sa2v_com_new(d->com, t, NULL); HC_T1(tc_, HC_COMNEW, 0);
    if (!o) return NULL;
    sa2v_d3d_res *r = RES(o);
    memset(r, 0, sizeof *r);
    r->kind = (uint8_t)kind; r->live = 1;
    d->stats.created[kind]++;
    r->refs_owner = d->rt->cur_caller;
    return o;
}

#ifndef SA2V_COMLIVE_FRAMES
#define SA2V_COMLIVE_FRAMES 1800u
#endif
/* COMLIVE: the evidence for the "COM: object pool full" throw-outs (2026-11-08). Per kind: created / destroyed / live / sum of
 * reference counts; then the three guest call sites that created most of the live textures (T) and level surfaces (S). */
int sa2v_d3d9_comlive_line(sa2v_d3d9 *d, char *buf, size_t n) {
    uint32_t live[SA2V_T_COUNT] = {0}, refs[SA2V_T_COUNT] = {0}, total = 0, orphan = 0;
    struct { uint32_t pc, n; } top[4][3]; memset(top, 0, sizeof top);
    struct { uint32_t pc, n; } sites[4][48]; unsigned ns[4] = {0, 0, 0, 0};
    for (uint32_t i = 0; i < d->com->nobjs; i++) {
        if (!d->com->objs[i].live) continue;
        total++;
        const sa2v_d3d_res *r = &d->res[i];
        if (!r->live || r->kind >= SA2V_T_COUNT) continue;
        live[r->kind]++; refs[r->kind] += d->com->objs[i].refs;
        if (r->kind == SA2V_T_SURFACE && r->parent && !d->com->objs[r->parent - 1u].live) orphan++;
        int g = r->kind == SA2V_T_TEXTURE ? 0 : r->kind == SA2V_T_SURFACE ? 1 :
                r->kind == SA2V_T_VB ? 2 : r->kind == SA2V_T_IB ? 3 : -1;
        if (g < 0) continue;
        unsigned k; for (k = 0; k < ns[g]; k++) if (sites[g][k].pc == r->refs_owner) break;
        if (k == ns[g]) { if (k >= 48) continue; sites[g][k].pc = r->refs_owner; sites[g][k].n = 0; ns[g]++; }
        sites[g][k].n++;
    }
    for (int g = 0; g < 4; g++) for (unsigned k = 0; k < ns[g]; k++) {
        for (int j = 0; j < 3; j++) if (sites[g][k].n > top[g][j].n) { for (int m = 2; m > j; m--) top[g][m] = top[g][m - 1]; top[g][j].pc = sites[g][k].pc; top[g][j].n = sites[g][k].n; break; }
    }
    int w = snprintf(buf, n, "COMLIVE pool %u/%u (nobjs %u) d3d live %u orphan surfaces %u |", total, SA2V_COM_MAX_OBJ, d->com->nobjs, total, orphan);
    for (unsigned k = 0; k < SA2V_T_COUNT && w < (int)n - 80; k++) {
        if (!d->stats.created[k]) continue;
        w += snprintf(buf + w, n - (size_t)w, " %s %u/%u/%u r%u;", sa2v_d3d9_kind_name(k), d->stats.created[k], d->stats.destroyed[k], live[k], refs[k]);
    }
    w += snprintf(buf + w, n - (size_t)w, " (kind created/destroyed/live rRefs) | top sites");
    static const char *const labels[4] = {"T", "S", "VB", "IB"};
    for (int g = 0; g < 4 && w < (int)n - 48; g++) {
        w += snprintf(buf + w, n - (size_t)w, " %s", labels[g]);
        for (int j = 0; j < 3 && w < (int)n - 40; j++) if (top[g][j].n)
            w += snprintf(buf + w, n - (size_t)w, " %x:%u", top[g][j].pc, top[g][j].n);
    }
    return w;
}

void sa2v_d3d9_comlive_event(sa2v_d3d9 *d, const char *event) {
    if (!d || !d->rt || !d->rt->trace_fn) return;
    char line[768], full[800];
    sa2v_d3d9_comlive_line(d, line, sizeof line);
    snprintf(full, sizeof full, "COMLIVE event=%s %s", event, line);
    d->rt->trace_fn(d->rt->trace_ctx, full);
}
static void announce(sa2v_d3d9 *d, sa2v_com_obj *o) { HC_T0(t_); sa2v_gfx_resource g; res_desc(d, o, &g); BE(d, resource_create, &g); HC_T1(t_, HC_ANNOUNCE, 0); }

/* ---- NCE static geometry blocks (see sa2v_d3d9.h). Never destroyed (the device lives for the whole run); the objects are private: their only
 * references are the ones the draw binds take and release. */
sa2v_d3d9 *sa2v_d3d9_nce_dev;
uint32_t sa2v_d3d9_nce_fe_draws;   /* static draws the front end made (NCE line) */
/* NCE l730 version: bumped whenever a vertex-shader constant register of the light / material window of 0x42C730 (c40-58, c70-81) CHANGES VALUE (set_consts_src / sa2v_d3d9_set_const_f are the only writers of st.vsf);
 * a memo that recorded the counter after the leaf ran and still sees it equal knows those registers hold what the leaf left, without comparing 31 registers. */
uint32_t sa2v_d3d9_nce_lver;
/* NCE l730 result cache (sa2v_nce.c): while a leaf execution is recorded (cap != 0) every constant upload reports its registers: the 31 of the window into the mask, anything else = foreign */
uint32_t sa2v_d3d9_l7c_cap, sa2v_d3d9_l7c_mask, sa2v_d3d9_l7c_foreign;
void sa2v_d3d9_l7c_note(int ps, uint32_t start, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) { const uint32_t r = start + i;
        if (ps ? (r - 100u < 4u) : (r < 4u || r - 12u < 4u)) continue;   /* (dl_obj's deferred matrix upload flushed by a compare inside the leaf: not the leaf's) */
        if (!ps && r - 40u < 19u) sa2v_d3d9_l7c_mask |= 1u << (r - 40u); else if (!ps && r - 70u < 12u) sa2v_d3d9_l7c_mask |= 1u << (r - 70u + 19u); else sa2v_d3d9_l7c_foreign = 1; }
}
void sa2v_d3d9_set_const_f(sa2v_d3d9 *d, int ps, uint32_t start, const float *v, uint32_t count);
#define NCE_LREG(r) (((r) - 40u) < 19u || ((r) - 70u) < 12u)
#define NCE_MAXBLK 20u
#define NCX_VS_LEN  3496u            /* the universal VS 5507882cdba5: token bytes / FNV-1a (set from the host print, tools/ncx) */
#define NCX_VS_HASH 0x985E2EE0u
static struct {
    uint32_t vb, ib, vbytes, ibytes, vhi, ihi;
    uint8_t *vbuf, *ibuf;
#if defined(__vita__)
    SceUID uid;
#endif
} nce_blk[NCE_MAXBLK];   /* front-end ids (object index + 1) + CPU-readable shadow for OBJWORLD */
static void nce_blk_free_shadows(void) {
    for (unsigned k = 0; k < NCE_MAXBLK; k++) {
#if defined(__vita__)
        if (nce_blk[k].uid > 0) sceKernelFreeMemBlock(nce_blk[k].uid);
#else
        if (nce_blk[k].vbuf) free(nce_blk[k].vbuf);
#endif
    }
}
static void nce_blk_alloc_shadow(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) {
    const size_t tot = ((size_t)vb_bytes + (size_t)ib_bytes + 4095u) & ~4095u;
#if defined(__vita__)
    SceUID uid = sceKernelAllocMemBlock("sa2v_nce_sh", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)tot, NULL);
    if (uid < 0) return;
    void *base = NULL;
    if (sceKernelGetMemBlockBase(uid, &base) < 0 || !base) { sceKernelFreeMemBlock(uid); return; }
    nce_blk[k].uid = uid;
    nce_blk[k].vbuf = (uint8_t *)base;
    nce_blk[k].ibuf = (uint8_t *)base + vb_bytes;
#else
    uint8_t *base = (uint8_t *)calloc(1, tot);
    if (!base) return;
    nce_blk[k].vbuf = base;
    nce_blk[k].ibuf = base + vb_bytes;
#endif
    nce_blk[k].vbytes = vb_bytes;
    nce_blk[k].ibytes = ib_bytes;
}
int sa2v_d3d9_nce_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || k >= NCE_MAXBLK || !vb_bytes || !ib_bytes) return -1;
    if (nce_blk[k].vb) return 0;
    sa2v_com_obj *v = new_obj(d, SA2V_T_VB);
    if (!v) return -1;
    { sa2v_d3d_res *r = RES(v); r->w = vb_bytes; r->usage = 8u /* D3DUSAGE_WRITEONLY */; r->fmt = 0; r->pool = 1u; }
    sa2v_com_obj *i = new_obj(d, SA2V_T_IB);
    if (!i) return -1;
    { sa2v_d3d_res *r = RES(i); r->w = ib_bytes; r->usage = 8u; r->fmt = 101u /* D3DFMT_INDEX16 */; r->pool = 1u; }
    announce(d, v); announce(d, i);
    nce_blk[k].vb = oidx(d, v) + 1u; nce_blk[k].ib = oidx(d, i) + 1u;
    if (k < 8u || k >= 12u) nce_blk_alloc_shadow(k, vb_bytes, ib_bytes);
    return 0;
}
/* NCE leaf elision (sa2v_nce.c): 1 when nothing but the model-matrix registers (VS c0-3 / c12-15, PS c100-103) and the stream / index bindings changed since the last draw or clear
 * (the dirty masks are cleared after every draw / clear and set only by value-changing setters), and no draw happened since the engine's last one (draws == last). */
int sa2v_d3d9_nce_clean(uint32_t last_draws) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || d->stats.draws != last_draws) return 0;
    if (d->st.dirty & ~(SA2V_DIRTY_VSF | SA2V_DIRTY_PSF | SA2V_DIRTY_STREAMS | SA2V_DIRTY_INDICES)) return 0;
    if (d->st.dirty & SA2V_DIRTY_VSF) {
        uint32_t m[SA2V_GFX_VS_F / 32u]; memcpy(m, d->st.vsf_dirty, sizeof m);
        m[0] &= ~0xF00Fu;                                   /* c0-3, c12-15 */
        for (unsigned i = 0; i < SA2V_GFX_VS_F / 32u; i++) if (m[i]) return 0;
    }
    if (d->st.dirty & SA2V_DIRTY_PSF) {
        uint32_t m[SA2V_GFX_PS_F / 32u]; memcpy(m, d->st.psf_dirty, sizeof m);
        m[3] &= ~(0xFu << 4);                               /* c100-103 */
        for (unsigned i = 0; i < SA2V_GFX_PS_F / 32u; i++) if (m[i]) return 0;
    }
    return 1;
}
#ifndef __vita__
/* host debug (SA2V_NCE_DBG): save the device state / print which fields differ from a saved copy */
static sa2v_gfx_state nce_dbg_saved;
void sa2v_d3d9_nce_dbg_save(void) { if (sa2v_d3d9_nce_dev) nce_dbg_saved = sa2v_d3d9_nce_dev->st; }
void sa2v_d3d9_nce_dbg_rsmask(uint32_t m[8]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (nce_dbg_saved.rs[i] != d->st.rs[i]) m[i >> 5] |= 1u << (i & 31); }
void sa2v_d3d9_nce_dbg_cmask(uint32_t vm[8], uint32_t pm[8]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < SA2V_GFX_VS_F && i < 256; i++) if (memcmp(nce_dbg_saved.vsf[i], d->st.vsf[i], 16)) vm[i >> 5] |= 1u << (i & 31); for (unsigned i = 0; i < SA2V_GFX_PS_F && i < 256; i++) if (memcmp(nce_dbg_saved.psf[i], d->st.psf[i], 16)) pm[i >> 5] |= 1u << (i & 31); }
void sa2v_d3d9_nce_dbg_diff(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; const sa2v_gfx_state *a = &nce_dbg_saved, *b = &d->st;
    for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (a->rs[i] != b->rs[i]) fprintf(stderr, "  diff rs[%u] %x -> %x\n", i, a->rs[i], b->rs[i]);
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) { if (a->tex[i] != b->tex[i]) fprintf(stderr, "  diff tex[%u]\n", i); for (unsigned t = 0; t < SA2V_GFX_SS_TYPES; t++) if (a->ss[i][t] != b->ss[i][t]) fprintf(stderr, "  diff ss[%u][%u] %x -> %x\n", i, t, a->ss[i][t], b->ss[i][t]); }
    for (unsigned r = 0; r < SA2V_GFX_VS_F; r++) if (memcmp(a->vsf[r], b->vsf[r], 16) && !(r < 4 || (r >= 12 && r < 16))) fprintf(stderr, "  diff vsf c%u: %g %g %g %g -> %g %g %g %g\n", r, a->vsf[r][0], a->vsf[r][1], a->vsf[r][2], a->vsf[r][3], b->vsf[r][0], b->vsf[r][1], b->vsf[r][2], b->vsf[r][3]);
    for (unsigned r = 0; r < SA2V_GFX_PS_F; r++) if (memcmp(a->psf[r], b->psf[r], 16) && !(r >= 100 && r < 104)) fprintf(stderr, "  diff psf c%u\n", r);
    if (a->vs != b->vs || a->ps != b->ps || a->decl != b->decl) fprintf(stderr, "  diff shader/decl\n");
}
#endif
/* NCE l730 footprint: the vertex-shader registers 0x42C730 writes (c40-58, c70-81) */
static const uint8_t k_l7_regs[31] = { 40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58, 70,71,72,73,74,75,76,77,78,79,80,81 };
void sa2v_d3d9_nce_vs_snap(float out[31][4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < 31; i++) memcpy(out[i], d->st.vsf[k_l7_regs[i]], 16); }
/* the guest light block lanes vs the registers 0x4241E0 uploaded from them (c40-42 <- rs+258h + 4i, c52-54 <- rs+288h + 4i): equal = the front end holds what the block says */
int sa2v_d3d9_nce_vs_consistent(const uint8_t *rsblk /* rs + 0x258 .. rs + 0x2D8 */) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0;
    for (unsigned i = 0; i < 3; i++) { if (memcmp(d->st.vsf[40 + i], rsblk + 4 * i, 16)) return 0; if (memcmp(d->st.vsf[52 + i], rsblk + 0x30 + 4 * i, 16)) return 0; }
    return 1;
}
/* NCE result caches (sa2v_nce.c l7c / l3c): the registers a cached leaf execution uploaded, set as its uploads set them (value compare, dirty bit, l730 version) */
int sa2v_d3d9_put31_nogen;   /* host mutant (SA2V_PUT31_NOGEN=1): the pre-s.14 behaviour */
void sa2v_d3d9_nce_vs_put31(uint32_t mask, const float v[31][4]) {   /* (= sa2v_d3d9_set_const_f per register, without its per-call overhead: none of the 31 overlaps dl_obj's registers, so no flush) */
    FJ_FOREIGN_V();
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return;
    int any = 0;
    for (unsigned i = 0; mask; i++, mask >>= 1) {
        if (!(mask & 1u)) continue;
        const unsigned r = k_l7_regs[i]; uint64_t a0, a1, b0, b1;
        if (__builtin_expect(sa2v_dlo_chk, 0)) sa2v_dlo_wr_fn(0, r, (const uint8_t *)v[i], 1);
        memcpy(&a0, d->st.vsf[r], 8); memcpy(&a1, (const uint8_t *)d->st.vsf[r] + 8, 8); memcpy(&b0, v[i], 8); memcpy(&b1, (const uint8_t *)v[i] + 8, 8);
        if (!((a0 ^ b0) | (a1 ^ b1))) continue;
        if (!any) { PMF(d, PMR_STATE); any = 1; }
        memcpy(d->st.vsf[r], v[i], 16); d->st.vsf_dirty[r >> 5] |= 1u << (r & 31u); sa2v_d3d9_nce_lver++;
        if (!sa2v_d3d9_put31_nogen) d->cgen[0][r]++;   /* NATIVE_S2 s.14: a value change is a write for rq_const's group memos too (was missing: an l730c hit left the generation, a later group hit then skipped an upload the leaf makes) */
    }
    if (any) d->st.dirty |= SA2V_DIRTY_VSF;
}
void sa2v_d3d9_nce_vs_put(unsigned reg, const void *v16) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; float f[4]; memcpy(f, v16, 16); sa2v_d3d9_set_const_f(d, 0, reg, f, 1); }
static inline __attribute__((always_inline)) int nce_eq16(const void *a, const void *b) {
    uint64_t a0, a1, b0, b1;
    memcpy(&a0, a, 8); memcpy(&a1, (const uint8_t *)a + 8, 8);
    memcpy(&b0, b, 8); memcpy(&b1, (const uint8_t *)b + 8, 8);
    return ((a0 ^ b0) | (a1 ^ b1)) == 0;
}
static inline __attribute__((always_inline)) int nce_eq_u64(const void *a, const void *b, unsigned n64) {
    const uint8_t *pa = (const uint8_t *)a, *pb = (const uint8_t *)b;
    for (unsigned i = 0; i < n64; i++) {
        uint64_t x, y; memcpy(&x, pa + 8u * i, 8); memcpy(&y, pb + 8u * i, 8);
        if (x != y) return 0;
    }
    return 1;
}
int sa2v_d3d9_nce_vs_eq(const float in[31][4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0; for (unsigned i = 0; i < 31; i++) if (!nce_eq16(in[i], d->st.vsf[k_l7_regs[i]])) return 0; return 1; }
/* NCE nce_lfn: do the front end's constant registers already hold what a constant-upload leaf would write? (rows = 16 bytes each, compared bit for bit; lane = one 32-bit lane) */
int sa2v_d3d9_nce_vsrows_eq(unsigned first, unsigned n, const void *src) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d && first + n <= SA2V_GFX_VS_F && nce_eq_u64(d->st.vsf[first], src, 2u * n); }
int sa2v_d3d9_nce_psrows_eq(unsigned first, unsigned n, const void *src) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d && first + n <= SA2V_GFX_PS_F && nce_eq_u64(d->st.psf[first], src, 2u * n); }
int sa2v_d3d9_nce_lane_eq(int ps, unsigned reg, unsigned lane, uint32_t bits) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d || lane > 3u || reg >= (ps ? SA2V_GFX_PS_F : SA2V_GFX_VS_F)) return 0; uint32_t v; memcpy(&v, (ps ? d->st.psf[reg] : d->st.vsf[reg]) + lane, 4); return v == bits; }
/* NCE leaf memo (0x42C4D0): the texture + sampler-state registers of stages 0 and 1 (what the texture-stage record sets), 2 + 2 * 16 words */
void sa2v_d3d9_nce_samp_snap(uint32_t out[34]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; out[0] = d->st.tex[0]; out[1] = d->st.tex[1]; memcpy(out + 2, d->st.ss[0], 64); memcpy(out + 18, d->st.ss[1], 64); }
int sa2v_d3d9_nce_samp_eq(const uint32_t in[34]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0; return in[0] == d->st.tex[0] && in[1] == d->st.tex[1] && nce_eq_u64(in + 2, d->st.ss[0], 8u) && nce_eq_u64(in + 18, d->st.ss[1], 8u); }
/* NCE leaf memo (0x42CA20): a list of render-state registers */
void sa2v_d3d9_nce_rs_snap(const uint16_t *idx, unsigned n, uint32_t *out) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < n; i++) out[i] = d->st.rs[idx[i]]; }
int sa2v_d3d9_nce_rs_eq(const uint16_t *idx, unsigned n, const uint32_t *in) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0; for (unsigned i = 0; i < n; i++) if (in[i] != d->st.rs[idx[i]]) return 0; return 1; }
/* NCE leaf memo (0x42C3F0): a list of vertex-shader constant registers */
void sa2v_d3d9_nce_vsf_snap(const uint16_t *idx, unsigned n, float (*out)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < n; i++) memcpy(out[i], d->st.vsf[idx[i]], 16); }
int sa2v_d3d9_nce_vsf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0; for (unsigned i = 0; i < n; i++) if (!nce_eq16(in[i], d->st.vsf[idx[i]])) return 0; return 1; }
void sa2v_d3d9_nce_psf_snap(const uint16_t *idx, unsigned n, float (*out)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; for (unsigned i = 0; i < n; i++) memcpy(out[i], d->st.psf[idx[i]], 16); }
int sa2v_d3d9_nce_psf_eq(const uint16_t *idx, unsigned n, const float (*in)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0; for (unsigned i = 0; i < n; i++) if (!nce_eq16(in[i], d->st.psf[idx[i]])) return 0; return 1; }
uint32_t sa2v_d3d9_nce_draw_count(void) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d ? d->stats.draws : 0u; }
/* hunt-sh sh_spr verify (sa2v_native_disp3.c): a signature of what a state setter could have done to the front end since the last
 * draw: particle-merge closes (any changed setter closes the open batch), draws, and the dirty masks. Equal before / after a stretch
 * of setter calls = those calls changed nothing the backend can see. */
uint32_t sa2v_d3d9_fe_sig(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0u;
    uint32_t h = d->stats.draws * 2654435761u;
    for (unsigned i = 0; i < PMR_NR; i++) h = (h ^ pm_c.close[i]) * 16777619u;
    h = (h ^ (uint32_t)d->st.dirty) * 16777619u; h = (h ^ (uint32_t)d->st.tex_dirty) * 16777619u;
    return h;
}
uint32_t sa2v_d3d9_nce_present_count(void) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d ? d->stats.presents : 0u; }   /* land_hide_test=9 census (host) */
/* digest of the whole device state a leaf can change (verify of the elision): every value field, no dirty masks */
static int nce_dig_mask;   /* verify of 0x56E4D0: VS c155 / PS c0 lanes y z w hold dead stack words and are left out */
void sa2v_d3d9_nce_digest_mask(int on) { nce_dig_mask = on; }
uint32_t sa2v_d3d9_nce_state_digest(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0;
    const sa2v_gfx_state *s = &d->st; uint32_t h = 2166136261u;
#define HW(f) do { const uint32_t *p_ = (const uint32_t *)(const void *)&(s->f); for (unsigned i_ = 0; i_ < sizeof(s->f) / 4u; i_++) h = (h ^ p_[i_]) * 16777619u; } while (0)
    HW(rs); HW(ss); HW(tex); HW(stream); HW(indices); HW(decl); HW(vs); HW(ps); HW(fvf); HW(rt); HW(ds); HW(vp); HW(scissor); HW(vsi); HW(psi); HW(vsb); HW(psb);
#undef HW
    for (unsigned r = 0; r < SA2V_GFX_VS_F; r++) if (!(r < 4u || (r >= 12u && r < 16u))) for (unsigned k = 0; k < 4; k++) h = (h ^ (((nce_dig_mask == 1 && r == 155u && k) || (nce_dig_mask == 2 && NCE_LREG(r)) || (nce_dig_mask == 3 && r == 66u)) ? 0u : ((const uint32_t *)(const void *)s->vsf[r])[k])) * 16777619u;
    for (unsigned r = 0; r < SA2V_GFX_PS_F; r++) if (!(r >= 100u && r < 104u)) for (unsigned k = 0; k < 4; k++) h = (h ^ ((nce_dig_mask == 1 && r == 0u && k) ? 0u : ((const uint32_t *)(const void *)s->psf[r])[k])) * 16777619u;
    return h;
}
void sa2v_d3d9_nce_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n) {
    FJ_FOREIGN_V();
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || k >= NCE_MAXBLK || !nce_blk[k].vb || !n) return;
    if (is_ib) {
        if (nce_blk[k].ibuf && (uint64_t)off + n <= nce_blk[k].ibytes) memcpy(nce_blk[k].ibuf + off, data, n);
    } else {
        if (nce_blk[k].vbuf && (uint64_t)off + n <= nce_blk[k].vbytes) memcpy(nce_blk[k].vbuf + off, data, n);
    }
    sa2v_com_obj *o = &d->com->objs[(is_ib ? nce_blk[k].ib : nce_blk[k].vb) - 1u];
    sa2v_gfx_resource g; res_desc(d, o, &g);
    sa2v_gfx_update u; memset(&u, 0, sizeof u);
    u.x = off; u.w = n; u.bytes = n; u.data = (const uint8_t *)data;
    { uint32_t *hi = is_ib ? &nce_blk[k].ihi : &nce_blk[k].vhi; if (off >= *hi) u.y = 1u; *hi = off + n; }
    BE(d, resource_update, &g, &u);
}

/* Static indexed GPU VB+IB pool for CHAOMESH (on-demand: 0 bytes allocated on non-Chao stages) */
#define CM_MAXBLK 8u
static struct { uint32_t vb, ib, vhi, ihi; } cm_blk[CM_MAXBLK];
int sa2v_d3d9_chao_block(uint32_t k, uint32_t vb_bytes, uint32_t ib_bytes) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || k >= CM_MAXBLK || !vb_bytes || !ib_bytes) return -1;
    if (cm_blk[k].vb) return 0;
    sa2v_com_obj *v = new_obj(d, SA2V_T_VB);
    if (!v) return -1;
    { sa2v_d3d_res *r = RES(v); r->w = vb_bytes; r->usage = 8u; r->fmt = 0; r->pool = 1u; }
    sa2v_com_obj *i = new_obj(d, SA2V_T_IB);
    if (!i) return -1;
    { sa2v_d3d_res *r = RES(i); r->w = ib_bytes; r->usage = 8u; r->fmt = 101u; r->pool = 1u; }
    announce(d, v); announce(d, i);
    cm_blk[k].vb = oidx(d, v) + 1u; cm_blk[k].ib = oidx(d, i) + 1u;
    return 0;
}
void sa2v_d3d9_chao_put(uint32_t k, int is_ib, uint32_t off, const void *data, uint32_t n) {
    FJ_FOREIGN_V();
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || k >= CM_MAXBLK || !cm_blk[k].vb || !n) return;
    sa2v_com_obj *o = &d->com->objs[(is_ib ? cm_blk[k].ib : cm_blk[k].vb) - 1u];
    sa2v_gfx_resource g; res_desc(d, o, &g);
    sa2v_gfx_update u; memset(&u, 0, sizeof u);
    u.x = off; u.w = n; u.bytes = n; u.data = (const uint8_t *)data;
    { uint32_t *hi = is_ib ? &cm_blk[k].ihi : &cm_blk[k].vhi; if (off >= *hi) u.y = 1u; *hi = off + n; }
    BE(d, resource_update, &g, &u);
}

/* ----------------------------------------------------------------------------------------- IUnknown */
static void guid(uint8_t out[16], uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]) {
    out[0] = (uint8_t)d1; out[1] = (uint8_t)(d1 >> 8); out[2] = (uint8_t)(d1 >> 16); out[3] = (uint8_t)(d1 >> 24);
    out[4] = (uint8_t)d2; out[5] = (uint8_t)(d2 >> 8); out[6] = (uint8_t)d3; out[7] = (uint8_t)(d3 >> 8);
    memcpy(out + 8, d4, 8);
}
typedef struct { uint32_t d1; uint16_t d2, d3; uint8_t d4[8]; } iid_row;
static const iid_row IID_UNK = {0, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
static const iid_row IID_RESOURCE = {0x05EEC05Du, 0x8F7D, 0x4362, {0xB9, 0x99, 0xD1, 0xBA, 0xF3, 0x57, 0xC7, 0x04}};
static const iid_row IID_BASETEX = {0x580CA87Eu, 0x1D3C, 0x4D54, {0x99, 0x1D, 0xB7, 0xD3, 0xE3, 0xC2, 0x98, 0xCE}};
static const iid_row IID_OWN[SA2V_T_COUNT] = {
    [SA2V_T_D3D9] = {0x81BDCBCAu, 0x64D4, 0x426D, {0xAE, 0x8D, 0xAD, 0x01, 0x47, 0xF4, 0x27, 0x5C}},
    [SA2V_T_DEVICE] = {0xD0223B96u, 0xBF7A, 0x43FD, {0x92, 0xBD, 0xA4, 0x3B, 0x0D, 0x82, 0xB9, 0xEB}},
    [SA2V_T_TEXTURE] = {0x85C31227u, 0x3DE5, 0x4F00, {0x9B, 0x3A, 0xF1, 0x1A, 0xC3, 0x8C, 0x18, 0xB5}},
    [SA2V_T_CUBETEX] = {0xFFF32F81u, 0xD953, 0x473A, {0x92, 0x23, 0x93, 0xD6, 0x52, 0xAB, 0xA9, 0x3F}},
    [SA2V_T_VOLTEX] = {0x2518526Cu, 0xE789, 0x4111, {0xA7, 0xB9, 0x47, 0xEF, 0x32, 0x8D, 0x13, 0xE6}},
    [SA2V_T_SURFACE] = {0x0CFBAF3Au, 0x9FF6, 0x429A, {0x99, 0xB3, 0xA2, 0x79, 0x6A, 0xF8, 0xB8, 0x9B}},
    [SA2V_T_VB] = {0xB64BB1B5u, 0xFD70, 0x4DF6, {0xBF, 0x91, 0x19, 0xD0, 0xA1, 0x24, 0x55, 0xE3}},
    [SA2V_T_IB] = {0x7C9DD65Eu, 0xD3F7, 0x4529, {0xAC, 0xEE, 0x78, 0x58, 0x30, 0xAC, 0xDE, 0x35}},
    [SA2V_T_DECL] = {0xDD13C59Cu, 0x36FA, 0x4098, {0xA8, 0xFB, 0xC7, 0xED, 0x39, 0xDC, 0x85, 0x46}},
    [SA2V_T_VS] = {0xEFC5557Eu, 0x6265, 0x4613, {0x8A, 0x94, 0x43, 0x85, 0x78, 0x89, 0xEB, 0x36}},
    [SA2V_T_PS] = {0x6D3BDBDCu, 0x5B02, 0x4415, {0xB8, 0x52, 0xCE, 0x5E, 0x8B, 0xCC, 0xB2, 0x89}},
    [SA2V_T_CTABLE] = {0x9DCA3190u, 0x38B9, 0x4FC3, {0x92, 0xE3, 0x39, 0xC6, 0xDD, 0xFB, 0x35, 0x8B}},
};
static int iid_is(const uint8_t *got, const iid_row *r) { uint8_t g[16]; guid(g, r->d1, r->d2, r->d3, r->d4); return !memcmp(got, g, 16); }

M(m_QueryInterface) {
    DEV;
    if (!a[1]) return SA2V_E_POINTER;
    sa2v_wr32(rt, a[1], 0);
    uint8_t *p = sa2v_gp(rt, a[0], 16);
    if (!p) return SA2V_E_POINTER;
    unsigned k = RES(o)->kind;
    int ok = iid_is(p, &IID_UNK) || iid_is(p, &IID_OWN[k]);
    if (!ok && k >= SA2V_T_TEXTURE && k <= SA2V_T_IB && k != SA2V_T_SURFACE && k != SA2V_T_VOLUME) ok = iid_is(p, &IID_RESOURCE);
    if (!ok && k >= SA2V_T_TEXTURE && k <= SA2V_T_VOLTEX) ok = iid_is(p, &IID_BASETEX);
    if (k == SA2V_T_SURFACE) ok = ok || iid_is(p, &IID_RESOURCE);
    if (!ok) return SA2V_E_NOINTERFACE;
    sa2v_wr32(rt, a[1], o->addr);
    owner_of(d, o)->refs++;
    return 0;
}
M(m_AddRef) { DEV; (void)rt; (void)a; return ++owner_of(d, o)->refs; }
M(m_Release) { DEV; (void)rt; (void)a; return release_owner(d, owner_of(d, o)); }
M(m_ok) { UNUSED_ALL; return 0; }

M(m_GetDevice) {
    DEV; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *dv = sa2v_com_lookup(d->com, d->device);
    if (!dv) return fail(d, SA2V_D3DERR_INVALIDCALL);
    dv->refs++; sa2v_wr32(rt, a[0], dv->addr); (void)o; return 0;
}
M(m_GetType) {
    DEV; (void)rt; (void)a;
    switch (RES(o)->kind) { case SA2V_T_SURFACE: return 1; case SA2V_T_VOLUME: return 2; case SA2V_T_TEXTURE: return 3; case SA2V_T_VOLTEX: return 4;
    case SA2V_T_CUBETEX: return 5; case SA2V_T_VB: return 6; case SA2V_T_IB: return 7; default: return 0; }
}
static uint32_t exposed_levels(const sa2v_d3d_res *r) { return (r->usage & AUTOGEN) ? 1u : (r->levels ? r->levels : 1u); }
M(m_GetLevelCount) { DEV; return exposed_levels(RES(o)); }
M(m_zero) { UNUSED_ALL; return 0; }

/* ----------------------------------------------------------------------------------------- IDirect3D9 */
M(m_GetAdapterCount) { UNUSED_ALL; return 1; }
M(m_GetAdapterModeCount) { UNUSED_ALL; return 1; }
static void put_str(sa2v_rt *rt, uint32_t at, const char *s) { sa2v_wr(rt, at, s, (uint32_t)strlen(s) + 1u); }
M(m_GetAdapterIdentifier) {
    UNUSED_ALL; if (!a[2]) return SA2V_D3DERR_INVALIDCALL;
    sa2v_fill(rt, a[2], 0, 1100);
    put_str(rt, a[2], "sa2v-d3d9.dll");
    put_str(rt, a[2] + 512, "SA2 Vita recompilation D3D9 front end (not a GPU)");
    put_str(rt, a[2] + 1024, "\\\\.\\DISPLAY1");
    return 0;
}
static void put_mode(sa2v_d3d9 *d, uint32_t p, uint32_t fmt) {
    sa2v_wr32(d->rt, p, d->cfg.screen_w); sa2v_wr32(d->rt, p + 4, d->cfg.screen_h);
    sa2v_wr32(d->rt, p + 8, d->cfg.refresh_hz); sa2v_wr32(d->rt, p + 12, fmt ? fmt : 22u);
}
M(m_EnumAdapterModes) { DEV; if (a[2] != 0 || !a[3]) return SA2V_D3DERR_INVALIDCALL; put_mode(d, a[3], a[1]); (void)o; return 0; }
M(m_GetAdapterDisplayMode) { DEV; if (!a[1]) return SA2V_D3DERR_INVALIDCALL; put_mode(d, a[1], 22u); (void)o; return 0; }
M(m_CheckOK) { UNUSED_ALL; return 0; }
M(m_CheckMultiSample) {          /* (adapter, type, format, windowed, mstype, pQualityLevels) */
    UNUSED_ALL;
    if (a[4] != 0) { if (a[5]) sa2v_wr32(rt, a[5], 0); return SA2V_D3DERR_NOTAVAILABLE; }
    if (a[5]) sa2v_wr32(rt, a[5], 1);
    return 0;
}
M(m_GetAdapterMonitor) { UNUSED_ALL; return 0x7E500000u + a[0] * 0x10u; }
static uint32_t fill_caps(sa2v_d3d9 *d, uint32_t p, uint32_t devtype, uint32_t adapter) {
    if (!p) return SA2V_D3DERR_INVALIDCALL;
    sa2v_rt *rt = d->rt;
    sa2v_fill(rt, p, 0, 304);
    sa2v_wr32(rt, p + 0x00, devtype); sa2v_wr32(rt, p + 0x04, adapter);
    sa2v_wr32(rt, p + 0xC4, d->cfg.vs_version); sa2v_wr32(rt, p + 0xC8, 256u); sa2v_wr32(rt, p + 0xCC, d->cfg.ps_version);
    return 0;
}
M(m_D3D9GetDeviceCaps) { DEV; return fill_caps(d, a[2], a[1], a[0]); }
M(m_DevGetDeviceCaps) { DEV; return fill_caps(d, a[0], d->devtype, d->adapter); }

M(m_CreateDevice) {          /* (adapter, type, hFocus, behavior, pPP, ppDevice) */
    DEV; (void)o;
    if (a[1] < 1u || a[1] > 3u) {
        sa2v_trap(rt, "IDirect3D9::CreateDevice from %#x: DeviceType is %#x (HAL 1, REF 2, SW 3 only): the caller's frame has drifted", rt->cur_caller, a[1]);
        return 0;
    }
    if (!a[5]) return fail(d, SA2V_D3DERR_INVALIDCALL);
#ifdef SA2V_OFF_FPU_CW
    /* Direct3D 9 switches the calling thread's x87 to single precision (CW 0x007F) unless D3DCREATE_FPU_PRESERVE
     * (0x2) is passed; the game relies on it and the translated x87 code has its fast path only for PC24 (the
     * generic path ran everything until this was modelled) */
    if (!(a[3] & 0x2u) && rt->state) { uint16_t cw = 0x007F; memcpy((uint8_t *)rt->state + SA2V_OFF_FPU_CW, &cw, 2); d->stats.fpu_pc24_set++; }
#endif
    if (d->device) return fail(d, SA2V_D3DERR_INVALIDCALL);       /* one device at a time */
    if (!(a[3] & 0x2u) && d->cfg.fpu_setup) d->cfg.fpu_setup(d->cfg.fpu_ctx, a[3]);
    sa2v_com_obj *dv = new_obj(d, SA2V_T_DEVICE);
    if (!dv) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    d->device = dv->addr; d->device_idx1 = oidx(d, dv) + 1u;
    d->adapter = a[0]; d->devtype = a[1]; d->hfocus = a[2]; d->behavior = a[3]; d->d3d_addr = o->addr;
    d->pp_valid = 0;
    if (a[4]) { uint8_t *p = sa2v_gp(rt, a[4], 56); if (p) { memcpy(d->pp, p, 56); d->pp_valid = 1; } }
    uint32_t w = d->pp_valid && d->pp[0] ? d->pp[0] : d->cfg.screen_w, h = d->pp_valid && d->pp[1] ? d->pp[1] : d->cfg.screen_h;
    uint32_t bfmt = d->pp_valid && d->pp[2] ? d->pp[2] : 22u;
    int depth = d->pp_valid && d->pp[9];
    state_defaults(d, depth, w, h);
    d->scene_open = 0; d->frames = 0;
    sa2v_com_obj *rtv = new_obj(d, SA2V_T_SURFACE);
    sa2v_com_obj *dsv = depth ? new_obj(d, SA2V_T_SURFACE) : NULL;
    if (!rtv || (depth && !dsv)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_d3d_res *rr = RES(rtv);
    rr->w = w; rr->h = h; rr->fmt = bfmt; rr->usage = 1; rr->levels = 1; rr->implicit = 1; rtv->refs = 0;
    d->post_dev = dv->addr; d->post_dev_rt = rtv->addr; d->post_dev_ds = 0;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd);
    dd.width = w; dd.height = h; dd.format = bfmt; dd.behavior = a[3]; dd.device = dv->addr;
    if (d->pp_valid) { dd.buffers = d->pp[3]; dd.multisample = d->pp[4]; dd.swap_effect = d->pp[6]; dd.hwnd = d->pp[7]; dd.windowed = d->pp[8];
                       dd.auto_depth = d->pp[9]; dd.depth_format = d->pp[10]; dd.flags = d->pp[11]; dd.interval = d->pp[13]; }
    dd.backbuffer_id = oidx(d, rtv) + 1u;
    if (dsv) {
        sa2v_d3d_res *dr = RES(dsv);
        dr->w = w; dr->h = h; dr->fmt = d->pp[10]; dr->usage = 2; dr->levels = 1; dr->implicit = 1; dsv->refs = 0;
        d->post_dev_ds = dsv->addr; dd.depth_id = oidx(d, dsv) + 1u;
    }
    BE(d, device_create, &dd);
    announce(d, rtv);
    if (dsv) announce(d, dsv);
    bind_swap(d, &d->st.rt[0], oidx(d, rtv) + 1u);
    if (dsv) bind_swap(d, &d->st.ds, oidx(d, dsv) + 1u);
    rt_epoch_update(d);
    sa2v_wr32(rt, a[5], dv->addr);
    return 0;
}

/* ----------------------------------------------------------------------------------------- device: lifecycle, scene, present */
static void device_teardown(sa2v_d3d9 *d) {
    FJ_SYNC();
    PMF(d, PMR_STATE);
    DRAIN(d);
    sa2v_gfx_state *s = &d->st;
    uint32_t *slots[] = {&s->indices, &s->decl, &s->vs, &s->ps, &s->ds};
    for (unsigned i = 0; i < 5; i++) bind_swap(d, slots[i], 0);
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) bind_swap(d, &s->tex[i], 0);
    for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) bind_swap(d, &s->stream[i].vb, 0);
    for (unsigned i = 0; i < SA2V_GFX_RTS; i++) bind_swap(d, &s->rt[i], 0);
    /* the implicit targets are the device's own: destroy them with it */
    for (uint32_t i = 0; i < d->com->nobjs; i++)
        if (d->res[i].live && d->res[i].implicit) {
            sa2v_com_obj *c = &d->com->objs[i];
            sa2v_gfx_resource g; res_desc(d, c, &g);
            BE(d, resource_destroy, &g);
            d->stats.destroyed[d->res[i].kind]++; d->res[i].live = 0; sa2v_com_free(d->com, c); d->res_gen++;
        }
    BE0(d, device_destroy);
    d->res_gen++; s_rt_resets++; rt_epoch_update(d);   /* Phase 2 packets: a new device never reuses what this one resolved */
    { extern void sa2v_d3d9_cui_snap_reset(void); sa2v_d3d9_cui_snap_reset(); }
    d->device = 0; d->device_idx1 = 0; d->scene_open = 0;
}
M(m_TestCooperativeLevel) { UNUSED_ALL; return 0; }
M(m_GetAvailableTextureMem) { DEV; (void)rt; (void)o; (void)a; return d->cfg.texmem; }
M(m_GetDirect3D) {
    DEV; sa2v_com_obj *dd = sa2v_com_lookup(d->com, d->d3d_addr);
    if (!a[0] || !dd) return fail(d, SA2V_D3DERR_INVALIDCALL);
    dd->refs++; sa2v_wr32(rt, a[0], dd->addr); return 0;
}
M(m_GetDisplayMode) { DEV; if (!a[1]) return SA2V_D3DERR_INVALIDCALL; put_mode(d, a[1], 22u); return 0; }
M(m_GetCreationParameters) {
    DEV; (void)o; if (!a[0]) return SA2V_D3DERR_INVALIDCALL;
    sa2v_wr32(rt, a[0], d->adapter); sa2v_wr32(rt, a[0] + 4, d->devtype); sa2v_wr32(rt, a[0] + 8, d->hfocus); sa2v_wr32(rt, a[0] + 12, d->behavior);
    return 0;
}
M(m_ShowCursor) { UNUSED_ALL; return 0; }
M(m_Reset) {
    DEV; (void)o; FJ_SYNC(); PMF(d, PMR_STATE); DRAIN(d);
    if (a[0]) { uint8_t *p = sa2v_gp(rt, a[0], 56); if (!p) return fail(d, SA2V_D3DERR_INVALIDCALL); memcpy(d->pp, p, 56); d->pp_valid = 1; }
    uint32_t w = d->pp_valid && d->pp[0] ? d->pp[0] : d->cfg.screen_w, h = d->pp_valid && d->pp[1] ? d->pp[1] : d->cfg.screen_h;
    sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd);
    dd.width = w; dd.height = h; dd.format = d->pp[2] ? d->pp[2] : 22u; dd.device = d->device; dd.behavior = d->behavior;
    dd.buffers = d->pp[3]; dd.multisample = d->pp[4]; dd.swap_effect = d->pp[6]; dd.hwnd = d->pp[7]; dd.windowed = d->pp[8];
    dd.auto_depth = d->pp[9]; dd.depth_format = d->pp[10]; dd.flags = d->pp[11]; dd.interval = d->pp[13];
    for (uint32_t i = 0; i < d->com->nobjs; i++)
        if (d->res[i].live && d->res[i].implicit) {
            d->res[i].w = w; d->res[i].h = h;
            if (d->res[i].usage == 1) dd.backbuffer_id = i + 1u; else dd.depth_id = i + 1u;
        }
    for (uint32_t i = 0; i < d->com->nobjs; i++) memset(&d->res[i].upload_cache, 0, sizeof d->res[i].upload_cache);
    BE(d, device_reset, &dd);
    d->res_gen++; s_rt_resets++; rt_epoch_update(d);   /* Phase 2 packets (sa2v_packet.h V1 / V5): nothing resolved before a Reset is reused */
    { extern void sa2v_d3d9_cui_snap_reset(void); sa2v_d3d9_cui_snap_reset(); }
    d->st.vp.x = 0; d->st.vp.y = 0; d->st.vp.w = w; d->st.vp.h = h; d->st.vp.minz = 0.0f; d->st.vp.maxz = 1.0f;
    d->st.scissor.left = 0; d->st.scissor.top = 0; d->st.scissor.right = (int32_t)w; d->st.scissor.bottom = (int32_t)h;
    d->st.dirty |= SA2V_DIRTY_VIEWPORT | SA2V_DIRTY_SCISSOR | SA2V_DIRTY_TARGETS;
    return 0;
}
/* Present is where a real device waits for the display: let the other guest threads run here (the game's loading
 * screen spins on Present while a loader thread works; under the single-lock scheduler that thread never ran) */
/* GPUSTAT (runtime/gxm): microseconds spent in the whole Present and in its yield, cumulative (wrap-safe differences) */
volatile uint32_t sa2v_d3d9_present_us, sa2v_d3d9_yield_us;
extern volatile uint32_t sa2v_cur_fn;
#if defined(SA2V_HEAPCOST) && !defined(__arm__)
static void hc_puts(const char *l) { fprintf(stderr, "%s\n", l); }
static void hc_host_report(void) { sa2v_hc_report((void (*)(const char *))hc_puts, "host"); }
#endif
M(m_Present) {
    FET_FRAME();
#if defined(SA2V_HEAPCOST) && !defined(__arm__)
    { static unsigned n; static int armed; if (!armed) { armed = 1; sa2v_hc_enable(1); } sa2v_hc_frame((++n & 31u) == 0); if ((n & 511u) == 0) hc_host_report(); }   /* host test: every 32nd frame counts as "slow" */
#endif
    const uint64_t p0 = sa2v_plat_mono_us();
    { extern void sa2v_lean_frame(void) __attribute__((weak)); if (sa2v_lean_frame) sa2v_lean_frame(); }   /* fastr24 self-test on the game thread (sa2v_lean.c) */
    if (__builtin_expect(sa2v_present_trace != NULL, 0)) sa2v_present_trace(0);
    DEV; (void)o; (void)a; DRAIN(d); titletrace(d, rt, NULL, NULL); d->frames++; d->stats.presents++; BE(d, present, &d->st);
#if !defined(__vita__) && !defined(__arm__)
    if (__builtin_expect(sa2v_rv2n_gc != 0, 0) && !(d->stats.presents % 300u)) { char gl[480]; sa2v_d3d9_gc_line(gl, sizeof gl); fprintf(stderr, "%s (present %u)\n", gl, (unsigned)d->stats.presents); if (sa2v_rv2n_gc_prof) { char gp[640]; for (int q = 0; q < 2; q++) { sa2v_d3d9_gcp_line(gp, sizeof gp, q); fprintf(stderr, "%s\n", gp); } } }   /* host: rv2n_gc counters */
#endif
    sa2v_d3d9_flush_stores(d);                       /* texture stores whose bytes the backend has (transient stores) */
    { extern void sa2v_s2_frame(void) __attribute__((weak)); if (sa2v_s2_frame) sa2v_s2_frame(); }   /* S2 prep-ahead (sa2v_objd.c): frame id */
    { extern void sa2v_nce_frame(void) __attribute__((weak)); if (sa2v_nce_frame) sa2v_nce_frame(); }   /* NCE: geometry built this frame goes into the static blocks now (nothing drew from them yet in the new frame) */
    if (d->frames % (SA2V_COMLIVE_FRAMES) == 0) {
        char cl[640]; sa2v_d3d9_comlive_line(d, cl, sizeof cl);
        if (d->rt->trace_fn) d->rt->trace_fn(d->rt->trace_ctx, cl);
#ifndef __vita__
        else { printf("%s\n", cl); fflush(stdout); }
#endif
    }   /* ~every 30-60 s */
#ifndef __vita__
    if (pm_host_report && d->frames % 100u == 0) pm_atexit();
#endif
#ifdef SA2V_OFF_FPU_CW
    if (rt->state) { uint16_t cw; memcpy(&cw, (const uint8_t *)rt->state + SA2V_OFF_FPU_CW, 2); d->stats.present_cw = cw; }
#endif
    if (rt->hooks.block) {
        const uint32_t save_fn = sa2v_cur_fn; const uint64_t y0 = sa2v_plat_mono_us();
        sa2v_cur_fn = 0xFD001Bu;                     /* profiler: Present's yield to the other guest threads */
        rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0);
        sa2v_d3d9_yield_us += (uint32_t)(sa2v_plat_mono_us() - y0);
        sa2v_cur_fn = save_fn;
    }
    if (d->pace_us) {   /* a display's refresh: the game counts frames, so host scripts need real frame timing */
        uint64_t now = sa2v_now_us(rt), due = d->pace_last + d->pace_us;
        /* wait through the scheduler, so the game's other threads (loading, sound) run meanwhile */
        if (d->pace_last && now + 1000 < due && rt->hooks.block) rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, (uint32_t)((due - now) / 1000));
        d->pace_last = sa2v_now_us(rt);
    }
    sa2v_d3d9_present_us += (uint32_t)(sa2v_plat_mono_us() - p0);
    if (__builtin_expect(sa2v_present_trace != NULL, 0)) sa2v_present_trace(1);
    return 0;
}
M(m_BeginScene) {
    DEV; (void)o; (void)a; (void)rt;
    DRAIN(d);
    if (d->scene_open) return fail(d, SA2V_D3DERR_INVALIDCALL);
    d->scene_open = 1; d->stats.scenes++; BE0(d, begin_scene); return 0;
}
M(m_EndScene) {
    DEV; (void)o; (void)a; (void)rt;
    DRAIN(d);
    if (!d->scene_open) return fail(d, SA2V_D3DERR_INVALIDCALL);
    d->scene_open = 0; BE0(d, end_scene); return 0;
}
M(m_GetBackBuffer) {         /* (swapchain, index, type, ppSurface) */
    DEV; (void)o;
    if (!a[3]) return SA2V_D3DERR_INVALIDCALL;
    sa2v_wr32(rt, a[3], 0);
    if (a[0] != 0 || a[1] != 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    for (uint32_t i = 0; i < d->com->nobjs; i++)
        if (d->res[i].live && d->res[i].implicit && d->res[i].usage == 1) { d->com->objs[i].refs++; sa2v_wr32(rt, a[3], d->com->objs[i].addr); return 0; }
    return fail(d, SA2V_D3DERR_INVALIDCALL);
}

/* ----------------------------------------------------------------------------------------- device: resource creation */
static sa2v_com_obj *make_tex(sa2v_d3d9 *d, unsigned kind, uint32_t w, uint32_t h, uint32_t depth, uint32_t levels,
                              uint32_t usage, uint32_t fmt, uint32_t pool) {
    sa2v_com_obj *o = new_obj(d, kind);
    if (!o) return NULL;
    sa2v_d3d_res *r = RES(o);
    r->w = w; r->h = h; r->d = depth; r->usage = usage; r->fmt = fmt; r->pool = pool;
    uint32_t full = sa2v_full_chain(w, h);
    r->levels = (!levels || levels > full) ? full : levels;
    if (d->cfg.tex_source_diag && fmt == 0x31545844u && w <= 128u && h <= 128u) {
        static unsigned logged;
        const uint32_t id = oidx(d, o) + 1u;
        if (id >= 800u && id <= 1200u && logged < 64u && d->rt->trace_fn) {
            extern __thread uint32_t sa2v_com_guest_return;
            char msg[160];
            const uint32_t caller = sa2v_com_guest_return ? sa2v_com_guest_return : d->rt->cur_caller;
            snprintf(msg, sizeof msg, "TEXSRC id %u guest %08x %ux%u fmt %08x levels %u caller %08x",
                     id, o->addr, w, h, fmt, r->levels, caller);
            d->rt->trace_fn(d->rt->trace_ctx, msg); logged++;
        }
    }
    announce(d, o);
    return o;
}
sa2v_com_obj *sa2v_d3d9_make_tex(sa2v_d3d9 *d, unsigned kind, uint32_t w, uint32_t h, uint32_t depth, uint32_t levels,
                                 uint32_t usage, uint32_t fmt, uint32_t pool) {
    return make_tex(d, kind, w, h, depth, levels, usage, fmt, pool);
}
static uint32_t chain_total(const sa2v_d3d_res *r) {
    if (r->kind == SA2V_T_VOLTEX) {
        uint32_t n = 0;
        for (uint32_t i = 0; i < r->levels; i++) n += level_bytes(sa2v_level_dim(r->w, i), sa2v_level_dim(r->h, i), r->fmt) * sa2v_level_dim(r->d, i);
        return n;
    }
    uint32_t c = sa2v_chain_bytes(r->w, r->h, r->fmt, r->levels);
    return r->kind == SA2V_T_CUBETEX ? 6u * c : c;
}
static uint32_t qd_chain_total(const sa2v_d3d_res *r) { return chain_total(r); }
/* Host pointer to the bytes of one level (face for cubes); ensures the store. */
uint8_t *sa2v_d3d9_level_ptr(sa2v_d3d9 *d, sa2v_com_obj *o, uint32_t face, uint32_t level, uint32_t *pitch, uint32_t *rows, uint32_t *bytes, uint32_t *gaddr) {
    sa2v_d3d_res *r = RES(o);
    if (level >= r->levels || (r->kind != SA2V_T_CUBETEX && face)) return NULL;
    uint32_t lw = sa2v_level_dim(r->w, level), lh = sa2v_level_dim(r->h, level);
    uint32_t p = sa2v_fmt_pitch(r->fmt, lw), rw = sa2v_fmt_rows(r->fmt, lh);
    if (!p) return NULL;
    uint32_t total = chain_total(r);
    if (!total || !sa2v_d3d9_store(d, r, total)) return NULL;
    uint32_t off = sa2v_chain_offset(r->w, r->h, r->fmt, level);
    if (r->kind == SA2V_T_CUBETEX) off += face * sa2v_chain_bytes(r->w, r->h, r->fmt, r->levels);
    if (pitch) *pitch = p;
    if (rows) *rows = rw;
    if (bytes) *bytes = p * rw;
    if (gaddr) *gaddr = r->store + off;
    return d->rt->mem + r->store + off;
}
void sa2v_d3d9_upload_forget(sa2v_d3d9 *d, uint32_t addr) {
    sa2v_com_obj *o = sa2v_d3d9_obj(d, addr);
    if (o) sa2v_upload_forget(&RES(owner_of(d, o))->upload_cache);
}
void sa2v_d3d9_level_uploaded(sa2v_d3d9 *d, sa2v_com_obj *o, uint32_t face, uint32_t level, int from_d3dx) {
    sa2v_d3d_res *r = RES(o);
    if (level == 0 && face == 0) sa2v_upload_forget(&r->upload_cache);   /* D3DX writes bypass UnlockRect (the cache is level 0) */
    uint32_t pitch, rows, bytes;
    uint8_t *p = sa2v_d3d9_level_ptr(d, o, face, level, &pitch, &rows, &bytes, NULL);
    if (!p) return;
    sa2v_gfx_resource g; res_desc(d, o, &g);
    sa2v_gfx_update u; memset(&u, 0, sizeof u);
    u.level = level; u.face = face; u.w = sa2v_level_dim(r->w, level); u.h = sa2v_level_dim(r->h, level);
    u.pitch = pitch; u.rows = rows; u.bytes = bytes; u.data = p; u.from_d3dx = from_d3dx;
    BE(d, resource_update, &g, &u);
}

M(m_CreateTexture) {          /* (w, h, levels, usage, fmt, pool, ppTex, shared) */
    DEV; (void)o;
    if (!a[6] || !a[0] || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (!sa2v_fmt_bpp(a[4]) && !sa2v_fmt_block(a[4])) { sa2v_trap(rt, "IDirect3DDevice9::CreateTexture: format %#x has no byte layout in this runtime", a[4]); return 0; }
    uint32_t rw = a[0], rh = a[1];
    {   /* relax_shadow_res=N (docs/RELAX_OPTIONS.md): the 512x512 shadow-mask render targets are created NxN (boot-time; the viewport follows the target size) */
        extern int sa2v_relax_shadow_res __attribute__((weak)); extern unsigned sa2v_relax_shadow_res_n __attribute__((weak));
        if (&sa2v_relax_shadow_res && sa2v_relax_shadow_res > 0 && sa2v_relax_shadow_res < 512 && (a[3] & 1u) && a[0] == 512 && a[1] == 512) {
            rw = rh = (uint32_t)sa2v_relax_shadow_res; if (&sa2v_relax_shadow_res_n) sa2v_relax_shadow_res_n++;
        }
    }
    sa2v_com_obj *t = make_tex(d, SA2V_T_TEXTURE, rw, rh, 1, a[2], a[3], a[4], a[5]);
    if (!t) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_wr32(rt, a[6], t->addr); return 0;
}
M(m_CreateCubeTexture) {      /* (edge, levels, usage, fmt, pool, ppTex, shared) */
    DEV; (void)o;
    if (!a[5] || !a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (!sa2v_fmt_bpp(a[3]) && !sa2v_fmt_block(a[3])) { sa2v_trap(rt, "IDirect3DDevice9::CreateCubeTexture: format %#x has no byte layout", a[3]); return 0; }
    sa2v_com_obj *t = make_tex(d, SA2V_T_CUBETEX, a[0], a[0], 1, a[1], a[2], a[3], a[4]);
    if (!t) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_wr32(rt, a[5], t->addr); return 0;
}
M(m_CreateVolumeTexture) {    /* (w, h, depth, levels, usage, fmt, pool, ppTex, shared) */
    DEV; (void)o;
    if (!a[7] || !a[0] || !a[1] || !a[2]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *t = make_tex(d, SA2V_T_VOLTEX, a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
    if (!t) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_wr32(rt, a[7], t->addr); return 0;
}
static uint32_t create_buffer_body(sa2v_d3d9 *d, unsigned kind, uint32_t len, uint32_t usage, uint32_t fmt, uint32_t pool, uint32_t out);
static uint32_t create_buffer(sa2v_d3d9 *d, unsigned kind, uint32_t len, uint32_t usage, uint32_t fmt, uint32_t pool, uint32_t out) {
    HC_T0(t_); uint32_t r = create_buffer_body(d, kind, len, usage, fmt, pool, out); HC_T1(t_, kind == SA2V_T_VB ? HC_CVB : HC_CIB, len); return r;
}
static uint32_t create_buffer_body(sa2v_d3d9 *d, unsigned kind, uint32_t len, uint32_t usage, uint32_t fmt, uint32_t pool, uint32_t out) {
    if (!out || !len) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *b = new_obj(d, kind);
    if (!b) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_d3d_res *r = RES(b);
    r->w = len; r->usage = usage; r->fmt = fmt; r->pool = pool;
    announce(d, b);
    sa2v_wr32(d->rt, out, b->addr);
    return 0;
}
#if !defined(__arm__)
static void vbc_trace(sa2v_d3d9 *d, const char *k, uint32_t len, uint32_t usage, uint32_t pool) {   /* host diag (CE60 landfix): SA2V_VBC_TRACE=1 */
    static int on = -1; if (on < 0) on = getenv("SA2V_VBC_TRACE") != NULL; if (!on) return;
    uint32_t tick; memcpy(&tick, d->rt->mem + 0x0174B03Cu, 4); char ch[160]; int lt = 0; qd_callers(d->rt, d->rt->cur_caller, 0, ch, sizeof ch, &lt);
    fprintf(stderr, "VBC tick %u %s len %u usage %x pool %u caller %x chain %s\n", tick, k, len, usage, pool, (unsigned)d->rt->cur_caller, ch); }
#endif
M(m_CreateVertexBuffer) { DEV; (void)o; (void)rt;
#if !defined(__arm__)
    vbc_trace(d, "VB", a[0], a[1], a[3]);
#endif
    return create_buffer(d, SA2V_T_VB, a[0], a[1], a[2], a[3], a[4]); }   /* (len, usage, fvf, pool, pp, shared) */
M(m_CreateIndexBuffer) { DEV; (void)o; (void)rt; return create_buffer(d, SA2V_T_IB, a[0], a[1], a[2], a[3], a[4]); }    /* (len, usage, fmt, pool, pp, shared) */
static uint32_t create_surface(sa2v_d3d9 *d, uint32_t w, uint32_t h, uint32_t fmt, uint32_t usage, uint32_t pool, uint32_t out) {
    if (!out || !w || !h) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *s = new_obj(d, SA2V_T_SURFACE);
    if (!s) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_d3d_res *r = RES(s);
    r->w = w; r->h = h; r->fmt = fmt; r->usage = usage; r->pool = pool; r->levels = 1;
    announce(d, s);
    sa2v_wr32(d->rt, out, s->addr);
    return 0;
}
M(m_CreateRenderTarget) { DEV; (void)o; (void)rt; return create_surface(d, a[0], a[1], a[2], 1u, 0u, a[6]); }          /* (w, h, fmt, ms, msq, lockable, pp, shared) */
M(m_CreateDepthStencilSurface) { DEV; (void)o; (void)rt; return create_surface(d, a[0], a[1], a[2], 2u, 0u, a[6]); }   /* (w, h, fmt, ms, msq, discard, pp, shared) */
M(m_CreateOffscreenPlainSurface) { DEV; (void)o; (void)rt; return create_surface(d, a[0], a[1], a[2], 0u, a[3], a[4]); }   /* (w, h, fmt, pool, pp, shared) */

M(m_CreateVertexDeclaration) {   /* (pElements, ppDecl) */
    DEV; (void)o;
    if (!a[0] || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t n = 0;
    for (; n < 65u; n++) { uint32_t w0 = sa2v_rd16(rt, a[0] + 8u * n); if (rt->trapped) return 0; if (w0 == 0xFFu) break; }
    if (n >= 65u) return fail(d, SA2V_D3DERR_INVALIDCALL);
    n++;                               /* include D3DDECL_END */
    sa2v_com_obj *dc = new_obj(d, SA2V_T_DECL);
    if (!dc) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_d3d_res *r = RES(dc);
    r->aux = 8u * n;
    if (!sa2v_d3d9_store(d, r, r->aux)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    memcpy(rt->mem + r->store, sa2v_gp(rt, a[0], r->aux), r->aux);
    announce(d, dc);
    sa2v_wr32(rt, a[1], dc->addr); return 0;
}
/* length of a shader token stream (version token to the 0x0000FFFF end token inclusive), 0 if not terminated */
uint32_t sa2v_shader_tokens(sa2v_rt *rt, uint32_t p) {
    uint32_t ver = sa2v_rd32(rt, p);
    int sm2 = (ver >> 16) >= 0xFFFEu && (ver & 0xFFFFu) >= 0x0200u;
    uint32_t i = 1;
    while (i < 65536u && !rt->trapped) {
        uint32_t t = sa2v_rd32(rt, p + 4u * i);
        if (t == 0x0000FFFFu) return i + 1u;
        if ((t & 0xFFFFu) == 0xFFFEu) { i += 1u + ((t >> 16) & 0x7FFFu); continue; }          /* comment */
        if (sm2) { i += 1u + ((t >> 24) & 0xFu); continue; }
        if ((t & 0xFFFFu) == 0x0051u) { i += 5u; continue; }                                   /* def */
        i++;
        while (i < 65536u && (sa2v_rd32(rt, p + 4u * i) & 0x80000000u) && sa2v_rd32(rt, p + 4u * i) != 0x0000FFFFu) i++;
    }
    return 0;
}
static int rv2_shader_live(sa2v_d3d9 *d, uint32_t id, uint32_t live[8]);
/* Wave 50: classify 3D vs 2D VS without bailing on relative addressing (5507882cdba5.vs uses a0.x!).
 * Returns 1 iff SM2+ VS directly reads c0..c3 (world-view-proj) and does NOT read c104 (2D screen-space). */
static int d3d9_vs_scan_3d(const uint32_t *t, uint32_t n) {
    if (!t || n < 2u || (t[0] & 0xFFFFu) < 0x0200u) return 0;
    int reads_c0_3 = 0, reads_c104 = 0;
    for (uint32_t i = 1u; i < n; ) {
        const uint32_t tok = t[i], op = tok & 0xFFFFu;
        if (op == 0xFFFFu) break;
        if (op == 0xFFFEu) { i += 1u + ((tok >> 16) & 0x7FFFu); continue; }
        const uint32_t len = (tok >> 24) & 0xFu;
        if (i + len >= n) break;
        if (op != 0x51u && op != 0x1Fu && op != 0x30u && op != 0x2Fu) {
            for (uint32_t k = 1u; k <= len; k++) {
                const uint32_t p = t[i + k], rt = ((p >> 28) & 7u) | (((p >> 11) & 3u) << 3);
                if (rt == 2u && !(p & (1u << 13))) {
                    const uint32_t rg = p & 0x7FFu;
                    if (rg < 4u) reads_c0_3 = 1;
                    else if (rg == 104u) reads_c104 = 1;
                }
            }
        }
        i += 1u + len;
    }
    return reads_c0_3 && !reads_c104;
}
static inline int d3d9_vs_is_3d(const sa2v_d3d9 *d) {
    const uint32_t id = d->st.vs;
    if (!id || id > SA2V_COM_MAX_OBJ) return 0;
    const uint32_t i = id - 1u;
    return (int)((d->vs_3d_bm[i >> 5] >> (i & 31u)) & 1u);
}
static uint32_t create_shader(sa2v_d3d9 *d, sa2v_rt *rt, unsigned kind, uint32_t fn, uint32_t out) {
    if (!fn || !out) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t n = sa2v_shader_tokens(rt, fn);
    if (!n) { if (!rt->trapped) sa2v_trap(rt, "d3d9: shader at %#x has no 0x0000FFFF end token within 64K tokens", fn); return 0; }
    sa2v_com_obj *s = new_obj(d, kind);
    if (!s) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_d3d_res *r = RES(s);
    r->aux = 4u * n;
    if (!sa2v_d3d9_store(d, r, r->aux)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    memcpy(rt->mem + r->store, sa2v_gp(rt, fn, r->aux), r->aux);
    if (kind == SA2V_T_VS) {
        const uint32_t idx = oidx(d, s);
        if (idx < SA2V_COM_MAX_OBJ) {
            d->vs_3d_bm[idx >> 5] &= ~(1u << (idx & 31u));
            uint32_t lv[8];
            if ((rv2_shader_live(d, idx + 1u, lv) && (lv[0] & 0xFu) != 0u && !((lv[104 >> 5] >> (104 & 31u)) & 1u)) ||
                d3d9_vs_scan_3d((const uint32_t *)(const void *)(rt->mem + r->store), r->aux / 4u))
                d->vs_3d_bm[idx >> 5] |= 1u << (idx & 31u);
        }
    }
    announce(d, s);
    sa2v_wr32(rt, out, s->addr); return 0;
}
M(m_CreateVertexShader) { DEV; (void)o; return create_shader(d, rt, SA2V_T_VS, a[0], a[1]); }
M(m_CreatePixelShader) { DEV; (void)o; return create_shader(d, rt, SA2V_T_PS, a[0], a[1]); }

/* ----------------------------------------------------------------------------------------- device: state setters */
#define COUNT_SET(d, changed) do { (d)->stats.sets++; if (!(changed)) (d)->stats.sets_redundant++; } while (0)
#define COUNT_SETK(d, k, changed) do { COUNT_SET(d, changed); (d)->stats.setk[k][0]++; if (!(changed)) (d)->stats.setk[k][1]++; } while (0)

/* fe_fast (run.cfg d3d_fe_fast=, docs/FE_PERDRAW.md). Cost model: a changed SetTexture / SetStreamSource read the COM pool
 * entry (live), the resource record (kind, live) and, in the addref, the record again for the level-surface owner (parent,
 * 48 bytes in: another line) = ~3 cold lines at ~265 ns each on the Vita; a redundant one still read the first two. With
 * fe_fast a handle already resolved in this resource generation is answered from a bitmap (1.5 KB, hot), and binding such an
 * object touches only its pool entry's refcount. Exact: a bit is set only after the full check passed; every destroy of a
 * texture / VB / declaration (and a device teardown or Reset) bumps res_gen, which clears all bits before the next answer,
 * and a slot is reused only after a destroy, so "bit set at this generation" == "the full check would pass now". The three
 * classes are never level surfaces (parent = 0 for every object new_obj makes except GetSurfaceLevel's): own owners. */
int sa2v_d3d9_fe_fast;
uint32_t sa2v_d3d9_fe_fast_n[6];
enum { FP_TEX, FP_VB, FP_DECL };
static inline void fp_sync(sa2v_d3d9 *d) {
    if (__builtin_expect(d->fp_gen1 != d->res_gen + 1u, 0)) {
        memset(d->fp_bm, 0, sizeof d->fp_bm); d->fp_gen1 = d->res_gen + 1u; sa2v_d3d9_fe_fast_n[3]++;
    }
}
void sa2v_d3d9_fe_fast_forget(sa2v_d3d9 *d) { memset(d->fp_bm, 0, sizeof d->fp_bm); d->fp_gen1 = d->res_gen + 1u; }
static inline int fp_bit(const sa2v_d3d9 *d, unsigned cls, uint32_t i) { return i < SA2V_COM_MAX_OBJ && (d->fp_bm[cls][i >> 5] >> (i & 31u) & 1u); }
static int64_t tex_id_full(sa2v_d3d9 *d, uint32_t addr) {     /* addr != 0 */
    sa2v_com_obj *t = sa2v_com_lookup(d->com, addr);
    unsigned k = t ? RES(t)->kind : 0;
    if (!t || !RES(t)->live || (k != SA2V_T_TEXTURE && k != SA2V_T_CUBETEX && k != SA2V_T_VOLTEX)) return -1;
    return (int64_t)oidx(d, t) + 1;
}
static int64_t fp_full(sa2v_d3d9 *d, unsigned cls, uint32_t addr) {
    return cls == FP_TEX ? tex_id_full(d, addr) : cls == FP_VB ? res_id(d, addr, SA2V_T_VB, SA2V_T_VB) : res_id(d, addr, SA2V_T_DECL, SA2V_T_DECL);
}
static __attribute__((noinline)) int64_t fp_resolve(sa2v_d3d9 *d, unsigned cls, uint32_t addr) {   /* addr != 0 */
    fp_sync(d);
    const uint32_t off = addr - d->com->obj_base, i = off / SA2V_COM_OBJ_STRIDE;   /* addr < obj_base wraps: i too large */
    if (!(off & (SA2V_COM_OBJ_STRIDE - 1u)) && fp_bit(d, cls, i)) {
        sa2v_d3d9_fe_fast_n[0]++;
        if (sa2v_d3d9_fe_fast == 2) {
            const int64_t full = fp_full(d, cls, addr);
            sa2v_d3d9_fe_fast_n[4]++;
            if (full != (int64_t)i + 1) { sa2v_d3d9_fe_fast_n[5]++; return full; }
        }
        return (int64_t)i + 1;
    }
    sa2v_d3d9_fe_fast_n[1]++;
    const int64_t id = fp_full(d, cls, addr);
    if (id > 0) { const uint32_t j = (uint32_t)id - 1u; d->fp_bm[cls][j >> 5] |= 1u << (j & 31u); }
    return id;
}
/* bind_swap_u for a slot of class `cls` (st.tex / st.stream[].vb / st.decl): an id whose bit is set is a live object of the
 * class, its own owner, so addref / release touch only its pool entry (the release's zero case as release_id_deferred) */
static void bind_swap_fp(sa2v_d3d9 *d, uint32_t *slot, uint32_t id, unsigned cls) {
    if (!sa2v_d3d9_fe_fast || !sa2v_d3d9_defer_release) { bind_swap_u(d, slot, id); return; }
    const uint32_t old = *slot;
    if (old == id) return;
    fp_sync(d);
    const int chk = sa2v_d3d9_fe_fast == 2;
    if (id) {
        sa2v_com_obj *o = &d->com->objs[id - 1u];
        if (fp_bit(d, cls, id - 1u) && (!chk || (sa2v_d3d9_fe_fast_n[4]++, (o->live && owner_of(d, o) == o) || (sa2v_d3d9_fe_fast_n[5]++, 0)))) {
            o->refs++; sa2v_d3d9_fe_fast_n[2]++;
        } else addref_id(d, id);
    }
    *slot = id;
    if (old) {
        sa2v_com_obj *own = &d->com->objs[old - 1u];
        if (fp_bit(d, cls, old - 1u) && (!chk || (sa2v_d3d9_fe_fast_n[4]++, (own->live && owner_of(d, own) == own) || (sa2v_d3d9_fe_fast_n[5]++, 0)))) {
            sa2v_d3d9_fe_fast_n[2]++;
            if (!own->refs) return;
            own->refs--;
            if (own->refs == 0 && !RES(own)->implicit) {
                sa2v_d3d_res *r = RES(own);
                if (!r->zombie) { r->zombie = 1; d->zq[d->nzq++] = (uint16_t)oidx(d, own); d->stats.deferred_destroys++; }
            }
        } else release_id_deferred(d, old);
    }
}
int sa2v_d3d9_fe_fast_line(char *buf, int cap) {
    const uint32_t *n = sa2v_d3d9_fe_fast_n;
    return snprintf(buf, (size_t)cap, "FEFAST mode %d: resolve hits %u misses %u, short binds %u, clears %u, check %u mismatches %u",
                    sa2v_d3d9_fe_fast, n[0], n[1], n[2], n[3], n[4], n[5]);
}
/* ----------------------------------------------------------------------------------------- front-end job context
 * native-mt L2 piece A (docs/NATIVE_MT.md s.8; contract in sa2v_d3d9.h "front-end job context"). A bound thread's fe_* calls
 * land in the fj_* functions below: the same value / dirty-mask rules as the main setters, on the job's own state, without
 * the main device's side effects (object refcounts, particle-merge / dl_obj flushes, stats, cull_req, NCE versions). */
#define FJ_LD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define FJ_ST(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define FJ_N(i, v) ((void)__atomic_fetch_add(&sa2v_d3d9_fe_job_n[i], (uint32_t)(v), __ATOMIC_RELAXED))
enum { FJ_MAXBIND = 8, FJ_MAXOPEN = 8, FJ_CLS_VS = 3, FJ_CLS_PS = 4 };   /* (lookup classes after FP_TEX / FP_VB / FP_DECL) */
int sa2v_d3d9_fe_job_mut;
uint32_t sa2v_d3d9_fe_job_n[16];
static struct { volatile uintptr_t tp; sa2v_fe_job *fj; } fj_bind[FJ_MAXBIND];   /* tp: claimed / released by the bound thread itself (CAS); fj: read only by that thread */
static sa2v_gfx_thread *fj_thr; static int fj_v2;
static sa2v_fe_job *fj_open[FJ_MAXOPEN];                                         /* core 0 */
static __attribute__((noinline)) sa2v_fe_job *fj_cur(void) {
    const uintptr_t me = sa2v_self_tp();
    for (unsigned i = 0; i < FJ_MAXBIND; i++) if (FJ_LD(&fj_bind[i].tp) == me) return fj_bind[i].fj;
    return NULL;
}
/* builder: the job is dead from now on (its calls do nothing, its lookups answer -1) */
static void fj_fail(sa2v_fe_job *fj, uint32_t why) {
    if (fj->dead) return;
    fj->dead = 1;
    if (!FJ_LD(&fj->why)) FJ_ST(&fj->why, why);
    sa2v_gfx_job_finish(&fj->gj, 0);               /* FAILED now: a core 0 that waits for this job goes on at once */
}
static inline int fj_live(sa2v_fe_job *fj) {
    if (__builtin_expect(fj->dead != 0u, 0)) return 0;
    if (__builtin_expect(FJ_LD(&fj->cancel) != 0u, 0)) { fj_fail(fj, SA2V_FJ_CANCEL); return 0; }
    return 1;
}
static void fj_foreign(sa2v_fe_job *fj) { FJ_N(10, 1); fj_fail(fj, SA2V_FJ_FOREIGN); }
/* the id lookups: d->res[] only (res[i].live implies the COM slot is that live object: every free clears it first) */
static int64_t fj_res_id(sa2v_fe_job *fj, const sa2v_d3d9 *d, uint32_t addr, unsigned cls) {   /* addr != 0 */
    if (!fj_live(fj)) return -1;
    const uint32_t off = addr - d->com->obj_base, i = off / SA2V_COM_OBJ_STRIDE;                /* addr < obj_base wraps: i too large */
    if ((off % SA2V_COM_OBJ_STRIDE) || i >= SA2V_COM_MAX_OBJ) return -1;
    const sa2v_d3d_res *r = &d->res[i];
    if (!r->live) return -1;
    const unsigned k = r->kind;
    if (cls == FP_TEX) {
        if (k != SA2V_T_TEXTURE && k != SA2V_T_CUBETEX && k != SA2V_T_VOLTEX) return -1;
        if (r->lazy_src) { FJ_N(15, 1); fj_fail(fj, SA2V_FJ_LAZY); return -1; }                 /* decoding it is core 0's work */
    } else if (k != (cls == FP_VB ? (unsigned)SA2V_T_VB : cls == FP_DECL ? (unsigned)SA2V_T_DECL : cls == FJ_CLS_VS ? (unsigned)SA2V_T_VS : (unsigned)SA2V_T_PS)) return -1;
    return (int64_t)i + 1;
}
static uint32_t fj_set_shader(sa2v_fe_job *fj, const sa2v_d3d9 *d, int ps, uint32_t addr) {
    if (!fj_live(fj)) return 0;
    const int64_t id = addr ? fj_res_id(fj, d, addr, ps ? FJ_CLS_PS : FJ_CLS_VS) : 0;
    if (id < 0) return fj->dead ? 0u : SA2V_D3DERR_INVALIDCALL;
    sa2v_gfx_state *s = &fj->st; uint32_t *slot = ps ? &s->ps : &s->vs; fj->n_set++;
    if (*slot != (uint32_t)id) { *slot = (uint32_t)id; s->dirty |= ps ? SA2V_DIRTY_PS : SA2V_DIRTY_VS; }
    return 0;
}
static uint32_t fj_set_rs(sa2v_fe_job *fj, uint32_t state, uint32_t value) {
    if (!fj_live(fj)) return 0;
    if (state >= SA2V_GFX_RS) return SA2V_D3DERR_INVALIDCALL;
    sa2v_gfx_state *s = &fj->st; fj->n_set++;
    if (s->rs[state] != value) { s->rs[state] = value; if (sa2v_d3d9_fe_job_mut != 1) s->rs_dirty[state >> 5] |= 1u << (state & 31u); s->dirty |= SA2V_DIRTY_RS; }
    return 0;
}
static uint32_t fj_set_sampler(sa2v_fe_job *fj, uint32_t n, uint32_t type, uint32_t value) {
    if (!fj_live(fj)) return 0;
    if (n >= SA2V_GFX_SAMPLERS || type == 0 || type >= SA2V_GFX_SS_TYPES) return SA2V_D3DERR_INVALIDCALL;
    sa2v_gfx_state *s = &fj->st; fj->n_set++;
    if (s->ss[n][type] != value) { s->ss[n][type] = value; s->ss_dirty[n] |= (uint16_t)(1u << type); s->dirty |= SA2V_DIRTY_SAMPLERS; }
    return 0;
}
static void fj_set_texture_id(sa2v_fe_job *fj, uint32_t stage, uint32_t id) {
    if (!fj_live(fj)) return;
    sa2v_gfx_state *s = &fj->st; fj->n_set++;
    if (s->tex[stage] != id) { s->tex[stage] = id; s->tex_dirty |= (uint16_t)(1u << stage); s->dirty |= SA2V_DIRTY_TEXTURES; }
}
static void fj_set_stream_id(sa2v_fe_job *fj, uint32_t n, uint32_t id, uint32_t offset, uint32_t stride) {
    if (!fj_live(fj)) return;
    sa2v_gfx_stream *t = &fj->st.stream[n]; fj->n_set++;
    if (t->vb != id || t->offset != offset || t->stride != stride) {
        t->vb = id; t->offset = offset; t->stride = stride; fj->st.stream_dirty |= (uint16_t)(1u << n); fj->st.dirty |= SA2V_DIRTY_STREAMS;
    }
}
static void fj_set_decl_id(sa2v_fe_job *fj, uint32_t id) {
    if (!fj_live(fj)) return;
    fj->n_set++;
    if (fj->st.decl != id) { fj->st.decl = id; fj->st.dirty |= SA2V_DIRTY_DECL; }
}
static uint32_t fj_set_consts(sa2v_fe_job *fj, int ps, uint32_t start, const void *src, uint32_t count) {
    if (!fj_live(fj)) return 0;
    const uint32_t limit = ps ? 224u : SA2V_GFX_VS_F;
    if (!src || start >= limit || count > limit - start) return SA2V_D3DERR_INVALIDCALL;
    sa2v_gfx_state *s = &fj->st;
    float (*regs)[4] = ps ? s->psf : s->vsf; uint32_t *dirty = ps ? s->psf_dirty : s->vsf_dirty, *cg = fj->cgen[ps != 0];
    uint32_t changed = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t r = start + i;
        const uint32_t *pa = (const uint32_t *)(const void *)regs[r];
        uint32_t b0, b1, b2, b3;
        const uint8_t *pb = (const uint8_t *)src + 16u * i;
        memcpy(&b0, pb, 4); memcpy(&b1, pb + 4, 4); memcpy(&b2, pb + 8, 4); memcpy(&b3, pb + 12, 4);
        if ((((pa[0] ^ b0) | (pa[1] ^ b1) | (pa[2] ^ b2) | (pa[3] ^ b3)) != 0u) || sa2v_d3d9_fe_job_mut == 6) {
            uint32_t *da = (uint32_t *)(void *)regs[r];
            da[0] = b0; da[1] = b1; da[2] = b2; da[3] = b3;
            dirty[r >> 5] |= 1u << (r & 31u); cg[r]++; changed++;
        }
    }
    fj->n_set++;
    if (changed) s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF;
    return 0;
}
static void fj_clear_dirty(sa2v_gfx_state *s) {          /* = clear_dirty, on a job's state */
    const uint32_t c = s->dirty;
    if (!c) return;
    s->dirty = 0;
    if (c & SA2V_DIRTY_RS) Z8(s->rs_dirty);
    if (c & SA2V_DIRTY_SAMPLERS) Z8(s->ss_dirty);
    if (c & SA2V_DIRTY_TEXTURES) s->tex_dirty = 0;
    if (c & SA2V_DIRTY_STREAMS) s->stream_dirty = 0;
    if (c & SA2V_DIRTY_VSF) Z8(s->vsf_dirty);
    if (c & SA2V_DIRTY_PSF) Z8(s->psf_dirty);
    if (c & SA2V_DIRTY_INTBOOL) s->vsi_dirty = s->psi_dirty = s->vsb_dirty = s->psb_dirty = 0;
}
static uint32_t fj_draw(sa2v_fe_job *fj, uint32_t prim, uint32_t start, uint32_t count) {
    if (!fj_live(fj)) return 0;
    if (prim < 1 || prim > 6 || !count) return SA2V_D3DERR_INVALIDCALL;
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = prim; g.start_vertex = start; g.prim_count = count; g.vertices = prim_verts(prim, count);
    fj->n_draw++;
    if (__builtin_expect(sa2v_d3d9_fe_job_tap != NULL, 0)) sa2v_d3d9_fe_job_tap(&fj->st, &g, NULL, 0, NULL, 0);   /* rpk verify (sa2v_rpk.c) */
    if (!sa2v_gfx_job_draw(&fj->gj, &fj->st, &g)) { fj_fail(fj, SA2V_FJ_FULL); return 0; }
    fj_clear_dirty(&fj->st);
    return 0;
}
/* native-mt E: the UP draw descriptor of m_DrawPrimitiveUP (ix == NULL) / m_DrawIndexedPrimitiveUP; 0 = invalid call */
static int up_desc(sa2v_gfx_draw *g, int indexed, uint32_t prim, uint32_t minv, uint32_t nverts, uint32_t count, const void *ix, uint32_t ifmt,
                   const void *v, uint32_t stride, uint32_t *vb, uint32_t *ib) {
    memset(g, 0, sizeof *g);
    if (prim < 1 || prim > 6 || !count || !v || !stride) return 0;
    if (!indexed) {
        const uint64_t bytes = (uint64_t)prim_verts(prim, count) * stride;
        if (bytes > 0x4000000u) return 0;
        g->prim = prim; g->prim_count = count; g->vertices = prim_verts(prim, count); g->stride = stride; g->up = 1;
        *vb = (uint32_t)bytes; *ib = 0; return 1;
    }
    if (!ix || (ifmt != 101 && ifmt != 102)) return 0;
    const uint64_t vbytes = ((uint64_t)minv + nverts) * stride, ibytes = (uint64_t)prim_verts(prim, count) * (ifmt == 101 ? 2u : 4u);
    if (vbytes > 0x4000000u || ibytes > 0x4000000u) return 0;
    g->prim = prim; g->min_vertex = minv; g->vertices = nverts; g->prim_count = count; g->index_format = ifmt; g->stride = stride; g->indexed = 1; g->up = 1;
    *vb = (uint32_t)vbytes; *ib = (uint32_t)ibytes; return 1;
}
static uint32_t fj_draw_up(sa2v_fe_job *fj, int indexed, uint32_t prim, uint32_t minv, uint32_t nverts, uint32_t count, const void *ix, uint32_t ifmt,
                           const void *v, uint32_t stride) {
    if (!fj_live(fj)) return 0;
    sa2v_gfx_draw g; uint32_t vb = 0, ib = 0;
    if (!up_desc(&g, indexed, prim, minv, nverts, count, ix, ifmt, v, stride, &vb, &ib)) return SA2V_D3DERR_INVALIDCALL;
    fj->n_draw++;
    if (__builtin_expect(sa2v_d3d9_fe_job_tap != NULL, 0)) sa2v_d3d9_fe_job_tap(&fj->st, &g, v, vb, indexed ? ix : NULL, ib);
    if (!sa2v_gfx_job_draw_up(&fj->gj, &fj->st, &g, v, vb, indexed ? ix : NULL, ib)) { fj_fail(fj, SA2V_FJ_FULL); return 0; }
    fj_clear_dirty(&fj->st);
    sa2v_gfx_state *s = &fj->st;                                   /* = unbind_stream0 on the job's state */
    if (s->stream[0].vb || s->stream[0].offset || s->stream[0].stride) {
        s->stream[0].vb = 0; s->stream[0].offset = 0; s->stream[0].stride = 0; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
    }
    if (indexed && s->indices) { s->indices = 0; s->dirty |= SA2V_DIRTY_INDICES; }
    return 0;
}
void (*sa2v_d3d9_fe_job_tap)(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *v, uint32_t vb, const void *ix, uint32_t ib);   /* called for every draw a bound thread makes, before it is recorded (NULL = off) */
/* rpk replay (sa2v_rpk.h "chunk replay"): the bound thread's job state is made equal to `want` (a resolved state recorded from a stock draw, with the caller's
 * per-instance entries already patched in), every entry that changes is marked dirty, then the draw is recorded. Targets, viewport, scissor and the int / bool
 * registers are taken too. Unbound threads: refused (returns an error, nothing happens): the main stream is never written this way. */
uint32_t sa2v_d3d9_fe_job_replay(const sa2v_gfx_state *want, const sa2v_gfx_draw *gd, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    sa2v_fe_job *fj = FJ_ON() ? fj_cur() : NULL;
    if (!fj) return SA2V_D3DERR_INVALIDCALL;
    if (!fj_live(fj)) return 0;
    sa2v_gfx_state *s = &fj->st;
    for (unsigned i = 0; i < SA2V_GFX_RS; i++) if (s->rs[i] != want->rs[i]) { s->rs[i] = want->rs[i]; s->rs_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_RS; }
    for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) {
        if (memcmp(s->ss[i], want->ss[i], sizeof s->ss[i])) for (unsigned t = 0; t < SA2V_GFX_SS_TYPES; t++) if (s->ss[i][t] != want->ss[i][t]) { s->ss[i][t] = want->ss[i][t]; s->ss_dirty[i] |= (uint16_t)(1u << t); s->dirty |= SA2V_DIRTY_SAMPLERS; }
        if (s->tex[i] != want->tex[i]) { s->tex[i] = want->tex[i]; s->tex_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_TEXTURES; }
    }
    for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) if (memcmp(&s->stream[i], &want->stream[i], sizeof s->stream[i])) { s->stream[i] = want->stream[i]; s->stream_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_STREAMS; }
    if (s->indices != want->indices) { s->indices = want->indices; s->dirty |= SA2V_DIRTY_INDICES; }
    if (s->decl != want->decl || s->fvf != want->fvf) { s->decl = want->decl; s->fvf = want->fvf; s->dirty |= SA2V_DIRTY_DECL; }
    if (s->vs != want->vs) { s->vs = want->vs; s->dirty |= SA2V_DIRTY_VS; }
    if (s->ps != want->ps) { s->ps = want->ps; s->dirty |= SA2V_DIRTY_PS; }
    if (memcmp(s->rt, want->rt, sizeof s->rt) || s->ds != want->ds) { memcpy(s->rt, want->rt, sizeof s->rt); s->ds = want->ds; s->dirty |= SA2V_DIRTY_TARGETS; }
    if (memcmp(&s->vp, &want->vp, sizeof s->vp)) { s->vp = want->vp; s->dirty |= SA2V_DIRTY_VIEWPORT; }
    if (memcmp(&s->scissor, &want->scissor, sizeof s->scissor)) { s->scissor = want->scissor; s->dirty |= SA2V_DIRTY_SCISSOR; }
    for (unsigned i = 0; i < SA2V_GFX_VS_F; i++) if (memcmp(s->vsf[i], want->vsf[i], 16)) { memcpy(s->vsf[i], want->vsf[i], 16); s->vsf_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_VSF; fj->cgen[0][i]++; }
    for (unsigned i = 0; i < SA2V_GFX_PS_F; i++) if (memcmp(s->psf[i], want->psf[i], 16)) { memcpy(s->psf[i], want->psf[i], 16); s->psf_dirty[i >> 5] |= 1u << (i & 31u); s->dirty |= SA2V_DIRTY_PSF; fj->cgen[1][i]++; }
    for (unsigned i = 0; i < SA2V_GFX_INT_REGS; i++) {
        if (memcmp(s->vsi[i], want->vsi[i], 16)) { memcpy(s->vsi[i], want->vsi[i], 16); s->vsi_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_INTBOOL; }
        if (memcmp(s->psi[i], want->psi[i], 16)) { memcpy(s->psi[i], want->psi[i], 16); s->psi_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_INTBOOL; }
    }
    for (unsigned i = 0; i < SA2V_GFX_BOOL_REGS; i++) {
        if (s->vsb[i] != want->vsb[i]) { s->vsb[i] = want->vsb[i]; s->vsb_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_INTBOOL; }
        if (s->psb[i] != want->psb[i]) { s->psb[i] = want->psb[i]; s->psb_dirty |= (uint16_t)(1u << i); s->dirty |= SA2V_DIRTY_INTBOOL; }
    }
    fj->n_draw++;
    if (__builtin_expect(sa2v_d3d9_fe_job_tap != NULL, 0)) sa2v_d3d9_fe_job_tap(s, gd, gd->up ? v : NULL, gd->up ? vb : 0, gd->up ? ix : NULL, gd->up ? ib : 0);
    if (gd->up) { if (!sa2v_gfx_job_draw_up(&fj->gj, s, gd, v, vb, ix, ib)) { fj_fail(fj, SA2V_FJ_FULL); return 0; } }
    else if (!sa2v_gfx_job_draw(&fj->gj, s, gd)) { fj_fail(fj, SA2V_FJ_FULL); return 0; }
    fj_clear_dirty(s);
    return 0;
}
/* ---- core 0 side */
static inline uint32_t fj_epoch(const sa2v_d3d9 *d) { return d->res_gen + fj_creates; }
static inline int fj_isopen(const sa2v_fe_job *fj) { const uint32_t ph = FJ_LD(&fj->phase); return ph == 1u || ph == 2u; }
/* stop a job that was not spliced: 2 = it was not bound yet (closed here, FAILED), 1 = bound (its builder sees the cancel at
 * its next fe call), 0 = it was closed already */
static int fj_kill(sa2v_fe_job *fj, uint32_t why) {
    FJ_ST(&fj->cancel, 1u);
    uint32_t one = 1u;
    if (__atomic_compare_exchange_n(&fj->phase, &one, 3u, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        if (!FJ_LD(&fj->why)) FJ_ST(&fj->why, why);   /* (no builder owns the job: its bind will find phase 3 and stay dead) */
        sa2v_gfx_job_finish(&fj->gj, 0);
        FJ_N(14, 1); FJ_N(7, 1);
        return 2;
    }
    return one == 2u;
}
static __attribute__((noinline)) void fj_sync_slow(void) {
    if (sa2v_d3d9_fe_job_mut == 4 || sa2v_d3d9_fe_job_mut == 7) return;
    for (uint32_t i = 0; i < fj_nopen; i++) {
        sa2v_fe_job *fj = fj_open[i];
        if (!fj_isopen(fj)) continue;
        FJ_N(11, 1);
        if (fj->spliced || fj_kill(fj, SA2V_FJ_CANCEL) == 1) {     /* a spliced job must end; a bound one leaves the tables at its next fe call */
            const uint64_t t0 = sa2v_plat_mono_us();
            while (FJ_LD(&fj->gj.state) == (uint32_t)SA2V_GFX_JOB_BUILD) sa2v_plat_sleep_us(50);
            FJ_N(12, 1); FJ_N(13, sa2v_plat_mono_us() - t0);
        }
    }
    fj_nopen = 0;
}
void sa2v_d3d9_fe_job_thread(sa2v_gfx_thread *t, int delta_v2) {
    fj_thr = t; fj_v2 = delta_v2 != 0;
    if (t && sa2v_d3d9_nce_dev) sa2v_gfx_thread_set_clear_state(t, &sa2v_d3d9_nce_dev->st, sa2v_d3d9_acc_fold);
}
void sa2v_d3d9_fe_job_init(sa2v_fe_job *fj, void *buf, uint32_t cap) { memset(fj, 0, sizeof *fj); sa2v_gfx_job_init(&fj->gj, buf, cap); }
void sa2v_d3d9_fe_job_up(sa2v_fe_job *fj, uint32_t arena_bytes) { fj->up_req = arena_bytes; }
int sa2v_d3d9_fe_job_idle(const sa2v_fe_job *fj) { return !fj_isopen(fj) && sa2v_gfx_job_idle(&fj->gj); }
uint32_t sa2v_d3d9_fe_job_why(const sa2v_fe_job *fj) { return FJ_LD(&fj->why); }
const sa2v_gfx_state *sa2v_d3d9_fe_job_state(const sa2v_d3d9 *d) { if (FJ_ON()) { const sa2v_fe_job *fj = fj_cur(); if (fj) return &fj->st; } return &d->st; }
uint32_t *sa2v_d3d9_fe_job_cgen(sa2v_d3d9 *d, int ps) { if (FJ_ON()) { sa2v_fe_job *fj = fj_cur(); if (fj) return fj->cgen[ps != 0]; } return d->cgen[ps != 0]; }
int sa2v_d3d9_fe_job_post(sa2v_fe_job *fj) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !d->device || !fj_thr || !fj->gj.buf || NOD3D2() || !sa2v_d3d9_fe_job_idle(fj)) { FJ_N(1, 1); return 0; }
    uint32_t n = 0;                                                /* the open list: drop the closed ones */
    for (uint32_t i = 0; i < fj_nopen; i++) if (fj_open[i] != fj && fj_isopen(fj_open[i])) fj_open[n++] = fj_open[i];
    fj_nopen = n;
    if (n >= FJ_MAXOPEN) { FJ_N(1, 1); return 0; }
    fj->st = d->st;
    if (sa2v_d3d9_fe_job_mut != 2) st_mark_all(&fj->st);          /* C-J1 */
    for (unsigned k = 0; k < 2; k++) for (unsigned j = 0; j < 256; j++) fj->cgen[k][j] = d->cgen[k][j] + 0x10000u;   /* a new state: no memo of an older one holds */
    fj->gen = fj_epoch(d); fj->n_draw = 0; fj->n_set = 0; FJ_ST(&fj->why, 0u);
    FJ_ST(&fj->cancel, 0u); fj->spliced = 0; fj->dead = 0; fj->owns = 0; fj->dev = d;
    sa2v_gfx_job_begin(&fj->gj, fj_v2);
    if (fj->up_req) (void)sa2v_gfx_job_up_arena(fj_thr, &fj->gj, fj->up_req);   /* native-mt E (0 granted = UP data copied) */
    FJ_ST(&fj->phase, 1u);
    fj_open[fj_nopen++] = fj;
    FJ_N(0, 1);
    return 1;
}
int sa2v_d3d9_fe_job_cancel(sa2v_fe_job *fj) {
    if (fj->spliced || !FJ_LD(&fj->phase)) return 0;
    FJ_N(5, 1);
    return fj_kill(fj, SA2V_FJ_CANCEL) != 0;
}
int sa2v_d3d9_fe_job_splice(sa2v_fe_job *fj) {
    sa2v_d3d9 *d = fj->dev;
    const uint32_t ph = FJ_LD(&fj->phase);
    if (!fj_thr || !d || !ph || fj->spliced) { FJ_N(3, 1); return 0; }
    if (fj->gen != fj_epoch(d) && sa2v_d3d9_fe_job_mut != 4) {     /* a resource the job may name was created / destroyed since the post */
        FJ_N(3, 1); FJ_N(4, 1); fj_kill(fj, SA2V_FJ_GEN); return 0;
    }
    const uint32_t gs = FJ_LD(&fj->gj.state);
    if (FJ_LD(&fj->why) || FJ_LD(&fj->cancel) || (gs != (uint32_t)SA2V_GFX_JOB_BUILD && gs != (uint32_t)SA2V_GFX_JOB_DONE)) {
        FJ_N(3, 1); fj_kill(fj, SA2V_FJ_CANCEL); return 0;
    }
    SA2V_DLO_FLUSH(__LINE__); PMF(d, PMR_BE);                      /* as before any backend call: pending batches are earlier in the stream */
    if (!sa2v_gfx_thread_splice(fj_thr, &fj->gj)) { FJ_N(3, 1); fj_kill(fj, SA2V_FJ_FRAME); return 0; }   /* C-J5: its UP arena is another frame's */
    fj->spliced = 1;
    if (sa2v_d3d9_fe_job_mut != 3) mark_all_dirty(d);              /* C-J2 */
    FJ_N(2, 1);
    return 1;
}
/* ---- builder side */
void sa2v_d3d9_fe_job_bind(sa2v_fe_job *fj) {
    uint32_t one = 1u;
    if (__atomic_compare_exchange_n(&fj->phase, &one, 2u, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) { fj->owns = 1; fj->dead = 0; }
    else { fj->owns = 0; fj->dead = 1; }                           /* closed before it was bound: every call does nothing */
    const uintptr_t me = sa2v_self_tp();
    for (;;) {
        for (unsigned i = 0; i < FJ_MAXBIND; i++) {
            uintptr_t z = 0;
            if (__atomic_compare_exchange_n(&fj_bind[i].tp, &z, me, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
                fj_bind[i].fj = fj;
                (void)__atomic_fetch_add(&fj_nbound, 1u, __ATOMIC_SEQ_CST);
                return;
            }
        }
        sa2v_plat_sleep_us(100);                                   /* more than FJ_MAXBIND builders at once: wait (never run unbound) */
    }
}
void sa2v_d3d9_fe_job_unbind(int ok) {
    const uintptr_t me = sa2v_self_tp();
    unsigned i = 0;
    while (i < FJ_MAXBIND && FJ_LD(&fj_bind[i].tp) != me) i++;
    if (i == FJ_MAXBIND) return;
    sa2v_fe_job *fj = fj_bind[i].fj;
    if (fj->owns) {
        if (!ok) fj_fail(fj, SA2V_FJ_UNBIND);
        if (fj_live(fj)) { sa2v_gfx_job_finish(&fj->gj, 1); FJ_N(6, 1); } else FJ_N(7, 1);
        FJ_N(8, fj->n_draw); FJ_N(9, fj->n_set);
        FJ_ST(&fj->phase, 3u);                                     /* the last touch of fj: core 0 may post it again */
    }
    fj_bind[i].fj = NULL;
    (void)__atomic_fetch_sub(&fj_nbound, 1u, __ATOMIC_SEQ_CST);
    FJ_ST(&fj_bind[i].tp, (uintptr_t)0);
}
int sa2v_d3d9_fe_job_line(char *buf, int cap) {
    uint32_t n[16]; for (unsigned i = 0; i < 16; i++) n[i] = FJ_LD(&sa2v_d3d9_fe_job_n[i]);
    const uint32_t *g = sa2v_gfx_splice_n;
    return snprintf(buf, (size_t)cap, "MTFE posts %u (refused %u) splices %u (refused %u, gen %u) cancels %u jobs done %u failed %u (unbound %u, lazy %u, foreign %u) "
                    "draws %u sets %u | closed for a resource change %u (waited %u, %u us) | GXM splice_n: placed %u replayed %u lost %u waits %u wait_us %u records %u bytes %u"
                    " | UP arenas %u (refused %u) placed %u (%u B) copied %u (%u B) frame-refused %u guard waits %u",
                    n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[14], n[15], n[10], n[8], n[9], n[11], n[12], n[13], g[0], g[1], g[2], g[3], g[4], g[5], g[6],
                    sa2v_gfx_job_up_n[0], sa2v_gfx_job_up_n[1], sa2v_gfx_job_up_n[2], sa2v_gfx_job_up_n[3], sa2v_gfx_job_up_n[4], sa2v_gfx_job_up_n[5],
                    sa2v_gfx_job_up_n[6], sa2v_gfx_job_up_n[7]);
}

/* The bodies of the hot state setters and DrawPrimitive, shared by the COM methods and the direct entries
 * sa2v_d3d9_fe_* (chunkdraw bit 4096, runtime/native/sa2v_chunkdraw.c): one code path, so the two cannot diverge. */
#if !defined(__vita__)
void (*sa2v_d3d9_rs_trace)(uint32_t state, uint32_t value, int changed);   /* host trace (ce60-mbake) */
#endif
/* Chaos Snap afterimage (native/sa2v_nshadow.c sa2v_ghost_zstate): while set, ZENABLE / ZWRITEENABLE / ZFUNC are held at on / off / ALWAYS for one model draw
 * (the game's own draw sets its depth states itself); the values asked for meanwhile are kept so they can be put in place afterwards (the game's caches hold them). */
int sa2v_d3d9_zforce;
uint32_t sa2v_d3d9_zreq[3];
uint32_t sa2v_d3d9_fe_set_rs(sa2v_d3d9 *d, uint32_t state, uint32_t value) {
    FET_SCOPE(FET_SET_RS);
    if (__builtin_expect(sa2v_d3d9_zforce, 0)) {
        const int k = state == 7u ? 0 : state == 14u ? 1 : state == 23u ? 2 : -1;
        if (k >= 0) { sa2v_d3d9_zreq[k] = value; value = k == 0 ? 1u : k == 1 ? 0u : 8u; }
    }
    FJ_ROUTE(fj_set_rs(fj_, state, value));
    if (NOD3D2()) return 0;
    if (state >= SA2V_GFX_RS) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int ch = d->st.rs[state] != value;
#if !defined(__vita__)
    if (__builtin_expect(sa2v_d3d9_rs_trace != NULL, 0)) sa2v_d3d9_rs_trace(state, value, ch);
#endif
    COUNT_SETK(d, 0, ch);
    if (ch) { PMF(d, PMR_STATE); d->st.rs[state] = value; d->st.rs_dirty[state >> 5] |= 1u << (state & 31u); d->st.dirty |= SA2V_DIRTY_RS; }
    return 0;
}
MN(m_SetRenderState) { DEV; (void)o; (void)rt; return sa2v_d3d9_fe_set_rs(d, a[0], a[1]); }
MN(m_GetRenderState) {
    DEV; (void)o; if (a[0] >= SA2V_GFX_RS || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr32(rt, a[1], d->st.rs[a[0]]); return 0;
}
uint32_t sa2v_d3d9_fe_set_sampler(sa2v_d3d9 *d, uint32_t s, uint32_t type, uint32_t value) {
    FET_SCOPE(FET_SET_SS);
    FJ_ROUTE(fj_set_sampler(fj_, s, type, value));
    if (NOD3D2()) return 0;
    if (s >= SA2V_GFX_SAMPLERS || type == 0 || type >= SA2V_GFX_SS_TYPES) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int ch = d->st.ss[s][type] != value;
    COUNT_SETK(d, 1, ch);
    if (ch) { PMF(d, PMR_STATE); d->st.ss[s][type] = value; d->st.ss_dirty[s] |= (uint16_t)(1u << type); d->st.dirty |= SA2V_DIRTY_SAMPLERS; }
    return 0;
}
MN(m_SetSamplerState) { DEV; (void)o; (void)rt; return sa2v_d3d9_fe_set_sampler(d, a[0], a[1], a[2]); }   /* (sampler, type, value) */
M(m_GetSamplerState) {
    DEV; (void)o; if (a[0] >= SA2V_GFX_SAMPLERS || a[1] == 0 || a[1] >= SA2V_GFX_SS_TYPES || !a[2]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr32(rt, a[2], d->st.ss[a[0]][a[1]]); return 0;
}
MN(m_SetTextureStageState) { DEV; (void)o; (void)rt; (void)a; d->stats.sets++; return 0; }       /* fixed function: unused by the game; accepted, not shadowed */
int64_t sa2v_d3d9_fe_tex_id(sa2v_d3d9 *d, uint32_t addr) {
    FET_SCOPE(FET_TEX_ID);     /* 0 = NULL, -1 = not a live texture */
    if (!addr) return 0;
    FJ_ROUTE(fj_res_id(fj_, d, addr, FP_TEX));
    if (__builtin_expect(sa2v_d3dx_lazy_live != 0, 0)) {            /* a lazy PNG texture about to be bound: decode it now (sa2v_d3dx.c) */
        sa2v_com_obj *lo = sa2v_d3d9_obj(d, addr);
        if (lo && RES(lo)->lazy_src) { FJ_SYNC(); sa2v_d3dx_realise(d, lo); }
    }
    return sa2v_d3d9_fe_fast ? fp_resolve(d, FP_TEX, addr) : tex_id_full(d, addr);
}
void sa2v_d3d9_fe_set_texture_id(sa2v_d3d9 *d, uint32_t stage, uint32_t id) {
    FET_SCOPE(FET_SET_TEX);   /* stage < SA2V_GFX_SAMPLERS, id resolved */
    if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_ && sa2v_d3d9_fe_job_mut != 5) { fj_set_texture_id(fj_, stage, id); return; } }
    if (NOD3D2()) return;
    int ch = d->st.tex[stage] != id;
    COUNT_SETK(d, 2, ch);
    if (ch) { if (!PM_MUT(3)) PMF(d, PMR_STATE); bind_swap_fp(d, &d->st.tex[stage], id, FP_TEX); d->st.tex_dirty |= (uint16_t)(1u << stage); d->st.dirty |= SA2V_DIRTY_TEXTURES; }
}
MN(m_SetTexture) {
    DEV; (void)o; (void)rt;
    if (NOD3D2()) return 0;
    if (a[0] >= SA2V_GFX_SAMPLERS) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const int64_t id = sa2v_d3d9_fe_tex_id(d, a[1]);
    if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_d3d9_fe_set_texture_id(d, a[0], (uint32_t)id);
    return 0;
}
M(m_GetTexture) {
    DEV; (void)o; if (a[0] >= SA2V_GFX_SAMPLERS || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *t = obj_of_id(d, d->st.tex[a[0]]);
    sa2v_wr32(rt, a[1], t ? t->addr : 0);
    if (t) t->refs++;
    return 0;
}
int64_t sa2v_d3d9_fe_vb_id(sa2v_d3d9 *d, uint32_t addr) { if (addr) FJ_ROUTE(fj_res_id(fj_, d, addr, FP_VB)); return addr && sa2v_d3d9_fe_fast ? fp_resolve(d, FP_VB, addr) : res_id(d, addr, SA2V_T_VB, SA2V_T_VB); }
int64_t sa2v_d3d9_fe_decl_id(sa2v_d3d9 *d, uint32_t addr) { if (addr) FJ_ROUTE(fj_res_id(fj_, d, addr, FP_DECL)); return addr && sa2v_d3d9_fe_fast ? fp_resolve(d, FP_DECL, addr) : res_id(d, addr, SA2V_T_DECL, SA2V_T_DECL); }
void sa2v_d3d9_fe_set_stream_id(sa2v_d3d9 *d, uint32_t n, uint32_t id, uint32_t offset, uint32_t stride) {
    FET_SCOPE(FET_SET_STREAM);   /* n < SA2V_GFX_STREAMS */
    FJ_ROUTE_V(fj_set_stream_id(fj_, n, id, offset, stride));
    if (NOD3D2()) return;
    sa2v_gfx_stream *s = &d->st.stream[n];
    int ch = s->vb != id || s->offset != offset || s->stride != stride;
    COUNT_SETK(d, 3, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap_fp(d, &s->vb, id, FP_VB); s->offset = offset; s->stride = stride; d->st.stream_dirty |= (uint16_t)(1u << n); d->st.dirty |= SA2V_DIRTY_STREAMS; }
}
MN(m_SetStreamSource) {       /* (stream, vb, offset, stride) */
    DEV; (void)o; (void)rt;
    if (__builtin_expect(sa2v_fe_cap.on, 0)) { sa2v_fe_cap.n_sv++; for (unsigned i = 0; i < 4; i++) sa2v_fe_cap.sv[i] = a[i]; }
    if (NOD3D2()) return 0;
    if (a[0] >= SA2V_GFX_STREAMS) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int64_t id = sa2v_d3d9_fe_vb_id(d, a[1]);
    if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_d3d9_fe_set_stream_id(d, a[0], (uint32_t)id, a[2], a[3]);
    return 0;
}
M(m_GetStreamSource) {
    DEV; (void)o; if (a[0] >= SA2V_GFX_STREAMS || !a[1] || !a[2] || !a[3]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_gfx_stream *s = &d->st.stream[a[0]]; sa2v_com_obj *v = obj_of_id(d, s->vb);
    sa2v_wr32(rt, a[1], v ? v->addr : 0); sa2v_wr32(rt, a[2], s->offset); sa2v_wr32(rt, a[3], s->stride);
    if (v) v->refs++;
    return 0;
}
M(m_SetStreamSourceFreq) {
    DEV; (void)o; (void)rt;
    if (a[0] >= SA2V_GFX_STREAMS) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_gfx_stream *s = &d->st.stream[a[0]];
    int ch = s->freq != a[1]; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); s->freq = a[1]; d->st.stream_dirty |= (uint16_t)(1u << a[0]); d->st.dirty |= SA2V_DIRTY_STREAMS; }
    return 0;
}
M(m_GetStreamSourceFreq) { DEV; (void)o; if (a[0] >= SA2V_GFX_STREAMS || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL); sa2v_wr32(rt, a[1], d->st.stream[a[0]].freq); return 0; }
MN(m_SetIndices) {
    DEV; (void)o; (void)rt;
    if (NOD3D2()) return 0;
    int64_t id = res_id(d, a[0], SA2V_T_IB, SA2V_T_IB);
    if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int ch = d->st.indices != (uint32_t)id; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap_u(d, &d->st.indices, (uint32_t)id); d->st.dirty |= SA2V_DIRTY_INDICES; }
    return 0;
}
M(m_GetIndices) {
    DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *b = obj_of_id(d, d->st.indices); sa2v_wr32(rt, a[0], b ? b->addr : 0); if (b) b->refs++; return 0;
}
void sa2v_d3d9_fe_set_decl_id(sa2v_d3d9 *d, uint32_t id) {
    FET_SCOPE(FET_SET_DECL);
    FJ_ROUTE_V(fj_set_decl_id(fj_, id));
    if (NOD3D2()) return;
    int ch = d->st.decl != id; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap_fp(d, &d->st.decl, id, FP_DECL); d->st.dirty |= SA2V_DIRTY_DECL; }
}
MN(m_SetVertexDeclaration) {
    DEV; (void)o; (void)rt;
    if (__builtin_expect(sa2v_fe_cap.on, 0)) { sa2v_fe_cap.n_vd++; sa2v_fe_cap.vd = a[0]; }
    if (NOD3D2()) return 0;
    int64_t id = sa2v_d3d9_fe_decl_id(d, a[0]);
    if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    return 0;
}
M(m_GetVertexDeclaration) {
    DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *b = obj_of_id(d, d->st.decl); sa2v_wr32(rt, a[0], b ? b->addr : 0); if (b) b->refs++; return 0;
}
/* SetVertexShader (ps = 0) / SetPixelShader (ps = 1) with the object address: the methods' body, and the job seam's entry for
 * the shader-select chain 0x41B1F0 (a bound thread's call acts on its job's state: no reference is taken) */
/* Wave 14: 16-entry (addr -> fe_id) shader lookup cache keyed on fj_epoch(d) (eliminates res_id COM decode per shader switch) */
static struct { uint32_t epoch, addr, id; uint8_t ps, valid; } s_sh_cache[16];
uint32_t sa2v_d3d9_fe_set_shader(sa2v_d3d9 *d, int ps, uint32_t addr) {
    FET_SCOPE(FET_SET_SHADER);
    if (FJ_ON()) { sa2v_fe_job *fj_ = fj_cur(); if (fj_ && sa2v_d3d9_fe_job_mut != 8) return fj_set_shader(fj_, d, ps, addr); }
    if (NOD3D2()) return 0;
    const uint32_t ep = fj_epoch(d);
    const unsigned sl = ((addr >> 4) ^ (uint32_t)ps) & 15u;
    uint32_t uid;
    if (__builtin_expect(s_sh_cache[sl].valid && s_sh_cache[sl].epoch == ep && s_sh_cache[sl].addr == addr && s_sh_cache[sl].ps == (uint8_t)(ps != 0), 1)) {
        uid = s_sh_cache[sl].id;
    } else {
        int64_t id = res_id(d, addr, ps ? SA2V_T_PS : SA2V_T_VS, ps ? SA2V_T_PS : SA2V_T_VS);
        if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
        uid = (uint32_t)id;
        s_sh_cache[sl].epoch = ep; s_sh_cache[sl].addr = addr; s_sh_cache[sl].id = uid;
        s_sh_cache[sl].ps = (uint8_t)(ps != 0); s_sh_cache[sl].valid = 1;
    }
    if (ps) {
        int ch = d->st.ps != uid; COUNT_SET(d, ch);
        if (ch) { PMF(d, PMR_STATE); bind_swap_u(d, &d->st.ps, uid); d->st.dirty |= SA2V_DIRTY_PS; }
        return 0;
    }
    int ch = d->st.vs != uid; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap_u(d, &d->st.vs, uid); d->st.dirty |= SA2V_DIRTY_VS; }
    return 0;
}
/* lst_dev=2 (sa2v_lstfa.inc sa2v_lst_setsh mode 3): 1 = the bound vertex / pixel shader is the object at addr (0 = no shader), 0 = it is not, -1 = not
 * checkable (the calling thread is bound to a job: its call acted on the job's state) */
int sa2v_d3d9_fe_shader_is(sa2v_d3d9 *d, int ps, uint32_t addr) {
    if (FJ_ON() && fj_cur()) return -1;
    if (NOD3D2()) return -1;
    const int64_t id = res_id(d, addr, ps ? SA2V_T_PS : SA2V_T_VS, ps ? SA2V_T_PS : SA2V_T_VS);
    return id >= 0 && (ps ? d->st.ps : d->st.vs) == (uint32_t)id;
}
MN(m_SetVertexShader) { DEV; (void)o; (void)rt; return sa2v_d3d9_fe_set_shader(d, 0, a[0]); }
MN(m_SetPixelShader) { DEV; (void)o; (void)rt; return sa2v_d3d9_fe_set_shader(d, 1, a[0]); }
M(m_GetVertexShader) { DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL); sa2v_com_obj *b = obj_of_id(d, d->st.vs); sa2v_wr32(rt, a[0], b ? b->addr : 0); if (b) b->refs++; return 0; }
M(m_GetPixelShader) { DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL); sa2v_com_obj *b = obj_of_id(d, d->st.ps); sa2v_wr32(rt, a[0], b ? b->addr : 0); if (b) b->refs++; return 0; }

static __attribute__((noinline, hot)) uint32_t set_consts_src(sa2v_d3d9 *d, float (*regs)[4], uint32_t *dirty, uint32_t cat, uint32_t start, const uint8_t *src, uint32_t count);
/* ln3_fc (runtime/native/sa2v_ln3.inc): 1 = for the calling thread an unchanged constant upload does nothing but count
 * (no job bound to this thread, no NCE leaf capture, no dl_obj shadow check, not nod3d = 2) */
int sa2v_d3d9_fe_quiet(void) {
    if (FJ_ON() && fj_cur()) return 0;
    return !NOD3D2() && !sa2v_d3d9_l7c_cap && !sa2v_dlo_chk;
}
static uint32_t set_consts_f(sa2v_d3d9 *d, float (*regs)[4], uint32_t *dirty, uint32_t limit, uint32_t cat, const uint32_t *a) {
    if (NOD3D2()) return 0;
    uint32_t start = a[0], count = a[2];
    SA2V_DLO_FLUSH_OV(regs == d->st.psf, start, count, __LINE__);
    if (!a[1] || start >= limit || count > limit - start) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const sa2v_rt *rt = d->rt;      /* the window test of sa2v_gp, inline; sa2v_gp itself (and its trap) outside it */
    const uint8_t *src = (a[1] >= rt->lo && a[1] < rt->hi && 16u * count <= rt->hi - a[1]) ? rt->mem + a[1] : sa2v_gp(d->rt, a[1], 16u * count);
    if (!src) return fail(d, SA2V_D3DERR_INVALIDCALL);
    return set_consts_src(d, regs, dirty, cat, start, src, count);
}
/* land-native v3 (runtime/native/sa2v_ln3.inc): Set{Vertex,Pixel}ShaderConstantF with the data in host memory, the same body */
uint32_t sa2v_d3d9_fe_set_consts_host(sa2v_d3d9 *d, int ps, uint32_t start, const void *src, uint32_t count) {
    FET_SCOPE(FET_SET_CONSTS_HOST);
    FJ_ROUTE(fj_set_consts(fj_, ps, start, src, count));
    if (NOD3D2()) return 0;
    const uint32_t limit = ps ? 224u : SA2V_GFX_VS_F;
    SA2V_DLO_FLUSH_OV(ps, start, count, __LINE__);
    if (!src || start >= limit || count > limit - start) return fail(d, SA2V_D3DERR_INVALIDCALL);
    return set_consts_src(d, ps ? d->st.psf : d->st.vsf,
                          ps ? d->st.psf_dirty : d->st.vsf_dirty,
                          ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF, start, (const uint8_t *)src, count);
}
static __attribute__((noinline, hot)) uint32_t set_consts_src(sa2v_d3d9 *d, float (*regs)[4], uint32_t *dirty, uint32_t cat, uint32_t start, const uint8_t *src, uint32_t count) {
    FET_SUB(FET_SUB_SET_CONSTS_SRC);
    /* Wave 30B/34A: count==1 straight-line fast path + hoisted PMF & sa2v_d3d9_nce_lver */
    typedef uint32_t __attribute__((may_alias, aligned(1))) d3d_u32u;
    const int is_vsf = (cat == SA2V_DIRTY_VSF);
    uint32_t *const cg = d->cgen[!is_vsf];   /* rq_const: per-register write generations */
    if (__builtin_expect(sa2v_d3d9_l7c_cap != 0, 0)) sa2v_d3d9_l7c_note(!is_vsf, start, count);
    if (__builtin_expect(count == 1u, 1)) {
        uint32_t *rg = (uint32_t *)(void *)regs[start];
        const d3d_u32u *sp = (const d3d_u32u *)src;
        const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
        uint32_t ch = 0u;
        if (__builtin_expect(((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u, 1)) {
            if (!PM_MUT(1)) PMF(d, PMR_STATE);
            rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
            dirty[start >> 5] |= 1u << (start & 31u);
            d->st.dirty |= cat;
            cg[start]++;
            if (is_vsf && NCE_LREG(start)) sa2v_d3d9_nce_lver++;
            ch = 1u;
        }
        d->stats.sets++; d->stats.sets_redundant += 1u - ch;
        d->stats.setk[4][0]++; d->stats.setk[4][1] += 1u - ch; d->stats.setk[5][0]++; if (!ch) d->stats.setk[5][1]++;
        if (__builtin_expect(sa2v_dlo_chk, 0)) sa2v_dlo_wr_fn(!is_vsf, start, src, 1u);
        return 0;
    }
    uint32_t changed = 0, bits = 0;
    const uint32_t w0 = start >> 5;
    const int may_lreg = is_vsf && (start < 82u && start + count > 40u);
    if (__builtin_expect(count > 0u && !may_lreg && ((start + count - 1u) >> 5) == w0, 1)) {
        const uint32_t b0 = start & 31u;
        int pmf_done = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t *rg = (uint32_t *)(void *)regs[start + i];
            const d3d_u32u *sp = (const d3d_u32u *)(src + 16u * i);
            const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
            if (((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u) {
                if (!pmf_done) { if (!PM_MUT(1)) PMF(d, PMR_STATE); pmf_done = 1; }
                rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
                bits |= 1u << (b0 + i); changed++; cg[start + i]++;
            }
        }
        if (bits) dirty[w0] |= bits;
    } else {
        uint32_t w = w0, lreg_chg = 0u;
        int pmf_done = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t *rg = (uint32_t *)(void *)regs[start + i];
            const d3d_u32u *sp = (const d3d_u32u *)(src + 16u * i);
            const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
            if (((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u) {
#if !defined(__arm__) && !defined(__vita__)
                { extern int sa2v_d1_cap; extern uint32_t sa2v_d1_wlog[8] __attribute__((weak)); extern float sa2v_d1_wv[4][8] __attribute__((weak)); extern uint32_t sa2v_d1_wsrc[4] __attribute__((weak)); if (sa2v_d1_cap == 2 && &sa2v_d1_wlog != 0 && is_vsf && (start + i == 40u || start + i == 52u) && sa2v_d1_wlog[0] < 4u) { const uint32_t k_ = sa2v_d1_wlog[0]++; float o_[4], n_[4]; memcpy(o_, rg, 16); memcpy(n_, src + 16u * i, 16); sa2v_d1_wlog[1 + k_] = (start << 16) | (count << 8) | (start + i); memcpy(sa2v_d1_wv[k_], o_, 16); memcpy(sa2v_d1_wv[k_] + 4, n_, 16); sa2v_d1_wsrc[k_] = (uint32_t)(src - d->rt->mem); } }
#endif
                if (!pmf_done) { if (!PM_MUT(1)) PMF(d, PMR_STATE); pmf_done = 1; }
                rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
                const uint32_t r = start + i;
                if ((r >> 5) != w) { dirty[w] |= bits; w = r >> 5; bits = 0; }
                bits |= 1u << (r & 31u); changed++;
                if (is_vsf && NCE_LREG(r)) lreg_chg = 1u;
                cg[r]++;
            }
        }
        if (bits) dirty[w] |= bits;
        if (lreg_chg) sa2v_d3d9_nce_lver++;
    }
    d->stats.sets += count ? count : 1u; d->stats.sets_redundant += count - changed;
    d->stats.setk[4][0] += count; d->stats.setk[4][1] += count - changed; d->stats.setk[5][0]++; if (!changed) d->stats.setk[5][1]++;
    if (changed) d->st.dirty |= cat;
    if (__builtin_expect(sa2v_dlo_chk, 0)) sa2v_dlo_wr_fn(!is_vsf, start, src, count);   /* (rc29: after the write, so a particle_merge batch closed by it is checked against the pre-write shadow) */
    return 0;
}
/* Wave 34A: fused dl_obj 12-register upload (VS c0..3, PS c100..103, VS c12..15) + cgen read-back in one call */
__attribute__((hot))
void sa2v_d3d9_fe_set_dlo12(sa2v_d3d9 *d, const uint32_t t1[16], const uint32_t t2[16], uint32_t g1[12]) {
    if (__builtin_expect(FJ_ON() || NOD3D2() || sa2v_d3d9_l7c_cap || sa2v_dlo_chk, 0)) {
        sa2v_d3d9_fe_set_consts_host(d, 0, 0, t1, 4);
        sa2v_d3d9_fe_set_consts_host(d, 1, 0x64u, t1, 4);
        sa2v_d3d9_fe_set_consts_host(d, 0, 0x0Cu, t2, 4);
        if (g1) { memcpy(g1, d->cgen[0], 16); memcpy(g1 + 4, d->cgen[1] + 100, 16); memcpy(g1 + 8, d->cgen[0] + 12, 16); }
        return;
    }
    int pmf_done = 0;
    uint32_t ch_v0 = 0u, ch_p100 = 0u, ch_v12 = 0u, tot_ch = 0u;
    uint32_t *const cv = d->cgen[0], *const cp = d->cgen[1];
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t *rg = (uint32_t *)(void *)d->st.vsf[i];
        const uint32_t *sp = t1 + 4u * i;
        const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
        if (((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u) {
            if (!pmf_done) { if (!PM_MUT(1)) PMF(d, PMR_STATE); pmf_done = 1; }
            rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
            ch_v0 |= 1u << i; cv[i]++; tot_ch++;
        }
    }
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t *rg = (uint32_t *)(void *)d->st.psf[100u + i];
        const uint32_t *sp = t1 + 4u * i;
        const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
        if (((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u) {
            if (!pmf_done) { if (!PM_MUT(1)) PMF(d, PMR_STATE); pmf_done = 1; }
            rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
            ch_p100 |= 1u << (4u + i); cp[100u + i]++; tot_ch++;
        }
    }
    for (uint32_t i = 0; i < 4u; i++) {
        uint32_t *rg = (uint32_t *)(void *)d->st.vsf[12u + i];
        const uint32_t *sp = t2 + 4u * i;
        const uint32_t v0 = sp[0], v1 = sp[1], v2 = sp[2], v3 = sp[3];
        if (((rg[0] ^ v0) | (rg[1] ^ v1) | (rg[2] ^ v2) | (rg[3] ^ v3)) != 0u) {
            if (!pmf_done) { if (!PM_MUT(1)) PMF(d, PMR_STATE); pmf_done = 1; }
            rg[0] = v0; rg[1] = v1; rg[2] = v2; rg[3] = v3;
            ch_v12 |= 1u << (12u + i); cv[12u + i]++; tot_ch++;
        }
    }
    if (ch_v0 | ch_v12) { d->st.vsf_dirty[0] |= ch_v0 | ch_v12; d->st.dirty |= SA2V_DIRTY_VSF; }
    if (ch_p100) { d->st.psf_dirty[3] |= ch_p100; d->st.dirty |= SA2V_DIRTY_PSF; }
    d->stats.sets += 12u; d->stats.sets_redundant += 12u - tot_ch;
    d->stats.setk[4][0] += 12u; d->stats.setk[4][1] += 12u - tot_ch;
    d->stats.setk[5][0] += 3u;
    if (!ch_v0) d->stats.setk[5][1]++; if (!ch_p100) d->stats.setk[5][1]++; if (!ch_v12) d->stats.setk[5][1]++;
    if (g1) {
        g1[0] = cv[0]; g1[1] = cv[1]; g1[2] = cv[2]; g1[3] = cv[3];
        g1[4] = cp[100]; g1[5] = cp[101]; g1[6] = cp[102]; g1[7] = cp[103];
        g1[8] = cv[12]; g1[9] = cv[13]; g1[10] = cv[14]; g1[11] = cv[15];
    }
}
uint32_t sa2v_d3d9_fe_set_consts(sa2v_rt *rt, sa2v_d3d9 *d, int ps, const uint32_t *a) {
    FET_SCOPE(FET_SET_CONSTS);   /* a = (start, guest ptr, count) */
    FJ_FOREIGN(0);
    if (ps) return set_consts_f(d, d->st.psf, d->st.psf_dirty, 224u, SA2V_DIRTY_PSF, a);
    uint32_t hr = set_consts_f(d, d->st.vsf, d->st.vsf_dirty, SA2V_GFX_VS_F, SA2V_DIRTY_VSF, a);
    /* These last-writer addresses are only consumed by the bounded FRONTMECH trace below. Avoid
     * six range checks and stores on every shader-constant call during normal play. */
    if (!hr && rt->trace_fn) {
        uint32_t end = a[0] + a[2];
        if (a[0] <= 8u && end > 8u) s_vsconst_writer[8] = rt->cur_caller;
        if (a[0] <= 9u && end > 9u) s_vsconst_writer[9] = rt->cur_caller;
        if (a[0] <= 10u && end > 10u) s_vsconst_writer[10] = rt->cur_caller;
        if (a[0] <= 11u && end > 11u) s_vsconst_writer[11] = rt->cur_caller;
        if (a[0] <= 66u && end > 66u) s_vsconst_writer[66] = rt->cur_caller;
        if (a[0] <= 68u && end > 68u) s_vsconst_writer[68] = rt->cur_caller;
    }
    return hr;
}
MN(m_SetVertexShaderConstantF) { DEV; (void)o; return sa2v_d3d9_fe_set_consts(rt, d, 0, a); }
MN(m_SetPixelShaderConstantF) { DEV; (void)o; return sa2v_d3d9_fe_set_consts(rt, d, 1, a); }
/* dl_obj (sa2v_dlobj.c): its precondition (the inner device's +178h / +1B4h resolve to these two methods) */
int sa2v_d3d9_is_consts_fn(sa2v_com_fn fn, int ps) { return fn == (ps ? m_SetPixelShaderConstantF : m_SetVertexShaderConstantF); }
static uint32_t get_consts_f(sa2v_d3d9 *d, float (*regs)[4], uint32_t limit, const uint32_t *a) {
    uint32_t start = a[0], count = a[2];
    if (!a[1] || start >= limit || count > limit - start) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr(d->rt, a[1], regs[start], 16u * count); return 0;
}
M(m_GetVertexShaderConstantF) { DEV; (void)o; (void)rt; return get_consts_f(d, d->st.vsf, SA2V_GFX_VS_F, a); }
M(m_GetPixelShaderConstantF) { DEV; (void)o; (void)rt; return get_consts_f(d, d->st.psf, 224u, a); }
static uint32_t set_consts_i(sa2v_d3d9 *d, int32_t (*regs)[4], uint16_t *dirty, const uint32_t *a) {
    uint32_t start = a[0], count = a[2];
    if (!a[1] || start >= SA2V_GFX_INT_REGS || count > SA2V_GFX_INT_REGS - start) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const uint8_t *src = sa2v_gp(d->rt, a[1], 16u * count);
    if (!src) return fail(d, SA2V_D3DERR_INVALIDCALL);
    for (uint32_t i = 0; i < count; i++) {
        uint64_t r0, r1, v0, v1;
        memcpy(&r0, regs[start + i], 8); memcpy(&r1, (const uint8_t *)regs[start + i] + 8, 8);
        memcpy(&v0, src + 16u * i, 8); memcpy(&v1, src + 16u * i + 8u, 8);
        int ch = ((r0 ^ v0) | (r1 ^ v1)) != 0u; COUNT_SET(d, ch);
        if (ch) { PMF(d, PMR_STATE); memcpy(regs[start + i], &v0, 8); memcpy((uint8_t *)regs[start + i] + 8, &v1, 8); *dirty |= (uint16_t)(1u << (start + i)); d->st.dirty |= SA2V_DIRTY_INTBOOL; }
    }
    return 0;
}
static uint32_t set_consts_b(sa2v_d3d9 *d, uint32_t *regs, uint16_t *dirty, const uint32_t *a) {
    uint32_t start = a[0], count = a[2];
    if (!a[1] || start >= SA2V_GFX_BOOL_REGS || count > SA2V_GFX_BOOL_REGS - start) return fail(d, SA2V_D3DERR_INVALIDCALL);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t v = sa2v_rd32(d->rt, a[1] + 4u * i) ? 1u : 0u;
        int ch = regs[start + i] != v; COUNT_SET(d, ch);
        if (ch) { PMF(d, PMR_STATE); regs[start + i] = v; *dirty |= (uint16_t)(1u << (start + i)); d->st.dirty |= SA2V_DIRTY_INTBOOL; }
    }
    return 0;
}
M(m_SetVertexShaderConstantI) { DEV; (void)o; (void)rt; return set_consts_i(d, d->st.vsi, &d->st.vsi_dirty, a); }
M(m_SetPixelShaderConstantI) { DEV; (void)o; (void)rt; return set_consts_i(d, d->st.psi, &d->st.psi_dirty, a); }
M(m_SetVertexShaderConstantB) { DEV; (void)o; (void)rt; return set_consts_b(d, d->st.vsb, &d->st.vsb_dirty, a); }
M(m_SetPixelShaderConstantB) { DEV; (void)o; (void)rt; return set_consts_b(d, d->st.psb, &d->st.psb_dirty, a); }

M(m_SetViewport) {
    DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const uint8_t *p = sa2v_gp(rt, a[0], 24); if (!p) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_gfx_viewport v; memcpy(&v, p, 24);
    int ch = memcmp(&v, &d->st.vp, sizeof v) != 0; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); d->st.vp = v; d->st.dirty |= SA2V_DIRTY_VIEWPORT; }
    return 0;
}
MN(m_GetViewport) { DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL); sa2v_wr(rt, a[0], &d->st.vp, 24); return 0; }
M(m_SetScissorRect) {
    DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const uint8_t *p = sa2v_gp(rt, a[0], 16); if (!p) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_gfx_rect r; memcpy(&r, p, 16);
    int ch = memcmp(&r, &d->st.scissor, sizeof r) != 0; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); d->st.scissor = r; d->st.dirty |= SA2V_DIRTY_SCISSOR; }
    return 0;
}
M(m_GetScissorRect) { DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL); sa2v_wr(rt, a[0], &d->st.scissor, 16); return 0; }

M(m_SetRenderTarget) {       /* (index, surface) */
    DEV; (void)o; (void)rt;
    if (a[0] >= SA2V_GFX_RTS) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int64_t id = res_id(d, a[1], SA2V_T_SURFACE, SA2V_T_SURFACE);
    if (id < 0 || (a[0] == 0 && id == 0)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int ch = d->st.rt[a[0]] != (uint32_t)id; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap(d, &d->st.rt[a[0]], (uint32_t)id); d->st.dirty |= SA2V_DIRTY_TARGETS; rt_epoch_update(d); }
    if (ch && a[0] == 0) {
        /* D3D9: "Setting a new render target will cause the viewport to be set to the full size of the new render target"
         * (MSDN, IDirect3DDevice9::SetRenderTarget); the runtime (and Wine) reset the scissor rectangle the same way.
         * SA2 relies on it: its shadow-mask pass sets a small viewport/scissor (192x145, 48x36) BEFORE SetRenderTarget
         * (512x512 mask texture) and draws the caster without setting them again; the receiver shader samples the
         * mask as a full 512x512 map. Without the reset the mask was rendered 2.7x smaller in the top-left corner and
         * the shadow landed ~10-15 units away from its caster (City Escape: a dark band on the wall behind Sonic,
         * "black copy of the rail", 2026-10-24 user shot; G2 in docs/OPEN_ISSUES_20261027.md). */
        const sa2v_d3d_res *r = &d->res[id - 1];
        sa2v_gfx_viewport v = {0, 0, r->w, r->h, 0.0f, 1.0f};
        sa2v_gfx_rect sc = {0, 0, (int32_t)r->w, (int32_t)r->h};
        if (memcmp(&v, &d->st.vp, sizeof v) != 0) { PMF(d, PMR_STATE); d->st.vp = v; d->st.dirty |= SA2V_DIRTY_VIEWPORT; }
        if (memcmp(&sc, &d->st.scissor, sizeof sc) != 0) { PMF(d, PMR_STATE); d->st.scissor = sc; d->st.dirty |= SA2V_DIRTY_SCISSOR; }
    }
    return 0;
}
M(m_GetRenderTarget) {
    DEV; (void)o; if (a[0] >= SA2V_GFX_RTS || !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *s = obj_of_id(d, d->st.rt[a[0]]);
    sa2v_wr32(rt, a[1], s ? s->addr : 0);
    if (!s) return SA2V_D3DERR_NOTFOUND;
    owner_of(d, s)->refs++; return 0;
}
M(m_SetDepthStencilSurface) {
    DEV; (void)o; (void)rt;
    int64_t id = res_id(d, a[0], SA2V_T_SURFACE, SA2V_T_SURFACE);
    if (id < 0) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int ch = d->st.ds != (uint32_t)id; COUNT_SET(d, ch);
    if (ch) { PMF(d, PMR_STATE); bind_swap(d, &d->st.ds, (uint32_t)id); d->st.dirty |= SA2V_DIRTY_TARGETS; rt_epoch_update(d); }
    return 0;
}
M(m_GetDepthStencilSurface) {
    DEV; (void)o; if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *s = obj_of_id(d, d->st.ds);
    sa2v_wr32(rt, a[0], s ? s->addr : 0);
    if (!s) return SA2V_D3DERR_NOTFOUND;
    owner_of(d, s)->refs++; return 0;
}

/* ----------------------------------------------------------------------------------------- device: clear and draws */
static struct { int have; uint32_t flags, color, stencil; float z; } last_clear;   /* the game's last full-surface Clear (target and/or depth): sa2v_d3d9_replay_clear */
M(m_Clear) {                 /* (count, pRects, flags, color, z, stencil) */
    DEV; (void)o; DRAIN(d);
    sa2v_gfx_rect rects[32];
    uint32_t n = a[0];
    if (n > 32u) n = 32u;
    if (a[0] && !a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (n) { const uint8_t *p = sa2v_gp(rt, a[1], 16u * n); if (!p) return fail(d, SA2V_D3DERR_INVALIDCALL); memcpy(rects, p, 16u * n); }
    sa2v_gfx_clear c; memset(&c, 0, sizeof c);
    c.flags = a[2]; c.color = a[3]; memcpy(&c.z, &a[4], 4); c.stencil = a[5]; c.nrects = n; c.rects = rects;
    d->stats.clears++;
    if (!n && (c.flags & 3u)) { last_clear.have = 1; last_clear.flags = c.flags; last_clear.color = c.color; last_clear.z = c.z; last_clear.stencil = c.stencil; }
    BE(d, clear, &d->st, &c);
    clear_dirty(d);
    return 0;
}
/* Auto 30 lock, menu catch-up (sa2v_fpsauto.c / sa2v_bootstage.c): the game's logic runs 2 GameModeHandler calls for one presented frame; the
 * first call's draws are already recorded, so the back buffer is cleared again (same flags / colour / depth as the game's last full Clear) before
 * the next call and only the last call's picture reaches the display. Returns 1 when a Clear was issued. Game thread, between handler calls. */
int sa2v_d3d9_replay_clear(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !last_clear.have) return 0;
    sa2v_gfx_clear c; memset(&c, 0, sizeof c);
    c.flags = last_clear.flags; c.color = last_clear.color; c.z = last_clear.z; c.stencil = last_clear.stencil;
    DRAIN(d);
    d->stats.clears++;
    BE(d, clear, &d->st, &c);
    clear_dirty(d);
    return 1;
}
static void unbind_stream0(sa2v_d3d9 *d, int and_indices) {
    if (d->st.stream[0].vb || d->st.stream[0].offset || d->st.stream[0].stride) {
        PMF(d, PMR_STATE);
        bind_swap_u(d, &d->st.stream[0].vb, 0); d->st.stream[0].offset = 0; d->st.stream[0].stride = 0;
        d->st.stream_dirty |= 1u; d->st.dirty |= SA2V_DIRTY_STREAMS;
    }
    if (and_indices && d->st.indices) { PMF(d, PMR_STATE); bind_swap_u(d, &d->st.indices, 0); d->st.dirty |= SA2V_DIRTY_INDICES; }
}
/* particle_merge (see the block at BE above): the device state without its dirty masks, as the verify mode compares it */
static int pm_state_eq(const sa2v_gfx_state *a, const sa2v_gfx_state *b) {
#define PMEQ(f) (memcmp(&a->f, &b->f, sizeof a->f) == 0)
    return PMEQ(rs) && PMEQ(ss) && PMEQ(tex) && PMEQ(stream) && a->indices == b->indices && a->decl == b->decl && a->vs == b->vs &&
           a->ps == b->ps && a->fvf == b->fvf && PMEQ(rt) && a->ds == b->ds && PMEQ(vp) && PMEQ(scissor) && PMEQ(vsf) && PMEQ(psf) &&
           PMEQ(vsi) && PMEQ(psi) && PMEQ(vsb) && PMEQ(psb);
#undef PMEQ
}
/* triangle i of a list / strip as vertex indices in the order the rasterizer gets them (strips: odd triangles swap the
 * first two, D3D9 / GXM convention); 0 when two of its vertices are byte-identical (zero area: draws nothing) */
static int pm_tri(const uint8_t *v, uint32_t stride, uint32_t prim, uint32_t i, uint32_t k[3]) {
    if (prim == 4u) { k[0] = 3u * i; k[1] = 3u * i + 1u; k[2] = 3u * i + 2u; }
    else if (i & 1u) { k[0] = i + 1u; k[1] = i; k[2] = i + 2u; }
    else { k[0] = i; k[1] = i + 1u; k[2] = i + 2u; }
    const uint8_t *p0 = v + k[0] * stride, *p1 = v + k[1] * stride, *p2 = v + k[2] * stride;
    return memcmp(p0, p1, stride) && memcmp(p1, p2, stride) && memcmp(p0, p2, stride);
}
static uint32_t pm_ntri(uint32_t prim, uint32_t nv) { return prim == 4u ? nv / 3u : nv >= 3u ? nv - 2u : 0u; }
/* verify close: the merged vertices expand to exactly the originals' non-degenerate triangles, in order */
static void pm_verify_close(uint32_t n) {
    pm_c.vchecks++;
    const uint32_t s = pm.g.stride, prim = pm.g.prim, nm = pm_ntri(prim, pm.g.vertices);
    uint32_t mi = 0, ob = 0; int bad = 0;
    for (uint32_t j = 0; j < n && !bad; j++) {
        const uint8_t *ov = pm_obuf + ob; const uint32_t nt = pm_ntri(prim, pm_onv[j]);
        for (uint32_t i = 0; i < nt && !bad; i++) {
            uint32_t ko[3], km[3];
            if (!pm_tri(ov, s, prim, i, ko)) continue;
            while (mi < nm && !pm_tri(pm_buf, s, prim, mi, km)) mi++;
            if (mi >= nm) { bad = 1; break; }
            for (int c = 0; c < 3; c++) if (memcmp(ov + ko[c] * s, pm_buf + km[c] * s, s)) bad = 1;
            mi++;
        }
        ob += pm_onv[j] * s;
    }
    while (!bad && mi < nm) { uint32_t km[3]; if (pm_tri(pm_buf, s, prim, mi, km)) bad = 1; mi++; }   /* nothing extra drawn */
    if (bad) pm_c.vtri_bad++;
}
/* a DrawPrimitiveUP the batch can take (1 = taken: no backend call now, dirty kept; 0 = draw it as before) */
static int pm_take(sa2v_d3d9 *d, const sa2v_gfx_draw *g, const uint8_t *v, uint32_t bytes) {
    if ((g->prim != 4u && g->prim != 5u) || g->stride < 4u || g->stride > 256u || g->vertices < 3u ||
        (uint64_t)g->vertices * g->stride != bytes || g->vertices > PM_MAX_VERTS) { pm_c.other++; return 0; }
    if (pm_owner_tp != sa2v_self_tp()) {
        if (pm_owner_set) { pm_c.foreign++; return 0; }               /* another thread merges: draw this one directly */
        pm_owner_set = 1; pm_owner_tp = sa2v_self_tp();
    }
    pm_c.eligible++;
    const uint32_t s = g->stride;
    uint32_t k = 0;                                                   /* strip bridge: copies of the batch's last vertex */
    if (pm.n) {
        k = g->prim == 5u ? (((pm.g.vertices & 1u) != 0) != PM_MUT(2) ? 2u : 1u) : 0u;   /* mutant 2: the parity inverted */
        const uint32_t add = (k ? (k + 1u) * s : 0u) + bytes, addv = (k ? k + 1u : 0u) + g->vertices;
        if (pm.g.prim != g->prim || pm.g.stride != s) pm_close(d, PMR_PRIM);
        else if (pm.bytes + add > PM_MAX_BYTES || pm.g.vertices + addv > PM_MAX_VERTS || pm.n >= PM_MAX_DRAWS) pm_close(d, PMR_FULL);
    }
    const int verify = sa2v_d3d9_pmerge == 2;
    if (!pm.n) {                                                      /* open a batch with this draw */
        if (pm_ref_ok && !verify) pm.ref = v; else { memcpy(pm_buf, v, bytes); pm.ref = NULL; }
        pm.g = *g; pm.bytes = bytes; pm.n = 1;
        if (verify) { memcpy(pm_obuf, v, bytes); pm_obytes = bytes; pm_onv[0] = g->vertices; pm_snap = d->st; }
    } else {
        if (pm.ref) { memcpy(pm_buf, pm.ref, pm.bytes); pm.ref = NULL; }   /* a second draw joins: the batch is built in pm_buf after all */
        uint8_t *w = pm_buf + pm.bytes;
        if (k) {
            const uint8_t *last = pm_buf + pm.bytes - s;
            for (uint32_t i = 0; i < k; i++) { memcpy(w, last, s); w += s; }
            memcpy(w, v, s); w += s;
            pm.g.vertices += k + 1u;
        }
        memcpy(w, v, bytes); w += bytes;
        pm.g.vertices += g->vertices;
        pm.bytes = (uint32_t)(w - pm_buf);
        pm.g.prim_count = g->prim == 4u ? pm.g.vertices / 3u : pm.g.vertices - 2u;
        if (verify) {
            pm_c.vappends++;
            if (!pm_state_eq(&pm_snap, &d->st)) pm_c.vstate_bad++;
            memcpy(pm_obuf + pm_obytes, v, bytes); pm_obytes += bytes; pm_onv[pm.n] = g->vertices;
        }
        pm.n++;
    }
    if (verify) {                                                     /* the frame is drawn the unmerged way */
        RV2I_CARRY(d);
        if (d->be.draw_up) d->be.draw_up(d->be.ctx, &d->st, g, v, bytes, NULL, 0);
        clear_dirty(d);
    }
    return 1;
}
int sa2v_d3d9_pmerge_line(char *buf, int cap) {
    return snprintf(buf, (size_t)cap, "PMERGE mode %d: up draws taken %u (other %u, foreign %u), batches %u absorbed %u singles %u max %u, "
                    "closed by state %u backend %u prim %u full %u ext %u; verify appends %u state_bad %u closes %u tri_bad %u",
                    sa2v_d3d9_pmerge, pm_c.eligible, pm_c.other, pm_c.foreign, pm_c.batches, pm_c.absorbed, pm_c.singles, pm_c.maxn,
                    pm_c.close[PMR_STATE], pm_c.close[PMR_BE], pm_c.close[PMR_PRIM], pm_c.close[PMR_FULL], pm_c.close[PMR_EXT],
                    pm_c.vappends, pm_c.vstate_bad, pm_c.vchecks, pm_c.vtri_bad);
}
/* Issue 13 diagnostic (EVDRAW): sa2v_evdraw_frame >= 0 while an event scene (GameState 7, then 8 = playing; v2) is in its first 150 frames (set by sa2v_moviesub_frame, only with a log
 * sink). Every draw of those frames is logged (capped) with its kind, state (qd_state: texture, blend, alpha test, z, cull, vs/ps), the guest caller and, for UP
 * draws, the first vertices; "BIGDARK" marks a 2D (z < 0) UP quad wider than 25 % of the 640 layer, or any draw whose first vertex colour is dark, so the black slab
 * over the subtitles after the rocket movie can be matched to a caller / texture / blend. Idle cost: one int compare per draw. */
volatile int sa2v_evdraw_frame __attribute__((weak)) = -1;
static unsigned evdraw_lines;
static __attribute__((noinline)) void evdraw_note(sa2v_rt *rt, sa2v_d3d9 *d, const char *kind, const sa2v_gfx_draw *g, const uint8_t *v) {
    extern __thread uint32_t sa2v_com_guest_return;
    /* v2 (2026-11-19, pt118 log): the scene after the rocket movie (event 21 = 0x15, hero story entry 29 "420,21") plays in GameState 8,
     * so v1 (GameState 7 only) logged one loading frame per event. The host (translated game, widescreen=1) draws that scene with NO slab
     * and the subtitles as the only 2D, last; on the Vita the slab hides the subtitles but not Sonic = a depth-tested draw issued AFTER the
     * 2D subtitle layer. v2 logs per frame the first 2D-layer UP draw ("2D-START"), every later non-2D draw ("AFTER2D") and wide 2D quads
     * ("BIGDARK-2D-wide"); nothing else; 250 lines per scene, 4000 per boot. Note: draws that native code sends straight
     * to the backend do not pass here; an empty AFTER2D list then points at those (or at the GXM backend). */
    static int ev_fr = -2, ev_seen2d; static unsigned scene_lines, ev_bar_lines;
    if (sa2v_evdraw_frame != ev_fr) {
        ev_fr = sa2v_evdraw_frame; ev_seen2d = 0;
        if (ev_fr == 0 || ev_fr == 1000) { scene_lines = 0; ev_bar_lines = 0; }   /* a new scene: its own 250-line budget (4000 lines per boot in all) */
    }
    if (evdraw_lines >= 4000u || scene_lines >= 250u) return;
    char m[620]; int n;
    const uint32_t caller = sa2v_com_guest_return ? sa2v_com_guest_return : rt->cur_caller;
    const char *flag = "";
    float x0 = 0, y0 = 0, z0 = 0, x1 = 0; uint32_t c0 = 0;
    int is2d = 0; float ulo = 0, uhi = 0, vlo = 0, vhi = 0;
    if (v && g->stride >= 16u) {
        memcpy(&x0, v, 4); memcpy(&y0, v + 4, 4); memcpy(&z0, v + 8, 4); memcpy(&c0, v + 12, 4);
        if (g->vertices > 1u) memcpy(&x1, v + g->stride, 4);
        is2d = (g->stride == 16u || g->stride == 24u) && z0 <= -0.5f && z0 >= -2.0f;   /* the 640x480 2D layer (as sa2v_ws_overlay.c) */
        if (is2d) {
            ulo = vlo = 1e9f; uhi = vhi = -1e9f;
            for (uint32_t i = 0; i < g->vertices && i < 8u; i++) {
                float x, y; memcpy(&x, v + i * g->stride, 4); memcpy(&y, v + i * g->stride + 4, 4); x /= z0; y /= z0;
                ulo = x < ulo ? x : ulo; uhi = x > uhi ? x : uhi; vlo = y < vlo ? y : vlo; vhi = y > vhi ? y : vhi;
            }
            if (uhi - ulo > 160.0f && ev_fr % 10 == 0) flag = " BIGDARK-2D-wide";   /* every 10th frame: the subtitles are wide too */
        }
    }
    if (is2d && (uhi <= 0.5f || ulo >= 639.5f)) { if (ev_bar_lines < 8u) { ev_bar_lines++; if (!*flag) flag = " SIDEBAR"; } }   /* a quad wholly in the side margin
                                       * (host, event 21: an untextured black u -103.5..0 quad drawn FIRST every frame, then covered by the 3D) */
    else if (is2d && !ev_seen2d) { ev_seen2d = 1; if (!*flag && ev_fr % 10 == 0) flag = " 2D-START"; }
    else if (!is2d && ev_seen2d) flag = " AFTER2D";
    if (!*flag) return;
    evdraw_lines++; scene_lines++;
    n = snprintf(m, sizeof m, "EVDRAW f%d %s caller %08x prim %u count %u verts %u stride %u |", sa2v_evdraw_frame, kind, caller, g->prim, g->prim_count, g->vertices, g->stride);
    qd_state(d, m, sizeof m, &n);
    if (n > 0 && (size_t)n < sizeof m)
        n += snprintf(m + n, sizeof m - (size_t)n, " | v0 %.4g,%.4g,%.4g col %08x x1 %.4g%s", x0, y0, z0, c0, x1, flag);
    if (is2d && n > 0 && (size_t)n < sizeof m) snprintf(m + n, sizeof m - (size_t)n, " | u %.1f..%.1f v %.1f..%.1f", ulo, uhi, vlo, vhi);
    qd_emit(rt, m);
}
/* ---- land bake seam (runtime/native/sa2v_landbake.c, run.cfg land_bake=): a tap on the main thread's draws (kind 0 vertex buffer, 1 indexed, 2 UP, 3 indexed UP),
 * reads of a vertex buffer's bytes / a declaration's elements, host-owned static vertex buffers, and the device + state for a save / replay / restore through the
 * ordinary fe setters. Main thread only; none of it is reached with land_bake=0 except the two NULL tests of the tap. */
void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
int sa2v_d3d9_lbk_dryrun;   /* Wave 42: when 1 during idle-headroom LandTable pre-bake, lbk_tap captures state/VBs while skipping GXM backend draw submission and keeping d->dirty intact */
void (*sa2v_d3d9_lbk_tap_up)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes);
sa2v_d3d9 *sa2v_d3d9_lbk_dev(void) { return sa2v_d3d9_nce_dev; }
const sa2v_gfx_state *sa2v_d3d9_lbk_state(void) { return sa2v_d3d9_nce_dev ? &sa2v_d3d9_nce_dev->st : NULL; }
uint32_t sa2v_d3d9_lbk_devgen(void) { return s_rt_resets; }   /* device teardowns / Resets: the bake's own buffers are gone */
uint32_t sa2v_d3d9_lbk_resgen(void) { return sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev->res_gen : 0u; }
int64_t sa2v_d3d9_lbk_tex_id(uint32_t com_addr) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return -1;
    if (!com_addr) return 0;
    return tex_id_full(d, com_addr);
}
/* the bytes of vertex buffer `id` as the guest last wrote them (or NCE/NCX static block shadow), NULL when it has none */
const uint8_t *sa2v_d3d9_lbk_vb_bytes(uint32_t id, uint32_t *bytes, uint32_t *wgen) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_com_obj *o = d ? obj_of_id(d, id) : NULL;
    if (!o || !o->live) return NULL;
    sa2v_d3d_res *r = RES(o);
    if (r->kind != SA2V_T_VB || r->locked) return NULL;
    if (r->store) { *bytes = r->w; if (wgen) *wgen = r->wgen; return d->rt->mem + r->store; }
    for (unsigned k = 0; k < NCE_MAXBLK; k++) {
        if (nce_blk[k].vb == id && nce_blk[k].vbuf) { *bytes = nce_blk[k].vbytes; if (wgen) *wgen = 0u; return nce_blk[k].vbuf; }
    }
    return NULL;
}
/* the bytes of index buffer `id` (guest store or NCE/NCX static block shadow); *fmt = 101 (INDEX16) or 102 (INDEX32) */
const uint8_t *sa2v_d3d9_lbk_ib_bytes(uint32_t id, uint32_t *bytes, uint32_t *fmt) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_com_obj *o = d ? obj_of_id(d, id) : NULL;
    if (!o || !o->live) return NULL;
    sa2v_d3d_res *r = RES(o);
    if (r->kind != SA2V_T_IB || r->locked) return NULL;
    if (r->store) { *bytes = r->w; if (fmt) *fmt = r->fmt; return d->rt->mem + r->store; }
    for (unsigned k = 0; k < NCE_MAXBLK; k++) {
        if (nce_blk[k].ib == id && nce_blk[k].ibuf) { *bytes = nce_blk[k].ibytes; if (fmt) *fmt = 101u; return nce_blk[k].ibuf; }
    }
    return NULL;
}
/* the D3DVERTEXELEMENT9 array of declaration `id` (8 bytes an element, without the end marker); 0 = not a declaration */
uint32_t sa2v_d3d9_lbk_decl(uint32_t id, const uint8_t **elems) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_com_obj *o = d ? obj_of_id(d, id) : NULL;
    if (!o || !o->live) return 0;
    sa2v_d3d_res *r = RES(o);
    if (r->kind != SA2V_T_DECL || !r->store) return 0;
    *elems = d->rt->mem + r->store; return r->aux / 8u;
}
/* replay: any deferred dl_obj matrix upload is resolved first (the bake then reads / saves / sets the matrix registers itself); shaders by id */
void sa2v_d3d9_lbk_begin(void) { SA2V_DLO_FLUSH(__LINE__); }
void sa2v_d3d9_lbk_set_shader_id(int ps, uint32_t id) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return;
    uint32_t *slot = ps ? &d->st.ps : &d->st.vs;
    if (*slot != id) { PMF(d, PMR_STATE); bind_swap_u(d, slot, id); d->st.dirty |= ps ? SA2V_DIRTY_PS : SA2V_DIRTY_VS; }
}
void sa2v_d3d9_lbk_draw(uint32_t prim, uint32_t start, uint32_t count) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return;
    if (__builtin_expect(!NOD3D2() && !sa2v_fe_cap.on && !sa2v_d3d9_lbk_tap && !d->rt->trace && !d->rt->trapped &&
                         !sa2v_dlo_pend && (prim == 4u || prim == 5u) && count, 1)) {
        union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
        gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
        gz.s.prim = prim; gz.s.start_vertex = start; gz.s.prim_count = count;
        gz.s.vertices = (prim == 4u) ? (3u * count) : (count + 2u);
        d->stats.draws++;
        d->be.draw(d->be.ctx, &d->st, &gz.s);
        if (d->st.dirty) clear_dirty(d);
        return;
    }
    sa2v_d3d9_fe_draw(d->rt, d, prim, start, count);
}
/* rv2n (docs/RENDERER_V2_N.md): direct v2 runs for the land bake. sa2v_d3d9_v2_ok: 1 = a run may be recorded now (the same conditions as the
 * lbk_draw fast path, plus a backend that offers v2). The run carries the front end's pending state delta; the front end's state itself is untouched. */
int sa2v_d3d9_v2_ok(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    return d && d->be.v2_batch && d->be.v2_def && !NOD3D2() && !sa2v_fe_cap.on && !sa2v_d3d9_lbk_tap && !d->rt->trace && !d->rt->trapped && !sa2v_dlo_pend && !FJ_ON();
}
int sa2v_d3d9_v2_def(uint32_t kind, uint32_t idx, const void *data, uint32_t bytes) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    ar_non_ar_gen++;
    return d && d->be.v2_def ? d->be.v2_def(d->be.ctx, kind, idx, data, bytes) : 0;
}
/* ce60-mbake: v2_batch with item extensions (indexed / placed items); 0 = not recorded (no backend support or the ring refused) */
int sa2v_d3d9_v2_batch_x(const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    ar_non_ar_gen++;
    if (!d || !d->be.v2_batch_x || !d->be.v2_batch_x(d->be.ctx, &d->st, h, it, x)) return 0;
    d->stats.draws += h->n;
    if (d->st.dirty) clear_dirty(d);
    return 1;
}
/* ce60-mbake (sa2v_mbake.c): sa2v_d3d9_v2_ok without "no dl_obj upload pending" (a model-bake run carries the pending matrix in its header, SA2V_V2H_MTX,
 * and the upload stays pending on core 0, marked taken); the batch closes an open particle merge first, as the stock call's first setter would */
uint32_t sa2v_d3d9_mbk_why[8];   /* refusals: no device / no v2 backend / nod3d / fe capture / tap / trace / foreign job bound */
int sa2v_d3d9_mbk_ok(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) { sa2v_d3d9_mbk_why[0]++; return 0; }
    if (!d->be.v2_batch || !d->be.v2_def) { sa2v_d3d9_mbk_why[1]++; return 0; }
    if (NOD3D2()) { sa2v_d3d9_mbk_why[2]++; return 0; }
    if (sa2v_fe_cap.on) { sa2v_d3d9_mbk_why[3]++; return 0; }
    if (sa2v_d3d9_lbk_tap) { sa2v_d3d9_mbk_why[4]++; return 0; }
    if (d->rt->trace || d->rt->trapped) { sa2v_d3d9_mbk_why[5]++; return 0; }
    if (FJ_ON()) { sa2v_d3d9_mbk_why[6]++; return 0; }
    return 1;
}
int sa2v_d3d9_v2_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it);
int sa2v_d3d9_mbk_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return 0;
    PMF(d, PMR_STATE);
    RV2I_CARRY(d);   /* a deferred strip's carried dirty marks go into this record's delta, as before any record (rv2j fix 1) */
    return sa2v_d3d9_v2_batch(h, it);
}
int sa2v_d3d9_v2_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !d->be.v2_batch || !d->be.v2_batch(d->be.ctx, &d->st, h, it)) return 0;
    ar_non_ar_gen++;
    d->stats.draws += h->n;
    if (d->st.dirty) clear_dirty(d);
    return 1;
} int sa2v_d3d9_v2_land_ok(void) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d && d->be.v2_land && d->be.v2_batch && d->be.v2_def && !NOD3D2() && !sa2v_fe_cap.on && !d->rt->trace && !d->rt->trapped && !FJ_ON(); }   /* land_mt: may a pass start (sa2v_d3d9_v2_ok without the per-moment conditions) */ int sa2v_d3d9_v2_land(sa2v_v2_land_fn fn, const void *rec, uint32_t bytes) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d || !d->be.v2_land) return 0; if (!fn) return d->be.v2_land(d->be.ctx, NULL, NULL, NULL, 0); PMF(d, PMR_STATE); RV2I_CARRY(d); if (!d->be.v2_land(d->be.ctx, &d->st, fn, rec, bytes)) return 0; ar_non_ar_gen++; if (d->st.dirty) clear_dirty(d); return 1; }   /* land_mt: one record with the pending state delta, as sa2v_d3d9_v2_batch; fn NULL = wait for the worker */
/* the token stream of shader `id` (version token .. end token); NULL = not a shader */
const uint8_t *sa2v_d3d9_lbk_shader(uint32_t id, uint32_t *bytes) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_com_obj *o = d ? obj_of_id(d, id) : NULL;
    if (!o || !o->live) return NULL;
    sa2v_d3d_res *r = RES(o);
    if ((r->kind != SA2V_T_VS && r->kind != SA2V_T_PS) || !r->store) return NULL;
    *bytes = r->aux; return d->rt->mem + r->store;
}
/* a host-owned write-only vertex buffer of `bytes` (released via sa2v_d3d9_lbk_vb_free on stage exit); 0 = failed */
uint32_t sa2v_d3d9_lbk_vb_new(uint32_t bytes) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !bytes) return 0;
    sa2v_com_obj *v = new_obj(d, SA2V_T_VB);
    if (!v) return 0;
    { sa2v_d3d_res *r = RES(v); r->w = bytes; r->usage = 8u /* D3DUSAGE_WRITEONLY */; r->fmt = 0; r->pool = 1u; }
    announce(d, v);
    return oidx(d, v) + 1u;
}
void sa2v_d3d9_lbk_vb_free(uint32_t id) {
    FJ_FOREIGN_V();
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !id) return;
    sa2v_com_obj *o = obj_of_id(d, id);
    if (!o || !o->live) return;
    for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) {
        if (d->st.stream[i].vb == id) {
            bind_swap(d, &d->st.stream[i].vb, 0);
            d->st.stream[i].offset = 0; d->st.stream[i].stride = 0;
            d->st.stream_dirty |= (uint16_t)(1u << i); d->st.dirty |= SA2V_DIRTY_STREAMS;
        }
    }
    if (o->live && RES(o)->live) destroy_obj(d, o);
}
void sa2v_d3d9_lbk_vb_put(uint32_t id, uint32_t off, const void *data, uint32_t n) {
    FJ_FOREIGN_V();
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_com_obj *o = d ? obj_of_id(d, id) : NULL;
    if (!o || !n) return;
    sa2v_gfx_resource g; res_desc(d, o, &g);
    sa2v_gfx_update u; memset(&u, 0, sizeof u);
    u.x = off; u.y = 1u; u.w = n; u.bytes = n; u.data = (const uint8_t *)data;   /* u.y=1: NOOVERWRITE append-only into untouched pool VB tail */
    BE(d, resource_update, &g, &u);
}
/* ---- rv2n_gc (Renderer V2 Stage C PR 1, branch stagec-pr1, docs/STAGEC_PR1_20261211.md) ----
 * run.cfg rv2n_gc= (host env SA2V_RV2N_GC): 0 off (default: one load + branch in sa2v_d3d9_fe_draw), 1 on, 2 verify. ab_live key rv2n_gc.
 * The opaque cached display-list draws of the native GC model draw (cdw_42bed0 pass 0: 0x41C9B0 cache hit -> 0x41BE30 -> 0x867FB0
 * DrawPrimitive; sa2v_chunkdraw.c sets sa2v_d3d9_gc_arm around them) are not sent as one record each: consecutive ones become one v2 run
 * (be.v2_batch, drawn by the GXM worker's v2_exec) whose items carry each draw's state as v2 blocks (be.v2_def). Every state setter between
 * them (the 0x42BDB0 handlers, 0x41BAD0, the guest shader select sub_867160 between models, ...) runs exactly as before on the front end's
 * state; only how the draw reaches the worker changes:
 *   item 0: the front end's state at that draw is snapshotted with its pending dirty marks (S0); the batch record's state delta is S0's, so
 *     the worker draws the run on a scratch copy of exactly S0;
 *   item k > 0: the fields marked dirty since item k-1 (what the stock record of this draw would carry) as a constant block (shader pair +
 *     the marked VS / PS float registers), a render-state block, a sampler block (stages 0-3), the texture mask (stages 0-3), declaration and
 *     stream 0. A mark an item cannot carry (targets, viewport, scissor, indices, int / bool constants, streams 1+, textures / samplers 4+,
 *     more than SA2V_V2_CREG registers, stream 0 frequency or fvf other than S0's) closes the run; the draw opens the next one;
 *   put-back: when the run closes, every mark set since item 0 is put back on the front end's state, so the next record carries the worker
 *     from S0 (its state after a v2 run) to the current state.
 * The run is closed (blocks are sent as they are made; the batch at the close) before ANY other record of the producer: the GXM thread calls
 * sa2v_gfx_pre_hook at the top of every recording entry (sa2v_gfx_thread.c), so no record can overtake the run's draws. Block indices
 * GC_BLK0.. (SA2V_V2_TAB 320: 256..319 belong to this producer; 256 = the empty render-state / sampler block).
 * Not taken (today's path): no v2 backend, capture / tap / trace / fe-job / d2-verify / draw-diagnostic modes, primitives other than
 * triangle lists / strips, stream 0 offset != 0, stride 0 or > 255.
 * Verify (2): each such draw is encoded the same way (no record) and the worker's application of the item is simulated on a copy of S0; the
 * simulated state's values are compared with the front end's (all fields but the dirty marks); the draw is the stock record. Line RV2NGC. */
enum { GCN_ITEMS, GCN_RUNS, GCN_BATCH, GCN_SERVED, GCN_LOST, GCN_DEFC, GCN_DEFR, GCN_DEFS, GCN_C_HOOK, GCN_C_MARK, GCN_C_BLK, GCN_C_FULL,
       GCN_FOREIGN, GCN_NOTAKE, GCN_VOK, GCN_VBAD, GCN_VFIELD, GCN_ARMED, GCN_REUSE, GCN_N };
int sa2v_rv2n_gc;
int sa2v_d3d9_gc_arm;
int sa2v_d3d9_gc_mut;   /* TEST ONLY (host): 1 = a run's render-state block drops the last marked state, 2 = no put-back, 3 = a constant block drops its last register */
uint32_t sa2v_d3d9_gc_n[GCN_N];
extern void (*sa2v_gfx_pre_hook)(void);   /* sa2v_gfx_thread.c */
extern int sa2v_d2_mode;
#define GC_BLK0 256u        /* empty rsb / ssb; run blocks from GC_BLK0 + 1 (256..319) */
#define GC_NBLK 63u
_Static_assert(GC_BLK0 + 1u + GC_NBLK <= 320u && 320u <= SA2V_V2_TAB, "rv2n_gc block range");
static struct {
    int open, mode, self, empty_sent, timed;
    uint32_t n, ncb, nrs, nss; uint16_t cb, rsb, ssb; uintptr_t owner; sa2v_d3d9 *d;
    uint32_t u_cat, u_rs[SA2V_GFX_RS / 32u], u_vsf[SA2V_GFX_VS_F / 32u], u_psf[SA2V_GFX_PS_F / 32u]; uint16_t u_ss[SA2V_GFX_SAMPLERS], u_tex, u_str, u_i[4];
    sa2v_gfx_state s0;          /* serve: S0 with its marks; verify: the simulated worker state */
    sa2v_v2_hdr h; sa2v_v2_item it[SA2V_V2_RUN];
    sa2v_v2_cblk cbk; sa2v_v2_rsb rbk; sa2v_v2_ssb sbk;
} gc;
/* blocks already sent in the open run, by content (a block is applied as values, so any index holding the same bytes is the same block):
 * sampler blocks, and constant blocks of up to GC_DCREG registers. Reset at each run's start: nothing is assumed about the worker's tables
 * beyond the run's own definitions. */
#define GC_DCREG 12u
static struct { uint32_t h; uint16_t ix; } gc_dss[GC_NBLK], gc_dcb[GC_NBLK]; static unsigned gc_ndss, gc_ndcb;
static sa2v_v2_ssb gc_css[GC_NBLK]; static uint8_t gc_ccb[GC_NBLK][12u + GC_DCREG * sizeof(sa2v_v2_creg)];
static uint32_t gc_fnv(const void *p, uint32_t n) { const uint8_t *b = (const uint8_t *)p; uint32_t h = 0x811C9DC5u; for (uint32_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u; return h; }
/* ---- rv2n_gc profile (run.cfg gc_prof=N, default 0 = off; branch gcprof1212b, docs/CORE0_DEVPLAN_20261211.md "rv2n_gc root cause"): where the front end's time goes per armed draw.
 * Counters (always while gc_prof != 0): items, items carrying a render-state / constant / sampler block, bits and registers in them, def records and bytes sent.
 * Timers (one run in N, ALL its items): whole gc_draw, gc_def (the v2_def record: lock + ring copy + commit), the constant/sampler hash + search, the render-state block copy,
 * the item-0 copy of the state (S0), gc_close (v2_batch + put-back). Vita clock = sceKernelGetProcessTimeWide (microseconds, one syscall-class read, ~16 reads per timed item:
 * the timed items are inflated, read the SHARES, and the per-item untimed cost from the CPUSECT display line of the same run). Host: clock_gettime ns. Line GCPROF. */
int sa2v_rv2n_gc_prof;
enum { GP_ITEMS, GP_RSI, GP_RSBITS, GP_CBI, GP_CBREGS, GP_CBNEW, GP_SSI, GP_SSNEW, GP_DEFS, GP_DEFB, GP_RUNS, GP_TRUNS, GP_TITEMS, GP_N };
enum { GT_ITEM, GT_DEF, GT_HASH, GT_RS, GT_S0, GT_CLOSE, GT_N };
static uint64_t gp_n[GP_N], gp_t[GT_N]; static int gp_tm, gp_runctr;
#ifdef __vita__
extern unsigned long long sceKernelGetProcessTimeWide(void);
static inline uint64_t gp_now(void) { return (uint64_t)sceKernelGetProcessTimeWide(); }
#define GP_UNIT "us"
#else
#include <time.h>
static inline uint64_t gp_now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec; }
#define GP_UNIT "ns"
#endif
#define GP_T0() const uint64_t gpt0_ = gp_tm ? gp_now() : 0
#define GP_T1(k) do { if (gpt0_) gp_t[k] += gp_now() - gpt0_; } while (0)
static void gc_hook(void);
static inline void gc_hook_set(int on) { sa2v_gfx_pre_hook = on ? gc_hook : NULL; }
static int gc_def(sa2v_d3d9 *d, uint32_t kind, uint32_t idx, const void *p, uint32_t bytes) {
    GP_T0();
    gc.self = 1; const int ok = d->be.v2_def(d->be.ctx, kind, idx, p, bytes); gc.self = 0;
    GP_T1(GT_DEF); if (sa2v_rv2n_gc_prof) { gp_n[GP_DEFS]++; gp_n[GP_DEFB] += bytes; }
    sa2v_d3d9_gc_n[kind == SA2V_V2_DEF_CB ? GCN_DEFC : kind == SA2V_V2_DEF_RSB ? GCN_DEFR : GCN_DEFS]++;
    return ok;
}
static void gc_fold(const sa2v_gfx_state *s) {   /* marks since the previous item -> the run's put-back set */
    const uint32_t c = s->dirty; gc.u_cat |= c;
    if (c & SA2V_DIRTY_RS) for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) gc.u_rs[w] |= s->rs_dirty[w];
    if (c & SA2V_DIRTY_SAMPLERS) for (unsigned g = 0; g < SA2V_GFX_SAMPLERS; g++) gc.u_ss[g] |= s->ss_dirty[g];
    if (c & SA2V_DIRTY_TEXTURES) gc.u_tex |= s->tex_dirty;
    if (c & SA2V_DIRTY_STREAMS) gc.u_str |= s->stream_dirty;
    if (c & SA2V_DIRTY_VSF) for (unsigned w = 0; w < SA2V_GFX_VS_F / 32u; w++) gc.u_vsf[w] |= s->vsf_dirty[w];
    if (c & SA2V_DIRTY_PSF) for (unsigned w = 0; w < SA2V_GFX_PS_F / 32u; w++) gc.u_psf[w] |= s->psf_dirty[w];
    if (c & SA2V_DIRTY_INTBOOL) { gc.u_i[0] |= s->vsi_dirty; gc.u_i[1] |= s->psi_dirty; gc.u_i[2] |= s->vsb_dirty; gc.u_i[3] |= s->psb_dirty; }
}
static void gc_putback(sa2v_gfx_state *s) {
    s->dirty |= gc.u_cat;
    for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) s->rs_dirty[w] |= gc.u_rs[w];
    for (unsigned g = 0; g < SA2V_GFX_SAMPLERS; g++) s->ss_dirty[g] |= gc.u_ss[g];
    s->tex_dirty |= gc.u_tex; s->stream_dirty |= gc.u_str;
    for (unsigned w = 0; w < SA2V_GFX_VS_F / 32u; w++) s->vsf_dirty[w] |= gc.u_vsf[w];
    for (unsigned w = 0; w < SA2V_GFX_PS_F / 32u; w++) s->psf_dirty[w] |= gc.u_psf[w];
    s->vsi_dirty |= gc.u_i[0]; s->psi_dirty |= gc.u_i[1]; s->vsb_dirty |= gc.u_i[2]; s->psb_dirty |= gc.u_i[3];
}
/* close the open run: serve = the batch record (state delta = S0's) + put-back; verify = nothing to send */
static __attribute__((noinline)) void gc_close(int why) {
    if (!gc.open) return;
    sa2v_d3d9 *d = gc.d;
    const uint64_t gpc0_ = (sa2v_rv2n_gc_prof && gc.timed) ? gp_now() : 0;
    gc.open = 0; gc_hook_set(0);
    sa2v_d3d9_gc_n[why]++;
    if (gc.mode != 1) return;
    memset(&gc.h, 0, sizeof gc.h); gc.h.n = gc.n;
    gc.self = 1; const int ok = d->be.v2_batch && d->be.v2_batch(d->be.ctx, &gc.s0, &gc.h, gc.it); gc.self = 0;
    if (ok) { sa2v_d3d9_gc_n[GCN_BATCH]++; sa2v_d3d9_gc_n[GCN_SERVED] += gc.n; }
    else { sa2v_d3d9_gc_n[GCN_LOST] += gc.n; gc_fold(&gc.s0); }   /* (never expected: S0's own marks are put back as well; the run's draws are lost and counted) */
    if (__builtin_expect(sa2v_d3d9_gc_mut != 2, 1)) gc_putback(&d->st);
    if (gpc0_) gp_t[GT_CLOSE] += gp_now() - gpc0_;
}
static void gc_hook(void) {
    if (gc.self) return;
    if (!gc.open) { gc_hook_set(0); return; }
    if (gc.owner != sa2v_self_tp()) { sa2v_d3d9_gc_n[GCN_FOREIGN]++; return; }
    gc_close(GCN_C_HOOK);
}
void sa2v_d3d9_gc_flush(void) { if (gc.open && gc.owner == sa2v_self_tp()) gc_close(GCN_C_HOOK); }
/* can item k > 0 carry the marks set since item k-1 */
static int gc_fits(const sa2v_gfx_state *s) {
    const uint32_t c = s->dirty;
    if (c & (SA2V_DIRTY_TARGETS | SA2V_DIRTY_VIEWPORT | SA2V_DIRTY_SCISSOR | SA2V_DIRTY_INDICES | SA2V_DIRTY_INTBOOL)) return 0;
    if ((c & SA2V_DIRTY_STREAMS) && (s->stream_dirty & ~1u)) return 0;
    if ((c & SA2V_DIRTY_TEXTURES) && (s->tex_dirty & ~((1u << SA2V_V2_NSTG) - 1u))) return 0;
    if (c & SA2V_DIRTY_SAMPLERS) for (unsigned g = SA2V_V2_NSTG; g < SA2V_GFX_SAMPLERS; g++) if (s->ss_dirty[g]) return 0;
    if (s->stream[0].freq != gc.s0.stream[0].freq || s->fvf != gc.s0.fvf) return 0;
    if (c & (SA2V_DIRTY_VSF | SA2V_DIRTY_PSF)) {
        unsigned n = 0;
        if (c & SA2V_DIRTY_VSF) for (unsigned w = 0; w < SA2V_GFX_VS_F / 32u; w++) n += (unsigned)__builtin_popcount(s->vsf_dirty[w]);
        if (c & SA2V_DIRTY_PSF) for (unsigned w = 0; w < SA2V_GFX_PS_F / 32u; w++) n += (unsigned)__builtin_popcount(s->psf_dirty[w]);
        if (n > SA2V_V2_CREG) return 0;
    }
    return 1;
}
/* verify: the worker's v2_exec on one item, applied to the simulated state x (same rules: blocks only when the index changes) */
static void gc_sim(sa2v_gfx_state *x, const sa2v_v2_cblk *cb, const sa2v_v2_rsb *rb, const sa2v_v2_ssb *sb, const sa2v_v2_item *it) {
    if (cb) {
        x->vs = cb->vs; x->ps = cb->ps;
        for (uint32_t c = 0; c < cb->n; c++) {
            float *dst = cb->r[c].ps ? x->psf[cb->r[c].reg] : x->vsf[cb->r[c].reg];
            const uint8_t lm = cb->r[c].lmask & 0xFu;
            if (lm == 0u || lm == 0xFu) memcpy(dst, cb->r[c].v, 16);
            else for (unsigned l = 0; l < 4u; l++) if ((lm >> l) & 1u) dst[l] = cb->r[c].v[l];
        }
    }
    if (rb) for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) { uint32_t b = rb->m[w]; while (b) { const unsigned q = (unsigned)__builtin_ctz(b); b &= b - 1u; x->rs[(w << 5) | q] = rb->v[(w << 5) | q]; } }
    if (sb) for (unsigned g = 0; g < SA2V_V2_NSTG; g++) { uint32_t b = sb->m[g] & ~1u; while (b) { const unsigned q = (unsigned)__builtin_ctz(b); b &= b - 1u; x->ss[g][q] = sb->v[g][q]; } }
    for (unsigned g = 0; g < SA2V_V2_NSTG; g++) if (it->texm >> g & 1u) x->tex[g] = it->tex[g];
    x->decl = it->decl;
    x->stream[0].vb = it->vb; x->stream[0].offset = 0; x->stream[0].stride = it->stride;
}
/* verify: the values (everything but the dirty marks) of the simulated state against the front end's; returns a field mask */
static uint32_t gc_cmp(const sa2v_gfx_state *a, const sa2v_gfx_state *b) {
    uint32_t m = 0;
    if (memcmp(a->rs, b->rs, sizeof a->rs)) m |= 1u;
    if (memcmp(a->ss, b->ss, sizeof a->ss)) m |= 2u;
    if (memcmp(a->tex, b->tex, sizeof a->tex)) m |= 4u;
    if (memcmp(a->stream, b->stream, sizeof a->stream)) m |= 8u;
    if (a->indices != b->indices || a->fvf != b->fvf) m |= 0x10u;
    if (a->decl != b->decl) m |= 0x20u;
    if (a->vs != b->vs || a->ps != b->ps) m |= 0x40u;
    if (memcmp(a->rt, b->rt, sizeof a->rt) || a->ds != b->ds || memcmp(&a->vp, &b->vp, sizeof a->vp) || memcmp(&a->scissor, &b->scissor, sizeof a->scissor)) m |= 0x80u;
    if (memcmp(a->vsf, b->vsf, sizeof a->vsf)) m |= 0x100u;
    if (memcmp(a->psf, b->psf, sizeof a->psf)) m |= 0x200u;
    if (memcmp(a->vsi, b->vsi, sizeof a->vsi) || memcmp(a->psi, b->psi, sizeof a->psi) || memcmp(a->vsb, b->vsb, sizeof a->vsb) || memcmp(a->psb, b->psb, sizeof a->psb)) m |= 0x400u;
    return m;
}
/* one armed draw (sa2v_d3d9_fe_draw, after its checks): 1 = taken (serve: an item of the open run; verify: encoded, compared and drawn stock) */
static int gc_draw_in(sa2v_d3d9 *d, const sa2v_gfx_draw *g);
static __attribute__((noinline)) int gc_draw(sa2v_d3d9 *d, const sa2v_gfx_draw *g) {
    if (__builtin_expect(!sa2v_rv2n_gc_prof, 1)) return gc_draw_in(d, g);
    const int was = gc.open, want = gp_runctr % sa2v_rv2n_gc_prof == 0, tm = was ? gc.timed : want; const uint32_t r0 = sa2v_d3d9_gc_n[GCN_RUNS];
    gp_tm = tm; const uint64_t t0 = tm ? gp_now() : 0;
    const int r = gc_draw_in(d, g);
    if (r) gp_n[GP_ITEMS]++;
    if (sa2v_d3d9_gc_n[GCN_RUNS] != r0) { gc.timed = want; gp_runctr++; gp_n[GP_RUNS]++; if (want) gp_n[GP_TRUNS]++; }   /* a run opened inside this call (item 0) */
    if (tm) { gp_t[GT_ITEM] += gp_now() - t0; if (r) gp_n[GP_TITEMS]++; }
    gp_tm = 0; return r;
}
static __attribute__((noinline)) int gc_draw_in(sa2v_d3d9 *d, const sa2v_gfx_draw *g) {
    sa2v_d3d9_gc_n[GCN_ARMED]++;
    const sa2v_gfx_stream *st0 = &d->st.stream[0];
    if ((g->prim != 4u && g->prim != 5u) || !st0->vb || st0->offset || !st0->stride || st0->stride > 255u || !d->be.v2_batch || !d->be.v2_def ||
        sa2v_fe_cap.on || sa2v_d3d9_lbk_tap || d->rt->trace || d->rt->trapped || FJ_ON() || sa2v_d2_mode == 2 || sa2v_diag_quads ||
        sa2v_evdraw_frame >= 0 || sa2v_longtri_n > 0) { sa2v_d3d9_gc_n[GCN_NOTAKE]++; return 0; }
    if (gc.open && gc.owner != sa2v_self_tp()) { sa2v_d3d9_gc_n[GCN_FOREIGN]++; return 0; }   /* (another thread's run is open: never touched from here) */
    PMF(d, PMR_BE); DLO_CHK(d); RV2I_CARRY(d);   /* what BE() does before any backend call (a particle-merge close is a record: it closes the run first) */
    sa2v_gfx_state *s = &d->st;
    if (gc.open && (gc.n >= SA2V_V2_RUN || !gc_fits(s))) gc_close(gc.n >= SA2V_V2_RUN ? GCN_C_FULL : GCN_C_MARK);
    if (gc.open && (((s->dirty & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF)) && gc.ncb >= GC_NBLK) ||
                    ((s->dirty & SA2V_DIRTY_RS) && gc.nrs >= GC_NBLK) || ((s->dirty & SA2V_DIRTY_SAMPLERS) && gc.nss >= GC_NBLK))) gc_close(GCN_C_BLK);
    const int mode = gc.open ? gc.mode : (sa2v_rv2n_gc == 1 ? 1 : 2);
    sa2v_v2_item *it = &gc.it[gc.open ? gc.n : 0];
    it->vb = st0->vb; it->start = g->start_vertex; it->prim = g->prim; it->count = g->prim_count; it->decl = s->decl; it->stride = (uint8_t)st0->stride;
    for (unsigned k = 0; k < SA2V_V2_NSTG; k++) it->tex[k] = s->tex[k];
    const sa2v_v2_cblk *ucb = NULL; const sa2v_v2_rsb *urb = NULL; const sa2v_v2_ssb *usb = NULL;
    if (!gc.open) {   /* item 0: S0 */
        if (mode == 1 && !gc.empty_sent) {
            memset(&gc.rbk, 0, sizeof gc.rbk); memset(&gc.sbk, 0, sizeof gc.sbk);
            if (!gc_def(d, SA2V_V2_DEF_RSB, GC_BLK0, &gc.rbk, sizeof gc.rbk) || !gc_def(d, SA2V_V2_DEF_SSB, GC_BLK0, &gc.sbk, sizeof gc.sbk)) { sa2v_d3d9_gc_n[GCN_NOTAKE]++; return 0; }
            gc.empty_sent = 1;
        }
        gc.cbk.vs = s->vs; gc.cbk.ps = s->ps; gc.cbk.n = 0;
        if (mode == 1 && !gc_def(d, SA2V_V2_DEF_CB, GC_BLK0 + 1u, &gc.cbk, 12u)) { sa2v_d3d9_gc_n[GCN_NOTAKE]++; return 0; }
        { GP_T0(); memcpy(&gc.s0, s, sizeof *s); GP_T1(GT_S0); }
        gc.open = 1; gc.mode = mode; gc.owner = sa2v_self_tp(); gc.d = d; gc.n = 0;
        gc.ncb = 1; gc.nrs = 0; gc.nss = 0; gc.cb = (uint16_t)(GC_BLK0 + 1u); gc.rsb = gc.ssb = (uint16_t)GC_BLK0;
        gc_ndss = gc_ndcb = 0;
        gc.u_cat = 0; memset(gc.u_rs, 0, sizeof gc.u_rs); memset(gc.u_vsf, 0, sizeof gc.u_vsf); memset(gc.u_psf, 0, sizeof gc.u_psf);
        memset(gc.u_ss, 0, sizeof gc.u_ss); gc.u_tex = gc.u_str = 0; memset(gc.u_i, 0, sizeof gc.u_i);
        it->texm = 0;
        ucb = &gc.cbk;   /* (the worker applies item 0's blocks: the shader pair of S0, empty render-state / sampler blocks) */
        sa2v_d3d9_gc_n[GCN_RUNS]++;
        gc_hook_set(1);
    } else {          /* item k > 0: the marks since item k-1 */
        const uint32_t c = s->dirty;
        it->texm = (c & SA2V_DIRTY_TEXTURES) ? (uint8_t)(s->tex_dirty & ((1u << SA2V_V2_NSTG) - 1u)) : 0u;
        if (c & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF)) {
            sa2v_v2_cblk *b = &gc.cbk; b->vs = s->vs; b->ps = s->ps; b->n = 0;
            for (int ps = 0; ps < 2; ps++) {
                if (!(c & (ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF))) continue;
                const uint32_t *m = ps ? s->psf_dirty : s->vsf_dirty; float (*v)[4] = ps ? s->psf : s->vsf;
                for (unsigned w = 0; w < 8u; w++) { uint32_t bits = m[w];
                    while (bits) { const unsigned q = (unsigned)__builtin_ctz(bits); bits &= bits - 1u; sa2v_v2_creg *r = &b->r[b->n++];
                        r->reg = (uint8_t)((w << 5) | q); r->ps = (uint8_t)ps; r->kind = 0; r->lmask = 0; memcpy(r->v, v[(w << 5) | q], 16); } }
            }
            if (__builtin_expect(sa2v_d3d9_gc_mut == 3, 0) && b->n) b->n--;   /* mutant: the last marked register dropped */
            const uint32_t bytes = 12u + b->n * (uint32_t)sizeof b->r[0];
            GP_T0();
            const uint32_t h = b->n <= GC_DCREG ? gc_fnv(b, bytes) : 0u;
            uint16_t ix = 0;
            if (b->n <= GC_DCREG) for (unsigned j = 0; j < gc_ndcb; j++) if (gc_dcb[j].h == h && !memcmp(gc_ccb[j], b, bytes)) { ix = gc_dcb[j].ix; break; }
            GP_T1(GT_HASH);
            if (sa2v_rv2n_gc_prof) { gp_n[GP_CBI]++; gp_n[GP_CBREGS] += b->n; if (!ix) gp_n[GP_CBNEW]++; }
            if (!ix) {
                ix = (uint16_t)(GC_BLK0 + 1u + gc.ncb++);
                if (mode == 1) gc_def(d, SA2V_V2_DEF_CB, ix, b, bytes);
                if (b->n <= GC_DCREG && gc_ndcb < GC_NBLK) { gc_dcb[gc_ndcb].h = h; gc_dcb[gc_ndcb].ix = ix; memcpy(gc_ccb[gc_ndcb], b, bytes); gc_ndcb++; }
            } else sa2v_d3d9_gc_n[GCN_REUSE]++;
            gc.cb = ix; ucb = b;
        }
        if (c & SA2V_DIRTY_RS) {
            sa2v_v2_rsb *b = &gc.rbk;
            { GP_T0(); memcpy(b->v, s->rs, sizeof b->v); memcpy(b->m, s->rs_dirty, sizeof b->m); GP_T1(GT_RS); }
            if (sa2v_rv2n_gc_prof) { gp_n[GP_RSI]++; for (unsigned w = 0; w < 8u; w++) gp_n[GP_RSBITS] += (unsigned)__builtin_popcount(b->m[w]); }
            if (__builtin_expect(sa2v_d3d9_gc_mut == 1, 0)) for (int w = 7; w >= 0; w--) if (b->m[w]) { b->m[w] &= ~(1u << (31 - __builtin_clz(b->m[w]))); break; }
            const uint16_t ix = (uint16_t)(GC_BLK0 + 1u + gc.nrs++);
            if (mode == 1) gc_def(d, SA2V_V2_DEF_RSB, ix, b, sizeof *b);
            gc.rsb = ix; urb = b;
        }
        if (c & SA2V_DIRTY_SAMPLERS) {
            sa2v_v2_ssb *b = &gc.sbk; memset(b, 0, sizeof *b);
            for (unsigned k = 0; k < SA2V_V2_NSTG; k++) { memcpy(b->v[k], s->ss[k], sizeof b->v[k]); b->m[k] = s->ss_dirty[k]; }
            GP_T0();
            const uint32_t h = gc_fnv(b, sizeof *b);
            uint16_t ix = 0;
            for (unsigned j = 0; j < gc_ndss; j++) if (gc_dss[j].h == h && !memcmp(&gc_css[j], b, sizeof *b)) { ix = gc_dss[j].ix; break; }
            GP_T1(GT_HASH);
            if (sa2v_rv2n_gc_prof) { gp_n[GP_SSI]++; if (!ix) gp_n[GP_SSNEW]++; }
            if (!ix) {
                ix = (uint16_t)(GC_BLK0 + 1u + gc.nss++);
                if (mode == 1) gc_def(d, SA2V_V2_DEF_SSB, ix, b, sizeof *b);
                if (gc_ndss < GC_NBLK) { gc_dss[gc_ndss].h = h; gc_dss[gc_ndss].ix = ix; gc_css[gc_ndss] = *b; gc_ndss++; }
            } else sa2v_d3d9_gc_n[GCN_REUSE]++;
            gc.ssb = ix; usb = b;
        }
    }
    it->cb = gc.cb; it->rsb = gc.rsb; it->ssb = gc.ssb;
    gc.n++; sa2v_d3d9_gc_n[GCN_ITEMS]++;
    if (mode == 1) {   /* serve: the draw is the run's item; this draw's marks join the put-back set (item 0's are in S0) */
        if (gc.n > 1u) gc_fold(s);
        d->stats.draws++;
        clear_dirty(d);
        return 1;
    }
    /* verify: simulate the worker on gc.s0 (item 0: S0 itself), compare with the front end, then the stock record */
    gc_sim(&gc.s0, ucb, urb, usb, it);
    const uint32_t bad = gc_cmp(&gc.s0, s);
    if (bad) { sa2v_d3d9_gc_n[GCN_VBAD]++; sa2v_d3d9_gc_n[GCN_VFIELD] |= bad; } else sa2v_d3d9_gc_n[GCN_VOK]++;
    d->stats.draws++;
    gc.self = 1; BE(d, draw, &d->st, g); gc.self = 0;
    clear_dirty(d);
    return 1;
}
/* GCPROF lines (Vita: main.c prints both at exit; host: with the RV2NGC line). part 0 = counters per item, part 1 = timer shares (SUMS over the timed items only, in GP_UNIT). */
int sa2v_d3d9_gcp_line(char *b, int n, int part) {
    const uint64_t *c = gp_n, *t = gp_t; const double ti = c[GP_TITEMS] ? (double)c[GP_TITEMS] : 1.0, it = c[GP_ITEMS] ? (double)c[GP_ITEMS] : 1.0;
    if (!part) return snprintf(b, (size_t)n, "GCPROF a (1 run in %d timed): items %llu runs %llu | per item: rs block %.2f (%.1f bits set), cb %.2f (%.1f regs, new %.2f), ss %.2f (new %.2f), def records %.2f, def bytes %.0f",
                    sa2v_rv2n_gc_prof, (unsigned long long)c[GP_ITEMS], (unsigned long long)c[GP_RUNS], c[GP_RSI] / it, c[GP_RSI] ? (double)c[GP_RSBITS] / (double)c[GP_RSI] : 0.0, c[GP_CBI] / it,
                    c[GP_CBI] ? (double)c[GP_CBREGS] / (double)c[GP_CBI] : 0.0, c[GP_CBI] ? (double)c[GP_CBNEW] / (double)c[GP_CBI] : 0.0, c[GP_SSI] / it, c[GP_SSI] ? (double)c[GP_SSNEW] / (double)c[GP_SSI] : 0.0,
                    c[GP_DEFS] / it, (double)c[GP_DEFB] / it);
    return snprintf(b, (size_t)n, "GCPROF b per TIMED item (%s, inflated by the clock reads): whole draw %.2f = def records %.2f + hash/search %.2f + rs block copy %.2f + S0 copy %.3f; close (v2_batch + put-back) per run %.2f | timed items %llu runs %llu",
                    GP_UNIT, t[GT_ITEM] / ti, t[GT_DEF] / ti, t[GT_HASH] / ti, t[GT_RS] / ti, t[GT_S0] / ti, c[GP_TRUNS] ? (double)t[GT_CLOSE] / (double)c[GP_TRUNS] : 0.0, (unsigned long long)c[GP_TITEMS], (unsigned long long)c[GP_TRUNS]);
}
int sa2v_d3d9_gc_line(char *b, int n) {
    const uint32_t *c = sa2v_d3d9_gc_n;
    return snprintf(b, (size_t)n, "RV2NGC mode %d: armed %u taken %u runs %u | serve: batches %u draws %u lost %u, defs cb %u rs %u ss %u reused %u | runs closed by another record %u, "
                    "marks %u, blocks %u, full %u | foreign %u not taken %u | verify ok %u bad %u fields %#x", sa2v_rv2n_gc, c[GCN_ARMED], c[GCN_ITEMS], c[GCN_RUNS],
                    c[GCN_BATCH], c[GCN_SERVED], c[GCN_LOST], c[GCN_DEFC], c[GCN_DEFR], c[GCN_DEFS], c[GCN_REUSE], c[GCN_C_HOOK], c[GCN_C_MARK], c[GCN_C_BLK], c[GCN_C_FULL],
                    c[GCN_FOREIGN], c[GCN_NOTAKE], c[GCN_VOK], c[GCN_VBAD], c[GCN_VFIELD]);
}
#if !defined(__vita__) && !defined(__arm__)
__attribute__((constructor)) static void gc_env(void) {   /* host: run.cfg rv2n_gc as SA2V_RV2N_GC (+ SA2V_RV2N_GC_MUT, TEST ONLY) */
    const char *e = getenv("SA2V_RV2N_GC"); if (e) sa2v_rv2n_gc = atoi(e);
    e = getenv("SA2V_RV2N_GC_PROF"); if (e) sa2v_rv2n_gc_prof = atoi(e);
    e = getenv("SA2V_RV2N_GC_MUT"); if (e) sa2v_d3d9_gc_mut = atoi(e);
}
#endif
static inline int dlo_take_up_try(sa2v_d3d9 *d, sa2v_gfx_inst *it_out, int need_non2d);
static inline void dlo_take_up_finish(sa2v_d3d9 *d);
static __attribute__((noinline)) int d2_draw(sa2v_d3d9 *d, const sa2v_cpk_draw *cd);

uint32_t sa2v_d3d9_get_rs_direct(uint32_t state) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || state >= SA2V_GFX_RS) return 0u;
    return d->st.rs[state];
}
int sa2v_d3d9_set_rs_direct(uint32_t state, uint32_t value) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || state >= SA2V_GFX_RS) return 0;
    return sa2v_d3d9_fe_set_rs(d, state, value) == 0u;
}

static inline void d3d9_strip_inst_dirty(sa2v_gfx_state *s) {
    s->vsf_dirty[0] &= ~0xF00Fu;
    if (!(s->vsf_dirty[0] | s->vsf_dirty[1] | s->vsf_dirty[2] | s->vsf_dirty[3] |
          s->vsf_dirty[4] | s->vsf_dirty[5] | s->vsf_dirty[6] | s->vsf_dirty[7]))
        s->dirty &= ~SA2V_DIRTY_VSF;
    s->psf_dirty[3] &= ~0xF0u;
    if (!(s->psf_dirty[0] | s->psf_dirty[1] | s->psf_dirty[2] | s->psf_dirty[3] |
          s->psf_dirty[4] | s->psf_dirty[5] | s->psf_dirty[6] | s->psf_dirty[7]))
        s->dirty &= ~SA2V_DIRTY_PSF;
}
uint32_t sa2v_d3d9_fe_draw(sa2v_rt *rt, sa2v_d3d9 *d, uint32_t prim, uint32_t start, uint32_t count) {
    FET_SCOPE(FET_DRAW);
    FJ_ROUTE(fj_draw(fj_, prim, start, count));
    if (NOD3D2()) return 0;
    if (prim < 1 || prim > 6 || !count) { SA2V_DLO_FLUSH(__LINE__); return fail(d, SA2V_D3DERR_INVALIDCALL); }
    if (d->cull_req == 1u && !sa2v_d3d9_lbk_tap) { SA2V_DLO_FLUSH(__LINE__); d->cull_req = 2u; return 0; }   /* Phase 2f / Wave 51: never cull LBKPRE dry-run taps! */
    sa2v_gfx_draw g;   /* zeroed by word stores (memset(&g, 0, 40) was a call on the Vita), padding included */
    { uint32_t *z = (uint32_t *)(void *)&g; z[0] = 0; z[1] = 0; z[2] = 0; z[3] = 0; z[4] = 0; z[5] = 0; z[6] = 0; z[7] = 0; z[8] = 0; z[9] = 0; }
    _Static_assert(sizeof(sa2v_gfx_draw) == 40, "sa2v_gfx_draw zeroed as 10 words");
    g.prim = prim; g.start_vertex = start; g.prim_count = count; g.vertices = prim_verts(prim, count);
    if (__builtin_expect(sa2v_dlo_pend && fj_thr && !sa2v_d3d9_lbk_tap && !sa2v_d3d9_gc_arm && !sa2v_diag_quads && sa2v_evdraw_frame < 0 && sa2v_longtri_n <= 0, 0)) {
        sa2v_gfx_inst it;
        if (dlo_take_up_try(d, &it, 0)) {
            if (pm.n) PMF(d, PMR_STATE);
            sa2v_gfx_state *s = &d->st;
            RV2I_CARRY(d);
            if (sa2v_gfx_thread_draw_s_mtx(fj_thr, s, &g, &it)) {
                ar_non_ar_gen++; d->stats.draws++; clear_dirty(d); return 0;
            }
            d3d9_strip_inst_dirty(s);
            d->be.draw_inst(d->be.ctx, s, &it);
            clear_dirty(d);
            d->stats.draws++; BE(d, draw, &d->st, &g); clear_dirty(d); dlo_take_up_finish(d); return 0;
        }
    }
    SA2V_DLO_FLUSH(__LINE__);
    if (sa2v_diag_quads) quaddiag_vb(d, rt, &g);
    if (__builtin_expect(sa2v_evdraw_frame >= 0, 0)) evdraw_note(rt, d, "vb", &g, NULL);
    if (__builtin_expect(sa2v_longtri_n > 0, 0) && g.vertices <= 6u) longtri_vb(d, rt, &g);
    if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) { sa2v_d3d9_lbk_tap(0, &d->st, &g); if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) return 0; }   /* land bake capture (sa2v_landbake.c): the resolved state of a land draw */
    if (__builtin_expect(sa2v_d3d9_gc_arm != 0, 0) && gc_draw(d, &g)) return 0;   /* rv2n_gc (above) */
    d->stats.draws++; BE(d, draw, &d->st, &g); clear_dirty(d); return 0;
}
/* TEST ONLY (run.cfg hud_dump=4, Chao Race course): the draw ORDER around the "stamina" label. Probes on every draw path found no name (crh1203b/c), so
 * this logs, once, the 24 draws before the label's UP draw and the 24 after it: path (0 UP, 1 indexed UP, 2 VB, 3 indexed VB), prim, count, stride,
 * texture, vertex shader, the guest caller and the first vertex. The name's draw is one of these, and its caller names the game code that draws it. */
static struct { uint8_t path, prim; uint16_t stride; uint32_t count, tex, vs, caller; float x, y, z; } rseq[48];
static unsigned rseq_n, rseq_after = 0, rseq_done;
extern void sa2v_gfxdiag_log_line(const char *line) __attribute__((weak));
static void race_seq(sa2v_d3d9 *d, sa2v_rt *rt, unsigned path, uint32_t prim, uint32_t count, uint32_t stride, const uint8_t *v) {
    if (sa2v_hud_dump < 4 || rseq_done) return;
    const uint8_t *lp = gp_peek(rt, 0x01934B70u, 2), *mp = gp_peek(rt, 0x0174B040u, 4), *ap = gp_peek(rt, 0x0134046Cu, 4);
    int16_t lv = -1; uint32_t md = 0; int32_t ar = -1;
    if (lp) memcpy(&lv, lp, 2);
    if (mp) memcpy(&md, mp, 4);
    if (ap) memcpy(&ar, ap, 4);
    if (lv != 90 || md != 5u || ar != 4) return;
    extern __thread uint32_t sa2v_com_guest_return;
    float p[3] = {0, 0, 0};
    if (v) memcpy(p, v, 12);
    const unsigned k = rseq_n++ % 48u;
    rseq[k].path = (uint8_t)path; rseq[k].prim = (uint8_t)prim; rseq[k].stride = (uint16_t)stride; rseq[k].count = count; rseq[k].tex = d->st.tex[0];
    rseq[k].vs = d->st.vs; rseq[k].caller = sa2v_com_guest_return ? sa2v_com_guest_return : rt->cur_caller; rseq[k].x = p[0]; rseq[k].y = p[1]; rseq[k].z = p[2];
    int dump = 0;
    if (rseq_after) { if (--rseq_after == 0) { dump = 1; rseq_done = 1; } }
    else if (path == 0 && v && stride == 24u && fabsf(p[2] + 1.0f) < 1e-4f && fabsf(p[0] + 396.0f) < 0.05f && fabsf(p[1] + 104.0f) < 0.05f && rseq_n > 200u) rseq_after = 24u;   /* the label's first vertex (u 396, v 104, z -1) */
    if (!dump || !sa2v_gfxdiag_log_line) return;
    for (unsigned i = 0; i < 48u; i++) {
        const unsigned j = (rseq_n + i) % 48u;
        char line[220];
        snprintf(line, sizeof line, "RACESEQ %2u path %u prim %u count %u stride %u tex %u vs %u caller %08x v0 %.2f %.2f %.3f", i, rseq[j].path, rseq[j].prim, rseq[j].count,
                 rseq[j].stride, rseq[j].tex, rseq[j].vs, rseq[j].caller, (double)rseq[j].x, (double)rseq[j].y, (double)rseq[j].z);
        sa2v_gfxdiag_log_line(line);
    }
}
/* H1 (Chao Race name, 2026-12-03): crh1203b's probe saw the "stamina" label, the bar and the TIME rows as UP draws but no name, so the name comes from a
 * vertex buffer. In the race course (level 90, mode 5, area 4) a small VB draw: hud_dump probes it (paths 2 / 3), and with run.cfg chao_race_hud bit 4 a
 * non-indexed one that the block mover changes is drawn as an UP draw from a moved copy (the game's buffer is not written). 1 = drawn here. */
static int race_vb(sa2v_d3d9 *d, sa2v_rt *rt, const sa2v_gfx_draw *g) {
    if (!sa2v_hud_corners || !(sa2v_hud_dump || (sa2v_hud_chao_race & 4)) || !g->vertices || g->vertices > 64u) return 0;
    const sa2v_gfx_stream *s = &d->st.stream[0];
    if (!s->vb || s->vb > SA2V_COM_MAX_OBJ || s->stride < 12u || s->stride > 64u) return 0;
    const uint8_t *lp = gp_peek(rt, 0x01934B70u, 2), *mp = gp_peek(rt, 0x0174B040u, 4), *ap = gp_peek(rt, 0x0134046Cu, 4);
    int16_t lv = -1; uint32_t md = 0; int32_t ar = -1;
    if (lp) memcpy(&lv, lp, 2);
    if (mp) memcpy(&md, mp, 4);
    if (ap) memcpy(&ar, ap, 4);
    if (lv != 90 || md != 5u || ar != 4) return 0;
    const sa2v_d3d_res *r = &d->res[s->vb - 1u];
    const uint64_t first = g->indexed ? (uint64_t)g->base_vertex + g->min_vertex : g->start_vertex;
    const uint64_t off = (uint64_t)s->offset + first * s->stride, need = (uint64_t)g->vertices * s->stride;
    if (!r->store || off + need > r->store_bytes || r->store < rt->lo || (uint64_t)r->store + r->store_bytes > rt->hi || need > 4096u) return 0;
    const uint8_t *v = rt->mem + r->store + off;
    sa2v_gfx_draw gv = *g; gv.stride = s->stride; gv.indexed = 0; gv.up = 1; gv.start_vertex = 0; gv.base_vertex = 0; gv.min_vertex = 0;
    const int m2d = !sa2v_hud_need_2d || d3d9_2d_matrix(&d->st);
    static uint8_t vbr_scratch[4096];
    const uint8_t *mv = v;
    if (!g->indexed && m2d && (sa2v_hud_chao_race & 6) == 6) mv = (const uint8_t *)sa2v_hud_chao_race_block(&d->st, &gv, v, (uint32_t)need, 0, vbr_scratch, sizeof vbr_scratch);
    if (sa2v_hud_dump) sa2v_hud_chao_race_probe2(&d->st, &gv, v, (uint32_t)need, g->indexed ? 3 : 2, m2d, mv != v);
    if (mv == v) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    d->stats.draws++;
    BE(d, draw_up, &d->st, &gv, mv, (uint32_t)need, NULL, 0);
    clear_dirty(d);
    return 1;
}
M(m_DrawPrimitive) { DEV; (void)o;   /* (type, start, count) */
    if (__builtin_expect(sa2v_hud_dump >= 4, 0)) race_seq(d, rt, 2, a[0], a[2], d->st.stream[0].stride, NULL);
    if (__builtin_expect(sa2v_hud_corners && (sa2v_hud_dump || (sa2v_hud_chao_race & 4)), 0) && a[0] >= 1u && a[0] <= 6u && a[2] && !NOD3D2()) {
        sa2v_gfx_draw gr; memset(&gr, 0, sizeof gr);
        gr.prim = a[0]; gr.start_vertex = a[1]; gr.prim_count = a[2]; gr.vertices = prim_verts(a[0], a[2]);
        if (race_vb(d, rt, &gr)) return 0;
    }
    if (a[2] <= 2u && sa2v_movie_stretch) {   /* movie diagnostics: a full-screen movie quad drawn from a vertex buffer would bypass the UP stretch (movstretch.txt) */
        extern int sa2v_movie_native_active(void) __attribute__((weak));
        if (sa2v_movie_native_active && sa2v_movie_native_active()) {
            extern void sa2v_movie_stretch_note_vb(uint32_t prim, uint32_t start, uint32_t count, uint32_t stride, uint32_t tex0);
            sa2v_movie_stretch_note_vb(a[0], a[1], a[2], d->st.stream[0].stride, d->st.tex[0]);
        }
    }
    return sa2v_d3d9_fe_draw(rt, d, a[0], a[1], a[2]); }
M(m_DrawIndexedPrimitive) {  /* (type, baseVertex, minIndex, numVertices, startIndex, primCount) */
    DEV; (void)o;
    if (NOD3D2()) return 0;
    if (a[0] < 1 || a[0] > 6 || !a[5] || !d->st.indices) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = a[0]; g.base_vertex = a[1]; g.min_vertex = a[2]; g.vertices = a[3]; g.start_index = a[4]; g.prim_count = a[5]; g.indexed = 1;
    if (a[5] <= 2u && a[3] <= 8u && sa2v_movie_stretch) {   /* movie diagnostics as in m_DrawPrimitive: a small indexed vertex-buffer quad while a native movie plays */
        extern int sa2v_movie_native_active(void) __attribute__((weak));
        if (sa2v_movie_native_active && sa2v_movie_native_active()) {
            extern void sa2v_movie_stretch_note_vb(uint32_t prim, uint32_t start, uint32_t count, uint32_t stride, uint32_t tex0);
            sa2v_movie_stretch_note_vb(a[0] | 0x100u, a[4], a[5], d->st.stream[0].stride, d->st.tex[0]);   /* prim | 0x100: indexed */
        }
    }
    if (__builtin_expect(sa2v_hud_corners && sa2v_hud_dump, 0)) (void)race_vb(d, rt, &g);   /* TEST ONLY: probe (indexed VB draws are never redrawn) */
    if (__builtin_expect(sa2v_hud_dump >= 4, 0)) race_seq(d, rt, 3, a[0], a[5], d->st.stream[0].stride, NULL);
    if (sa2v_diag_quads) quaddiag_vb(d, rt, &g);
    if (__builtin_expect(sa2v_evdraw_frame >= 0, 0)) evdraw_note(rt, d, "idx", &g, NULL);
    if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) { sa2v_d3d9_lbk_tap(1, &d->st, &g); if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) return 0; }
    d->stats.draws++; BE(d, draw, &d->st, &g); clear_dirty(d); return 0;
}
/* NCE: DrawIndexedPrimitive of a strip from a static block; stream 0 is unbound afterwards like after an UP draw, the guest's index binding is restored. 0 = the block is not there. */
extern int sa2v_d1_cap; extern void (*sa2v_d1_cap_fn)(void);
uint32_t sa2v_d3d9_nce_dlo_pend;   /* static draws made with a dl_obj matrix upload still pending (counted, then flushed) */
/* Wave 22: Final Rush HW UV-scroll & color-pulse override (set by __wrap_sub_4ade70, consumed by d3d9 + objworld) */
uint8_t sa2v_fr_anim_cur;
float sa2v_fr_anim_uv[9][2];
float sa2v_fr_anim_pulse[4];

typedef struct {
    uint8_t tag;
    float c160_w, c161_w, c40_x, c42_x, c66[4];
} fr_anim_sv;

static inline void fr_anim_push(sa2v_d3d9 *d, fr_anim_sv *sv) {
    const uint8_t tag = sa2v_fr_anim_cur;
    sv->tag = tag;
    if (__builtin_expect(!tag, 1)) return;
    if (tag <= 8u) {
        sv->c160_w = d->st.vsf[160][3];
        sv->c161_w = d->st.vsf[161][3];
        const float du = sa2v_fr_anim_uv[tag][0], dv = sa2v_fr_anim_uv[tag][1];
        d->st.vsf[160][3] = sv->c160_w + d->st.vsf[160][0] * du + d->st.vsf[160][1] * dv;
        d->st.vsf[161][3] = sv->c161_w + d->st.vsf[161][0] * du + d->st.vsf[161][1] * dv;
        d->st.vsf_dirty[5] |= 3u;
        d->st.dirty |= SA2V_DIRTY_VSF;
    } else if (tag == 9u) {
        sv->c40_x = d->st.vsf[40][0];
        sv->c42_x = d->st.vsf[42][0];
        memcpy(sv->c66, d->st.vsf[66], 16u);
        d->st.vsf[40][0] = 1.0f;
        d->st.vsf[42][0] = 1.0f;
        memcpy(d->st.vsf[66], sa2v_fr_anim_pulse, 16u);
        d->st.vsf_dirty[1] |= (1u << 8) | (1u << 10);
        d->st.vsf_dirty[2] |= (1u << 2);
        d->st.dirty |= SA2V_DIRTY_VSF;
    }
}

static inline void fr_anim_pop(sa2v_d3d9 *d, const fr_anim_sv *sv) {
    const uint8_t tag = sv->tag;
    if (__builtin_expect(!tag, 1)) return;
    if (tag <= 8u) {
        d->st.vsf[160][3] = sv->c160_w;
        d->st.vsf[161][3] = sv->c161_w;
        d->st.vsf_dirty[5] |= 3u;
        d->st.dirty |= SA2V_DIRTY_VSF;
    } else if (tag == 9u) {
        d->st.vsf[40][0] = sv->c40_x;
        d->st.vsf[42][0] = sv->c42_x;
        memcpy(d->st.vsf[66], sv->c66, 16u);
        d->st.vsf_dirty[1] |= (1u << 8) | (1u << 10);
        d->st.vsf_dirty[2] |= (1u << 2);
        d->st.dirty |= SA2V_DIRTY_VSF;
    }
}

static int nce_draw_static(sa2v_d3d9 *d, const sa2v_cpk_draw *cd) {
    const uint32_t bk = cd->gpu - 1u;
    if (__builtin_expect(sa2v_dlo_pend, 0)) { sa2v_d3d9_nce_dlo_pend++; sa2v_dlo_flush_fn(__LINE__); }   /* every D3D method that draws starts with this (M()): the deferred matrix upload (VS c0-3 / c12-15, PS c100-103) must be in the register file before the draw is recorded */
    if (bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    if (__builtin_expect(sa2v_d1_cap != 0, 0)) sa2v_d1_cap_fn();   /* D1 record / verify: the state this strip is drawn with */
    { extern int sa2v_rv2_mode __attribute__((weak)); extern void sa2v_rv2_strip(void) __attribute__((weak)); if (__builtin_expect(&sa2v_rv2_mode != NULL && sa2v_rv2_mode != 0, 0)) sa2v_rv2_strip(); }   /* renderer v2 (sa2v_rv2.c): cook + predict this strip's resolved slots (counts only) */
    const uint32_t vbid = nce_blk[bk].vb, ibid = nce_blk[bk].ib, old_ib = d->st.indices, cvs = cd->stride ? cd->stride : 24u;
    PMF(d, PMR_STATE);
    if (d->st.stream[0].vb != vbid || d->st.stream[0].offset || d->st.stream[0].stride != cvs) {
        bind_swap_u(d, &d->st.stream[0].vb, vbid); d->st.stream[0].offset = 0; d->st.stream[0].stride = cvs;
        d->st.stream_dirty |= 1u; d->st.dirty |= SA2V_DIRTY_STREAMS;
    }
    if (old_ib != ibid) { bind_swap_u(d, &d->st.indices, ibid); d->st.dirty |= SA2V_DIRTY_INDICES; }
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = 5; g.indexed = 1; g.base_vertex = cd->gbase; g.vertices = cd->nvtx; g.start_index = cd->gstart; g.prim_count = cd->prim_count;
    fr_anim_sv fsv; fr_anim_push(d, &fsv);
    if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) {
        sa2v_d3d9_lbk_tap(1, &d->st, &g);
        if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) {
            fr_anim_pop(d, &fsv); unbind_stream0(d, 0);
            if (old_ib != ibid) { bind_swap_u(d, &d->st.indices, old_ib); d->st.dirty |= SA2V_DIRTY_INDICES; }
            return 1;
        }
    }
    d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
    BE(d, draw, &d->st, &g);
    clear_dirty(d); fr_anim_pop(d, &fsv); unbind_stream0(d, 0);
    if (old_ib != ibid) { bind_swap_u(d, &d->st.indices, old_ib); d->st.dirty |= SA2V_DIRTY_INDICES; }
    return 1;
}
/* NCE chain=1: what the guest chain 0x41C620 -> 0x41C070 -> 0x867D60 does for a static strip, minus its guest-side bookkeeping (the caller writes that): SetVertexDeclaration when the
 * wrapper's cached declaration differs, the draw, (SetStreamSource(0, NULL) is done by the unbind). Returns 0 when nothing was done (the caller then runs the chain). */
int sa2v_d3d9_nce_draw_direct(const void *cdv, uint32_t decl_addr, int set_decl) {
    FJ_FOREIGN(0);
    const sa2v_cpk_draw *cd = (const sa2v_cpk_draw *)cdv;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped) return 0;
    if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
    if (__builtin_expect(sa2v_d2_mode != 0 && sa2v_dlo_pend != 0 && !sa2v_d1_cap && !sa2v_d3d9_lbk_tap && !sa2v_fe_cap.on && !sa2v_fr_anim_cur, 0)) {
        extern int sa2v_rv2_mode __attribute__((weak));
        if (!(&sa2v_rv2_mode != NULL && sa2v_rv2_mode != 0) && d2_draw(d, cd)) return 1;
    }
    return nce_draw_static(d, cd);
}
/* ---- D1 (docs/NATIVE_S2.md section 11; sa2v_nce.c "D1"): the material slots of the front end's state as one block. A replayed emitter instance puts the block its
 * model's first instance of the frame was drawn with, draws the static strips and puts the previous values back, so the guest's render caches (untouched) still
 * describe the front end. Not in the block: the dl_obj matrix registers (VS c0-3 / c12-15, PS c100-103: per instance, flushed by the draw), streams / indices
 * (the static draw binds them), targets, viewport. */
int sa2v_d1_cap; void (*sa2v_d1_cap_fn)(void);
void sa2v_d3d9_d1_get(sa2v_d1_slots *o) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    memcpy(o->rs, s->rs, sizeof o->rs);
    for (unsigned t = 0; t < D1_ST; t++) { o->tex[t] = s->tex[t]; memcpy(o->ss[t], s->ss[t], sizeof o->ss[t]); }
    o->decl = s->decl; o->vs = s->vs; o->ps = s->ps; o->pad = 0;
    memcpy(o->va, s->vsf[D1_VA], sizeof o->va); memcpy(o->vb, s->vsf[D1_VB], sizeof o->vb); memcpy(o->pf, s->psf[0], sizeof o->pf); memcpy(o->pg, s->psf[D1_PG], sizeof o->pg);
}
/* s.14: a row write that CHANGES a value is a constant write like any other: rq_const's per-register generation and the l730 window version move with it (while a replay
 * only put what was already there, rounds 1-3, neither could matter). pm (may be NULL) = words a put leaves alone (pass-through words of a memo record). */
static inline __attribute__((always_inline)) int d3d9_ne16(const void *a, const void *b) {
    uint64_t a0, a1, b0, b1;
    memcpy(&a0, a, 8); memcpy(&a1, (const uint8_t *)a + 8, 8);
    memcpy(&b0, b, 8); memcpy(&b1, (const uint8_t *)b + 8, 8);
    return ((a0 ^ b0) | (a1 ^ b1)) != 0;
}
static inline __attribute__((always_inline)) int d3d9_ne_u64(const void *a, const void *b, unsigned n64) {
    const uint8_t *pa = (const uint8_t *)a, *pb = (const uint8_t *)b;
    for (unsigned i = 0; i < n64; i++) {
        uint64_t x, y; memcpy(&x, pa + 8u * i, 8); memcpy(&y, pb + 8u * i, 8);
        if (x != y) return 1;
    }
    return 0;
}
static inline uint32_t d1_rows(sa2v_d3d9 *d, int ps, unsigned first, const float (*src)[4], const float (*skp)[4], unsigned n) {
    float (*dst)[4] = ps ? d->st.psf : d->st.vsf; uint32_t *dirty = ps ? d->st.psf_dirty : d->st.vsf_dirty, *cg = d->cgen[ps];
    uint32_t any = 0;
    for (unsigned i = 0; i < n; i++) if (__builtin_expect(d3d9_ne16(dst[first + i], src[i]), 0)) {
        const unsigned r = first + i;
        if (skp) { uint32_t a[4], b[4], m[4], ch = 0; memcpy(a, dst[r], 16); memcpy(b, src[i], 16); memcpy(m, skp[i], 16);
                  for (unsigned l = 0; l < 4; l++) if (a[l] != b[l] && !m[l]) { a[l] = b[l]; ch = 1; }
                  if (!ch) continue; memcpy(dst[r], a, 16); }
        else memcpy(dst[r], src[i], 16);
        dirty[r >> 5] |= 1u << (r & 31u); any = 1; cg[r]++;
        if (!ps && NCE_LREG(r)) sa2v_d3d9_nce_lver++;
    }
    return any;
}
void sa2v_d3d9_d1_putm(const sa2v_d1_slots *in, const sa2v_d1_slots *skp) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    PMF(d, PMR_STATE);
    if (d3d9_ne_u64(s->rs, in->rs, sizeof in->rs / 8u)) {
        uint32_t ch = 0;
        for (unsigned i = 0; i < D1_RS; i++) if (s->rs[i] != in->rs[i] && !(skp && skp->rs[i])) { s->rs[i] = in->rs[i]; s->rs_dirty[i >> 5] |= 1u << (i & 31u); ch = 1; }
        if (ch) s->dirty |= SA2V_DIRTY_RS;
    }
    for (unsigned t = 0; t < D1_ST; t++) {
        if (s->tex[t] != in->tex[t] && !(skp && skp->tex[t])) { bind_swap_fp(d, &s->tex[t], in->tex[t], FP_TEX); s->tex_dirty |= (uint16_t)(1u << t); s->dirty |= SA2V_DIRTY_TEXTURES; }
        if (d3d9_ne_u64(s->ss[t], in->ss[t], sizeof in->ss[t] / 8u)) {
            uint32_t ch = 0;
            for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (s->ss[t][k] != in->ss[t][k] && !(skp && skp->ss[t][k])) { s->ss[t][k] = in->ss[t][k]; s->ss_dirty[t] |= (uint16_t)(1u << k); ch = 1; }
            if (ch) s->dirty |= SA2V_DIRTY_SAMPLERS;
        }
    }
    if (s->decl != in->decl && !(skp && skp->decl)) { bind_swap_fp(d, &s->decl, in->decl, FP_DECL); s->dirty |= SA2V_DIRTY_DECL; }
    if (s->vs != in->vs && !(skp && skp->vs)) { bind_swap_u(d, &s->vs, in->vs); s->dirty |= SA2V_DIRTY_VS; }
    if (s->ps != in->ps && !(skp && skp->ps)) { bind_swap_u(d, &s->ps, in->ps); s->dirty |= SA2V_DIRTY_PS; }
    if (d1_rows(d, 0, D1_VA, in->va, skp ? skp->va : NULL, D1_VAN) | d1_rows(d, 0, D1_VB, in->vb, skp ? skp->vb : NULL, D1_VBN)) s->dirty |= SA2V_DIRTY_VSF;
    if (d1_rows(d, 1, 0, in->pf, skp ? skp->pf : NULL, D1_PN) | d1_rows(d, 1, D1_PG, in->pg, skp ? skp->pg : NULL, D1_PGN)) s->dirty |= SA2V_DIRTY_PSF;
}
void sa2v_d3d9_d1_put(const sa2v_d1_slots *in) { sa2v_d3d9_d1_putm(in, NULL); }
/* s.14 (in-place compare): 1 = every material slot of the live front end equals x, except words whose cm word is non-zero. No copy of the 4 KB block. */
static inline uint32_t d1_cmpw(const void *live, const void *x, const void *m, unsigned nw) {
    const uint32_t *a = (const uint32_t *)live, *b = (const uint32_t *)x, *c = (const uint32_t *)m; uint32_t r = 0;
    for (unsigned i = 0; i < nw; i++) r |= (a[i] ^ b[i]) & ~c[i];
    return r;
}
int sa2v_d3d9_d1_same(const sa2v_d1_slots *x, const sa2v_d1_slots *cm) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    uint32_t r = d1_cmpw(s->rs, x->rs, cm->rs, D1_RS);
    for (unsigned t = 0; t < D1_ST; t++) { r |= (s->tex[t] ^ x->tex[t]) & ~cm->tex[t]; r |= d1_cmpw(s->ss[t], x->ss[t], cm->ss[t], 16u); }
    r |= ((s->decl ^ x->decl) & ~cm->decl) | ((s->vs ^ x->vs) & ~cm->vs) | ((s->ps ^ x->ps) & ~cm->ps);
    if (r) return 0;
    r = d1_cmpw(s->vsf[D1_VA], x->va, cm->va, D1_VAN * 4u) | d1_cmpw(s->vsf[D1_VB], x->vb, cm->vb, D1_VBN * 4u) | d1_cmpw(s->psf[0], x->pf, cm->pf, D1_PN * 4u) | d1_cmpw(s->psf[D1_PG], x->pg, cm->pg, D1_PGN * 4u);
    return !r;
}
/* s.14c (sparse records): the slots as one array of D1 words (the order of sa2v_d1_slots). d1_diff: bit w of bits[] = live word w differs from ref's; d1_getw: one live word;
 * d1_putw: store (word, value) pairs with the setters' bookkeeping (dirty masks, bind refcounts, rq_const generations, l730 version). A replay then touches a few hundred bytes of
 * its record instead of 12-16 KB (Vita: the block compare + block put made a replay ~80 us slower than the stock walker, cold DRAM lines). */
#define D1W_TEX (__builtin_offsetof(sa2v_d1_slots, tex) / 4u)
#define D1W_SS  (__builtin_offsetof(sa2v_d1_slots, ss) / 4u)
#define D1W_DECL (__builtin_offsetof(sa2v_d1_slots, decl) / 4u)
#define D1W_VA  (__builtin_offsetof(sa2v_d1_slots, va) / 4u)
#define D1W_VB  (__builtin_offsetof(sa2v_d1_slots, vb) / 4u)
#define D1W_PF  (__builtin_offsetof(sa2v_d1_slots, pf) / 4u)
#define D1W_PG  (__builtin_offsetof(sa2v_d1_slots, pg) / 4u)
#define D1W_N   (sizeof(sa2v_d1_slots) / 4u)
static inline void d1_diffw(const void *live, const void *ref, unsigned nw, unsigned w0, uint32_t *bits) {
    const uint32_t *a = (const uint32_t *)live, *b = (const uint32_t *)ref;
    for (unsigned i = 0; i < nw; i++) if (__builtin_expect(a[i] != b[i], 0)) bits[(w0 + i) >> 5] |= 1u << ((w0 + i) & 31u);
}
void sa2v_d3d9_d1_diff(const sa2v_d1_slots *r, uint32_t *bits) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    memset(bits, 0, ((D1W_N + 31u) / 32u) * 4u);
    d1_diffw(s->rs, r->rs, D1_RS, 0, bits);
    for (unsigned t = 0; t < D1_ST; t++) { if (s->tex[t] != r->tex[t]) bits[(D1W_TEX + t) >> 5] |= 1u << ((D1W_TEX + t) & 31u); d1_diffw(s->ss[t], r->ss[t], 16u, D1W_SS + 16u * t, bits); }
    if (s->decl != r->decl) bits[D1W_DECL >> 5] |= 1u << (D1W_DECL & 31u);
    if (s->vs != r->vs) bits[(D1W_DECL + 1u) >> 5] |= 1u << ((D1W_DECL + 1u) & 31u);
    if (s->ps != r->ps) bits[(D1W_DECL + 2u) >> 5] |= 1u << ((D1W_DECL + 2u) & 31u);
    d1_diffw(s->vsf[D1_VA], r->va, D1_VAN * 4u, D1W_VA, bits); d1_diffw(s->vsf[D1_VB], r->vb, D1_VBN * 4u, D1W_VB, bits);
    d1_diffw(s->psf[0], r->pf, D1_PN * 4u, D1W_PF, bits); d1_diffw(s->psf[D1_PG], r->pg, D1_PGN * 4u, D1W_PG, bits);
}
/* s.14d: bring bits[] (= live word differs from ref's, as d1_diff computes) up to date for the slots written since the last call: the sticky masks + the masks not yet cleared */
uint32_t sa2v_d1_dbw[4];   /* work counters: dbupd calls, word bits recomputed, registers visited, render states visited */
#if defined(__arm__)
#define D1B_CNT1() ((void)0)
#define D1B_CNT2() ((void)0)
#else
#define D1B_CNT1() (sa2v_d1_dbw[1]++)
#define D1B_CNT2() (sa2v_d1_dbw[2]++)
#endif
#define D1B(w, ne) do { D1B_CNT1(); const unsigned w_ = (w); if (ne) bits[w_ >> 5] |= 1u << (w_ & 31u); else bits[w_ >> 5] &= ~(1u << (w_ & 31u)); } while (0)
static inline void d1_dbreg(const float (*live)[4], const float (*rf)[4], unsigned r0, unsigned n, unsigned w0, uint32_t m, unsigned mbase, uint32_t *bits) {
    while (m) { const unsigned b = (unsigned)__builtin_ctz(m), r = mbase + b; m &= m - 1u;
        D1B_CNT2();
        if (r < r0 || r >= r0 + n) continue;
        uint32_t a[4], c[4]; memcpy(a, live[r], 16); memcpy(c, rf[r - r0], 16);
        for (unsigned l = 0; l < 4; l++) D1B(w0 + 4u * (r - r0) + l, a[l] != c[l]); }
}
void sa2v_d3d9_d1_dbupd(const sa2v_d1_slots *rf, uint32_t *bits) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    sa2v_d3d9_d1_acc(s);   /* (the pending masks join the sticky set; they are seen again after their draw: harmless) */
    sa2v_d1_dbw[0]++;
    const uint32_t c = d1_acc.cat;
    if (c & SA2V_DIRTY_RS) for (unsigned i = 0; i < 7; i++) { uint32_t m = d1_acc.rs[i]; d1_acc.rs[i] = 0; while (m) { const unsigned k = 32u * i + (unsigned)__builtin_ctz(m); m &= m - 1u; if (k < D1_RS) D1B(k, s->rs[k] != rf->rs[k]); } }
    if (c & SA2V_DIRTY_SAMPLERS) for (unsigned t = 0; t < D1_ST; t++) { uint32_t m = d1_acc.ss[t]; d1_acc.ss[t] = 0; while (m) { const unsigned k = (unsigned)__builtin_ctz(m); m &= m - 1u; D1B(D1W_SS + 16u * t + k, s->ss[t][k] != rf->ss[t][k]); } }
    if (c & SA2V_DIRTY_TEXTURES) { for (unsigned t = 0; t < D1_ST; t++) if (d1_acc.tex >> t & 1u) D1B(D1W_TEX + t, s->tex[t] != rf->tex[t]); d1_acc.tex = 0; }
    if (c & (SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS)) { D1B(D1W_DECL, s->decl != rf->decl); D1B(D1W_DECL + 1u, s->vs != rf->vs); D1B(D1W_DECL + 2u, s->ps != rf->ps); }
    if (c & SA2V_DIRTY_VSF) for (unsigned i = 0; i < 6; i++) { const uint32_t m = d1_acc.vsf[i]; d1_acc.vsf[i] = 0; if (!m) continue;
        d1_dbreg(s->vsf, rf->va, D1_VA, D1_VAN, D1W_VA, m, 32u * i, bits); d1_dbreg(s->vsf, rf->vb, D1_VB, D1_VBN, D1W_VB, m, 32u * i, bits); }
    if (c & SA2V_DIRTY_PSF) { uint32_t m = d1_acc.psf[0]; d1_acc.psf[0] = 0; if (m) d1_dbreg(s->psf, rf->pf, 0, D1_PN, D1W_PF, m, 0, bits);
        m = d1_acc.psf[5]; d1_acc.psf[5] = 0; if (m) d1_dbreg(s->psf, rf->pg, D1_PG, D1_PGN, D1W_PG, m, 160u, bits); }
    d1_acc.cat = 0;
}
void sa2v_d3d9_d1_dbreset(void) { memset(&d1_acc, 0, sizeof d1_acc); }
uint32_t sa2v_ar_db_gen;
void sa2v_d3d9_ar_dbupd(const sa2v_d1_slots *rf, uint32_t *bits) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    /* Wave 21B: skip O(B^2) sticky s->dirty re-scan when only ar_v2_batch/d1_putw touched state since prev bone! */
    if (s->dirty && ar_non_ar_gen != ar_v2_gen) sa2v_d3d9_ar_acc(s);
    const uint32_t c = ar_acc.cat;
    if (!c) return;
    sa2v_ar_db_gen++;
    if (c & SA2V_DIRTY_RS) for (unsigned i = 0; i < 7; i++) { uint32_t m = ar_acc.rs[i]; ar_acc.rs[i] = 0; while (m) { const unsigned k = 32u * i + (unsigned)__builtin_ctz(m); m &= m - 1u; if (k < D1_RS) D1B(k, s->rs[k] != rf->rs[k]); } }
    if (c & SA2V_DIRTY_SAMPLERS) for (unsigned t = 0; t < D1_ST; t++) { uint32_t m = ar_acc.ss[t]; ar_acc.ss[t] = 0; while (m) { const unsigned k = (unsigned)__builtin_ctz(m); m &= m - 1u; D1B(D1W_SS + 16u * t + k, s->ss[t][k] != rf->ss[t][k]); } }
    if (c & SA2V_DIRTY_TEXTURES) { for (unsigned t = 0; t < D1_ST; t++) if (ar_acc.tex >> t & 1u) D1B(D1W_TEX + t, s->tex[t] != rf->tex[t]); ar_acc.tex = 0; }
    if (c & (SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS)) { D1B(D1W_DECL, s->decl != rf->decl); D1B(D1W_DECL + 1u, s->vs != rf->vs); D1B(D1W_DECL + 2u, s->ps != rf->ps); }
    if (c & SA2V_DIRTY_VSF) {
        const uint32_t m0 = ar_acc.vsf[0]; ar_acc.vsf[0] = 0;
        if (m0 & 0x00000FF0u) d1_dbreg(s->vsf, rf->va, D1_VA, D1_VAN, D1W_VA, m0 & 0x00000FF0u, 0u, bits);
        if (m0 & 0xFFFF0000u) d1_dbreg(s->vsf, rf->vb, D1_VB, D1_VBN, D1W_VB, m0 & 0xFFFF0000u, 0u, bits);
        for (unsigned i = 1; i < 6; i++) {
            const uint32_t m = ar_acc.vsf[i]; ar_acc.vsf[i] = 0;
            if (m) d1_dbreg(s->vsf, rf->vb, D1_VB, D1_VBN, D1W_VB, (i == 5u) ? (m & 0x0000000Fu) : m, 32u * i, bits);
        }
    }
    if (c & SA2V_DIRTY_PSF) { uint32_t m = ar_acc.psf[0]; ar_acc.psf[0] = 0; if (m) d1_dbreg(s->psf, rf->pf, 0, D1_PN, D1W_PF, m, 0, bits);
        m = ar_acc.psf[5]; ar_acc.psf[5] = 0; if (m) d1_dbreg(s->psf, rf->pg, D1_PG, D1_PGN, D1W_PG, m, 160u, bits); }
    ar_acc.cat = 0;
}
void sa2v_d3d9_ar_dbreset(void) { memset(&ar_acc, 0, sizeof ar_acc); ar_v2_gen = ar_non_ar_gen - 1u; }
/* Wave 14: pre-resolved byte-offset lookup table for D1/ANIMRP slot words (eliminates 8-way branch ladder in d1_eqw/d1_putw) */
enum { D1K_RS = 0, D1K_TEX = 1, D1K_SS = 2, D1K_DECL = 3, D1K_VS = 4, D1K_PS = 5, D1K_VSF = 6, D1K_PSF = 7, D1K_NONE = 8 };
typedef struct { uint16_t st_off; uint8_t kind, reg; } d1_wmap_t;
static d1_wmap_t s_d1_wmap[D1W_N];
static int s_d1_wmap_ok;
static void d1_wmap_init(void) {
    if (__builtin_expect(s_d1_wmap_ok, 1)) return;
    for (unsigned w = 0; w < D1W_N; w++) {
        d1_wmap_t e = { 0, D1K_NONE, 0 };
        if (w < D1W_TEX) { e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, rs) + 4u * w); e.kind = D1K_RS; e.reg = (uint8_t)w; }
        else if (w < D1W_SS) { const unsigned t = w - D1W_TEX; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, tex) + 4u * t); e.kind = D1K_TEX; e.reg = (uint8_t)t; }
        else if (w < D1W_DECL) { const unsigned t = (w - D1W_SS) >> 4, k = (w - D1W_SS) & 15u; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, ss) + 4u * (16u * t + k)); e.kind = k ? D1K_SS : D1K_NONE; e.reg = (uint8_t)((t << 4) | k); }
        else if (w < D1W_VA) {
            if (w == D1W_DECL) { e.st_off = (uint16_t)__builtin_offsetof(sa2v_gfx_state, decl); e.kind = D1K_DECL; }
            else if (w == D1W_DECL + 1u) { e.st_off = (uint16_t)__builtin_offsetof(sa2v_gfx_state, vs); e.kind = D1K_VS; }
            else if (w == D1W_DECL + 2u) { e.st_off = (uint16_t)__builtin_offsetof(sa2v_gfx_state, ps); e.kind = D1K_PS; }
        } else if (w < D1W_VB) { const unsigned r = D1_VA + ((w - D1W_VA) >> 2), l = (w - D1W_VA) & 3u; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, vsf) + 16u * r + 4u * l); e.kind = D1K_VSF; e.reg = (uint8_t)r; }
        else if (w < D1W_PF) { const unsigned r = D1_VB + ((w - D1W_VB) >> 2), l = (w - D1W_VB) & 3u; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, vsf) + 16u * r + 4u * l); e.kind = D1K_VSF; e.reg = (uint8_t)r; }
        else if (w < D1W_PG) { const unsigned r = (w - D1W_PF) >> 2, l = (w - D1W_PF) & 3u; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, psf) + 16u * r + 4u * l); e.kind = D1K_PSF; e.reg = (uint8_t)r; }
        else { const unsigned r = D1_PG + ((w - D1W_PG) >> 2), l = (w - D1W_PG) & 3u; e.st_off = (uint16_t)(__builtin_offsetof(sa2v_gfx_state, psf) + 16u * r + 4u * l); e.kind = D1K_PSF; e.reg = (uint8_t)r; }
        s_d1_wmap[w] = e;
    }
    s_d1_wmap_ok = 1;
}
int sa2v_d3d9_d1_eqw(const uint16_t *idx, const uint32_t *val, unsigned n) {
    if (__builtin_expect(!s_d1_wmap_ok, 0)) d1_wmap_init();
    const uint8_t *sb = (const uint8_t *)&sa2v_d3d9_nce_dev->st;
    for (unsigned i = 0; i < n; i++) {
        const d1_wmap_t m = s_d1_wmap[idx[i]];
        uint32_t cur = 0u;
        if (__builtin_expect(m.kind != D1K_NONE, 1)) memcpy(&cur, sb + m.st_off, 4);
        if (cur != val[i]) return 0;
    }
    return 1;
}
uint32_t sa2v_d3d9_d1_getw(unsigned w) {
    if (__builtin_expect(!s_d1_wmap_ok, 0)) d1_wmap_init();
    const d1_wmap_t m = s_d1_wmap[w];
    if (m.kind == D1K_NONE) return 0u;
    uint32_t v; memcpy(&v, (const uint8_t *)&sa2v_d3d9_nce_dev->st + m.st_off, 4);
    return v;
}
__attribute__((hot))
void sa2v_d3d9_d1_putw(const uint16_t *idx, const uint32_t *val, unsigned n) {
    if (!n) return;
    if (__builtin_expect(!s_d1_wmap_ok, 0)) d1_wmap_init();
    typedef uint32_t __attribute__((may_alias, aligned(4))) d1_u32a;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    uint8_t *const sb = (uint8_t *)s;
    const int was_v2 = (ar_non_ar_gen == ar_v2_gen);
    const int acc_on = sa2v_ar_acc_on;
    int pmf_done = 0;
    uint32_t dirty_add = 0u;
    for (unsigned i = 0; i < n; i++) {
        const d1_wmap_t m = s_d1_wmap[idx[i]];
        const uint32_t v = val[i];
        if (__builtin_expect(m.kind == D1K_NONE, 0)) continue;
        d1_u32a *const wp = (d1_u32a *)(void *)(sb + m.st_off);
        if (*wp == v) continue;
        if (!pmf_done) { PMF(d, PMR_STATE); pmf_done = 1; }
        switch (m.kind) {
        case D1K_RS:
            *wp = v;
            s->rs_dirty[m.reg >> 5] |= 1u << (m.reg & 31u);
            dirty_add |= SA2V_DIRTY_RS;
            if (__builtin_expect(acc_on, 0)) ar_acc.rs[m.reg >> 5] |= 1u << (m.reg & 31u);
            break;
        case D1K_VSF:
            *wp = v;
            s->vsf_dirty[m.reg >> 5] |= 1u << (m.reg & 31u);
            dirty_add |= SA2V_DIRTY_VSF;
            if (__builtin_expect(acc_on, 0)) ar_acc.vsf[m.reg >> 5] |= 1u << (m.reg & 31u);
            if (NCE_LREG(m.reg)) sa2v_d3d9_nce_lver++;
            d->cgen[0][m.reg]++;
            break;
        case D1K_PSF:
            *wp = v;
            s->psf_dirty[m.reg >> 5] |= 1u << (m.reg & 31u);
            dirty_add |= SA2V_DIRTY_PSF;
            if (__builtin_expect(acc_on, 0)) ar_acc.psf[m.reg >> 5] |= 1u << (m.reg & 31u);
            d->cgen[1][m.reg]++;
            break;
        case D1K_SS: {
            const unsigned t = m.reg >> 4, k = m.reg & 15u;
            *wp = v;
            s->ss_dirty[t] |= (uint16_t)(1u << k);
            dirty_add |= SA2V_DIRTY_SAMPLERS;
            if (__builtin_expect(acc_on, 0)) ar_acc.ss[t] |= (uint16_t)(1u << k);
            break;
        }
        case D1K_TEX:
            bind_swap_fp(d, &s->tex[m.reg], v, FP_TEX);
            s->tex_dirty |= (uint16_t)(1u << m.reg);
            dirty_add |= SA2V_DIRTY_TEXTURES;
            if (__builtin_expect(acc_on, 0)) ar_acc.tex |= (uint16_t)(1u << m.reg);
            break;
        case D1K_DECL:
            bind_swap_fp(d, &s->decl, v, FP_DECL);
            dirty_add |= SA2V_DIRTY_DECL;
            break;
        case D1K_VS:
            bind_swap_u(d, &s->vs, v);
            dirty_add |= SA2V_DIRTY_VS;
            break;
        case D1K_PS:
            bind_swap_u(d, &s->ps, v);
            dirty_add |= SA2V_DIRTY_PS;
            break;
        }
    }
    if (dirty_add) {
        s->dirty |= dirty_add;
        if (__builtin_expect(acc_on, 0)) ar_acc.cat |= dirty_add;
    }
    if (was_v2 && pmf_done) ar_v2_gen = ar_non_ar_gen;
}
/* s.14: 1 = no material slot has been written with a new value since the last draw (every writer sets the dirty masks, only a draw clears them) */
int sa2v_d3d9_d1_clean(void) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    if (s->dirty & (SA2V_DIRTY_RS | SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS)) return 0;
    return !((s->vsf_dirty[0] & ~0xF00Fu) | s->vsf_dirty[1] | s->vsf_dirty[2] | s->vsf_dirty[3] | s->vsf_dirty[4] | (s->vsf_dirty[5] & 0xFu) | s->psf_dirty[0] | (s->psf_dirty[5] & 0xFu));
}
int sa2v_d3d9_d1_ok(uint32_t blk, uint32_t *vs, uint32_t *ps, uint32_t *gen) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || blk >= NCE_MAXBLK || !nce_blk[blk].vb || !nce_blk[blk].ib) return 0;
    *vs = d->st.vs; *ps = d->st.ps; *gen = d->res_gen;
    return 1;
}
/* ---- D2 (docs/NATIVE_S2.md s.15; run.cfg d2=0/1/2, host env SA2V_D2): the draw of a D1 replay strip as an instance item in the submission thread's ring.
 * Core 0 keeps: the particle-merge close, the state delta of the front end as it is (the put already happened), clear_dirty, and the state the stock draw
 * leaves (stream 0 unbound + dirty, indices dirty when the block's differ). It does NOT run the dl_obj flush (transpose / inverse / three uploads), bind
 * the block's buffers or encode those: the item carries the matrix and the submission thread does it on its copy (sa2v_gfx_inst_expand).
 * Invariant: after an item with a matrix the worker's 12 matrix registers differ from the front end's (which lag; the upload stays pending on core 0), so
 * those 12 are marked dirty here until a main record's delta carries them; an item's own delta leaves them out (the item overwrites all 12).
 * Their write generations (rq_const) are bumped as the flush would have (all 12: a superset of the changed ones, so no memo can skip an upload stock makes).
 * 2 = verify: the item goes out flagged, the stock draw follows, the worker compares its expansion with the stock record (sa2v_gfx_inst_n[4..7]). */
int sa2v_d2_mode, sa2v_d2_mut;
__attribute__((weak)) int sa2v_native_ui_drawing = 0;
uint32_t sa2v_d2_n[8];   /* 0 items, 1 with a matrix, 2 fallback-matrix records, 3 inline: backend refused / none, 4 inline: pending upload not takeable, 5 inline: no block / capture, 6 verify items, 7 particle batches closed */
int (*sa2v_dlo_take_fn)(uint32_t *m, uint32_t *fbm, int peek);
uint32_t sa2v_dlo_take_n[4];   /* sa2v_dlobj.c counts here: taken, fallback matrix changes, refused, late flushes of a taken upload */
static inline uint32_t d3d9_ps_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int d3d9_ps_no_c100(sa2v_d3d9 *d, uint32_t ps_id) {
    if (!ps_id || ps_id > d->com->nobjs) return 0;
    const sa2v_d3d_res *r = RES(&d->com->objs[ps_id - 1u]);
    static struct { uint32_t id, store; uint8_t ok; } pc[16];
    static unsigned rr;
    for (unsigned i = 0; i < 16u; i++) if (pc[i].id == ps_id && pc[i].store == r->store) return pc[i].ok;
    uint8_t ok = 0u;
    if (r->kind == SA2V_T_PS && r->store && r->aux >= 8u) {
        const uint8_t *b = d->rt->mem + r->store;
        const uint32_t nt = r->aux / 4u, ver = d3d9_ps_u32(b) & 0xFFFFu;
        if (((ver >> 8) & 0xFFu) >= 2u) {
            const int sm3 = ((ver >> 8) & 0xFFu) >= 3u;
            ok = 1u;
            for (uint32_t i = 1u; i < nt && ok; ) {
                const uint32_t t = d3d9_ps_u32(b + 4u * i), op = t & 0xFFFFu; i++;
                if (op == 0xFFFFu) break;
                if (op == 0xFFFEu) { i += (t >> 16) & 0x7FFFu; continue; }
                const uint32_t len = (t >> 24) & 0xFu;
                if (op == 81u || op == 31u) { i += len; continue; }
                const uint32_t end = i + len;
                while (i < end && i < nt) {
                    const uint32_t p = d3d9_ps_u32(b + 4u * i); i++;
                    const uint32_t rt = ((p >> 28) & 7u) | ((p >> 8) & 0x18u), rn = p & 0x7FFu;
                    const int relp = (int)((p >> 13) & 1u);
                    if (relp && sm3) i++;
                    if (rt == 2u && (relp || (rn >= 100u && rn <= 103u))) { ok = 0u; break; }
                }
                i = end;
            }
        }
    }
    pc[rr & 15u].id = ps_id; pc[rr & 15u].store = r->store; pc[rr & 15u].ok = ok; rr++;
    return ok;
}
static __attribute__((noinline)) int d2_draw(sa2v_d3d9 *d, const sa2v_cpk_draw *cd) {
    const uint32_t bk = cd->gpu - 1u;
    if (bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib || sa2v_d1_cap || sa2v_d3d9_lbk_tap) { sa2v_d2_n[5]++; return 0; }
    if (!d->be.draw_inst || !d->be.draw_inst(d->be.ctx, NULL, NULL)) { sa2v_d2_n[3]++; return 0; }
    const int verify = sa2v_d2_mode == 2;
    sa2v_gfx_inst it; uint32_t fbm[16];
    const int tk = sa2v_dlo_pend ? (sa2v_dlo_take_fn ? sa2v_dlo_take_fn(it.m, fbm, verify) : -1) : 0;
    if (tk < 0) { sa2v_d2_n[4]++; return 0; }
    if (tk & 4) { sa2v_gfx_inst f; memset(&f, 0, sizeof f); f.flags = SA2V_INST_FB; memcpy(f.m, fbm, 64); d->be.draw_inst(d->be.ctx, NULL, &f); sa2v_d2_n[2]++; }
    it.flags = (tk & 1 ? SA2V_INST_MTX : 0u) | (tk & 2 ? SA2V_INST_P24 : 0u) | (verify ? SA2V_INST_VERIFY : 0u);
    if ((tk & 1) && !verify && d3d9_ps_no_c100(d, d->st.ps)) it.flags |= SA2V_INST_NO_PS100;
    if (!(tk & 1)) memset(it.m, 0, sizeof it.m);
    it.vb = nce_blk[bk].vb; it.ib = nce_blk[bk].ib; it.stride = cd->stride ? cd->stride : 24u;
    it.base_vertex = cd->gbase; it.vertices = cd->nvtx; it.start_index = cd->gstart; it.prim_count = cd->prim_count;
    if (__builtin_expect(sa2v_d2_mut >= 7, 0)) { if (sa2v_d2_mut == 7) it.start_index++; else if (sa2v_d2_mut == 8 && (tk & 1)) it.m[5] ^= 1u; }   /* host mutants: a wrong descriptor / matrix bit */
    if (verify) { d->be.draw_inst(d->be.ctx, NULL, &it); sa2v_d2_n[6]++; return 0; }   /* the stock draw follows */
    sa2v_gfx_state *s = &d->st;
    if (pm.n) { sa2v_d2_n[7]++; PMF(d, PMR_STATE); }
    if (tk & 1) { d3d9_strip_inst_dirty(s); }   /* the item overwrites all 12: their (lagging) front-end values stay out of its delta */
    RV2I_CARRY(d);
    d->be.draw_inst(d->be.ctx, s, &it);
    ar_non_ar_gen++;
    d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++; sa2v_d2_n[0]++;
    clear_dirty(d);
    /* Restore stream 0 unbound on Core 0 without dirtying STREAMS/INDICES (Core 2 R_DRAW_INST restores them too) */
    if (s->stream[0].vb) bind_swap_u(d, &s->stream[0].vb, 0);
    s->stream[0].offset = 0; s->stream[0].stride = 0;
    if (sa2v_d2_mut == 6) { /* mutant 6 kept for host tests */ }
    if (tk & 1) {
        sa2v_d2_n[1]++;
        if (sa2v_d2_mut != 3) { s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF; }
        if (sa2v_d2_mut != 5) for (uint32_t i = 0; i < 4; i++) { d->cgen[0][i]++; d->cgen[0][12u + i]++; d->cgen[1][100u + i]++; }
    }
    return 1;
}
/* ---- rv2i (docs/RV2_STAGE1.md "rv2i"; sa2v_nce.c "rv2i"): a served strip whose DRAW is deferred into a group (the front end puts and the guest stores of
 * the serve happen as always). sa2v_d3d9_rv2i_take: once a serve, the pending dl_obj upload's matrix as a group instance (d2_draw's take): 0 = not
 * deferrable (no takeable matrix: the serve draws as before), else 1 | 4 when the fallback matrix changed (*fbm: the caller flushes its groups, then
 * sa2v_d3d9_rv2i_fb records it). sa2v_d3d9_rv2i_strip: per strip, what the deferred draw would have left in the front end (d2_draw minus the record
 * and clear_dirty: the state changes stay marked for the next record). sa2v_d3d9_rv2i_emit: the group's record with the front end as its state (the
 * caller put the strip's image + rows), then what n items would leave (stream 0 unbound, the 12 matrix registers marked). */
int sa2v_d3d9_rv2i_take(sa2v_gfx_ginst *gi, uint32_t fbm[16]) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !d->be.draw_grp || !d->be.draw_grp(d->be.ctx, NULL, NULL, NULL) || sa2v_d1_cap || sa2v_d3d9_lbk_tap || sa2v_d2_mode == 2 || !sa2v_dlo_pend || !sa2v_dlo_take_fn) return 0;
    const int tk = sa2v_dlo_take_fn(gi->m, fbm, 0);
    if (tk < 0 || !(tk & 1)) return 0;
    gi->flags = SA2V_INST_MTX | (tk & 2 ? SA2V_INST_P24 : 0u);
    return 1 | (tk & 4);
}
void sa2v_d3d9_rv2i_fb(const uint32_t fbm[16]) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_inst f; memset(&f, 0, sizeof f); f.flags = SA2V_INST_FB; memcpy(f.m, fbm, 64);
    d->be.draw_inst(d->be.ctx, NULL, &f); sa2v_d2_n[2]++;
}
uint32_t sa2v_rv2i_fe[4];   /* 0 deferred strips, 1 groups emitted, 2 instances emitted, 3 refused emits */
int sa2v_rv2i_nocarry;   /* host mutant / A-B: 1 = the old behaviour (marks stay live) */
void sa2v_d3d9_rv2i_strip(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    if (pm.n) PMF(d, PMR_STATE);
    if (s->dirty && !sa2v_rv2i_nocarry) {   /* rv2j fix 1: what the item would have sent waits in the carry (merged before the next record); clear_dirty folds the accumulators as after an item */
        sa2v_gfx_state *c = &rv2i_carry; const uint32_t k = s->dirty; c->dirty |= k;
        for (unsigned i = 0; i < SA2V_GFX_RS / 32u; i++) c->rs_dirty[i] |= s->rs_dirty[i];
        for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) c->ss_dirty[i] |= s->ss_dirty[i];
        c->tex_dirty |= s->tex_dirty; c->stream_dirty |= s->stream_dirty;
        for (unsigned i = 0; i < SA2V_GFX_VS_F / 32u; i++) c->vsf_dirty[i] |= s->vsf_dirty[i];
        for (unsigned i = 0; i < SA2V_GFX_PS_F / 32u; i++) c->psf_dirty[i] |= s->psf_dirty[i];
        c->vsi_dirty |= s->vsi_dirty; c->psi_dirty |= s->psi_dirty; c->vsb_dirty |= s->vsb_dirty; c->psb_dirty |= s->psb_dirty;
        sa2v_rv2i_carry_on = 1;
        clear_dirty(d);
    }
    d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++; sa2v_rv2i_fe[0]++;
    if (s->stream[0].vb) bind_swap_u(d, &s->stream[0].vb, 0);
    s->stream[0].offset = 0; s->stream[0].stride = 0; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
    s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
    for (uint32_t i = 0; i < 4; i++) { d->cgen[0][i]++; d->cgen[0][12u + i]++; d->cgen[1][100u + i]++; }
}
int sa2v_d3d9_rv2i_emit(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp, const sa2v_gfx_ginst *in, uint32_t n) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    if (blk >= NCE_MAXBLK || !nce_blk[blk].vb || !nce_blk[blk].ib || !n || n > SA2V_GRP_MAX) { sa2v_rv2i_fe[3]++; return 0; }
    sa2v_gfx_grp gh; memset(&gh, 0, sizeof gh);
    gh.vb = nce_blk[blk].vb; gh.ib = nce_blk[blk].ib; gh.stride = 24u; gh.base_vertex = gbase; gh.vertices = nvtx; gh.start_index = gstart; gh.prim_count = nexp - 2u; gh.n = n;
    if (pm.n) PMF(d, PMR_STATE);
    d3d9_strip_inst_dirty(s);
    RV2I_CARRY(d);
    if (!d->be.draw_grp(d->be.ctx, s, &gh, in)) { sa2v_rv2i_fe[3]++; s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF; return 0; }
    ar_non_ar_gen++;
    clear_dirty(d);
    if (s->stream[0].vb) bind_swap_u(d, &s->stream[0].vb, 0);
    s->stream[0].offset = 0; s->stream[0].stride = 0; s->stream_dirty |= 1u; s->dirty |= SA2V_DIRTY_STREAMS;
    if (s->indices != gh.ib) s->dirty |= SA2V_DIRTY_INDICES;
    s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
    for (uint32_t i = 0; i < 4; i++) { d->cgen[0][i]++; d->cgen[0][12u + i]++; d->cgen[1][100u + i]++; }
    sa2v_rv2i_fe[1]++; sa2v_rv2i_fe[2] += n;
    return 1;
}
int sa2v_d3d9_d2_line(char *b, int cap) {
    sa2v_gfx_inst q; memset(&q, 0, sizeof q); q.flags = SA2V_INST_STATS;   /* the worker's counters, through the backend (its file is not linked into every user of this one) */
    sa2v_d3d9 *const d = sa2v_d3d9_nce_dev;
    if (d && d->be.draw_inst) d->be.draw_inst(d->be.ctx, NULL, &q);
    const uint32_t *const gi = q.m, *const tn = sa2v_dlo_take_n;
    return snprintf(b, (size_t)cap, "D2 mode %d: items %u (matrix %u, fb %u) inline: be %u pend %u blk %u | pm closed %u | worker: drawn %u matrix %u fb %u | verify sent %u ok %u bad %u (kinds %x, unmatched %u) | take %u fbchg %u refused %u late %u",
                    sa2v_d2_mode, sa2v_d2_n[0], sa2v_d2_n[1], sa2v_d2_n[2], sa2v_d2_n[3], sa2v_d2_n[4], sa2v_d2_n[5], sa2v_d2_n[7], gi[0], gi[1], gi[2],
                    sa2v_d2_n[6], gi[4], gi[5], gi[6], gi[7], tn[0], tn[1], tn[2], tn[3]);
}
/* ---- renderer v2 Stage 1 (runtime/native/sa2v_nce.c "RV2 serve", docs/RV2_STAGE1.md). Word index w of sa2v_d1_slots viewed as uint32_t[1016]:
 * rs 0..209, tex 210..211, ss 212..243 (212 + 16 t + k), decl 244, vs 245, ps 246, pad 247, VS c4-11 248..279, VS c16-163 280..871, PS c0-31 872..999, PS c160-163 1000..1015.
 * sa2v_d3d9_rv2_take: wb |= every slot word written since the last take (the sticky set + the marks not yet consumed by a draw), then the sticky set starts over.
 * sa2v_d3d9_rv2_putw: store the words of `in` named by wb that differ from the live state, as the setters do (dirty marks, binding references, rq_const generations, l730 version). */
_Static_assert(__builtin_offsetof(sa2v_d1_slots, tex) == 210u * 4u && __builtin_offsetof(sa2v_d1_slots, ss) == 212u * 4u && __builtin_offsetof(sa2v_d1_slots, decl) == 244u * 4u && __builtin_offsetof(sa2v_d1_slots, va) == 248u * 4u &&
               __builtin_offsetof(sa2v_d1_slots, vb) == 280u * 4u && __builtin_offsetof(sa2v_d1_slots, pf) == 872u * 4u && __builtin_offsetof(sa2v_d1_slots, pg) == 1000u * 4u && sizeof(sa2v_d1_slots) == 1016u * 4u, "rv2 word map");
static inline void rv2_set4(uint32_t *wb, unsigned w) { wb[w >> 5] |= 0xFu << (w & 31u); }   /* (row words are 4-aligned: never straddle) */
static void rv2_regs(uint32_t *wb, const uint32_t *m, int ps) {
    for (unsigned q = 0; q < 6; q++) { uint32_t b = m[q]; while (b) { const unsigned r = q * 32u + (unsigned)__builtin_ctz(b); b &= b - 1u;
        if (!ps) { if (r >= 4u && r < 12u) rv2_set4(wb, 248u + 4u * (r - 4u)); else if (r >= 16u && r < 164u) rv2_set4(wb, 280u + 4u * (r - 16u)); }
        else { if (r < 32u) rv2_set4(wb, 872u + 4u * r); else if (r >= 160u && r < 164u) rv2_set4(wb, 1000u + 4u * (r - 160u)); } } }
}
int sa2v_d3d9_rv2_any(void) {   /* rv2g sizing: was any slot word written since the last take (take without consuming) */
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st; const uint32_t m = SA2V_DIRTY_RS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS;
    if ((rv2_acc.cat | s->dirty) & m) return 1;
    uint32_t wb[32] = { 0 };
    if (rv2_acc.cat & SA2V_DIRTY_VSF) rv2_regs(wb, rv2_acc.vsf, 0); if (rv2_acc.cat & SA2V_DIRTY_PSF) rv2_regs(wb, rv2_acc.psf, 1);
    if (s->dirty & SA2V_DIRTY_VSF) rv2_regs(wb, s->vsf_dirty, 0); if (s->dirty & SA2V_DIRTY_PSF) rv2_regs(wb, s->psf_dirty, 1);
    for (unsigned q = 0; q < 32; q++) if (wb[q]) return 1;
    return 0;
}
void sa2v_d3d9_rv2_take(uint32_t wb[32]) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t cat = pass ? s->dirty : rv2_acc.cat;
        if (!cat) continue;
        const uint32_t *rs = pass ? s->rs_dirty : rv2_acc.rs, *vs = pass ? s->vsf_dirty : rv2_acc.vsf, *ps = pass ? s->psf_dirty : rv2_acc.psf;
        const uint32_t ss0 = pass ? s->ss_dirty[0] : rv2_acc.ss[0], ss1 = pass ? s->ss_dirty[1] : rv2_acc.ss[1], tx = pass ? s->tex_dirty : rv2_acc.tex;
        if (cat & SA2V_DIRTY_RS) { for (unsigned i = 0; i < 6; i++) wb[i] |= rs[i]; wb[6] |= rs[6] & 0x3FFFFu; }
        if (cat & SA2V_DIRTY_TEXTURES) wb[6] |= (tx & 3u) << 18;
        if (cat & SA2V_DIRTY_SAMPLERS) { wb[6] |= (ss0 & 0xFFFu) << 20; wb[7] |= (ss0 >> 12) & 0xFu; wb[7] |= (ss1 & 0xFFFFu) << 4; }   /* 212 + k = word 6 bit 20 + k; 228 + k = word 7 bit 4 + k */
        if (cat & SA2V_DIRTY_DECL) wb[7] |= 1u << 20;
        if (cat & SA2V_DIRTY_VS) wb[7] |= 1u << 21;
        if (cat & SA2V_DIRTY_PS) wb[7] |= 1u << 22;
        if (cat & SA2V_DIRTY_VSF) rv2_regs(wb, vs, 0);
        if (cat & SA2V_DIRTY_PSF) rv2_regs(wb, ps, 1);
    }
    if (rv2_acc.cat) memset(&rv2_acc, 0, sizeof rv2_acc);
}
void sa2v_d3d9_rv2_clear(void) {
    if (rv2_acc.cat) memset(&rv2_acc, 0, sizeof rv2_acc);
}
int sa2v_d3d9_rv2_take_fast(uint32_t wb[32]) {
    const sa2v_gfx_state *s = &sa2v_d3d9_nce_dev->st;
    const uint32_t both = rv2_acc.cat | s->dirty;
    const uint32_t m = SA2V_DIRTY_RS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_DECL | SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
    if (!(both & m)) { if (rv2_acc.cat) memset(&rv2_acc, 0, sizeof rv2_acc); return 0; }
    memset(wb, 0, 128);
    sa2v_d3d9_rv2_take(wb);
    uint32_t any = 0; for (unsigned q = 0; q < 32; q++) any |= wb[q];
    return any != 0u;
}
static inline __attribute__((always_inline)) void rv2_put1(sa2v_d3d9 *d, sa2v_gfx_state *s, unsigned w, uint32_t v, uint32_t *any) {
    if (w < D1_RS) { if (s->rs[w] != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } s->rs[w] = v; s->rs_dirty[w >> 5] |= 1u << (w & 31u); s->dirty |= SA2V_DIRTY_RS; } }
    else if (w < 212u) { const unsigned t = w - 210u; if (s->tex[t] != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } bind_swap_fp(d, &s->tex[t], v, FP_TEX); s->tex_dirty |= (uint16_t)(1u << t); s->dirty |= SA2V_DIRTY_TEXTURES; } }
    else if (w < 244u) { const unsigned t = (w - 212u) >> 4, k = (w - 212u) & 15u; if (k && s->ss[t][k] != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } s->ss[t][k] = v; s->ss_dirty[t] |= (uint16_t)(1u << k); s->dirty |= SA2V_DIRTY_SAMPLERS; } }
    else if (w == 244u) { if (s->decl != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } bind_swap_fp(d, &s->decl, v, FP_DECL); s->dirty |= SA2V_DIRTY_DECL; } }
    else if (w == 245u) { if (s->vs != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } bind_swap_u(d, &s->vs, v); s->dirty |= SA2V_DIRTY_VS; } }
    else if (w == 246u) { if (s->ps != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } bind_swap_u(d, &s->ps, v); s->dirty |= SA2V_DIRTY_PS; } }
    else if (w >= 248u) {
        int ps; unsigned r; if (w < 280u) { ps = 0; r = 4u + (w - 248u) / 4u; } else if (w < 872u) { ps = 0; r = 16u + (w - 280u) / 4u; } else if (w < 1000u) { ps = 1; r = (w - 872u) / 4u; } else { ps = 1; r = 160u + (w - 1000u) / 4u; }
        uint32_t *dst = (uint32_t *)(void *)(ps ? s->psf[r] : s->vsf[r]); const unsigned l = w & 3u;
        if (dst[l] != v) { if (!*any) { PMF(d, PMR_STATE); *any = 1; } dst[l] = v; (ps ? s->psf_dirty : s->vsf_dirty)[r >> 5] |= 1u << (r & 31u); s->dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; d->cgen[ps][r]++; if (!ps && NCE_LREG(r)) sa2v_d3d9_nce_lver++; }
    }
}
__attribute__((hot))
uint32_t sa2v_d3d9_rv2_putw(const sa2v_d1_slots *in, const uint32_t wb[32]) {
    /* Wave 34B: section-split 4-lane nibble fast path (eliminates per-lane 11-way ladder, batches dirty/cgen/lver) */
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    const uint32_t *iw = (const uint32_t *)(const void *)in;
    uint32_t n = 0, any = 0, rs_any = 0, vsf_any = 0, psf_any = 0, lreg_chg = 0;
    for (unsigned q = 0; q < 6u; q++) {
        uint32_t b = wb[q];
        if (!b) continue;
        uint32_t ch = 0u;
        const unsigned base = q << 5;
        while (b) {
            const unsigned bit = (unsigned)__builtin_ctz(b); b &= b - 1u; n++;
            const unsigned w = base + bit;
            const uint32_t v = iw[w];
            if (s->rs[w] != v) { if (!any) { PMF(d, PMR_STATE); any = 1; } s->rs[w] = v; ch |= 1u << bit; }
        }
        if (ch) { s->rs_dirty[q] |= ch; rs_any = 1u; }
    }
    if (wb[6]) {
        uint32_t b = wb[6] & 0x3FFFFu;
        if (b) {
            uint32_t ch = 0u;
            while (b) {
                const unsigned bit = (unsigned)__builtin_ctz(b); b &= b - 1u; n++;
                const unsigned w = 192u + bit;
                const uint32_t v = iw[w];
                if (s->rs[w] != v) { if (!any) { PMF(d, PMR_STATE); any = 1; } s->rs[w] = v; ch |= 1u << bit; }
            }
            if (ch) { s->rs_dirty[6] |= ch; rs_any = 1u; }
        }
        b = wb[6] >> 18;
        while (b) {
            const unsigned bit = (unsigned)__builtin_ctz(b); b &= b - 1u; n++;
            const unsigned w = 210u + bit;
            rv2_put1(d, s, w, iw[w], &any);
        }
    }
    if (rs_any) s->dirty |= SA2V_DIRTY_RS;
    if (wb[7]) {
        uint32_t b = wb[7] & 0x00FFFFFFu;
        while (b) {
            const unsigned bit = (unsigned)__builtin_ctz(b); b &= b - 1u; n++;
            const unsigned w = 224u + bit;
            rv2_put1(d, s, w, iw[w], &any);
        }
        b = wb[7] >> 24;
        while (b) {
            const unsigned sh = (unsigned)__builtin_ctz(b) & ~3u;
            const uint32_t nib = (b >> sh) & 0xFu; b &= ~(0xFu << sh);
            const unsigned w = 248u + sh;
            const unsigned r = 4u + (sh >> 2);
            uint32_t *dst = (uint32_t *)(void *)s->vsf[r];
            if (nib == 0xFu) {
                n += 4u;
                const uint32_t v0 = iw[w], v1 = iw[w + 1u], v2 = iw[w + 2u], v3 = iw[w + 3u];
                if (((dst[0] ^ v0) | (dst[1] ^ v1) | (dst[2] ^ v2) | (dst[3] ^ v3)) != 0u) {
                    if (!any) { PMF(d, PMR_STATE); any = 1; }
                    dst[0] = v0; dst[1] = v1; dst[2] = v2; dst[3] = v3;
                    s->vsf_dirty[0] |= 1u << r; vsf_any = 1u; d->cgen[0][r]++;
                }
            } else {
                uint32_t m = nib, ch = 0u;
                while (m) {
                    const unsigned l = (unsigned)__builtin_ctz(m); m &= m - 1u; n++;
                    if (dst[l] != iw[w + l]) { if (!any) { PMF(d, PMR_STATE); any = 1; } dst[l] = iw[w + l]; ch = 1u; }
                }
                if (ch) { s->vsf_dirty[0] |= 1u << r; vsf_any = 1u; d->cgen[0][r]++; }
            }
        }
    }
    for (unsigned q = 8u; q < 32u; q++) {
        uint32_t b = wb[q];
        if (!b) continue;
        const unsigned base = q << 5;
        while (b) {
            const unsigned sh = (unsigned)__builtin_ctz(b) & ~3u;
            const uint32_t nib = (b >> sh) & 0xFu; b &= ~(0xFu << sh);
            const unsigned w = base + sh;
            int ps; unsigned r;
            if (w < 280u)       { ps = 0; r = 4u + ((w - 248u) >> 2); }
            else if (w < 872u)  { ps = 0; r = 16u + ((w - 280u) >> 2); }
            else if (w < 1000u) { ps = 1; r = (w - 872u) >> 2; }
            else                { ps = 1; r = 160u + ((w - 1000u) >> 2); }
            uint32_t *dst = (uint32_t *)(void *)(ps ? s->psf[r] : s->vsf[r]);
            if (__builtin_expect(nib == 0xFu, 1)) {
                n += 4u;
                const uint32_t v0 = iw[w], v1 = iw[w + 1u], v2 = iw[w + 2u], v3 = iw[w + 3u];
                if (((dst[0] ^ v0) | (dst[1] ^ v1) | (dst[2] ^ v2) | (dst[3] ^ v3)) != 0u) {
                    if (!any) { PMF(d, PMR_STATE); any = 1; }
                    dst[0] = v0; dst[1] = v1; dst[2] = v2; dst[3] = v3;
                    if (!ps) { s->vsf_dirty[r >> 5] |= 1u << (r & 31u); vsf_any = 1u; d->cgen[0][r]++; if (NCE_LREG(r)) lreg_chg = 1u; }
                    else     { s->psf_dirty[r >> 5] |= 1u << (r & 31u); psf_any = 1u; d->cgen[1][r]++; }
                }
            } else {
                uint32_t m = nib, ch = 0u;
                while (m) {
                    const unsigned l = (unsigned)__builtin_ctz(m); m &= m - 1u; n++;
                    if (dst[l] != iw[w + l]) { if (!any) { PMF(d, PMR_STATE); any = 1; } dst[l] = iw[w + l]; ch = 1u; }
                }
                if (ch) {
                    if (!ps) { s->vsf_dirty[r >> 5] |= 1u << (r & 31u); vsf_any = 1u; d->cgen[0][r]++; if (NCE_LREG(r)) lreg_chg = 1u; }
                    else     { s->psf_dirty[r >> 5] |= 1u << (r & 31u); psf_any = 1u; d->cgen[1][r]++; }
                }
            }
        }
    }
    if (vsf_any) s->dirty |= SA2V_DIRTY_VSF;
    if (psf_any) s->dirty |= SA2V_DIRTY_PSF;
    if (lreg_chg) sa2v_d3d9_nce_lver++;
    return n;
}
/* rv2e: store (word index, value) pairs (the compact hot record's per-strip list) */
void sa2v_d3d9_rv2_putp(const uint16_t *idx, const uint32_t *val, unsigned n) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st; uint32_t any = 0;
    for (unsigned j = 0; j < n; j++) rv2_put1(d, s, idx[j], val[j], &any);
}
/* neon4: when sticky marks are empty (any == 0), restore words in lidx (sorted) that are not in eidx (sorted) from ref,
 * and apply (eidx, eval) in a single O(ln + en) merge with zero 128 B memset and zero 32-word bitmask scan. */
uint32_t sa2v_d3d9_rv2_putdiff(const sa2v_d1_slots *ref, const uint16_t *lidx, unsigned ln, const uint16_t *eidx, const uint32_t *eval, unsigned en) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; sa2v_gfx_state *s = &d->st;
    const uint32_t *rw = (const uint32_t *)(const void *)ref;
    uint32_t n = 0, any = 0;
    unsigned a = 0, b = 0;
    while (a < ln && b < en) {
        const unsigned wa = lidx[a], wb = eidx[b];
        if (wa < wb) { rv2_put1(d, s, wa, rw[wa], &any); a++; n++; }
        else if (wa == wb) { rv2_put1(d, s, wb, eval[b], &any); a++; b++; n++; }
        else { rv2_put1(d, s, wb, eval[b], &any); b++; n++; }
    }
    while (a < ln) { const unsigned wa = lidx[a++]; rv2_put1(d, s, wa, rw[wa], &any); n++; }
    while (b < en) { rv2_put1(d, s, eidx[b], eval[b], &any); b++; n++; }
    return n;
}
/* rv2: the float constants a shader reads that its own def instructions do not define (SM2 / SM3 token stream). 0 = cannot tell (SM1, relative addressing, no code). */
static int rv2_shader_live(sa2v_d3d9 *d, uint32_t id, uint32_t live[8]) {
    memset(live, 0, 32);
    sa2v_com_obj *o = obj_of_id(d, id); if (!o) return 0;
    const sa2v_d3d_res *r = RES(o); if (!r->store || r->aux < 8u) return 0;
    const uint32_t *t = (const uint32_t *)(const void *)(d->rt->mem + r->store), n = r->aux / 4u;
    if ((t[0] & 0xFFFFu) < 0x0200u) return 0;
    uint32_t defs[8] = { 0 };
    for (uint32_t i = 1; i < n; ) {
        const uint32_t tok = t[i], op = tok & 0xFFFFu;
        if (op == 0xFFFFu) break;
        if (op == 0xFFFEu) { i += 1u + ((tok >> 16) & 0x7FFFu); continue; }
        const uint32_t len = (tok >> 24) & 0xFu;
        if (i + len >= n) return 0;
        if (op == 0x51u) { const uint32_t rg = t[i + 1] & 0x7FFu; if (rg < 256u) defs[rg >> 5] |= 1u << (rg & 31u); }
        else if (op != 0x1Fu && op != 0x30u && op != 0x2Fu) for (uint32_t k = 1; k <= len; k++) {   /* (dcl, defi, defb carry no float-constant reads) */
            const uint32_t p = t[i + k], rt = ((p >> 28) & 7u) | (((p >> 11) & 3u) << 3);
            if (rt == 11u || rt == 12u || rt == 13u) return 0;
            if (rt != 2u) continue;
            if (p & (1u << 13)) return 0;   /* relative addressing: any register */
            const uint32_t rg = p & 0x7FFu; if (rg >= 256u) return 0;
            live[rg >> 5] |= 1u << (rg & 31u);
        }
        i += 1u + len;
    }
    for (unsigned q = 0; q < 8; q++) live[q] &= ~defs[q];
    return 1;
}
/* the slot words of constant registers neither bound shader reads (their values cannot reach a pixel) */
int sa2v_d3d9_rv2_dead(uint32_t vs, uint32_t ps, uint32_t dead[32]) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; memset(dead, 0, 128);
    uint32_t lv[8], lp[8];
    if (!d) return 0;
    const int okv = rv2_shader_live(d, vs, lv), okp = rv2_shader_live(d, ps, lp);   /* (each shader on its own: a VS with relative addressing keeps all its registers live) */
    if (okv) for (unsigned r = 4; r < 164; r++) if ((r < 12u || r >= 16u) && !(lv[r >> 5] >> (r & 31u) & 1u)) rv2_set4(dead, r < 12u ? 248u + 4u * (r - 4u) : 280u + 4u * (r - 16u));
    if (okp) for (unsigned r = 0; r < 164; r++) if ((r < 32u || r >= 160u) && !(lp[r >> 5] >> (r & 31u) & 1u)) rv2_set4(dead, r < 32u ? 872u + 4u * r : 1000u + 4u * (r - 160u));
    return okv | okp << 1;
}
/* rv2i census (host): the constant registers a sealed entry's shaders read, and a token hash naming the shader (FNV of its token stream) */
void sa2v_d3d9_rv2_live_print(uint32_t vs, uint32_t ps, uint32_t model, unsigned nstrip) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return;
    uint32_t lv[8], lp[8]; const int okv = rv2_shader_live(d, vs, lv), okp = rv2_shader_live(d, ps, lp);
    uint32_t hv = 0, hp = 0;
    for (int k = 0; k < 2; k++) { sa2v_com_obj *o = obj_of_id(d, k ? ps : vs); if (!o) continue; const sa2v_d3d_res *r = RES(o); if (!r->store) continue;
        const uint8_t *t = d->rt->mem + r->store; uint32_t h = 2166136261u; for (uint32_t i = 0; i < r->aux; i++) h = (h ^ t[i]) * 16777619u; if (k) hp = h; else hv = h; }
    char b[700]; int n = snprintf(b, sizeof b, "RV2ICEN model %x strips %u vs %u (%08x, live %d):", model, nstrip, vs, hv, okv);
    for (unsigned r = 0; r < 256 && n < 640; r++) if (lv[r >> 5] >> (r & 31u) & 1u) n += snprintf(b + n, sizeof b - (size_t)n, " c%u", r);
    n += snprintf(b + n, sizeof b - (size_t)n, " | ps %u (%08x, live %d):", ps, hp, okp);
    for (unsigned r = 0; r < 256 && n < 690; r++) if (lp[r >> 5] >> (r & 31u) & 1u) n += snprintf(b + n, sizeof b - (size_t)n, " c%u", r);
    fprintf(stderr, "%s\n", b);
}
uint32_t sa2v_rv2_items, sa2v_rv2_inline;
int sa2v_d3d9_rv2_draw(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp, int item) {
    sa2v_cpk_draw cd; memset(&cd, 0, sizeof cd);
    cd.gpu = blk + 1u; cd.gbase = gbase; cd.gstart = gstart; cd.nvtx = nvtx; cd.nexp = nexp; cd.prim_count = nexp - 2u; cd.stride = 24u;
    if (item && !sa2v_fr_anim_cur && d2_draw(sa2v_d3d9_nce_dev, &cd)) { sa2v_rv2_items++; return 1; }
    sa2v_rv2_inline++;
    return nce_draw_static(sa2v_d3d9_nce_dev, &cd);
}
int sa2v_d3d9_d1_draw(uint32_t blk, uint32_t gbase, uint32_t gstart, uint32_t nvtx, uint32_t nexp) {
    sa2v_cpk_draw cd; memset(&cd, 0, sizeof cd);
    cd.gpu = blk + 1u; cd.gbase = gbase; cd.gstart = gstart; cd.nvtx = nvtx; cd.nexp = nexp; cd.prim_count = nexp - 2u; cd.stride = 24u;
    if (__builtin_expect(sa2v_d2_mode != 0, 0) && d2_draw(sa2v_d3d9_nce_dev, &cd)) return 1;
    return nce_draw_static(sa2v_d3d9_nce_dev, &cd);
}
/* d1=2 (verify): the whole value state at a draw, saved for the replay and compared at the stock draw of the same strip. 0 = equal, else bit 0 rs, 1 samplers,
 * 2 textures, 3 decl / shaders, 4 VS float registers, 5 PS float registers, 6 int / bool registers; *idx = the first differing index of the lowest category */
static sa2v_gfx_state *d1_vst;
void sa2v_d3d9_d1_vsave(unsigned i) {
    if (!d1_vst) d1_vst = (sa2v_gfx_state *)malloc(D1_MAXS * sizeof *d1_vst);
    if (d1_vst && i < D1_MAXS) { SA2V_DLO_FLUSH(__LINE__); d1_vst[i] = sa2v_d3d9_nce_dev->st; }
}
uint32_t sa2v_d3d9_d1_vcmp(unsigned i, uint32_t *idx) {
    if (!d1_vst || i >= D1_MAXS) return 0x40u;
    SA2V_DLO_FLUSH(__LINE__);
    const sa2v_gfx_state *a = &d1_vst[i], *b = &sa2v_d3d9_nce_dev->st; uint32_t r = 0, first = 0xFFFFFFFFu;
#define D1C(bit, cond, k) do { if (cond) { if (!r) first = (k); r |= 1u << (bit); } } while (0)
    for (unsigned k = 0; k < SA2V_GFX_RS; k++) D1C(0, a->rs[k] != b->rs[k], k);
    for (unsigned k = 0; k < SA2V_GFX_SAMPLERS; k++) for (unsigned t = 1; t < SA2V_GFX_SS_TYPES; t++) D1C(1, a->ss[k][t] != b->ss[k][t], k * 16u + t);
    for (unsigned k = 0; k < SA2V_GFX_SAMPLERS; k++) D1C(2, a->tex[k] != b->tex[k], k);
    D1C(3, a->decl != b->decl, 0); D1C(3, a->vs != b->vs, 1); D1C(3, a->ps != b->ps, 2);
    for (unsigned k = 0; k < SA2V_GFX_VS_F; k++) D1C(4, memcmp(a->vsf[k], b->vsf[k], k == 155u ? 4 : 16) != 0, k);
    if (memcmp(&a->vsf[155][1], &b->vsf[155][1], 12)) r |= 0x80u;   /* VS c155 lanes 1-3: stack bytes, as PS c0's */
    D1C(5, memcmp(a->psf[0], b->psf[0], 4) != 0, 0);
    for (unsigned k = 1; k < SA2V_GFX_PS_F; k++) D1C(5, memcmp(a->psf[k], b->psf[k], 16) != 0, k);
    if (memcmp(&a->psf[0][1], &b->psf[0][1], 12)) r |= 0x80u;   /* PS c0 lanes 1-3: the leaf uploads its own uninitialised stack bytes there (code addresses as floats); counted, not a mismatch */
    D1C(6, memcmp(a->vsi, b->vsi, sizeof a->vsi) || memcmp(a->psi, b->psi, sizeof a->psi) || memcmp(a->vsb, b->vsb, sizeof a->vsb) || memcmp(a->psb, b->psb, sizeof a->psb), 0);
#undef D1C
    *idx = first;
    return r;
}
void sa2v_d3d9_d1_vdiff(unsigned i, uint32_t tag) {   /* host debug (SA2V_D1_DBG): every differing register of the saved replay state vs the live (stock) one */
    if (!d1_vst || i >= D1_MAXS) return;
    const sa2v_gfx_state *a = &d1_vst[i], *b = &sa2v_d3d9_nce_dev->st;
    fprintf(stderr, "D1DBG %x strip %u:", tag, i);
    for (unsigned k = 0; k < SA2V_GFX_VS_F; k++) if (memcmp(a->vsf[k], b->vsf[k], 16)) fprintf(stderr, " vs c%u replay(%g %g %g %g) stock(%g %g %g %g)", k, a->vsf[k][0], a->vsf[k][1], a->vsf[k][2], a->vsf[k][3], b->vsf[k][0], b->vsf[k][1], b->vsf[k][2], b->vsf[k][3]);
    for (unsigned k = 0; k < SA2V_GFX_VS_F; k++) for (unsigned l = 0; l < 4; l++) if ((k != 155u || !l) && memcmp(&a->vsf[k][l], &b->vsf[k][l], 4)) fprintf(stderr, " VL%u.%u", k, l);
    for (unsigned k = 0; k < SA2V_GFX_PS_F; k++) for (unsigned l = 0; l < 4; l++) if ((k || !l) && memcmp(&a->psf[k][l], &b->psf[k][l], 4)) fprintf(stderr, " PL%u.%u", k, l);
    for (unsigned k = 1; k < SA2V_GFX_PS_F; k++) if (memcmp(a->psf[k], b->psf[k], 16)) fprintf(stderr, " ps c%u replay(%g %g %g %g) stock(%g %g %g %g)", k, a->psf[k][0], a->psf[k][1], a->psf[k][2], a->psf[k][3], b->psf[k][0], b->psf[k][1], b->psf[k][2], b->psf[k][3]);
    for (unsigned k = 0; k < SA2V_GFX_RS; k++) if (a->rs[k] != b->rs[k]) fprintf(stderr, " rs%u %x/%x", k, a->rs[k], b->rs[k]);
    fprintf(stderr, "\n");
}
static inline int dlo_take_up_try(sa2v_d3d9 *d, sa2v_gfx_inst *it_out, int need_non2d) {
    if (!sa2v_dlo_pend || !sa2v_dlo_take_fn || !d->be.draw_inst || sa2v_d2_mode == 2 || sa2v_dlo_chk) return 0;
    if (!d->be.draw_inst(d->be.ctx, NULL, NULL)) return 0;
    uint32_t fbm[16];
    if (need_non2d) {
        const int pk = sa2v_dlo_take_fn(it_out->m, fbm, 1);
        if (pk <= 0) return 0;
        float tx, ty, tz;
        memcpy(&tx, &it_out->m[12], 4); memcpy(&ty, &it_out->m[13], 4); memcpy(&tz, &it_out->m[14], 4);
        if (!(tx > 1e-3f || tx < -1e-3f || ty > 1e-3f || ty < -1e-3f || tz > 1e-3f || tz < -1e-3f)) return 0;
    }
    const int tk = sa2v_dlo_take_fn(it_out->m, fbm, 0);
    if (tk <= 0) return 0;
    if (tk & 4) {
        sa2v_gfx_inst f; memset(&f, 0, sizeof f); f.flags = SA2V_INST_FB; memcpy(f.m, fbm, 64);
        d->be.draw_inst(d->be.ctx, NULL, &f); sa2v_d2_n[2]++;
    }
    it_out->flags = SA2V_INST_MTX | SA2V_INST_MTX_ONLY | (tk & 2 ? SA2V_INST_P24 : 0u);
    return 1;
}
static inline void dlo_take_up_finish(sa2v_d3d9 *d) {
    sa2v_gfx_state *s = &d->st;
    ar_non_ar_gen++;
    s->vsf_dirty[0] |= 0xF00Fu;
    s->psf_dirty[3] |= 0xF0u;
    s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
    for (uint32_t i = 0; i < 4; i++) { d->cgen[0][i]++; d->cgen[0][12u + i]++; d->cgen[1][100u + i]++; }
}
/* Wave 55: fast VS c66 (0x42) + c68 (0x44) color update for batched Chao UI 0x558ca0 quads (zero guest calls; 0x41f4e0(4, col) writes [rs+0x308]/c66 and 0x41f5c0 writes [rs+0x2e8]/c68) */
int sa2v_d3d9_cui_color(uint8_t *g, uint32_t col) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2()) return 0;
    uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    const float inv = (float)(1.0 / 255.0);
    float f[4] = {
        (float)((col >>  0) & 0xFFu) * inv,
        (float)((col >>  8) & 0xFFu) * inv,
        (float)((col >> 16) & 0xFFu) * inv,
        (float)((col >> 24) & 0xFFu) * inv
    };
    memcpy(g + rs + 0x308u, f, 16);
    memcpy(g + rs + 0x2E8u, f, 16);
    sa2v_gfx_state *s = &d->st;
    memcpy(s->vsf[0x42u], f, 16);
    memcpy(s->vsf[0x44u], f, 16);
    s->vsf_dirty[0x42u >> 5] |= 1u << (0x42u & 31u);
    s->vsf_dirty[0x44u >> 5] |= 1u << (0x44u & 31u);
    s->dirty |= SA2V_DIRTY_VSF;
    d->cgen[0][0x42u]++; d->cgen[0][0x44u]++;
    return 1;
}
/* Wave 56/57/59/60/62: 72-slot cross-frame D3D9 state snapshot save/restore with targeted per-handle destroy invalidation
 * and viewport/RT keying (avoids wiping all 72 UI snapshots whenever an unrelated 256x1 transient texture is destroyed):
 *   slots  0..11 = CHAOUI 558ca0, 12..13 = CHAO97 559720, 14..21 = CHAOTEXT 536be0, 22..69 = NJSP2D 77d0b0 (48 slots). */
#define SA2V_CUI_SNAP_N 72
typedef struct {
    const sa2v_d3d9 *dev;
    uint32_t gen, rt0, vs, ps, decl, tex0;
    sa2v_gfx_viewport vp;
    uint32_t ss0[SA2V_GFX_SS_TYPES];
    uint32_t rs[SA2V_GFX_RS];
    float vsf_m0_15[16][4], vsf_c31_69[39][4], vsf_c140[2][4], vsf_c155[4], vsf_c160[4][4], psf_c0[16][4];
} sa2v_cui_snap;
static sa2v_cui_snap s_cui_snap[SA2V_CUI_SNAP_N];
static uint32_t s_cui_reset_gen = 1u;
void sa2v_d3d9_cui_snap_reset(void) {
    s_cui_reset_gen++;
    if (!s_cui_reset_gen) s_cui_reset_gen = 1u;
    for (int i = 0; i < SA2V_CUI_SNAP_N; i++) s_cui_snap[i].dev = NULL;
}
void sa2v_d3d9_cui_snap_destroy(const sa2v_d3d9 *dev, uint32_t id) {
    if (!id) return;
    for (int i = 0; i < SA2V_CUI_SNAP_N; i++) {
        sa2v_cui_snap *o = &s_cui_snap[i];
        if (o->dev == dev && (o->tex0 == id || o->vs == id || o->ps == id || o->decl == id || o->rt0 == id))
            o->dev = NULL;
    }
}
uint32_t sa2v_d3d9_cui_epoch(void) { return sa2v_d3d9_nce_dev ? s_cui_reset_gen : 0u; }
uint32_t sa2v_d3d9_cui_vpkey(void) {
    const sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return 0u;
    const sa2v_gfx_state *s = &d->st;
    uint32_t zmin, zmax;
    memcpy(&zmin, &s->vp.minz, 4); memcpy(&zmax, &s->vp.maxz, 4);
    uint32_t h = 2166136261u ^ s->rt[0];
    h = (h * 16777619u) ^ s->vp.x;
    h = (h * 16777619u) ^ s->vp.y;
    h = (h * 16777619u) ^ s->vp.w;
    h = (h * 16777619u) ^ s->vp.h;
    h = (h * 16777619u) ^ zmin;
    h = (h * 16777619u) ^ zmax;
    return h;
}
int sa2v_d3d9_cui_snap_save(int slot, uint32_t *gen_out) {
    if (slot < 0 || slot >= SA2V_CUI_SNAP_N) return 0;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2()) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    const sa2v_gfx_state *s = &d->st;
    if (!s->vs || !s->ps || !s->decl) return 0;
    sa2v_cui_snap *o = &s_cui_snap[slot];
    o->dev = d; o->gen = s_cui_reset_gen; o->rt0 = s->rt[0]; o->vp = s->vp;
    o->vs = s->vs; o->ps = s->ps; o->decl = s->decl; o->tex0 = s->tex[0];
    memcpy(o->ss0, s->ss[0], sizeof o->ss0);
    memcpy(o->rs, s->rs, sizeof o->rs);
    memcpy(o->vsf_m0_15, s->vsf[0], sizeof o->vsf_m0_15);
    memcpy(o->vsf_c31_69, s->vsf[31u], sizeof o->vsf_c31_69);
    memcpy(o->vsf_c140, s->vsf[140u], sizeof o->vsf_c140);
    memcpy(o->vsf_c155, s->vsf[155u], 16);
    memcpy(o->vsf_c160, s->vsf[160u], sizeof o->vsf_c160);
    memcpy(o->psf_c0, s->psf[0], sizeof o->psf_c0);
    if (gen_out) *gen_out = o->gen;
    return 1;
}
int sa2v_d3d9_cui_snap_restore(int slot, uint32_t gen, uint8_t *g, uint32_t col, int set_col) {
    FJ_FOREIGN(0);
    if (slot < 0 || slot >= SA2V_CUI_SNAP_N) return 0;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2()) return 0;
    const sa2v_cui_snap *o = &s_cui_snap[slot];
    if (o->dev != d || o->gen != s_cui_reset_gen || o->gen != gen || !o->vs || !o->ps || !o->decl) return 0;
    sa2v_gfx_state *s = &d->st;
    if (o->rt0 != s->rt[0] || memcmp(&o->vp, &s->vp, sizeof o->vp) != 0) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    PMF(d, PMR_STATE);
    bind_swap_u(d, &s->vs, o->vs);
    bind_swap_u(d, &s->ps, o->ps);
    bind_swap_fp(d, &s->decl, o->decl, FP_DECL);
    bind_swap_fp(d, &s->tex[0], o->tex0, FP_TEX);
    memcpy(s->ss[0], o->ss0, sizeof o->ss0);
    memcpy(s->rs, o->rs, sizeof o->rs);
    memcpy(s->vsf[0], o->vsf_m0_15, sizeof o->vsf_m0_15);
    memcpy(s->vsf[31u], o->vsf_c31_69, sizeof o->vsf_c31_69);
    memcpy(s->vsf[140u], o->vsf_c140, sizeof o->vsf_c140);
    memcpy(s->vsf[155u], o->vsf_c155, 16);
    memcpy(s->vsf[160u], o->vsf_c160, sizeof o->vsf_c160);
    memcpy(s->psf[0], o->psf_c0, sizeof o->psf_c0);
    s->tex_dirty |= 1u;
    s->ss_dirty[0] = 0xFFFEu;
    memset(s->rs_dirty, 0xFF, sizeof s->rs_dirty);
    s->vsf_dirty[0] |= 0x8000FFFFu;
    s->vsf_dirty[1] = 0xFFFFFFFFu;
    s->vsf_dirty[2] |= 0x0000003Fu;
    s->vsf_dirty[140u >> 5] |= 0x03u << (140u & 31u);
    s->vsf_dirty[155u >> 5] |= 1u << (155u & 31u);
    s->vsf_dirty[160u >> 5] |= 0x0Fu << (160u & 31u);
    s->psf_dirty[0] |= 0x0000FFFFu;
    s->dirty |= SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_DECL | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_SAMPLERS | SA2V_DIRTY_RS | SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
    for (unsigned i = 0; i < 16u; i++) d->cgen[0][i]++;
    for (unsigned i = 31u; i <= 69u; i++) d->cgen[0][i]++;
    for (unsigned i = 0; i < 4u; i++) d->cgen[0][160u + i]++;
    for (unsigned i = 0; i < 16u; i++) d->cgen[1][i]++;
    d->cgen[0][140u]++; d->cgen[0][141u]++; d->cgen[0][155u]++;
    ar_non_ar_gen++;
    if (set_col) {
        uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
        if (rs < 0x10000u) return 0;
        const float inv = (float)(1.0 / 255.0);
        float f[4] = { (float)((col >> 0) & 0xFFu) * inv, (float)((col >> 8) & 0xFFu) * inv, (float)((col >> 16) & 0xFFu) * inv, (float)((col >> 24) & 0xFFu) * inv };
        memcpy(g + rs + 0x308u, f, 16);
        memcpy(g + rs + 0x2E8u, f, 16);
        memcpy(s->vsf[0x42u], f, 16);
        memcpy(s->vsf[0x44u], f, 16);
    }
    return 1;
}
/* rv1214ae: flock-batched 3D UP draw for unlit 24-byte-stride TRIANGLESTRIP (Dry Lagoon butterflies) with Core 2 dl_obj offload */
int sa2v_d3d9_up_trilist(const uint8_t *vtx, uint32_t ntris, uint32_t stride, uint32_t decl_addr) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || !vtx || !ntris || !stride) return 0;
    if (decl_addr) {
        const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (id < 0) return 0;
        sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    }
    const uint32_t nverts = ntris * 3u;
    const uint32_t bytes = nverts * stride;
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = 4u; gz.s.prim_count = ntris; gz.s.vertices = nverts; gz.s.stride = stride; gz.s.up = 1;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && fj_thr && dlo_take_up_try(d, &it, 0)) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, vtx, bytes, NULL, 0, &it)) {
            ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
            clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        BE(d, draw_up, &d->st, &gz.s, vtx, bytes, NULL, 0);
        d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    SA2V_DLO_FLUSH(__LINE__);
    d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
    BE(d, draw_up, &d->st, &gz.s, vtx, bytes, NULL, 0);
    clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
int sa2v_d3d9_bfly_draw_insts(const void *insts, uint32_t n_inst, uint32_t nverts) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !fj_thr || NOD3D2() || !insts || !n_inst || nverts < 3u) return 0;
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = 5u; gz.s.prim_count = nverts - 2u; gz.s.vertices = nverts; gz.s.stride = 24u; gz.s.up = 1;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && dlo_take_up_try(d, &it, 0)) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_bfly_mtx(fj_thr, s, &gz.s, (const sa2v_gfx_bfly_inst *)insts, n_inst, &it)) {
            ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
            clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        return 0;
    } else {
        SA2V_DLO_FLUSH(__LINE__);
    }
    if (pm.n) PMF(d, PMR_STATE);
    if (sa2v_gfx_thread_draw_bfly_mtx(fj_thr, &d->st, &gz.s, (const sa2v_gfx_bfly_inst *)insts, n_inst, NULL)) {
        ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
        clear_dirty(d); unbind_stream0(d, 0);
        return 1;
    }
    return 0;
}
int sa2v_d3d9_bfly_draw_up(const uint8_t *vtx, uint32_t nverts) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || !vtx || nverts < 3u) return 0;
    const uint32_t bytes = nverts * 24u;
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = 5u; gz.s.prim_count = nverts - 2u; gz.s.vertices = nverts; gz.s.stride = 24u; gz.s.up = 1;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && fj_thr && dlo_take_up_try(d, &it, 0)) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, vtx, bytes, NULL, 0, &it)) {
            ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
            clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        BE(d, draw_up, &d->st, &gz.s, vtx, bytes, NULL, 0);
        d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    SA2V_DLO_FLUSH(__LINE__);
    d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
    BE(d, draw_up, &d->st, &gz.s, vtx, bytes, NULL, 0);
    clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
MN(m_DrawPrimitiveUP) {       /* (type, count, pVertices, stride) */
    DEV; (void)o;
    NCE_T0();   /* id 56 */
    if (__builtin_expect(sa2v_fe_cap.on, 0)) { SA2V_DLO_FLUSH(__LINE__); sa2v_fe_cap.n_dp++; for (unsigned i = 0; i < 4; i++) sa2v_fe_cap.dp[i] = a[i]; }
    extern __thread uint32_t sa2v_com_guest_return;
    extern __thread uint32_t sa2v_com_guest_stack;
    /* The guest caller is only used by the diagnostics below (FRONTMECH, QUADDIAG): read lazily. Reading the two __thread
     * variables at entry was a __emutls_get_address call (~100 instructions + a dmb on the Vita) on every UP draw. */
#define DRAW_CALLER() (sa2v_com_guest_return ? sa2v_com_guest_return : rt->cur_caller)
    if (NOD3D2()) { SA2V_DLO_FLUSH(__LINE__); return 0; }
    if (a[0] < 1 || a[0] > 6 || !a[1] || !a[2] || !a[3]) { SA2V_DLO_FLUSH(__LINE__); return fail(d, SA2V_D3DERR_INVALIDCALL); }
    uint32_t nv = prim_verts(a[0], a[1]);
    uint64_t bytes = (uint64_t)nv * a[3];
    if (bytes > 0x4000000u) { SA2V_DLO_FLUSH(__LINE__); return fail(d, SA2V_D3DERR_INVALIDCALL); }
    const uint8_t *v = sa2v_gp(rt, a[2], (uint32_t)bytes);
    if (!v) { SA2V_DLO_FLUSH(__LINE__); return fail(d, SA2V_D3DERR_INVALIDCALL); }
    if (__builtin_expect(sa2v_hud_dump >= 4, 0)) race_seq(d, rt, 0, a[0], a[1], a[3], v);
    /* neon25: offload pending dl_obj matrix straight to Core 2 via fused R_DRAW_UPO for 3D UP draws!
     * sa2v_cpk_pending draws are ALWAYS 3D Ninja chunks (never 2D HUD/movie/overlay quads), so check them BEFORE bytes<=192u 2D gates.
     * Non-cpk 3D draws use need_non2d=1 (rejects 2D identity matrices) and only defer bytes<=192u when GameState==8 (movies/events) or 2D HUD stride. */
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (__builtin_expect(sa2v_dlo_pend && fj_thr && !sa2v_fr_anim_cur && !sa2v_fe_cap.on && !sa2v_d3d9_lbk_tap && !sa2v_d3d9_lbk_tap_up && !d->rt->trace && !d->rt->trapped &&
        sa2v_evdraw_frame < 0 && !sa2v_diag_quads && sa2v_longtri_n <= 0 && !fe_up_alias &&
        !(sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) && !sa2v_hud_dump &&   /* hud_dump (TEST ONLY): every UP draw reaches the HUD probes */
        !(a[0] == 2u && a[3] == 16u) && a[0] != 3u, 0)) {
        if (sa2v_cpk_pending && !fe_up_src) {
            sa2v_cpk_draw cd;
            if (sa2v_chunkpkt_take(a[2], a[0], a[1], a[3], &cd)) {
                if (cd.gpu && nce_draw_static(d, &cd)) { NCE_T1(56); return 0; }
                union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
                gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
                gz.s.prim = a[0]; gz.s.prim_count = a[1]; gz.s.stride = a[3];
                gz.s.indexed = 1; gz.s.index_format = 101; gz.s.min_vertex = 0; gz.s.vertices = cd.nvtx; gz.s.up = 2;
                const uint32_t cvs = cd.stride ? cd.stride : 32u;
                sa2v_gfx_inst it;
                if (dlo_take_up_try(d, &it, 0)) {
                    d->stats.draws_up++; d->stats.draws++;
                    if (pm.n) PMF(d, PMR_STATE);
                    sa2v_gfx_state *s = &d->st;
                    RV2I_CARRY(d);
                    int ok = cd.fill ? sa2v_gfx_thread_draw_up_fill_mtx(fj_thr, s, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill, &it)
                                     : sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, &it);
                    if (!ok) {
                        d3d9_strip_inst_dirty(s);
                        d->be.draw_inst(d->be.ctx, s, &it);
                        clear_dirty(d);
                        if (cd.fill) d->be.draw_up_fill(d->be.ctx, NULL, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill);
                        else d->be.draw_up(d->be.ctx, &d->st, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                        dlo_take_up_finish(d);
                    } else { ar_non_ar_gen++; clear_dirty(d); }
                    unbind_stream0(d, 0);
                    NCE_T1(56);
                    return 0;
                }
                SA2V_DLO_FLUSH(__LINE__);
                d->stats.draws_up++; d->stats.draws++;
                if (cd.fill) {
                    PMF(d, PMR_BE); RV2I_CARRY(d);
                    if (d->be.draw_up_fill) d->be.draw_up_fill(d->be.ctx, &d->st, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill);
                    else { uint8_t *fs = sa2v_cpk_scratch(); const uint32_t tk_ = cd.fill->post(cd.fill, fs); sa2v_d3d9_fill_wait(cd.fill, tk_); BE(d, draw_up, &d->st, &gz.s, fs, cd.nvtx * cvs, cd.idx, cd.nexp * 2u); }
                } else BE(d, draw_up, &d->st, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                clear_dirty(d); unbind_stream0(d, 0);
                NCE_T1(56);
                return 0;
            }
        } else if (!sa2v_cpk_pending && bytes <= 262144u) {
            /* Wave 25/26/34A: 1-bit vs_3d_bm immediately skips 2D/HUD defer checks for 100% of SM2/SM3 3D vertex shaders */
            const uint8_t *const vs = fe_up_src ? fe_up_src : v;
            const int vs3d_pre = !sa2v_hud_dump && d3d9_vs_is_3d(d);
            int defer_2d = 0, need_non2d = 0;
            if (!vs3d_pre) {
                extern int sa2v_dlo_pending_is_id(void) __attribute__((weak));
                if (&sa2v_dlo_pending_is_id && sa2v_dlo_pending_is_id()) {
                    defer_2d = 1;
                } else {
                float up_z0 = 0.0f;
                const int has_z0 = (bytes >= 12u);
                if (has_z0) memcpy(&up_z0, vs + 8, 4);
                const int in_2d_z = has_z0 && (up_z0 <= -0.5f && up_z0 >= -3.5f);
                defer_2d = (bytes <= 192u && (a[3] == 16u || a[3] == 24u) &&
                            (sa2v_hud_corners || sa2v_ws_overlay || sa2v_movie_stretch) &&
                            ((a[3] == 16u && in_2d_z) ||
                             (rt->hi > 0x0174B044u && *(const uint32_t *)(const void *)(rt->mem + 0x0174B040u) == 8u) ||
                             (in_2d_z && sa2v_hud_row_candidate_state(vs, a[3], (uint32_t)bytes, 17u))));
                need_non2d = (sa2v_hud_corners && bytes <= 4096u && in_2d_z &&
                    (a[3] == 24u || a[3] == 16u || a[3] == 20u || a[3] == 28u || a[3] == 32u));
                /* Jast playtest 2026-12-22 (Chao Race: stamina bar empty, minimap / TIME not in the corners): in Chao World (level 90, mode 5) a
                 * pending DL object with a 3D matrix took the race HUD quads here, before sa2v_hud_chao could move them; only the stride-16 fill
                 * was deferred (it moved alone, away from its frame). Chao World's 2D HUD candidates always go the HUD way. */
                if (need_non2d && !defer_2d && rt->hi > 0x01934B72u &&
                    *(const int16_t *)(const void *)(rt->mem + 0x01934B70u) == 90 &&
                    *(const uint32_t *)(const void *)(rt->mem + 0x0174B040u) == 5u)
                    defer_2d = 1;
                /* Native immediate UI sprites (reward toasts, Chao prize banners, etc.) never belong to a pending 3D DL object. */
                if (!defer_2d && sa2v_native_ui_drawing) defer_2d = 1;
                }
            } else if (a[3] == 20u && a[0] == 6u && nv == 4u && sa2v_hud_corners && (sa2v_hud_chao_race & 2) &&
                       rt->hi > 0x01934B72u &&
                       *(const int16_t *)(const void *)(rt->mem + 0x01934B70u) == 90 &&
                       *(const uint32_t *)(const void *)(rt->mem + 0x0174B040u) == 5u) {
                /* Chao Race name glyphs (stride-20 fan quads drawn with 3D VS in view space): never taken by a pending DLO */
                defer_2d = 1;
            }
            if (!defer_2d) {
            sa2v_gfx_inst it;
            if (dlo_take_up_try(d, &it, need_non2d)) {
                union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
                gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
                gz.s.prim = a[0]; gz.s.prim_count = a[1]; gz.s.vertices = nv; gz.s.stride = a[3]; gz.s.up = 1;
                if (pm.n) PMF(d, PMR_STATE);
                sa2v_gfx_state *s = &d->st;
                RV2I_CARRY(d);
                if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, vs, (uint32_t)bytes, NULL, 0, &it)) {
                    ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++;
                    clear_dirty(d); unbind_stream0(d, 0);
                    NCE_T1(56);
                    return 0;
                }
                d3d9_strip_inst_dirty(s);
                d->be.draw_inst(d->be.ctx, s, &it);
                clear_dirty(d); dlo_take_up_finish(d);
            }
            }
        }
    }
    SA2V_DLO_FLUSH(__LINE__);
    if (__builtin_expect(fe_up_src != NULL, 0)) v = fe_up_src;   /* native-mt J: the caller's own copy stands in for the game's buffer (range-checked above as the guest pointer) */
    const uint8_t *const v_game = v;     /* QUADDIAG: whether the HUD / overlay movers replaced the vertices */
    /* zeroed by word stores through a union (memset(&g, 0, 40) and a `= {...}` initialiser are both a library call on the Vita; a
     * uint32_t pointer cast would break strict aliasing: clang -O1 dropped such stores in the host build) */
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    _Static_assert(sizeof(sa2v_gfx_draw) == 40, "sa2v_gfx_draw zeroed as 10 words");
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
#define g (gz.s)
    g.prim = a[0]; g.prim_count = a[1]; g.vertices = nv; g.stride = a[3]; g.up = 1;
    d->stats.draws_up++; d->stats.draws++;
    int ws_fitted = 0;
    const int vs3d_up = !sa2v_hud_dump && d3d9_vs_is_3d(d);
    if (!sa2v_cpk_pending && vs3d_up) {
        extern int sa2v_hud_sq_pend __attribute__((weak));
        extern int sa2v_hud_seen3d __attribute__((weak));
        if (&sa2v_hud_sq_pend && __builtin_expect(sa2v_hud_sq_pend != 0, 0)) sa2v_hud_sq_pend = 0;
        if (&sa2v_hud_seen3d && __builtin_expect(!sa2v_hud_seen3d, 0)) sa2v_hud_seen3d = 1;
        if (__builtin_expect(sa2v_evdraw_frame >= 0, 0)) evdraw_note(rt, d, "up", &g, v_game);
        /* Chao Race name glyphs (stride-20 fan quads drawn with 3D VS at z ~ -2.21): move right with the stamina block */
        if (__builtin_expect(g.stride == 20u && g.prim == 6u && nv == 4u && sa2v_hud_corners && (sa2v_hud_chao_race & 2) && !sa2v_native_ui_drawing, 0)) {
            if (rt->hi > 0x01934B72u &&
                *(const int16_t *)(const void *)(rt->mem + 0x01934B70u) == 90 &&
                *(const uint32_t *)(const void *)(rt->mem + 0x0174B040u) == 5u &&
                *(const int32_t *)(const void *)(rt->mem + 0x0134046Cu) == 4) {
                static uint8_t name_scratch[256];
                v = (const uint8_t *)sa2v_hud_chao_race_block(&d->st, &g, v, (uint32_t)bytes, 0, name_scratch, sizeof name_scratch);
            }
        }
    } else if (!sa2v_cpk_pending) {
    /* Wave 14: fast gate for event/movie overlay checks — skips 5x gp_peek + 2x ws_overlay_event + movie_native_active on normal gameplay quads */
    if (__builtin_expect(bytes <= 192u && (sa2v_ws_overlay || sa2v_movie_stretch), 0)) {
        uint32_t gsv = 0, mtv = 0;
        const uint8_t *gsp = gp_peek(rt, 0x0174B040u, 4); if (gsp) memcpy(&gsv, gsp, 4);
        const uint8_t *mtp = gp_peek(rt, 0x01AEDE10u, 4); if (mtp) memcpy(&mtv, mtp, 4);
        if (__builtin_expect(gsv == 8u || mtv != 0u, 0)) {
            if (sa2v_ws_overlay && sa2v_ws_overlay_fit && g.stride == 24 && bytes <= 144) {
                const uint8_t *ev = gp_peek(rt, 0x01DB0FCCu, 4);
                uint32_t evv = 0; if (ev) memcpy(&evv, ev, 4);
                static uint8_t fit_scratch[192];
                if (sa2v_ws_overlay_event(gsv, evv)) {
                    sa2v_gfx_draw fg;
                    const void *fv = sa2v_ws_overlay_fit_quad(&d->st, &g, v, (uint32_t)bytes, fit_scratch, sizeof fit_scratch, &fg);
                    if (fv) { g = fg; v = (const uint8_t *)fv; bytes = 192u; ws_fitted = 1; }
                }
            }
            if (sa2v_movie_stretch && !ws_fitted) {
                static uint8_t mov_scratch[192];
                { extern int sa2v_movie_native_active(void) __attribute__((weak)); if (!mtv && sa2v_movie_native_active) mtv = (uint32_t)sa2v_movie_native_active(); }
                if (!mtv) mtv = (gsv == 8u);
                if (mtv) v = (const uint8_t *)sa2v_movie_stretch_adjust(&d->st, &g, v, (uint32_t)bytes, mov_scratch, sizeof mov_scratch);
            }
            if (sa2v_ws_overlay && !ws_fitted && g.stride == 24) {
                const uint8_t *ev = gp_peek(rt, 0x01DB0FCCu, 4);
                uint32_t evv = 0; if (ev) memcpy(&evv, ev, 4);
                static uint8_t ovl_scratch[192];
                if (sa2v_ws_overlay_event(gsv, evv)) v = (const uint8_t *)sa2v_ws_overlay_adjust(&d->st, &g, v, (uint32_t)bytes, ovl_scratch, sizeof ovl_scratch);
            }
        } else if (sa2v_movie_stretch) {
            extern int sa2v_movie_native_active(void) __attribute__((weak));
            if (sa2v_movie_native_active && __builtin_expect(sa2v_movie_native_active() != 0, 0)) {
                static uint8_t mov_scratch[192];
                v = (const uint8_t *)sa2v_movie_stretch_adjust(&d->st, &g, v, (uint32_t)bytes, mov_scratch, sizeof mov_scratch);
            }
        }
    }
    if (__builtin_expect(sa2v_evdraw_frame >= 0, 0)) evdraw_note(rt, d, "up", &g, v_game);
    /* Wave 30B: test z0 BEFORE d3d9_2d_matrix + single range-check for 4 guest globals + drop duplicate row_candidate call */
    float hz0 = 0.0f;
    int hud_z_ok = 1;
    if (__builtin_expect(!sa2v_hud_dump && bytes >= 12u, 1)) {
        memcpy(&hz0, v + 8, 4);
        hud_z_ok = (hz0 <= -0.5f && hz0 >= -3.0f);
    }
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (__builtin_expect(sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open, 0)) {   /* Chao World with a Costumes menu open */
        const uint8_t *lp = gp_peek(rt, 0x01934B70u, 2), *mp = gp_peek(rt, 0x0174B040u, 4);
        int16_t lv = -1; uint32_t md = 0;
        if (lp) memcpy(&lv, lp, 2);
        if (mp) memcpy(&md, mp, 4);
        if (lv == 90 && md == 5u) { static uint8_t menu_scratch[4096]; v = (const uint8_t *)sa2v_hud_chao_menu(&d->st, &g, v, (uint32_t)bytes, menu_scratch, sizeof menu_scratch); }
    }
    const int hud_matrix_ok = (sa2v_hud_corners && (hud_z_ok || sa2v_hud_dump)) ? (!sa2v_hud_need_2d || d3d9_2d_matrix(&d->st)) : 0;
    const int hud_row_cand = (hud_z_ok && !hud_matrix_ok && sa2v_hud_corners && (g.stride == 16u || g.stride == 24u) &&
                              bytes >= (uint64_t)(4u * g.stride) && bytes <= (uint64_t)(8u * g.stride))
                             ? sa2v_hud_row_candidate_state(v, g.stride, (uint32_t)bytes, 17u) : 0;
    if (sa2v_hud_corners && !sa2v_native_ui_drawing && hud_z_ok && (hud_matrix_ok || hud_row_cand)) {   /* HUD toward the screen corners (sa2v_hud.c); native UI overlays excluded (2026-12-22 item 8) */
        uint32_t mode = 0, title_texture = 0; uint16_t state = 0; int16_t level = -1;
        if (__builtin_expect(rt->lo <= 0x0174B040u && rt->hi >= 0x01A5A288u, 1)) {
            memcpy(&mode, rt->mem + 0x0174B040u, 4);
            memcpy(&state, rt->mem + 0x01934BE0u, 2);
            memcpy(&level, rt->mem + 0x01934B70u, 2);
            memcpy(&title_texture, rt->mem + 0x01A5A284u, 4);
        } else {
            const uint8_t *modep = gp_peek(rt, 0x0174B040u, 4), *statep = gp_peek(rt, 0x01934BE0u, 2),
                          *levelp = gp_peek(rt, 0x01934B70u, 2), *titlep = gp_peek(rt, 0x01A5A284u, 4);
            if (modep) memcpy(&mode, modep, 4);
            if (statep) memcpy(&state, statep, 2);
            if (levelp) memcpy(&level, levelp, 2);
            if (titlep) memcpy(&title_texture, titlep, 4);
        }
        static uint8_t hud_scratch[4096];
        float hud_z = 0.0f;
        if (title_texture && ((g.stride == 24u && bytes >= 72u) || (g.stride == 16u && bytes >= 48u))) {
            if (__builtin_expect(!sa2v_hud_dump, 1)) hud_z = hz0;
            else memcpy(&hud_z, v + 8, sizeof hud_z);
        }
        const int row_ok = hud_matrix_ok || (__builtin_expect(!sa2v_hud_dump, 1)
            ? (hud_row_cand && (state == 17u || (hz0 > -1.12f && hz0 < -1.08f)))
            : sa2v_hud_row_candidate_state(v, g.stride, (uint32_t)bytes, state));
        extern int sa2v_hud_sq_pend __attribute__((weak));
        const int hud_fast_skip = !sa2v_hud_dump && d->st.rs[27] != 0u &&
            !(&sa2v_hud_sq_pend && sa2v_hud_sq_pend) &&
            !((g.stride == 24u || g.stride == 16u) && d->st.vsf[104][3] > 0.2f && d->st.vsf[104][3] <= 1.0f && hz0 <= -0.5f && hz0 >= -2.0f);
        if (!hud_fast_skip && row_ok && sa2v_hud_gameplay_draw(mode, state, level, title_texture, g.stride, (uint32_t)bytes, hud_z))
            v = (const uint8_t *)sa2v_hud_adjust_state(&d->st, &g, v, (uint32_t)bytes, d->frames, state,
                                                      hud_scratch, sizeof hud_scratch);
        if (level == 90 && mode == 5u && hud_matrix_ok && bytes <= 4096u) {   /* Chao World: only the items named in sa2v_hud_chao */
            int32_t area = -1; const uint8_t *areap = gp_peek(rt, 0x0134046Cu, 4);
            if (areap) memcpy(&area, areap, 4);
            const uint8_t *const v_chao = v;
            if (d->st.vsf[104][3] > 0.2f && d->st.vsf[104][3] <= 1.0f &&
                (g.stride == 24u || g.stride == 16u || g.stride == 20u || g.stride == 28u || g.stride == 32u))
                v = (const uint8_t *)sa2v_hud_chao(&d->st, &g, v, (uint32_t)bytes, area, state, hud_scratch, sizeof hud_scratch);
            if (area == 4 && v == v_chao && (sa2v_hud_chao_race & 2))   /* H1 bit 2: the race name + stamina block, whatever draw carries the name */
                v = (const uint8_t *)sa2v_hud_chao_race_block(&d->st, &g, v, (uint32_t)bytes, 0, hud_scratch, sizeof hud_scratch);
            if (area == 4 && __builtin_expect(sa2v_hud_dump != 0, 0)) sa2v_hud_chao_race_probe2(&d->st, &g, v_chao, (uint32_t)bytes, 0, 1, v != v_chao);
        }
    } else if (sa2v_hud_corners && sa2v_hud_dump) {
        sa2v_hud_dump_gate_miss(&d->st, &g, v, (uint32_t)bytes);   /* TEST ONLY: HUDGATE lines (sa2v_hud.c) */
        const uint8_t *lp = gp_peek(rt, 0x01934B70u, 2), *mp = gp_peek(rt, 0x0174B040u, 4), *ap = gp_peek(rt, 0x0134046Cu, 4);
        int16_t lv = -1; uint32_t md = 0; int32_t ar = -1;
        if (lp) memcpy(&lv, lp, 2);
        if (mp) memcpy(&md, mp, 4);
        if (ap) memcpy(&ar, ap, 4);
        if (lv == 90 && md == 5u && ar == 4) sa2v_hud_chao_race_probe2(&d->st, &g, v, (uint32_t)bytes, 0, 0, 0);   /* TEST ONLY: a race draw the 2D gate refused */
    }
    }
    /* The mech line / GUN board sparks are 3D (vs=14, prim=2, stride=16) UP line draws, so keep them
     * OUTSIDE the !vs3d_up 2D-only branch above! */
    if (!sa2v_cpk_pending && g.prim == 2u && g.stride == 16u && g.vertices >= 2u && bytes >= 32u && d->rt->trace && d->rt->trace_fn) {
        const uint8_t *p = v; uint32_t c0, c1;
        memcpy(&c0, p + 12u, 4); memcpy(&c1, p + 28u, 4);
        static unsigned front_mech_logged;
        if (front_mech_logged < 2u && d3d9_dark_red(c0) && d3d9_dark_red(c1)) {
            front_mech_logged++;
            char msg[160];
            snprintf(msg, sizeof msg,
                     "FRONTMECH caller=%08x vs%u ps%u tex%u c8 %.3g,%.3g,%.3g,%.3g",
                     DRAW_CALLER(), d->st.vs, d->st.ps, d->st.tex[0],
                     d->st.vsf[8][0], d->st.vsf[8][1], d->st.vsf[8][2], d->st.vsf[8][3]);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
            uint32_t outer_caller = 0;
            if (sa2v_com_guest_stack >= rt->lo && sa2v_com_guest_stack <= rt->hi - 36u)
                memcpy(&outer_caller, rt->mem + sa2v_com_guest_stack + 32u, 4u);
            snprintf(msg, sizeof msg, "FRONTMECH renderer-caller=%08x effect-caller=%08x",
                     DRAW_CALLER(), outer_caller);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
            snprintf(msg, sizeof msg, "FRONTMECH guest-draw-return=%08x profiler-marker=%08x",
                     DRAW_CALLER(), sa2v_cur_fn);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
            char lighting[320];
            snprintf(lighting, sizeof lighting,
                     "FRONTMECH vsC31-47 %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g %.3g",
                     d->st.vsf[31][0], d->st.vsf[32][0], d->st.vsf[33][0], d->st.vsf[34][0],
                     d->st.vsf[35][0], d->st.vsf[36][0], d->st.vsf[37][0], d->st.vsf[38][0],
                     d->st.vsf[39][0], d->st.vsf[40][0], d->st.vsf[41][0], d->st.vsf[42][0],
                     d->st.vsf[43][0], d->st.vsf[44][0], d->st.vsf[45][0], d->st.vsf[46][0],
                     d->st.vsf[47][0]);
            d->rt->trace_fn(d->rt->trace_ctx, lighting);
            snprintf(lighting, sizeof lighting,
                     "FRONTMECH material c44 %.3g,%.3g,%.3g,%.3g c45 %.3g,%.3g,%.3g,%.3g",
                     d->st.vsf[44][0], d->st.vsf[44][1], d->st.vsf[44][2], d->st.vsf[44][3],
                     d->st.vsf[45][0], d->st.vsf[45][1], d->st.vsf[45][2], d->st.vsf[45][3]);
            d->rt->trace_fn(d->rt->trace_ctx, lighting);
            const float vertex_alpha = (float)(c0 >> 24) * (1.0f / 255.0f);
            const float alpha_r4 = 0.5f < d->st.vsf[42][0] ? d->st.vsf[66][3] : vertex_alpha;
            const float alpha_r5 = 0.5f < d->st.vsf[46][0] ? d->st.vsf[68][3] : vertex_alpha;
            snprintf(lighting, sizeof lighting,
                     "FRONTMECH mapped c40 %.3g,%.3g,%.3g,%.3g c42 %.3g,%.3g,%.3g,%.3g c44 %.3g,%.3g,%.3g,%.3g c46 %.3g,%.3g,%.3g,%.3g c66 %.3g,%.3g,%.3g,%.3g c68 %.3g,%.3g,%.3g,%.3g",
                     d->st.vsf[40][0], d->st.vsf[40][1], d->st.vsf[40][2], d->st.vsf[40][3],
                     d->st.vsf[42][0], d->st.vsf[42][1], d->st.vsf[42][2], d->st.vsf[42][3],
                     d->st.vsf[44][0], d->st.vsf[44][1], d->st.vsf[44][2], d->st.vsf[44][3],
                     d->st.vsf[46][0], d->st.vsf[46][1], d->st.vsf[46][2], d->st.vsf[46][3],
                     d->st.vsf[66][0], d->st.vsf[66][1], d->st.vsf[66][2], d->st.vsf[66][3],
                     d->st.vsf[68][0], d->st.vsf[68][1], d->st.vsf[68][2], d->st.vsf[68][3]);
            d->rt->trace_fn(d->rt->trace_ctx, lighting);
            snprintf(lighting, sizeof lighting,
                     "FRONTMECH shader-output alpha %.3g (input %.3g x %.3g; select c66.w if .5<c42.x; select c68.w if .5<c46.x) writers c66=%08x c68=%08x",
                     alpha_r4 * alpha_r5, alpha_r4, alpha_r5, s_vsconst_writer[66], s_vsconst_writer[68]);
            d->rt->trace_fn(d->rt->trace_ctx, lighting);
            snprintf(msg, sizeof msg, "FRONTMECH psC0 %.3g,%.3g,%.3g,%.3g psC1 %.3g,%.3g,%.3g,%.3g color %08x/%08x",
                     d->st.psf[0][0], d->st.psf[0][1], d->st.psf[0][2], d->st.psf[0][3],
                     d->st.psf[1][0], d->st.psf[1][1], d->st.psf[1][2], d->st.psf[1][3], c0, c1);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
            snprintf(msg, sizeof msg, "FRONTMECH c10 %.3g,%.3g,%.3g,%.3g c11 %.3g,%.3g,%.3g,%.3g",
                     d->st.vsf[10][0], d->st.vsf[10][1], d->st.vsf[10][2], d->st.vsf[10][3],
                     d->st.vsf[11][0], d->st.vsf[11][1], d->st.vsf[11][2], d->st.vsf[11][3]);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
            snprintf(msg, sizeof msg, "FRONTMECH writers c8=%08x c9=%08x c10=%08x c11=%08x",
                     s_vsconst_writer[8], s_vsconst_writer[9], s_vsconst_writer[10], s_vsconst_writer[11]);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
        }
    }
    static uint8_t mech_line_scratch[49152];   /* 512 segments (one full line-queue buffer of gun board sparks) */
    uint32_t expanded_bytes = 0, expanded_segments = 0;
    const unsigned long spark_draws0 = sa2v_d3d9_spark_draws;
    if (__builtin_expect(!sa2v_cpk_pending && g.prim == 2u && g.stride == 16u && bytes <= UINT32_MAX, 0) &&
        mech_line_expand(&d->st, &g, v, (uint32_t)bytes,
                         mech_line_scratch, sizeof mech_line_scratch,
                         &expanded_bytes, &expanded_segments)) {
        g.prim = 4u; g.prim_count = expanded_segments * 2u;
        g.vertices = expanded_segments * 6u;
        v = mech_line_scratch; bytes = expanded_bytes;
#ifndef __vita__
        { static FILE *sd; static int sdi = -1;   /* host proof (SA2V_SPARK_DUMP=file): the expanded spark triangles in screen pixels, per Present count */
          if (sdi < 0) { const char *e = getenv("SA2V_SPARK_DUMP"); sdi = e && *e; if (sdi) sd = fopen(e, "w"); }
          if (sd && sa2v_d3d9_spark_draws != spark_draws0) {
              for (uint32_t k = 0; k + 3u <= g.vertices; k += 3u) {
                  float px[3][2]; uint32_t col; int okp = 1;
                  for (unsigned j = 0; j < 3u && okp; j++) { float q[3]; memcpy(q, mech_line_scratch + (k + j) * 16u, 12u); okp = mech_line_screen(&d->st, q, px[j]); }
                  memcpy(&col, mech_line_scratch + k * 16u + 12u, 4u);
                  if (okp) fprintf(sd, "%u %08x %.2f %.2f %.2f %.2f %.2f %.2f\n", d->frames, col,
                                   d->st.vp.w * 0.5f + px[0][0], d->st.vp.h * 0.5f - px[0][1], d->st.vp.w * 0.5f + px[1][0], d->st.vp.h * 0.5f - px[1][1],
                                   d->st.vp.w * 0.5f + px[2][0], d->st.vp.h * 0.5f - px[2][1]);
              }
              fflush(sd);
          } }
#endif
        if (d->rt->trace && d->rt->trace_fn && sa2v_d3d9_spark_draws == spark_draws0) {   /* mech beam only (sparks: counters, SPARKS line) */
            char msg[96];
            snprintf(msg, sizeof msg, "MECHLINE expanded %u original line(s) to triangles", expanded_segments);
            d->rt->trace_fn(d->rt->trace_ctx, msg);
        }
    }
#ifndef __vita__
    { static int env = -1; if (env < 0) { const char *e = getenv("SA2V_QUADDIAG"); env = e && *e == '1'; if (env) sa2v_diag_quads = 1;
        if ((e = getenv("SA2V_SHOT_LONGTRI"))) sa2v_longtri_n = atoi(e);   /* host: the run.cfg shot_longtri* keys */
        if ((e = getenv("SA2V_SHOT_LONGTRI_PX"))) sa2v_longtri_px = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_ASPECT"))) sa2v_longtri_aspect = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_2D"))) sa2v_longtri_2d = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_VERTS"))) sa2v_longtri_verts = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_BLEND"))) sa2v_longtri_blend = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_FRAME"))) sa2v_longtri_frame = atoi(e);
        if ((e = getenv("SA2V_SHOT_LONGTRI_WORLD"))) sa2v_longtri_world = atoi(e); } }
#endif
    if (sa2v_diag_quads && g.stride && bytes >= (uint64_t)g.vertices * g.stride) quaddiag(d, rt, &g, v, DRAW_CALLER(), sa2v_com_guest_stack, v != v_game);
    if (__builtin_expect(sa2v_longtri_n > 0, 0) && g.vertices <= 6u && bytes >= (uint64_t)g.vertices * g.stride) longtri(d, rt, &g, v, g.stride, v != v_game ? "UP moved" : "UP", DRAW_CALLER(), sa2v_com_guest_stack);
    /* Phase 2 stage 2c (chunkdraw bit 131072, native/sa2v_chunkpkt.h K1-K5): the 0x42E1E0 hook left the compact form of this
     * strip draw pending; the backend draws it indexed. The overlay / HUD / mech / quaddiag code above never changes a
     * stride-32 draw of more than 8 vertices (v == v_game checks it); stats were counted above as for the COM path. */
    NCE_T1(56);
#ifndef __vita__   /* NCX piece 2 host proof (SA2V_NCX_POISON=1): a slot whose CPU transform was skipped and never written late carries this word; it must not reach any UP draw */
    uint32_t ncx_pw = 0;
    { extern uint32_t sa2v_ncx_poison_word(void) __attribute__((weak)); extern void sa2v_ncx_poison_hit(void) __attribute__((weak));
      if (sa2v_ncx_poison_word && (ncx_pw = sa2v_ncx_poison_word()) != 0 && !sa2v_cpk_pending && bytes <= (1u << 22)) { for (uint64_t o_ = 0; o_ + 4u <= bytes; o_ += 4u) { uint32_t w_; memcpy(&w_, (const uint8_t *)v + o_, 4); if ((w_ | 0x00400000u) == (ncx_pw | 0x00400000u)) { sa2v_ncx_poison_hit(); break; } } } }
#endif
    NCE_T1(56);
    if (sa2v_cpk_pending && v == v_game) {
        sa2v_cpk_draw cd;
        if (sa2v_chunkpkt_take(a[2], g.prim, g.prim_count, g.stride, &cd)) {
#ifndef __vita__
            if (ncx_pw && cd.vtx && !cd.gpu) { extern void sa2v_ncx_poison_hit(void) __attribute__((weak)); const uint32_t nb_ = cd.nvtx * (cd.stride ? cd.stride : 32u); for (uint32_t o_ = 0; o_ + 4u <= nb_; o_ += 4u) { uint32_t w_; memcpy(&w_, cd.vtx + o_, 4); if ((w_ | 0x00400000u) == (ncx_pw | 0x00400000u)) { sa2v_ncx_poison_hit(); break; } } }
#endif
#ifndef __vita__   /* host research (env SA2V_CHUNKPKT bit 4 = CPK_EXPAND: the guest buffer holds the expanded bytes too) */
            { static int ck = -1; if (ck < 0) { const char *e = getenv("SA2V_CHUNKPKT"); ck = e && (atoi(e) & CPK_EXPAND); } if (ck && cd.vtx) sa2v_chunkpkt_check_take(&cd, v); }
#endif
            if (cd.gpu) { NCE_T0(); const int sd_ = nce_draw_static(d, &cd); NCE_T1(70); if (sd_) { d->stats.draws--; d->stats.draws_up--; return 0; } }   /* (12-13: nce_draw_static counts this draw itself; undo the generic count above, else every NCX/NCE static strip that reaches this path was counted twice: DC +73, WB +100, LC +12, EE +84 draws/frame on the host. Counters only: one GPU draw either way) */   /* NCE: the strip's geometry lives in a static block (sa2v_nce.c) */
            g.indexed = 1; g.index_format = 101; g.min_vertex = 0; g.vertices = cd.nvtx; g.up = 2;
            const uint32_t cvs = cd.stride ? cd.stride : 32u;   /* 24 for the 0x42E750 compact draw (cpk_e750) */
            NCE_T0();
            fr_anim_sv fsv; fr_anim_push(d, &fsv);
            if (cd.fill) {   /* deferred vertex jobs (native/sa2v_vtxjob.h V6): a job writes the vertex bytes */
                PMF(d, PMR_BE);
                RV2I_CARRY(d);
                if (d->be.draw_up_fill && __builtin_expect(sa2v_d3d9_lbk_tap_up == NULL && !sa2v_d3d9_lbk_dryrun, 1)) d->be.draw_up_fill(d->be.ctx, &d->st, &g, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill);
                else {        /* a backend without deferred payloads (or OBJWORLD UP sampling): wait for the job right here (same draw, same frame) */
                    uint8_t *fs = sa2v_cpk_scratch();   /* the 2c build scratch: free until the next build (K5) */
                    const uint32_t tk_ = cd.fill->post(cd.fill, fs);
                    sa2v_d3d9_fill_wait(cd.fill, tk_);
                    if (__builtin_expect(sa2v_d3d9_lbk_tap_up != NULL, 0)) sa2v_d3d9_lbk_tap_up(3, &d->st, &g, fs, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                    else if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) sa2v_d3d9_lbk_tap(3, &d->st, &g);
                    if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) { fr_anim_pop(d, &fsv); unbind_stream0(d, 0); return 0; }
                    BE(d, draw_up, &d->st, &g, fs, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                }
            } else {
                if (__builtin_expect(sa2v_d3d9_lbk_tap_up != NULL, 0)) sa2v_d3d9_lbk_tap_up(3, &d->st, &g, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                else if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) sa2v_d3d9_lbk_tap(3, &d->st, &g);
                if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) { fr_anim_pop(d, &fsv); unbind_stream0(d, 0); return 0; }
                BE(d, draw_up, &d->st, &g, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
            }
            NCE_T1(57);
            { NCE_T0(); clear_dirty(d); fr_anim_pop(d, &fsv); unbind_stream0(d, 0); NCE_T1(58); }
            return 0;
        }
    }
    if (__builtin_expect(fe_up_alias != NULL, 0) && v == v_game) { v = fe_up_alias; pm_ref_ok = 1; }   /* native-mt F: the same bytes, already placed in the UP ring (no gate above replaced them) */
    if (__builtin_expect(sa2v_d3d9_pmerge != 0 && sa2v_d3d9_lbk_tap_up == NULL && sa2v_d3d9_lbk_tap == NULL && !sa2v_fr_anim_cur, 0) && bytes <= PM_MAX_BYTES && pm_take(d, &g, v, (uint32_t)bytes)) { pm_ref_ok = 0; unbind_stream0(d, 0); return 0; }
    pm_ref_ok = 0;
    fr_anim_sv fsv2; fr_anim_push(d, &fsv2);
    if (__builtin_expect(sa2v_d3d9_lbk_tap_up != NULL, 0)) sa2v_d3d9_lbk_tap_up(2, &d->st, &g, v, (uint32_t)bytes, NULL, 0);
    else if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) sa2v_d3d9_lbk_tap(2, &d->st, &g);
    if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) { fr_anim_pop(d, &fsv2); unbind_stream0(d, 0); return 0; }
    BE(d, draw_up, &d->st, &g, v, (uint32_t)bytes, NULL, 0);
    clear_dirty(d);
    fr_anim_pop(d, &fsv2);
    unbind_stream0(d, 0);
    return 0;
#undef g
}
/* native-mt F (mt_ptcl=4, native/sa2v_neptcl.inc): one particle run without the guest chain 0x41C070 -> 0x867D60 and its COM dispatch, as nce_cup below:
 * the declaration as the chain sets it, then the DrawPrimitiveUP method itself on the game's buffer (every gate of the stock path runs unchanged on the
 * game's bytes). `alias` (or NULL) = the same vertex bytes already written into the backend's UP ring by the plan job: when no gate replaced the
 * vertices, the backend call (or the particle_merge batch, by reference while it holds this one draw) gets the alias, so the submission thread records the
 * draw in place and core 0 copies nothing. The caller writes the chain's guest-visible stores. 0 = nothing done. */
int sa2v_d3d9_fog_set_direct(const uint8_t *g, uint32_t dev, const float c50_51[8]) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || FJ_ON() || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t vt, fn;
    memcpy(&vt, g + dev, 4);
    if (vt < 0x10000u) return 0;
    memcpy(&fn, g + vt + 0xF4u, 4);
    if (fn != 0x00866E30u) return 0;
    if (memcmp(d->st.psf[0x32], c50_51, 32u) == 0) {
        d->stats.sets += 2u; d->stats.sets_redundant += 2u;
        return 1;
    }
    sa2v_d3d9_fe_set_consts_host(d, 1, 0x32u, c50_51, 2u);
    return 1;
}
int sa2v_d3d9_ptcl_draw_batch(uint32_t decl_addr, int set_decl, const void *items, uint32_t n) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !fj_thr || !items || n < 2u || n > 128u || NOD3D2() || d->rt->trace || d->rt->trapped) return 0;
    if (sa2v_fe_cap.on || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up || sa2v_diag_quads || sa2v_hud_dump || sa2v_evdraw_frame >= 0 || sa2v_longtri_n > 0 || sa2v_cpk_pending) return 0;
    SA2V_DLO_FLUSH(__LINE__);
    /* Wave 26 fix: 3D world particles (0x491BF0) are pre-transformed to view space and use identity world matrix vsf[0..2][3]==0,
     * so d3d9_2d_matrix(&d->st) was ALWAYS true and killed R_PTCL_BATCH 100%! Solo HUD-depth quads are already filtered in sa2v_neptcl.inc. */
    const uint32_t orig_decl = d->st.decl, orig_tex0 = d->st.tex[0];
    if (set_decl) {
        const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (id < 0) return 0;
        sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    }
    const sa2v_gfx_ptcl_item *it = (const sa2v_gfx_ptcl_item *)items;
    if (d->st.tex[0] != it[0].tex0) sa2v_d3d9_fe_set_texture_id(d, 0u, it[0].tex0);
    if (pm.n) PMF(d, PMR_STATE);
    if (!sa2v_gfx_thread_ptcl_batch(fj_thr, &d->st, it, n)) {
        if (d->st.decl != orig_decl) sa2v_d3d9_fe_set_decl_id(d, orig_decl);
        if (d->st.tex[0] != orig_tex0) sa2v_d3d9_fe_set_texture_id(d, 0u, orig_tex0);
        return 0;
    }
    const uint32_t last_tex0 = it[n - 1u].tex0;
    if (d->st.tex[0] != last_tex0) {
        bind_swap_fp(d, &d->st.tex[0], last_tex0, FP_TEX);
        if (sa2v_d1_acc_on)  { d1_acc.tex  |= 1u; d1_acc.cat  |= SA2V_DIRTY_TEXTURES; }
        if (sa2v_rv2_acc_on) { rv2_acc.tex |= 1u; rv2_acc.cat |= SA2V_DIRTY_TEXTURES; }
        if (sa2v_ar_acc_on)  { ar_acc.tex  |= 1u; ar_acc.cat  |= SA2V_DIRTY_TEXTURES; }
    }
    ar_non_ar_gen++;
    d->stats.draws_up += n; d->stats.draws += n;
    clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count, uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped) return 0;
    if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
    /* Fast path for stitched multi-particle 3D runs (count > 2 => >4 verts, never a solo 2D HUD quad): bypass m_DrawPrimitiveUP's HUD/movie/overlay/pm_take gauntlet */
    if (count > 2u && !sa2v_fe_cap.on && !sa2v_d3d9_lbk_tap && !sa2v_d3d9_lbk_tap_up && !sa2v_diag_quads && !sa2v_hud_dump && sa2v_evdraw_frame < 0 && sa2v_longtri_n <= 0 && !sa2v_cpk_pending) {
        const uint32_t nv = count + 2u, bytes = nv * stride;
        const uint8_t *v = (const uint8_t *)(alias ? alias : (src ? src : sa2v_gp(d->rt, guest_ptr, bytes)));
        if (v) {
            sa2v_gfx_inst it;
            if (sa2v_dlo_pend && fj_thr && dlo_take_up_try(d, &it, 1)) {
                union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
                gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
                gz.s.prim = 5u; gz.s.prim_count = count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
                if (pm.n) PMF(d, PMR_STATE);
                sa2v_gfx_state *s = &d->st;
                RV2I_CARRY(d);
                if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, v, bytes, NULL, 0, &it)) {
                    ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++;
                    clear_dirty(d); unbind_stream0(d, 0);
                    return 1;
                }
                d3d9_strip_inst_dirty(s);
                d->be.draw_inst(d->be.ctx, s, &it);
                clear_dirty(d);
                d->stats.draws_up++; d->stats.draws++;
                BE(d, draw_up, &d->st, &gz.s, v, bytes, NULL, 0);
                clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
                return 1;
            }
            SA2V_DLO_FLUSH(__LINE__);
            if (d3d9_vs_is_3d(d) || !d3d9_2d_matrix(&d->st)) {
                union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
                gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
                gz.s.prim = 5u; gz.s.prim_count = count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
                d->stats.draws_up++; d->stats.draws++;
                BE(d, draw_up, &d->st, &gz.s, v, bytes, NULL, 0);
                clear_dirty(d); unbind_stream0(d, 0);
                return 1;
            }
        }
    }
    const uint32_t a[4] = { 5u, count, guest_ptr, stride };
    fe_up_alias = (const uint8_t *)alias; fe_up_src = (const uint8_t *)src;   /* src (mt_ptcl=5, or NULL): the run's bytes in host memory, NOT in the game's buffer; valid until the walk ends (a particle_merge batch copies them unless it holds the alias) */
    m_DrawPrimitiveUP(d->rt, NULL, a);
    fe_up_alias = NULL; fe_up_src = NULL;
    return 1;
}
/* native-mt F: an arena in the backend's UP ring for data a helper thread writes (owner job gj: sa2v_gfx_job_up_arena's lifetime rules C-J5 / C-J6 apply;
 * the writer ends with sa2v_gfx_job_finish). Poster = the ring's producer (core 0). *begun = 1 when gj was begun (the writer must finish it). NULL = none. */
uint8_t *sa2v_d3d9_fe_up_arena(sa2v_gfx_job *gj, uint32_t bytes, uint32_t *cap, int *begun) {
    *cap = 0; *begun = 0;
    if (!fj_thr || !sa2v_d3d9_nce_dev || NOD3D2() || !sa2v_gfx_job_idle(gj)) return NULL;
    sa2v_gfx_job_begin(gj, fj_v2); *begun = 1;
    const uint32_t n = sa2v_gfx_job_up_arena(fj_thr, gj, bytes);
    if (!n) return NULL;
    *cap = n; return gj->up_dst;
}
int sa2v_d3d9_fe_up_live(const sa2v_gfx_job *gj) { return fj_thr && sa2v_gfx_job_up_live(fj_thr, gj); }
/* NCE nce_cup=1: the compact UP draw of an unflagged 0x42E1E0 strip without the guest chain 0x41C620 -> 0x41C070 -> 0x867D60 and its COM dispatch: the declaration as the chain sets it, the pending compact draw handed
 * over, then the DrawPrimitiveUP method itself (every gate of the stock path, HUD / movie / overlay included, runs unchanged). The caller writes the chain's guest-visible stores. 0 = nothing done. */
int sa2v_d3d9_nce_draw_up_direct(const void *cdv, uint32_t decl_addr, int set_decl) {
    FJ_FOREIGN(0);
    const sa2v_cpk_draw *cd = (const sa2v_cpk_draw *)cdv;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || cd->gpu) return 0;
    extern int sa2v_skinmenu_open __attribute__((weak));
    const uint32_t cvs = cd->stride ? cd->stride : 32u;
    if (__builtin_expect(!sa2v_fe_cap.on && !sa2v_d3d9_lbk_tap && !sa2v_d3d9_lbk_tap_up && !sa2v_fr_anim_cur && sa2v_evdraw_frame < 0 && !sa2v_diag_quads && sa2v_longtri_n <= 0 &&
        !(sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) &&
        cd->prim_count > 0 && cd->nvtx > 0 && cd->nexp > 0 && cd->guest_ptr != 0, 1)) {
        int64_t id = 0;
        if (set_decl) { id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; }
        sa2v_gfx_inst it;
        int taken = 0;
        if (sa2v_dlo_pend && fj_thr) taken = dlo_take_up_try(d, &it, 0);
        if (!taken) {
            SA2V_DLO_FLUSH(__LINE__);
            if (d3d9_2d_matrix(&d->st)) goto stock_path;
        }
        if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
        union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
        gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
        gz.s.prim = 5u; gz.s.prim_count = cd->prim_count; gz.s.indexed = 1; gz.s.index_format = 101;
        gz.s.vertices = cd->nvtx; gz.s.stride = cvs; gz.s.up = 2;
        d->stats.draws_up++; d->stats.draws++;
        if (taken) {
            if (pm.n) PMF(d, PMR_STATE);
            sa2v_gfx_state *s = &d->st;
            RV2I_CARRY(d);
            int ok = 0;
            if (cd->fill) ok = sa2v_gfx_thread_draw_up_fill_mtx(fj_thr, s, &gz.s, cd->nvtx * cvs, cd->idx, cd->nexp * 2u, cd->fill, &it);
            else ok = sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, cd->vtx, cd->nvtx * cvs, cd->idx, cd->nexp * 2u, &it);
            if (!ok) {
                d3d9_strip_inst_dirty(s);
                d->be.draw_inst(d->be.ctx, s, &it);
                clear_dirty(d);
                if (cd->fill) d->be.draw_up_fill(d->be.ctx, NULL, &gz.s, cd->nvtx * cvs, cd->idx, cd->nexp * 2u, cd->fill);
                else BE(d, draw_up, &d->st, &gz.s, cd->vtx, cd->nvtx * cvs, cd->idx, cd->nexp * 2u);
                clear_dirty(d);
                dlo_take_up_finish(d);
            } else { ar_non_ar_gen++; clear_dirty(d); }
            unbind_stream0(d, 0);
            return 1;
        }
        if (cd->fill) {
            PMF(d, PMR_BE);
            RV2I_CARRY(d);
            if (d->be.draw_up_fill) d->be.draw_up_fill(d->be.ctx, &d->st, &gz.s, cd->nvtx * cvs, cd->idx, cd->nexp * 2u, cd->fill);
            else {
                uint8_t *fs = sa2v_cpk_scratch();
                const uint32_t tk_ = cd->fill->post(cd->fill, fs);
                sa2v_d3d9_fill_wait(cd->fill, tk_);
                BE(d, draw_up, &d->st, &gz.s, fs, cd->nvtx * cvs, cd->idx, cd->nexp * 2u);
            }
        } else BE(d, draw_up, &d->st, &gz.s, cd->vtx, cd->nvtx * cvs, cd->idx, cd->nexp * 2u);
        clear_dirty(d);
        unbind_stream0(d, 0);
        return 1;
    }
stock_path:
    SA2V_DLO_FLUSH(__LINE__);
    if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
    sa2v_chunkpkt_set_pending(cd);
    const uint32_t a[4] = { 5u, cd->prim_count, cd->guest_ptr, cvs };
    m_DrawPrimitiveUP(d->rt, NULL, a);
    sa2v_chunkpkt_clear_pending();
    return 1;
}
/* NCX (native/sa2v_ncx.h): an unflagged 0x42E1E0 strip of a rigid model drawn from a static block of MODEL-SPACE vertices, the node matrix m12 (3 rows x 4, the game's current
 * matrix: what its CPU vertex pass multiplies by) in VS c0-2 (position) and c12-14 (normal) for this one draw. Equivalence with the stock draw (view-space vertices, c0-3 / c12-14 =
 * identity) holds only when (checked here, per draw; `why` gets the refusal): the bound VS is the universal shader 5507882cdba5 (r1 = pos * c0-3, normal = nrm(nrm(n) * c12-14)), its
 * texgen selector c140.x >= 2 (plain UV: the other modes read the RAW position / normal), the PS reads only TEXCOORD3 (lit colour) and TEXCOORD7 (UV) (the other interpolants are
 * projections of the raw position), and the registers c0-3 / c12-14 hold the identity (after the deferred dl_obj upload). The registers are restored before returning, so nothing
 * else can observe the override. dry = 1: only the checks (verify mode). Returns 1 = drawn (or would be), 0 = refused: the caller draws the stock way. */
uint32_t sa2v_d3d9_ncx_vs_seen[2];   /* host: length / hash of the last VS that was refused (to find the constant below) */
static uint32_t ncx_fnv(const uint8_t *p, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
/* which interpolants a ps_3_0 program reads: 0 = something NCX cannot keep equal (a colour input, TEXCOORD1 / 2 = the raw normal / UV0 copy, TEXCOORD0.xyz = the raw position),
 * 1 = only TEXCOORD3 (lit colour), TEXCOORD7 (UV) and TEXCOORD0.w (depth, the fog variants), 2 = also TEXCOORD4-6 (the five projections of the raw position through c164-182: shadow
 * and light textures; kept equal by composing those rows with the node matrix for the draw) */
static int ncx_ps_ok(const uint8_t *code, uint32_t bytes) {
    if (bytes < 8u || (bytes & 3u)) return 0;
    const uint32_t n = bytes / 4u; uint32_t t; memcpy(&t, code, 4);
    if (t != 0xFFFF0300u) return 0;
    int cls = 1, tc0 = -1, ended = 0;
    for (uint32_t i = 1; i < n; ) {
        memcpy(&t, code + 4u * i, 4);
        const uint32_t op = t & 0xFFFFu;
        if (op == 0xFFFFu) { ended = 1; break; }
        if (op == 0xFFFEu) { i += 1u + ((t >> 16) & 0x7FFFu); continue; }
        const uint32_t len = (t >> 24) & 0xFu;
        if (i + len >= n) return 0;
        if (op == 0x1Fu) {
            if (len != 2u) return 0;
            uint32_t u, r; memcpy(&u, code + 4u * (i + 1u), 4); memcpy(&r, code + 4u * (i + 2u), 4);
            const uint32_t rt = ((r >> 28) & 7u) | ((r >> 8) & 0x18u);
            if (rt == 10u) { /* sampler */ }
            else if (rt == 1u) {
                const uint32_t usage = u & 0x1Fu, ui = (u >> 16) & 0xFu;
                if (usage != 5u) return 0;
                if (ui == 0u) tc0 = (int)(r & 0x7FFu);
                else if (ui >= 4u && ui <= 6u) cls = 2;
                else if (ui != 3u && ui != 7u) return 0;
            } else return 0;
        } else if (op != 0x51u && op != 0x30u && op != 0x2Fu && tc0 >= 0) {   /* (def / defi / defb carry raw constants) every operand naming the TEXCOORD0 input must read .w only */
            for (uint32_t k = 1; k <= len; k++) {
                uint32_t r; memcpy(&r, code + 4u * (i + k), 4);
                if (!(r & 0x80000000u) || (((r >> 28) & 7u) | ((r >> 8) & 0x18u)) != 1u || (int)(r & 0x7FFu) != tc0) continue;
                if (k == 1u || ((r >> 16) & 0xFFu) != 0xFFu) return 0;   /* (the first operand is the destination: never an input; anything but .wwww reads the raw position) */
            }
        }
        i += 1u + len;
    }
    return ended ? cls : 0;
}
#if !defined(__arm__) && !defined(__vita__)
/* host probe (tools/ncxcov): the programs and the registers bound right now: VS length / FNV, PS length / FNV / ncx_ps_ok class, c140, identity of c0-3 and c12-14 */
int sa2v_d3d9_ncx_probe(uint32_t *o, float *c140) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 0;
    const uint32_t vs = d->st.vs, ps = d->st.ps;
    if (!vs || !ps || vs > d->com->nobjs || ps > d->com->nobjs) return 0;
    const sa2v_d3d_res *rv = RES(&d->com->objs[vs - 1u]), *rp = RES(&d->com->objs[ps - 1u]);
    o[0] = rv->aux; o[1] = ncx_fnv(d->rt->mem + rv->store, rv->aux); o[2] = rp->aux; o[3] = ncx_fnv(d->rt->mem + rp->store, rp->aux); o[4] = (uint32_t)ncx_ps_ok(d->rt->mem + rp->store, rp->aux);
    static const float id[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
    o[5] = 1; for (unsigned r = 0; r < 4; r++) for (unsigned k = 0; k < 4; k++) if (d->st.vsf[r][k] != id[r][k]) o[5] = 0;
    o[6] = 1; for (unsigned r = 0; r < 3; r++) for (unsigned k = 0; k < 3; k++) if (d->st.vsf[12u + r][k] != id[r][k]) o[6] = 0;
    memcpy(c140, d->st.vsf[140], 16);
    return 1;
}
const uint8_t *sa2v_d3d9_ncx_probe_prog(int ps, uint32_t *len) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return NULL;
    const uint32_t id = ps ? d->st.ps : d->st.vs; if (!id || id > d->com->nobjs) return NULL;
    const sa2v_d3d_res *r = RES(&d->com->objs[id - 1u]); *len = r->aux; return d->rt->mem + r->store;
}
#endif
int sa2v_d3d9_ncx_k40;   /* ncx_40 (sa2v_ncx.h): set by the 0x42F2B0 NCX path around sa2v_d3d9_ncx_draw_up: a stride-24 {position, normal} draw whose texgen rows may be composed */
void sa2v_d3d9_ncx_vsf(float (*out)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (d) memcpy(out, d->st.vsf, 256u * 16u); }
int sa2v_d3d9_ncx_draw_up(const void *cdv, uint32_t decl_addr, int set_decl, const float *m12, int dry, uint32_t *why) {
    FJ_FOREIGN(0);
    const sa2v_cpk_draw *cd = (const sa2v_cpk_draw *)cdv;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    NCE_T0();   /* ids 71 / 72 */
    *why = 0;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_dlo_chk) return 0;
    *why = 1;
    static uint32_t vs_ok_id, vs_ok_store, ps_ok_id, ps_ok_store, ps_bad_id, ps_bad_store; static int ps_ok_cls;
    const uint32_t vs = d->st.vs, ps = d->st.ps;
    if (!vs || !ps || vs > d->com->nobjs || ps > d->com->nobjs) return 0;
    const sa2v_d3d_res *rv = RES(&d->com->objs[vs - 1u]), *rp = RES(&d->com->objs[ps - 1u]);
    if (vs != vs_ok_id || rv->store != vs_ok_store) {
        const uint32_t h = ncx_fnv(d->rt->mem + rv->store, rv->aux);
        if (rv->aux != NCX_VS_LEN || h != NCX_VS_HASH) { sa2v_d3d9_ncx_vs_seen[0] = rv->aux; sa2v_d3d9_ncx_vs_seen[1] = h; return 0; }
        vs_ok_id = vs; vs_ok_store = rv->store;
    }
    *why = 2;
    if (!m12) {   /* ncx_f29 (sa2v_ncx.h): a flagged call's strip: the block holds the stock vertex bytes themselves (model space = what the copy pass put in the slots); no constant is overridden, so no
                   * shader / register condition applies (the VS check above is kept as the unflagged path's guard). The same draw as below without the override. */
        *why = 5;
        const uint32_t bk0 = cd->gpu - 1u;
        const uint32_t st = cd->stride ? cd->stride : 32u;
        if (!cd->gpu || bk0 >= NCE_MAXBLK || !nce_blk[bk0].vb || !nce_blk[bk0].ib || (st != 32u && !(sa2v_d3d9_ncx_k40 && st == 24u))) return 0;
        if (dry) return 1;
        if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
        if (!sa2v_fr_anim_cur && !sa2v_d3d9_lbk_tap && !sa2v_d1_cap && !sa2v_fe_cap.on && d2_draw(d, cd)) {
            *why = 0u;
            NCE_T1(71);
            return 1;
        }
        if (__builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(__LINE__);
        sa2v_chunkpkt_set_pending(cd);
        const uint32_t a0[4] = { 5u, cd->prim_count, cd->guest_ptr, st };
        NCE_T1(71);
        m_DrawPrimitiveUP(d->rt, NULL, a0);
        *why = sa2v_chunkpkt_clear_pending() ? 6u : 0u;
        return 1;
    }
    if (ps != ps_ok_id || rp->store != ps_ok_store) {
        if (ps == ps_bad_id && rp->store == ps_bad_store) return 0;
        const int cls = ncx_ps_ok(d->rt->mem + rp->store, rp->aux);
        if (!cls) { ps_bad_id = ps; ps_bad_store = rp->store; return 0; }
        ps_ok_id = ps; ps_ok_store = rp->store; ps_ok_cls = cls;
    }
    const int k40 = sa2v_d3d9_ncx_k40;
    if (cd->stride == 24u && ps_ok_cls != 1 && !k40) return 0;   /* ncx_t23 (24-byte vertices): only the pixel shaders that read the lit colour, the UV and the depth; not the projection variants */
    *why = 3;
    int tg = 0;   /* ncx_40 texgen (the UV o8 from c160-162 x the RAW normal (1 <= c140.x < 2) or position (c140.x < 1)): those rows composed with the node matrix for the draw, 1 = 3x3 (normal), 2 = full (position) */
    if (!(d->st.vsf[140][0] >= 2.0f)) { const float t = d->st.vsf[140][0]; if (!k40 || t != t) return 0; tg = t >= 1.0f ? 1 : 2; }
    if (__builtin_expect(sa2v_dlo_pend, 0)) {
        extern int sa2v_dlo_pending_is_id(void) __attribute__((weak));
        if (&sa2v_dlo_pending_is_id && !sa2v_dlo_pending_is_id()) { *why = 4; return 0; }
        sa2v_dlo_flush_fn(__LINE__);
    }
    *why = 4;
    { static const float id[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
      for (unsigned r = 0; r < 4; r++) for (unsigned k = 0; k < 4; k++) if (d->st.vsf[r][k] != id[r][k]) return 0;
      for (unsigned r = 0; r < 3; r++) for (unsigned k = 0; k < 3; k++) if (d->st.vsf[12u + r][k] != id[r][k]) return 0; }
    *why = 5;
    const uint32_t bk = cd->gpu - 1u;
    if (!cd->gpu || bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    if (dry) return 1;
    if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
    const int proj = ps_ok_cls == 2;
    {
        extern int sa2v_rv2_capon __attribute__((weak));
        if (d->be.draw_ncx && !sa2v_fr_anim_cur && !sa2v_d3d9_lbk_tap && !sa2v_d1_cap && !sa2v_fe_cap.on && !(&sa2v_rv2_capon != NULL && sa2v_rv2_capon != 0)) {
            PMF(d, PMR_BE); DLO_CHK(d); RV2I_CARRY(d);
            sa2v_gfx_ncx nx; memset(&nx, 0, sizeof nx);
            nx.draw.prim = 5; nx.draw.indexed = 1; nx.draw.base_vertex = cd->gbase;
            nx.draw.vertices = cd->nvtx; nx.draw.start_index = cd->gstart; nx.draw.prim_count = cd->prim_count;
            memcpy(nx.m12, m12, 48);
            nx.vb = nce_blk[bk].vb; nx.ib = nce_blk[bk].ib; nx.stride = cd->stride ? cd->stride : 24u;
            nx.flags = SA2V_NCX_F_NRM | (proj ? SA2V_NCX_F_PROJ : 0u) | (tg == 1 ? SA2V_NCX_F_TG1 : tg == 2 ? SA2V_NCX_F_TG2 : 0u);
            if (d->be.draw_ncx(d->be.ctx, &d->st, &nx)) {
                d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
                clear_dirty(d); unbind_stream0(d, 0);
                *why = 0;
                NCE_T1(71);
                return 1;
            }
        }
    }
    float sv[6][4], svp[19][4];
    PMF(d, PMR_STATE);
    memcpy(sv[0], d->st.vsf[0], 48); memcpy(sv[3], d->st.vsf[12], 48);
    for (unsigned r = 0; r < 3; r++) {
        memcpy(d->st.vsf[r], m12 + 4u * r, 16);
        memcpy(d->st.vsf[12u + r], m12 + 4u * r, 12);
    }
    d->st.vsf_dirty[0] |= 0x7007u; d->st.dirty |= SA2V_DIRTY_VSF;
    if (proj) {   /* c164-182 (five 3-row projections; rows 167 / 171 / 175 / 179 are not read): row' = row o M, so that row' . (p, 1) = row . (M p, 1) */
        memcpy(svp, d->st.vsf[164], sizeof svp);
        for (unsigned r = 0; r < 19; r++) {
            if ((r & 3u) == 3u) continue;
            const float x = svp[r][0], y = svp[r][1], z = svp[r][2]; float *o = d->st.vsf[164u + r];
            o[0] = (x * m12[0] + y * m12[4]) + z * m12[8]; o[1] = (x * m12[1] + y * m12[5]) + z * m12[9]; o[2] = (x * m12[2] + y * m12[6]) + z * m12[10];
            o[3] = ((x * m12[3] + y * m12[7]) + z * m12[11]) + svp[r][3];
        }
        d->st.vsf_dirty[5] |= 0x00777770u;
    }
    float svt[3][4];
    if (tg) {   /* c160-162: row' = row o M (3x3 for the normal mode: the normal's w is 0, the row's w stays), so that row' . (n, 0) = row . (M n, 0) / row' . (p, 1) = row . (M p, 1) */
        memcpy(svt, d->st.vsf[160], sizeof svt);
        for (unsigned r = 0; r < 3; r++) {
            const float x = svt[r][0], y = svt[r][1], z = svt[r][2]; float *o = d->st.vsf[160u + r];
            o[0] = (x * m12[0] + y * m12[4]) + z * m12[8]; o[1] = (x * m12[1] + y * m12[5]) + z * m12[9]; o[2] = (x * m12[2] + y * m12[6]) + z * m12[10];
            o[3] = tg == 2 ? ((x * m12[3] + y * m12[7]) + z * m12[11]) + svt[r][3] : svt[r][3];
        }
        d->st.vsf_dirty[5] |= 0x7u;
    }
    sa2v_chunkpkt_set_pending(cd);
    const uint32_t a[4] = { 5u, cd->prim_count, cd->guest_ptr, cd->stride ? cd->stride : 32u };
    NCE_T1(71);
    m_DrawPrimitiveUP(d->rt, NULL, a);
    { NCE_T0();
    const int lost = sa2v_chunkpkt_clear_pending();
    PMF(d, PMR_STATE);
    memcpy(d->st.vsf[0], sv[0], 48); memcpy(d->st.vsf[12], sv[3], 48);
    d->st.vsf_dirty[0] |= 0x7007u; d->st.dirty |= SA2V_DIRTY_VSF;
    if (proj) { memcpy(d->st.vsf[164], svp, sizeof svp); d->st.vsf_dirty[5] |= 0x00777770u; }
    if (tg) { memcpy(d->st.vsf[160], svt, sizeof svt); d->st.vsf_dirty[5] |= 0x7u; }
    *why = lost ? 6u : 0u;
    NCE_T1(72); }
    return 1;
}
/* NCX piece 3: the shadow-pass strip of a rigid model from the static position block (stride 12), the node matrix in c0-2 for the draw. Conditions (else 0 = the stock path): the bound VS is the
 * position-only shadow shader 4d21c49ddd99 (o0 = p x c0-3 x c8-11, nothing else, so no pixel-shader input can differ), c0-3 hold the identity. A direct static draw as nce_chain's (the UP method's 2D / HUD
 * gates read vertex bytes the guest buffer would not hold). */
int sa2v_d3d9_ncx_shd_draw(const void *cdv, uint32_t decl_addr, int set_decl, const float *m12, int dry, uint32_t *why) {
    FJ_FOREIGN(0);
    const sa2v_cpk_draw *cd = (const sa2v_cpk_draw *)cdv;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    *why = 0;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_dlo_chk) return 0;
    *why = 1;
    static uint32_t vs_ok_id, vs_ok_store;
    const uint32_t vs = d->st.vs;
    if (!vs || vs > d->com->nobjs) return 0;
    const sa2v_d3d_res *rv = RES(&d->com->objs[vs - 1u]);
    if (vs != vs_ok_id || rv->store != vs_ok_store) {
        if (rv->aux != 384u || ncx_fnv(d->rt->mem + rv->store, rv->aux) != 0x0C9B6C88u) return 0;
        vs_ok_id = vs; vs_ok_store = rv->store;
    }
    if (__builtin_expect(sa2v_dlo_pend, 0)) {
        extern int sa2v_dlo_pending_is_id(void) __attribute__((weak));
        if (&sa2v_dlo_pending_is_id && !sa2v_dlo_pending_is_id()) { *why = 4; return 0; }
        sa2v_dlo_flush_fn(__LINE__);
    }
    *why = 4;
    { static const float id[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
      for (unsigned r = 0; r < 4; r++) for (unsigned k = 0; k < 4; k++) if (d->st.vsf[r][k] != id[r][k]) return 0; }
    *why = 5;
    const uint32_t bk = cd->gpu - 1u;
    if (!cd->gpu || bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    if (dry) return 1;
    if (set_decl) { const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id); }
    {
        extern int sa2v_rv2_capon __attribute__((weak));
        if (d->be.draw_ncx && !sa2v_fr_anim_cur && !sa2v_d3d9_lbk_tap && !sa2v_d1_cap && !sa2v_fe_cap.on && !(&sa2v_rv2_capon != NULL && sa2v_rv2_capon != 0)) {
            PMF(d, PMR_BE); DLO_CHK(d); RV2I_CARRY(d);
            sa2v_gfx_ncx nx; memset(&nx, 0, sizeof nx);
            nx.draw.prim = 5; nx.draw.indexed = 1; nx.draw.base_vertex = cd->gbase;
            nx.draw.vertices = cd->nvtx; nx.draw.start_index = cd->gstart; nx.draw.prim_count = cd->prim_count;
            memcpy(nx.m12, m12, 48);
            nx.vb = nce_blk[bk].vb; nx.ib = nce_blk[bk].ib; nx.stride = cd->stride ? cd->stride : 24u;
            nx.flags = 0u;
            if (d->be.draw_ncx(d->be.ctx, &d->st, &nx)) {
                d->stats.draws_up++; d->stats.draws++; sa2v_d3d9_nce_fe_draws++;
                clear_dirty(d); unbind_stream0(d, 0);
                *why = 0;
                return 1;
            }
        }
    }
    float sv[3][4];
    PMF(d, PMR_STATE);
    memcpy(sv, d->st.vsf[0], 48); memcpy(d->st.vsf[0], m12, 48);
    d->st.vsf_dirty[0] |= 7u; d->st.dirty |= SA2V_DIRTY_VSF;
    const int ok = nce_draw_static(d, cd);
    memcpy(d->st.vsf[0], sv, 48);
    d->st.vsf_dirty[0] |= 7u; d->st.dirty |= SA2V_DIRTY_VSF;
    return ok;
}
/* Wave 26: fast check whether vsf[0..3] is already exact 4x4 identity with no pending dl_obj matrix (lets shadow bones 2..N skip redundant sa2v_dlo_set(identity) so R_NCX_BATCH coalesces!) */
int sa2v_d3d9_vsf03_is_id(void) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || sa2v_dlo_pend) return 0;
    const uint32_t *w = (const uint32_t *)(const void *)d->st.vsf[0];
    return ((w[0] ^ 0x3F800000u) | (w[5] ^ 0x3F800000u) | (w[10] ^ 0x3F800000u) | (w[15] ^ 0x3F800000u) |
            w[1] | w[2] | w[3] | w[4] | w[6] | w[7] | w[8] | w[9] | w[11] | w[12] | w[13] | w[14]) == 0u;
}
/* NCX piece 4: a shadow-pass strip as an indexed UP draw: the unique slot positions (12 bytes each, gathered by the caller from the slots the stock expansion would read) + the learned index per
 * expanded vertex. Same vertex bytes, same triangle sequence as the stock expanded DrawPrimitiveUP: no state or constant is touched. 0 = nothing done (the caller runs the stock walker + draw). */
int sa2v_d3d9_ncx_shd_up(const uint8_t *vtx, uint32_t nvtx, const uint16_t *idx, uint32_t nexp, uint32_t decl_addr, int set_decl) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || nexp < 3u) return 0;
    int64_t id = 0;
    if (set_decl) { id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; }
    sa2v_gfx_inst it;
    int taken = 0;
    if (sa2v_dlo_pend && fj_thr) taken = dlo_take_up_try(d, &it, 0);
    if (!taken && __builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(__LINE__);
    if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = 5; g.prim_count = nexp - 2u; g.vertices = nvtx; g.stride = 12; g.up = 1; g.indexed = 1; g.index_format = 101; g.min_vertex = 0;
    d->stats.draws_up++; d->stats.draws++;
    if (taken) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &g, vtx, nvtx * 12u, idx, nexp * 2u, &it)) {
            ar_non_ar_gen++; clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        BE(d, draw_up, &d->st, &g, vtx, nvtx * 12u, idx, nexp * 2u);
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    BE(d, draw_up, &d->st, &g, vtx, nvtx * 12u, idx, nexp * 2u);
    clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
/* neon34: deferred-fill version of sa2v_d3d9_ncx_shd_up (vertex worker gathers 12-byte positions directly into GXM UP ring) */
__attribute__((hot))
int sa2v_d3d9_ncx_shd_up_fill(uint32_t nvtx, const uint16_t *idx, uint32_t nexp, uint32_t decl_addr, int set_decl, const sa2v_gfx_fill *fill) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !d->be.draw_up_fill || !fill || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || nexp < 3u) return 0;
    /* Wave 30A: zero-overhead shadow bone fast path when D3D9 state is clean (bones 2..N skip put_state_pkt_ex) */
    if (__builtin_expect(!set_decl && !sa2v_dlo_pend && !pm.n && d->st.dirty == 0u && d->st.stream[0].vb == 0u && !sa2v_rv2i_carry_on && !sa2v_dlo_chk, 1)) {
        sa2v_gfx_draw g; memset(&g, 0, sizeof g);
        g.prim = 5; g.prim_count = nexp - 2u; g.vertices = nvtx; g.stride = 12; g.up = 1; g.indexed = 1; g.index_format = 101;
        d->stats.draws_up++; d->stats.draws++;
        d->be.draw_up_fill(d->be.ctx, NULL, &g, nvtx * 12u, idx, nexp * 2u, fill);
        return 1;
    }
    int64_t id = 0;
    if (set_decl) { id = sa2v_d3d9_fe_decl_id(d, decl_addr); if (id < 0) return 0; }
    sa2v_gfx_inst it;
    int taken = 0;
    if (sa2v_dlo_pend && fj_thr) taken = dlo_take_up_try(d, &it, 0);
    if (!taken && __builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(__LINE__);
    if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = 5; g.prim_count = nexp - 2u; g.vertices = nvtx; g.stride = 12; g.up = 1; g.indexed = 1; g.index_format = 101; g.min_vertex = 0;
    d->stats.draws_up++; d->stats.draws++;
    if (taken) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_fill_mtx(fj_thr, s, &g, nvtx * 12u, idx, nexp * 2u, fill, &it)) {
            ar_non_ar_gen++; clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        d->be.draw_up_fill(d->be.ctx, NULL, &g, nvtx * 12u, idx, nexp * 2u, fill);
        unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    BE(d, draw_up_fill, &d->st, &g, nvtx * 12u, idx, nexp * 2u, fill);
    clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
M(m_DrawIndexedPrimitiveUP) {   /* (type, minVertex, numVertices, primCount, pIndices, indexFmt, pVertices, stride) */
    DEV; (void)o;
    if (NOD3D2()) return 0;
    if (a[0] < 1 || a[0] > 6 || !a[3] || !a[4] || !a[6] || !a[7] || (a[5] != 101 && a[5] != 102)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint64_t vbytes = ((uint64_t)a[1] + a[2]) * a[7];
    uint64_t ibytes = (uint64_t)prim_verts(a[0], a[3]) * (a[5] == 101 ? 2u : 4u);
    if (vbytes > 0x4000000u || ibytes > 0x4000000u) return fail(d, SA2V_D3DERR_INVALIDCALL);
    const uint8_t *v = sa2v_gp(rt, a[6], (uint32_t)vbytes), *ix = sa2v_gp(rt, a[4], (uint32_t)ibytes);
    if (!v || !ix) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (__builtin_expect(sa2v_hud_dump >= 4, 0)) race_seq(d, rt, 1, a[0], a[3], a[7], v + (size_t)a[1] * a[7]);
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = a[0]; g.min_vertex = a[1]; g.vertices = a[2]; g.prim_count = a[3]; g.index_format = a[5]; g.stride = a[7]; g.indexed = 1; g.up = 1;
    d->stats.draws_up++; d->stats.draws++;
    if (sa2v_movie_stretch && !a[1] && vbytes <= 192u) {   /* the movie quad as an indexed UP draw (4 vertices + 6 indices): same stretch as m_DrawPrimitiveUP */
        extern int sa2v_movie_native_active(void) __attribute__((weak));
        const uint8_t *mt = gp_peek(rt, 0x01AEDE10u, 4); uint32_t mtv = 0; if (mt) memcpy(&mtv, mt, 4);
        if (!mtv && sa2v_movie_native_active) mtv = (uint32_t)sa2v_movie_native_active();
        if (mtv) {
            static uint8_t movi_scratch[192];
            sa2v_gfx_draw gv = g; gv.indexed = 0;   /* the stretch reads the vertex array only; the indices are unchanged */
            v = (const uint8_t *)sa2v_movie_stretch_adjust(&d->st, &gv, v, (uint32_t)vbytes, movi_scratch, sizeof movi_scratch);
        }
    }
    if (sa2v_hud_corners && ((sa2v_hud_chao_race & 2) || sa2v_hud_dump) && vbytes <= 4096u) {   /* H1 bit 2: the Chao Race name may be an indexed UP draw (no other HUD hook here) */
        const uint8_t *lp = gp_peek(rt, 0x01934B70u, 2), *mp = gp_peek(rt, 0x0174B040u, 4);
        int16_t lv = -1; uint32_t md = 0;
        if (lp) memcpy(&lv, lp, 2);
        if (mp) memcpy(&md, mp, 4);
        if (lv == 90 && md == 5u) {
            int32_t ar = -1; const uint8_t *ap = gp_peek(rt, 0x0134046Cu, 4);
            if (ap) memcpy(&ar, ap, 4);
            if (ar == 4) {
                static uint8_t ixr_scratch[4096];
                const int m2d = !sa2v_hud_need_2d || d3d9_2d_matrix(&d->st);
                sa2v_gfx_draw gv = g; gv.indexed = 0;   /* the vertex array only; the indices are unchanged */
                const uint8_t *const v_in = v;
                if (m2d && (sa2v_hud_chao_race & 2)) v = (const uint8_t *)sa2v_hud_chao_race_block(&d->st, &gv, v, (uint32_t)vbytes, 1, ixr_scratch, sizeof ixr_scratch);
                if (sa2v_hud_dump) sa2v_hud_chao_race_probe2(&d->st, &gv, v_in, (uint32_t)vbytes, 1, m2d, v != v_in);
            }
        }
    }
    if (__builtin_expect(sa2v_d3d9_lbk_tap_up != NULL, 0)) sa2v_d3d9_lbk_tap_up(3, &d->st, &g, v, (uint32_t)vbytes, ix, (uint32_t)ibytes);
    else if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) sa2v_d3d9_lbk_tap(3, &d->st, &g);
    if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) { unbind_stream0(d, 1); return 0; }
    BE(d, draw_up, &d->st, &g, v, (uint32_t)vbytes, ix, (uint32_t)ibytes);
    clear_dirty(d);
    unbind_stream0(d, 1);
    return 0;
}
/* native-mt E seam (sa2v_d3d9.h): the plain bodies of the two COM methods above, on host pointers; a bound thread goes to fj_draw_up */
static uint32_t fe_draw_up_any(sa2v_d3d9 *d, int indexed, uint32_t prim, uint32_t minv, uint32_t nverts, uint32_t count, const void *ix, uint32_t ifmt,
                               const void *v, uint32_t stride) {
    FJ_ROUTE(fj_draw_up(fj_, indexed, prim, minv, nverts, count, ix, ifmt, v, stride));
    if (NOD3D2()) return 0;
    sa2v_gfx_draw g; uint32_t vb = 0, ib = 0;
    if (!up_desc(&g, indexed, prim, minv, nverts, count, ix, ifmt, v, stride, &vb, &ib)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    d->stats.draws_up++; d->stats.draws++;
    if (!indexed && __builtin_expect(sa2v_d3d9_pmerge != 0 && sa2v_d3d9_lbk_tap_up == NULL, 0) && vb <= PM_MAX_BYTES && pm_take(d, &g, (const uint8_t *)v, vb)) { unbind_stream0(d, 0); return 0; }
    if (__builtin_expect(sa2v_d3d9_lbk_tap_up != NULL, 0)) sa2v_d3d9_lbk_tap_up(indexed ? 3 : 2, &d->st, &g, v, vb, indexed ? ix : NULL, ib);
    else if (__builtin_expect(sa2v_d3d9_lbk_tap != NULL, 0)) sa2v_d3d9_lbk_tap(indexed ? 3 : 2, &d->st, &g);
    if (__builtin_expect(sa2v_d3d9_lbk_dryrun, 0)) { unbind_stream0(d, indexed); return 0; }
    BE(d, draw_up, &d->st, &g, v, vb, indexed ? ix : NULL, ib);
    clear_dirty(d);
    unbind_stream0(d, indexed);
    return 0;
}
uint32_t sa2v_d3d9_fe_draw_up(sa2v_d3d9 *d, uint32_t prim, uint32_t count, const void *v, uint32_t stride) {
    FET_SCOPE(FET_DRAW_UP);
    return fe_draw_up_any(d, 0, prim, 0, 0, count, NULL, 0, v, stride);
}
uint32_t sa2v_d3d9_fe_draw_indexed_up(sa2v_d3d9 *d, uint32_t prim, uint32_t min_vertex, uint32_t num_vertices, uint32_t count,
                                      const void *ix, uint32_t index_fmt, const void *v, uint32_t stride) {
    FET_SCOPE(FET_DRAW_IUP);
    return fe_draw_up_any(d, 1, prim, min_vertex, num_vertices, count, ix, index_fmt, v, stride);
}

/* ----------------------------------------------------------------------------------------- resources: levels, locks, descs */
static void put_surface_desc(sa2v_rt *rt, uint32_t p, uint32_t type, uint32_t w, uint32_t h, const sa2v_d3d_res *r) {
    sa2v_wr32(rt, p, r->fmt); sa2v_wr32(rt, p + 4, type); sa2v_wr32(rt, p + 8, r->usage); sa2v_wr32(rt, p + 12, r->pool);
    sa2v_wr32(rt, p + 16, 0); sa2v_wr32(rt, p + 20, 0); sa2v_wr32(rt, p + 24, w); sa2v_wr32(rt, p + 28, h);
}
M(m_TexGetLevelDesc) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[1] || a[0] >= exposed_levels(r)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    put_surface_desc(rt, a[1], r->kind == SA2V_T_TEXTURE ? 3u : 1u, sa2v_level_dim(r->w, a[0]), sa2v_level_dim(r->h, a[0]), r);
    return 0;
}
M(m_VolGetLevelDesc) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[1] || a[0] >= exposed_levels(r)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr32(rt, a[1], r->fmt); sa2v_wr32(rt, a[1] + 4, 2u); sa2v_wr32(rt, a[1] + 8, r->usage); sa2v_wr32(rt, a[1] + 12, r->pool);
    sa2v_wr32(rt, a[1] + 16, sa2v_level_dim(r->w, a[0])); sa2v_wr32(rt, a[1] + 20, sa2v_level_dim(r->h, a[0])); sa2v_wr32(rt, a[1] + 24, sa2v_level_dim(r->d, a[0]));
    return 0;
}
/* A texture has at most one surface per (face, level): this function is the only place that creates level surfaces, and only
 * when the scan finds none. So a cached index that still names a live surface of (texture, face, level) is the object the
 * scan would return. */
int sa2v_d3d9_lvl_cache;
static uint32_t lvl_slot(uint32_t id, uint32_t face, uint32_t level) {
    return ((id * 0x9E3779B1u) ^ (level * 0x85EBCA77u) ^ (face * 0xC2B2AE3Du)) >> 22;   /* 10 bits: lvl_cache[1024] */
}
static sa2v_com_obj *level_surface(sa2v_d3d9 *d, sa2v_com_obj *tex, uint32_t face, uint32_t level) {
    uint32_t id = oidx(d, tex) + 1u, h = 0;
    if (sa2v_d3d9_lvl_cache) {
        h = lvl_slot(id, face, level);
        uint32_t c = d->lvl_cache[h];
        if (c && c <= d->com->nobjs) {
            const sa2v_d3d_res *r = &d->res[c - 1u];
            if (r->live && d->com->objs[c - 1u].live && r->kind == SA2V_T_SURFACE && r->parent == id && r->level == level && r->face == face) {
                d->stats.lvl_cache_hits++;
                return &d->com->objs[c - 1u];
            }
        }
    }
    d->stats.lvl_scans++;
    for (uint32_t i = 0; i < d->com->nobjs; i++)
        if (d->res[i].live && d->res[i].parent == id && d->res[i].level == level && d->res[i].face == face) {
            if (sa2v_d3d9_lvl_cache) d->lvl_cache[h] = (uint16_t)(i + 1u);
            return &d->com->objs[i];
        }
    sa2v_com_obj *s = new_obj(d, SA2V_T_SURFACE);
    if (!s) return NULL;
    if (sa2v_d3d9_lvl_cache) d->lvl_cache[h] = (uint16_t)(oidx(d, s) + 1u);
    sa2v_d3d_res *r = RES(s), *t = RES(tex);
    r->parent = id; r->level = (uint16_t)level; r->face = (uint16_t)face; r->fmt = t->fmt; r->usage = t->usage; r->pool = t->pool; r->levels = 1;
    r->w = sa2v_level_dim(t->w, level); r->h = sa2v_level_dim(t->h, level);
    s->refs = 0;
    announce(d, s);
    return s;
}
M(m_TexGetSurfaceLevel) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[1]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr32(rt, a[1], 0);
    if (a[0] >= exposed_levels(r)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *s = level_surface(d, o, 0, a[0]);
    if (!s) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    o->refs++; sa2v_wr32(rt, a[1], s->addr); return 0;
}
M(m_CubeGetSurface) {        /* (face, level, ppSurface) */
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[2]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr32(rt, a[2], 0);
    if (a[0] >= 6u || a[1] >= exposed_levels(r)) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_com_obj *s = level_surface(d, o, a[0], a[1]);
    if (!s) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    o->refs++; sa2v_wr32(rt, a[2], s->addr); return 0;
}
M(m_SurfGetContainer) {
    DEV; (void)a; sa2v_d3d_res *r = RES(o); sa2v_com_obj *c = r->parent ? obj_of_id(d, r->parent) : NULL;
    if (!c || !a[1]) return fail(d, SA2V_E_NOINTERFACE);
    sa2v_wr32(rt, a[1], c->addr); c->refs++; return 0;
}
M(m_SurfGetDesc) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    put_surface_desc(rt, a[0], 1u, r->w, r->h, r); return 0;
}

/* Lock bookkeeping shared by textures, surfaces and buffers. `c` is the resource that owns the bytes. */
static uint32_t lock_image(sa2v_d3d9 *d, sa2v_com_obj *c, uint32_t face, uint32_t level, uint32_t out, uint32_t prect, uint32_t flags, uint32_t surf_addr UNU) {
    sa2v_rt *rt = d->rt; sa2v_d3d_res *r = RES(c);
    if (!out) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (r->locked) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (!(flags & LOCK_READONLY)) upload_settle(d, r);   /* the game is about to write bytes the backend may still read */
    uint32_t lw, lh;
    if (r->kind == SA2V_T_SURFACE) { lw = r->w; lh = r->h; level = 0; }
    else { if (level >= exposed_levels(r)) return fail(d, SA2V_D3DERR_INVALIDCALL); lw = sa2v_level_dim(r->w, level); lh = sa2v_level_dim(r->h, level); }
    if (!sa2v_fmt_bpp(r->fmt) && !sa2v_fmt_block(r->fmt)) {
        sa2v_trap(rt, "d3d9: LockRect on format %#x: this runtime has no bytes per pixel for it", r->fmt); return 0;
    }
    int32_t rc[4] = {0, 0, (int32_t)lw, (int32_t)lh}; int has = 0;
    if (prect) {
        const uint8_t *p = sa2v_gp(rt, prect, 16);
        if (!p) return fail(d, SA2V_D3DERR_INVALIDCALL);
        int32_t t[4]; memcpy(t, p, 16);
        if (t[0] < 0 || t[1] < 0 || t[2] <= t[0] || t[3] <= t[1] || (uint32_t)t[2] > lw || (uint32_t)t[3] > lh) return fail(d, SA2V_D3DERR_INVALIDCALL);
        memcpy(rc, t, 16); has = 1;
    }
    uint32_t pitch, rows, bytes, gaddr;
    if (r->kind == SA2V_T_SURFACE) {
        pitch = sa2v_fmt_pitch(r->fmt, lw); rows = sa2v_fmt_rows(r->fmt, lh); bytes = pitch * rows;
        if (!sa2v_d3d9_store(d, r, bytes)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
        gaddr = r->store;
    } else {
        if (r->store_dropped && !r->store && r->relocks < 255u && ++r->relocks == SA2V_D3D9_STICKY) {
            sa2v_d3d9_sticky_stores++;
            static unsigned nlog;
            if (nlog++ < 16 && d->rt->trace_fn) {
                extern __thread uint32_t sa2v_com_guest_return;
                char m[200]; snprintf(m, sizeof m, "d3d9: texture %#x (%ux%u fmt %#x pool %u usage %#x levels %u) relocked %u times: store kept (lock flags %#x, from %#x)",
                                      c->addr, r->w, r->h, r->fmt, r->pool, r->usage, r->levels, (unsigned)r->relocks, flags,
                                      sa2v_com_guest_return ? sa2v_com_guest_return : d->rt->cur_caller);
                d->rt->trace_fn(d->rt->trace_ctx, m);
            }
        }
        if (r->lazy_src) { FJ_SYNC(); sa2v_d3dx_realise(d, c); }       /* a lazy PNG texture is locked: its pixels must exist now */
        if (!(flags & 0x2000u)) sa2v_d3d9_store_refill(d, c, "LockRect", level, flags);   /* 0x2000 D3DLOCK_DISCARD */
        if (!sa2v_d3d9_level_ptr(d, c, face, level, &pitch, &rows, &bytes, &gaddr)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    }
    uint32_t blk = sa2v_fmt_block(r->fmt), bits = gaddr;
    if (blk) bits += ((uint32_t)rc[1] / 4u) * pitch + ((uint32_t)rc[0] / 4u) * blk;
    else bits += (uint32_t)rc[1] * pitch + (uint32_t)rc[0] * sa2v_fmt_bpp(r->fmt);
    sa2v_wr32(rt, out, pitch); sa2v_wr32(rt, out + 4, bits);
    r->locked = 1; r->lock_flags = flags; r->lock_level = level; r->lock_face = face; r->lock_pitch = pitch; r->lock_bits = bits;
    r->lock_has_rect = (uint8_t)has; memcpy(r->lock_rect, rc, 16);
    r->lock_rows = blk ? (uint32_t)(rc[3] + 3) / 4u : (uint32_t)rc[3];      /* rows from the level origin to the rect's bottom */
    r->lock_off = gaddr; r->lock_size = bytes;
    d->stats.locks++;
    return 0;
}
static uint32_t unlock_image(sa2v_d3d9 *d, sa2v_com_obj *c, uint32_t surface_addr) {
    sa2v_d3d_res *r = RES(c);
    if (!r->locked) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t origin = r->lock_off;                   /* guest address of the level origin */
    uint32_t pitch = r->lock_pitch, rows = r->lock_rows, bytes = rows * pitch;
    uint32_t w = r->kind == SA2V_T_SURFACE ? r->w : sa2v_level_dim(r->w, r->lock_level);
    uint32_t h = r->kind == SA2V_T_SURFACE ? r->h : sa2v_level_dim(r->h, r->lock_level);
    /* recorder info (sa2s_lock_info) */
    uint32_t *li = d->post_lock;
    li[0] = surface_addr ? surface_addr : c->addr; li[1] = (surface_addr && surface_addr != c->addr) ? c->addr : 0u; li[2] = r->lock_level; li[3] = r->lock_bits; li[4] = pitch; li[5] = rows;
    li[6] = bytes; li[7] = r->fmt; li[8] = w; li[9] = h; li[10] = r->lock_has_rect;
    memcpy(&li[11], r->lock_rect, 16); li[15] = r->lock_flags; li[16] = 0;
    d->post_locked = d->rt->mem + origin; d->post_locked_bytes = bytes; d->post_has_lock = 1;
    if (!(r->lock_flags & LOCK_READONLY)) {
        sa2v_gfx_resource g; res_desc(d, c, &g);
        sa2v_gfx_update u; memset(&u, 0, sizeof u);
        u.level = r->lock_level; u.face = r->lock_face; u.x = (uint32_t)r->lock_rect[0]; u.y = (uint32_t)r->lock_rect[1];
        u.w = (uint32_t)(r->lock_rect[2] - r->lock_rect[0]); u.h = (uint32_t)(r->lock_rect[3] - r->lock_rect[1]);
        u.pitch = pitch; u.rows = rows; u.bytes = bytes; u.data = d->rt->mem + origin;
        /* Upload de-duplication (sa2v_upload_cache.h): the Black Market rewrites six whole 512x512 ARGB levels every
         * frame. A whole level-0 write of a hot (repeatedly uploaded) ARGB texture whose bytes fingerprint the same as
         * the last upload skips the backend: no ring copy / fence, no swizzle, no GPU-storage rename. Any other write
         * to level 0 (sub-rectangle, D3DX, GPU copy, reset) forgets the fingerprint. */
        int unchanged = 0, lend = 0;
        if (r->lock_level == 0 && r->lock_face == 0) {
            if (r->kind == SA2V_T_TEXTURE && !(r->usage & 3u) && (r->fmt == 21u || r->fmt == 22u) && bytes >= 65536u &&
                u.x == 0 && u.y == 0 && u.w == w && u.h == h) {
                /* Lend instead of copy (gxm_thread: the worker reads the store itself; no 1 MB ring copy, no direct-call
                 * fence, the swizzle runs on the worker) when the store outlives the upload: sticky stores are freed only
                 * through store_free, which waits, as does the next writable LockRect. */
                lend = !d->cfg.no_upload_borrow && d->be.resource_update_borrowed && d->be.upload_wait &&
                       (r->relocks >= SA2V_D3D9_STICKY || d->cfg.keep_stores || !sa2v_d3d9_free_stores);
                if (!d->cfg.no_upload_dedup && (!lend || d->cfg.dedup_borrowed)) {
                    uint32_t scanned;
                    if (r->relocks >= SA2V_D3D9_STICKY) r->upload_cache.hot = SA2V_UPLOAD_HOT;   /* proven hot: no warm-up */
                    unchanged = sa2v_upload_unchanged(&r->upload_cache, u.data, bytes, &scanned);
                    d->stats.upload_hash_bytes += scanned;
                } else sa2v_upload_forget(&r->upload_cache);
            } else sa2v_upload_forget(&r->upload_cache);
        }
        if (unchanged) {
            d->stats.uploads_skipped++;
            d->stats.upload_bytes_skipped += bytes;
        } else if (lend) {
            PMF(d, PMR_BE); r->upload_ticket = d->be.resource_update_borrowed(d->be.ctx, &g, &u);
            d->stats.uploads_borrowed++;
        } else BE(d, resource_update, &g, &u);
    }
    r->locked = 0; d->stats.unlocks++;
    sa2v_d3d9_store_done(d, c, 0);
    return 0;
}
M(m_TexLockRect) {           /* (level, pLockedRect, pRect, flags) */
    DEV; (void)rt; return lock_image(d, o, 0, a[0], a[1], a[2], a[3], 0);
}
M(m_TexUnlockRect) { DEV; (void)rt; (void)a; return unlock_image(d, o, 0); }
M(m_CubeLockRect) {          /* (face, level, pLockedRect, pRect, flags) */
    DEV; (void)rt; if (a[0] >= 6u) return fail(d, SA2V_D3DERR_INVALIDCALL); return lock_image(d, o, a[0], a[1], a[2], a[3], a[4], 0);
}
M(m_CubeUnlockRect) { DEV; (void)rt; (void)a; return unlock_image(d, o, 0); }
M(m_SurfLockRect) {          /* (pLockedRect, pRect, flags) */
    DEV; (void)rt; sa2v_d3d_res *r = RES(o);
    if (r->parent) { sa2v_com_obj *t = obj_of_id(d, r->parent); return lock_image(d, t, r->face, r->level, a[0], a[1], a[2], o->addr); }
    return lock_image(d, o, 0, 0, a[0], a[1], a[2], o->addr);
}
M(m_SurfUnlockRect) {
    DEV; (void)rt; (void)a; sa2v_d3d_res *r = RES(o);
    if (r->parent) { sa2v_com_obj *t = obj_of_id(d, r->parent); return unlock_image(d, t, o->addr); }
    return unlock_image(d, o, o->addr);
}
M(m_BufLock) {               /* (offset, size, ppData, flags) */
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[2] || r->locked) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t size = a[1] ? a[1] : (r->w > a[0] ? r->w - a[0] : 0);
    if (a[0] > r->w || size > r->w - a[0] || !size) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (!sa2v_d3d9_store(d, r, r->w)) return fail(d, SA2V_D3DERR_OUTOFVIDEOMEMORY);
    sa2v_wr32(rt, a[2], r->store + a[0]);
    r->locked = 1; r->lock_off = a[0]; r->lock_size = size; r->lock_flags = a[3]; r->lock_bits = r->store + a[0];
    d->stats.locks++; return 0;
}
M(m_BufUnlock) {
    DEV; (void)rt; (void)a; sa2v_d3d_res *r = RES(o);
    if (!r->locked) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t *li = d->post_lock; memset(li, 0, 17 * 4);
    li[0] = o->addr; li[3] = r->lock_bits; li[5] = 1; li[6] = r->lock_size; li[15] = r->lock_flags; li[16] = r->lock_off;
    d->post_locked = d->rt->mem + r->lock_bits; d->post_locked_bytes = r->lock_size; d->post_has_lock = 1;
    if (!(r->lock_flags & LOCK_READONLY)) {
        sa2v_gfx_resource g; res_desc(d, o, &g);
        sa2v_gfx_update u; memset(&u, 0, sizeof u);
        u.x = r->lock_off; u.w = r->lock_size; u.bytes = r->lock_size; u.data = d->rt->mem + r->lock_bits; u.rows = 1; u.h = 1;
        BE(d, resource_update, &g, &u);
    }
    r->locked = 0; r->wgen++; d->stats.unlocks++; return 0;
}
M(m_BufGetDesc) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[0]) return fail(d, SA2V_D3DERR_INVALIDCALL);
    int vb = r->kind == SA2V_T_VB;
    sa2v_wr32(rt, a[0], vb ? 100u : r->fmt); sa2v_wr32(rt, a[0] + 4, vb ? 6u : 7u); sa2v_wr32(rt, a[0] + 8, r->usage);
    sa2v_wr32(rt, a[0] + 12, r->pool); sa2v_wr32(rt, a[0] + 16, r->w);
    if (vb) sa2v_wr32(rt, a[0] + 20, r->fmt);
    return 0;
}
M(m_GetFunction) {           /* (pData, pSizeOfData) */
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[1] || !r->store) return fail(d, SA2V_D3DERR_INVALIDCALL);
    if (!a[0]) { sa2v_wr32(rt, a[1], r->aux); return 0; }
    if (sa2v_rd32(rt, a[1]) < r->aux) return fail(d, SA2V_D3DERR_INVALIDCALL);
    sa2v_wr(rt, a[0], rt->mem + r->store, r->aux); sa2v_wr32(rt, a[1], r->aux); return 0;
}
M(m_GetDeclaration) {
    DEV; sa2v_d3d_res *r = RES(o);
    if (!a[1] || !r->store) return fail(d, SA2V_D3DERR_INVALIDCALL);
    uint32_t n = r->aux / 8u;
    if (!a[0]) { sa2v_wr32(rt, a[1], n); return 0; }
    sa2v_wr(rt, a[0], rt->mem + r->store, r->aux); sa2v_wr32(rt, a[1], n); return 0;
}

/* ----------------------------------------------------------------------------------------- method tables */
#define RESOURCE_ROWS \
    {0, 2, 0, "QueryInterface", m_QueryInterface}, {1, 0, 0, "AddRef", m_AddRef}, {2, 0, 0, "Release", m_Release}, \
    {3, 1, 0, "GetDevice", m_GetDevice}, {4, 4, 0, "SetPrivateData", NULL}, {5, 3, 0, "GetPrivateData", NULL}, \
    {6, 1, 0, "FreePrivateData", NULL}, {7, 1, 0, "SetPriority", m_zero}, {8, 0, 0, "GetPriority", m_zero}, \
    {9, 0, 0, "PreLoad", m_zero}, {10, 0, 0, "GetType", m_GetType}
#define BASETEX_ROWS \
    {11, 1, 0, "SetLOD", m_zero}, {12, 0, 0, "GetLOD", m_zero}, {13, 0, 0, "GetLevelCount", m_GetLevelCount}, \
    {14, 1, 0, "SetAutoGenFilterType", m_ok}, {15, 0, 0, "GetAutoGenFilterType", m_zero}, {16, 0, 0, "GenerateMipSubLevels", m_zero}
#define END_ROWS {0, 0, 0, NULL, NULL}
#define SIMPLE_ROWS \
    {0, 2, 0, "QueryInterface", m_QueryInterface}, {1, 0, 0, "AddRef", m_AddRef}, {2, 0, 0, "Release", m_Release}, \
    {3, 1, 0, "GetDevice", m_GetDevice}

static const sa2v_com_method ROWS_D3D9[] = {
    {0, 2, 0, "QueryInterface", m_QueryInterface}, {1, 0, 0, "AddRef", m_AddRef}, {2, 0, 0, "Release", m_Release},
    {3, 1, 0, "RegisterSoftwareDevice", NULL}, {4, 0, 0, "GetAdapterCount", m_GetAdapterCount},
    {5, 3, 0, "GetAdapterIdentifier", m_GetAdapterIdentifier}, {6, 2, 0, "GetAdapterModeCount", m_GetAdapterModeCount},
    {7, 4, 0, "EnumAdapterModes", m_EnumAdapterModes}, {8, 2, 0, "GetAdapterDisplayMode", m_GetAdapterDisplayMode},
    {9, 5, 0, "CheckDeviceType", m_CheckOK}, {10, 6, 0, "CheckDeviceFormat", m_CheckOK},
    {11, 6, 0, "CheckDeviceMultiSampleType", m_CheckMultiSample}, {12, 5, 0, "CheckDepthStencilMatch", m_CheckOK},
    {13, 4, 0, "CheckDeviceFormatConversion", m_CheckOK}, {14, 3, 0, "GetDeviceCaps", m_D3D9GetDeviceCaps},
    {15, 1, 0, "GetAdapterMonitor", m_GetAdapterMonitor}, {16, 6, 0, "CreateDevice", m_CreateDevice}, END_ROWS
};
static const sa2v_com_method ROWS_DEVICE[] = {
    {0, 2, 0, "QueryInterface", m_QueryInterface}, {1, 0, 0, "AddRef", m_AddRef}, {2, 0, 0, "Release", m_Release},
    {3, 0, 0, "TestCooperativeLevel", m_TestCooperativeLevel}, {4, 0, 0, "GetAvailableTextureMem", m_GetAvailableTextureMem},
    {5, 0, 0, "EvictManagedResources", m_ok}, {6, 1, 0, "GetDirect3D", m_GetDirect3D}, {7, 1, 0, "GetDeviceCaps", m_DevGetDeviceCaps},
    {8, 2, 0, "GetDisplayMode", m_GetDisplayMode}, {9, 1, 0, "GetCreationParameters", m_GetCreationParameters},
    {10, 3, 0, "SetCursorProperties", m_ok}, {11, 3, 0, "SetCursorPosition", m_zero}, {12, 1, 0, "ShowCursor", m_ShowCursor},
    {13, 2, 0, "CreateAdditionalSwapChain", NULL}, {14, 2, 0, "GetSwapChain", NULL}, {15, 0, 0, "GetNumberOfSwapChains", NULL},
    {16, 1, 0, "Reset", m_Reset}, {17, 4, 0, "Present", m_Present}, {18, 4, 0, "GetBackBuffer", m_GetBackBuffer},
    {19, 2, 0, "GetRasterStatus", NULL}, {20, 1, 0, "SetDialogBoxMode", m_ok}, {21, 3, 0, "SetGammaRamp", m_zero},
    {22, 2, 0, "GetGammaRamp", NULL}, {23, 8, 0, "CreateTexture", m_CreateTexture}, {24, 9, 0, "CreateVolumeTexture", m_CreateVolumeTexture},
    {25, 7, 0, "CreateCubeTexture", m_CreateCubeTexture}, {26, 6, 0, "CreateVertexBuffer", m_CreateVertexBuffer},
    {27, 6, 0, "CreateIndexBuffer", m_CreateIndexBuffer}, {28, 8, 0, "CreateRenderTarget", m_CreateRenderTarget},
    {29, 8, 0, "CreateDepthStencilSurface", m_CreateDepthStencilSurface}, {30, 4, 0, "UpdateSurface", NULL},
    {31, 2, 0, "UpdateTexture", NULL}, {32, 2, 0, "GetRenderTargetData", NULL}, {33, 2, 0, "GetFrontBufferData", NULL},
    {34, 5, 0, "StretchRect", NULL}, {35, 3, 0, "ColorFill", NULL}, {36, 6, 0, "CreateOffscreenPlainSurface", m_CreateOffscreenPlainSurface},
    {37, 2, 0, "SetRenderTarget", m_SetRenderTarget}, {38, 2, 0, "GetRenderTarget", m_GetRenderTarget},
    {39, 1, 0, "SetDepthStencilSurface", m_SetDepthStencilSurface}, {40, 1, 0, "GetDepthStencilSurface", m_GetDepthStencilSurface},
    {41, 0, 0, "BeginScene", m_BeginScene}, {42, 0, 0, "EndScene", m_EndScene}, {43, 6, 0, "Clear", m_Clear},
    {44, 2, 0, "SetTransform", NULL}, {45, 2, 0, "GetTransform", NULL}, {46, 2, 0, "MultiplyTransform", NULL},
    {47, 1, 0, "SetViewport", m_SetViewport}, {48, 1, 0, "GetViewport", m_GetViewport}, {49, 1, 0, "SetMaterial", NULL},
    {50, 1, 0, "GetMaterial", NULL}, {51, 2, 0, "SetLight", NULL}, {52, 2, 0, "GetLight", NULL}, {53, 2, 0, "LightEnable", NULL},
    {54, 2, 0, "GetLightEnable", NULL}, {55, 2, 0, "SetClipPlane", NULL}, {56, 2, 0, "GetClipPlane", NULL},
    {57, 2, 0, "SetRenderState", m_SetRenderState}, {58, 2, 0, "GetRenderState", m_GetRenderState},
    {59, 2, 0, "CreateStateBlock", NULL}, {60, 0, 0, "BeginStateBlock", NULL}, {61, 1, 0, "EndStateBlock", NULL},
    {62, 1, 0, "SetClipStatus", NULL}, {63, 1, 0, "GetClipStatus", NULL}, {64, 2, 0, "GetTexture", m_GetTexture},
    {65, 2, 0, "SetTexture", m_SetTexture}, {66, 3, 0, "GetTextureStageState", NULL}, {67, 3, 0, "SetTextureStageState", m_SetTextureStageState},
    {68, 3, 0, "GetSamplerState", m_GetSamplerState}, {69, 3, 0, "SetSamplerState", m_SetSamplerState},
    {70, 1, 0, "ValidateDevice", NULL}, {71, 2, 0, "SetPaletteEntries", NULL}, {72, 2, 0, "GetPaletteEntries", NULL},
    {73, 1, 0, "SetCurrentTexturePalette", NULL}, {74, 1, 0, "GetCurrentTexturePalette", NULL},
    {75, 1, 0, "SetScissorRect", m_SetScissorRect}, {76, 1, 0, "GetScissorRect", m_GetScissorRect},
    {77, 1, 0, "SetSoftwareVertexProcessing", NULL}, {78, 0, 0, "GetSoftwareVertexProcessing", NULL},
    {79, 1, 0, "SetNPatchMode", NULL}, {80, 0, 0, "GetNPatchMode", NULL},
    {81, 3, 0, "DrawPrimitive", m_DrawPrimitive}, {82, 6, 0, "DrawIndexedPrimitive", m_DrawIndexedPrimitive},
    {83, 4, 0, "DrawPrimitiveUP", m_DrawPrimitiveUP}, {84, 8, 0, "DrawIndexedPrimitiveUP", m_DrawIndexedPrimitiveUP},
    {85, 6, 0, "ProcessVertices", NULL}, {86, 2, 0, "CreateVertexDeclaration", m_CreateVertexDeclaration},
    {87, 1, 0, "SetVertexDeclaration", m_SetVertexDeclaration}, {88, 1, 0, "GetVertexDeclaration", m_GetVertexDeclaration},
    {89, 1, 0, "SetFVF", NULL}, {90, 1, 0, "GetFVF", NULL}, {91, 2, 0, "CreateVertexShader", m_CreateVertexShader},
    {92, 1, 0, "SetVertexShader", m_SetVertexShader}, {93, 1, 0, "GetVertexShader", m_GetVertexShader},
    {94, 3, 0, "SetVertexShaderConstantF", m_SetVertexShaderConstantF}, {95, 3, 0, "GetVertexShaderConstantF", m_GetVertexShaderConstantF},
    {96, 3, 0, "SetVertexShaderConstantI", m_SetVertexShaderConstantI}, {97, 3, 0, "GetVertexShaderConstantI", NULL},
    {98, 3, 0, "SetVertexShaderConstantB", m_SetVertexShaderConstantB}, {99, 3, 0, "GetVertexShaderConstantB", NULL},
    {100, 4, 0, "SetStreamSource", m_SetStreamSource}, {101, 4, 0, "GetStreamSource", m_GetStreamSource},
    {102, 2, 0, "SetStreamSourceFreq", m_SetStreamSourceFreq}, {103, 2, 0, "GetStreamSourceFreq", m_GetStreamSourceFreq},
    {104, 1, 0, "SetIndices", m_SetIndices}, {105, 1, 0, "GetIndices", m_GetIndices}, {106, 2, 0, "CreatePixelShader", m_CreatePixelShader},
    {107, 1, 0, "SetPixelShader", m_SetPixelShader}, {108, 1, 0, "GetPixelShader", m_GetPixelShader},
    {109, 3, 0, "SetPixelShaderConstantF", m_SetPixelShaderConstantF}, {110, 3, 0, "GetPixelShaderConstantF", m_GetPixelShaderConstantF},
    {111, 3, 0, "SetPixelShaderConstantI", m_SetPixelShaderConstantI}, {112, 3, 0, "GetPixelShaderConstantI", NULL},
    {113, 3, 0, "SetPixelShaderConstantB", m_SetPixelShaderConstantB}, {114, 3, 0, "GetPixelShaderConstantB", NULL},
    {115, 3, 0, "DrawRectPatch", NULL}, {116, 3, 0, "DrawTriPatch", NULL}, {117, 1, 0, "DeletePatch", NULL},
    {118, 2, 0, "CreateQuery", NULL}, END_ROWS
};
static const sa2v_com_method ROWS_TEXTURE[] = {
    RESOURCE_ROWS, BASETEX_ROWS, {17, 2, 0, "GetLevelDesc", m_TexGetLevelDesc}, {18, 2, 0, "GetSurfaceLevel", m_TexGetSurfaceLevel},
    {19, 4, 0, "LockRect", m_TexLockRect}, {20, 1, 0, "UnlockRect", m_TexUnlockRect}, {21, 1, 0, "AddDirtyRect", m_ok}, END_ROWS
};
static const sa2v_com_method ROWS_CUBETEX[] = {
    RESOURCE_ROWS, BASETEX_ROWS, {17, 2, 0, "GetLevelDesc", m_TexGetLevelDesc}, {18, 3, 0, "GetCubeMapSurface", m_CubeGetSurface},
    {19, 5, 0, "LockRect", m_CubeLockRect}, {20, 2, 0, "UnlockRect", m_CubeUnlockRect}, {21, 2, 0, "AddDirtyRect", m_ok}, END_ROWS
};
static const sa2v_com_method ROWS_VOLTEX[] = {
    RESOURCE_ROWS, BASETEX_ROWS, {17, 2, 0, "GetLevelDesc", m_VolGetLevelDesc}, {18, 2, 0, "GetVolumeLevel", NULL},
    {19, 3, 0, "LockBox", NULL}, {20, 1, 0, "UnlockBox", NULL}, {21, 1, 0, "AddDirtyBox", NULL}, END_ROWS
};
static const sa2v_com_method ROWS_SURFACE[] = {
    RESOURCE_ROWS, {11, 2, 0, "GetContainer", m_SurfGetContainer}, {12, 1, 0, "GetDesc", m_SurfGetDesc},
    {13, 3, 0, "LockRect", m_SurfLockRect}, {14, 0, 0, "UnlockRect", m_SurfUnlockRect}, {15, 1, 0, "GetDC", NULL},
    {16, 1, 0, "ReleaseDC", NULL}, END_ROWS
};
static const sa2v_com_method ROWS_BUFFER[] = {
    RESOURCE_ROWS, {11, 4, 0, "Lock", m_BufLock}, {12, 0, 0, "Unlock", m_BufUnlock}, {13, 1, 0, "GetDesc", m_BufGetDesc}, END_ROWS
};
static const sa2v_com_method ROWS_DECL[] = { SIMPLE_ROWS, {4, 2, 0, "GetDeclaration", m_GetDeclaration}, END_ROWS };
static const sa2v_com_method ROWS_SHADER[] = { SIMPLE_ROWS, {4, 2, 0, "GetFunction", m_GetFunction}, END_ROWS };

/* tables by stream kind, for the recorder's header and for D3DX (ctable lives in sa2v_d3dx.c) */
extern const sa2v_com_method sa2v_rows_ctable[];
const sa2v_com_method *sa2v_d3d9_rows(unsigned kind) {
    switch (kind) {
    case SA2V_T_D3D9: return ROWS_D3D9; case SA2V_T_DEVICE: return ROWS_DEVICE; case SA2V_T_TEXTURE: return ROWS_TEXTURE;
    case SA2V_T_CUBETEX: return ROWS_CUBETEX; case SA2V_T_VOLTEX: return ROWS_VOLTEX; case SA2V_T_SURFACE: return ROWS_SURFACE;
    case SA2V_T_VB: case SA2V_T_IB: return ROWS_BUFFER; case SA2V_T_DECL: return ROWS_DECL;
    case SA2V_T_VS: case SA2V_T_PS: return ROWS_SHADER; case SA2V_T_CTABLE: return sa2v_rows_ctable;
    default: return NULL;
    }
}
const char *sa2v_d3d9_kind_name(unsigned kind) {
    static const char *const n[SA2V_T_COUNT] = {
        "IDirect3D9", "IDirect3DDevice9", "IDirect3DTexture9", "IDirect3DCubeTexture9", "IDirect3DVolumeTexture9", "IDirect3DSurface9",
        "IDirect3DVolume9", "IDirect3DVertexBuffer9", "IDirect3DIndexBuffer9", "IDirect3DVertexDeclaration9", "IDirect3DVertexShader9",
        "IDirect3DPixelShader9", "IDirect3DStateBlock9", "IDirect3DSwapChain9", "IDirect3DQuery9", "ID3DXConstantTable" };
    return kind < SA2V_T_COUNT ? n[kind] : "?";
}

/* ----------------------------------------------------------------------------------------- the `after` hook (recorder feed) */
static void after_call(sa2v_com *com, sa2v_com_obj *o, unsigned slot, const sa2v_com_method *m, const uint32_t *args, uint32_t ret) {
    sa2v_d3d9 *d = (sa2v_d3d9 *)com->d3d9;
    if (!d) return;
    if (!d->be.on_call) { d->post_has_lock = 0; return; }
    sa2v_d3d_res *r = &d->res[oidx(d, o)];
    if (d->cull_req == 2u && r->kind == SA2V_T_DEVICE && slot == 81u) { d->cull_req = 0; d->post_has_lock = 0; return; }   /* a culled DrawPrimitive: not reported */
    sa2v_gfx_call c; memset(&c, 0, sizeof c);
    c.rt = d->rt; c.kind = r->kind; c.slot = slot; c.this_addr = o->addr; c.thread = d->rt->cur;
    c.argc = m->argc; c.args = args; c.eax = ret;
    if (d->post_has_lock) { c.lock_info = d->post_lock; c.locked = d->post_locked; c.locked_bytes = d->post_locked_bytes; }
    if (r->kind == SA2V_T_D3D9 && slot == 16) { c.dev_obj = d->post_dev; c.dev_rt = d->post_dev_rt; c.dev_ds = d->post_dev_ds; }
    if (r->kind == SA2V_T_DEVICE && slot == 17) { c.is_present = 1; c.virtual_us = sa2v_now_us(d->rt); c.frames = d->frames; }
    d->be.on_call(d->be.ctx, &c);
    d->post_has_lock = 0;
}

/* ----------------------------------------------------------------------------------------- attach */
void sa2v_d3d9_cfg_default(sa2v_d3d9_cfg *c) {
    memset(c, 0, sizeof *c);
    c->screen_w = 960; c->screen_h = 544; c->refresh_hz = 60;
    c->vs_version = 0xFFFE0300u; c->ps_version = 0xFFFF0300u;
    c->texmem = 256u << 20;
}
/* the `after` hook only matters to a backend that watches calls (the recorder); without one it is not installed at
 * all (it used to run on every D3D call just to clear post_has_lock, which only it reads) */
static void install_after(sa2v_d3d9 *d) {
    d->post_has_lock = 0;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++)
        if (d->ty[k] >= 0) d->com->after[d->ty[k]] = d->be.on_call ? after_call : NULL;
}
void sa2v_d3d9_set_backend(sa2v_d3d9 *d, const sa2v_gfx_backend *be) {
    for (uint32_t i = 0; i < d->com->nobjs; i++) { upload_settle(d, &d->res[i]); memset(&d->res[i].upload_cache, 0, sizeof d->res[i].upload_cache); }
    d->be = be ? *be : sa2v_gfx_null_backend; install_after(d);
}

#ifndef __vita__
static void pm_atexit(void) { char b[400]; sa2v_d3d9_pmerge_line(b, sizeof b); printf("%s\n", b); fflush(stdout); }
#endif
int sa2v_d3d9_attach(sa2v_d3d9 *d, sa2v_com *com, const sa2v_gfx_backend *be) {
    memset(d, 0, sizeof *d);
    d->com = com; d->rt = com->rt;
    sa2v_d3d9_cfg_default(&d->cfg);
    d->be = be ? *be : sa2v_gfx_null_backend;
#ifndef __vita__
    d->be = sa2v_gfx_tap_from_env(&d->be);         /* host research: SA2V_GFX_TAP=file records every backend call (sa2v_gfx_tap.h) */
    { const char *e = getenv("SA2V_PMERGE"); if (e) { sa2v_d3d9_pmerge = atoi(e); if (!pm_host_report) atexit(pm_atexit); pm_host_report = 1; } }   /* host: run.cfg particle_merge=; PMERGE line every 100 frames */
    { const char *e = getenv("SA2V_PMERGE_MUTANT"); pm_mutant = e ? atoi(e) : 0; }
#endif
    memset(&pm, 0, sizeof pm); memset(&pm_c, 0, sizeof pm_c);   /* particle_merge: no batch, counters from zero */
    for (unsigned i = 0; i < SA2V_T_COUNT; i++) d->ty[i] = -1;
    static const unsigned kinds[] = {SA2V_T_D3D9, SA2V_T_DEVICE, SA2V_T_TEXTURE, SA2V_T_CUBETEX, SA2V_T_VOLTEX, SA2V_T_SURFACE,
                                     SA2V_T_VB, SA2V_T_IB, SA2V_T_DECL, SA2V_T_VS, SA2V_T_PS, SA2V_T_CTABLE};
    com->d3d9 = d; sa2v_d3d9_nce_dev = d; nce_blk_free_shadows(); memset(nce_blk, 0, sizeof nce_blk);
    if (fj_thr) sa2v_gfx_thread_set_clear_state(fj_thr, &d->st, sa2v_d3d9_acc_fold);
    for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        sa2v_com_type t; memset(&t, 0, sizeof t);
        t.name = sa2v_d3d9_kind_name(kinds[i]); t.methods = sa2v_d3d9_rows(kinds[i]); t.conv = SA2V_COM_STDCALL; t.iunknown = 0;
        int id = sa2v_com_register(com, &t);
        if (id < 0) { com->d3d9 = NULL; return -1; }
        d->ty[kinds[i]] = id;
    }
    extern uint32_t sa2v_com_trace_target;
    sa2v_com_trace_target = sa2v_com_thunk_addr((unsigned)d->ty[SA2V_T_DEVICE], 83u);
    install_after(d);
    return 0;
}

/* own-core mode: the bind methods and UP draws may skip the runtime lock once their releases are deferred (audit: they touch
 * the state shadow, d->stats, d->zq, reference counts of D3D objects (no own thread calls a D3D method: sa2v_com_type_unlocked),
 * guest memory through sa2v_gp, the HUD adjuster's static scratch and the GXM draw path, like DrawPrimitive) */
static const char *const k_bind_unlocked[] = {
    "SetTexture", "SetStreamSource", "SetIndices", "SetVertexDeclaration", "SetVertexShader", "SetPixelShader",
    "DrawPrimitiveUP", "DrawIndexedPrimitiveUP", NULL
};
int sa2v_d3d9_enable_unlocked_binds(sa2v_d3d9 *d) {
    if (!sa2v_d3d9_defer_release || d->ty[SA2V_T_DEVICE] < 0) return 0;
    return sa2v_com_allow_unlocked(d->com, d->ty[SA2V_T_DEVICE], k_bind_unlocked);
}

/* ----------------------------------------------------------------------------------------- exports for d3dx */
sa2v_com_obj *sa2v_d3d9_new_object(sa2v_d3d9 *d, unsigned kind) { FJ_FOREIGN(NULL); return new_obj(d, kind); }
void sa2v_d3d9_release_obj(sa2v_d3d9 *d, sa2v_com_obj *o) { FJ_FOREIGN_V(); release_owner(d, owner_of(d, o)); }
void sa2v_d3d9_set_const_f(sa2v_d3d9 *d, int ps, uint32_t start, const float *v, uint32_t count) {
    FJ_FOREIGN_V();
    SA2V_DLO_FLUSH_OV(ps, start, count, __LINE__);
    if (__builtin_expect(sa2v_dlo_chk, 0)) sa2v_dlo_wr_fn(ps, start, (const uint8_t *)v, count);
    if (__builtin_expect(sa2v_d3d9_l7c_cap != 0, 0)) sa2v_d3d9_l7c_note(ps, start, count);
    float (*regs)[4] = ps ? d->st.psf : d->st.vsf; uint32_t *dirty = ps ? d->st.psf_dirty : d->st.vsf_dirty;
    uint32_t limit = ps ? 224u : SA2V_GFX_VS_F;
    for (uint32_t i = 0; i < count && start + i < limit; i++) {
        uint32_t *da = (uint32_t *)(void *)regs[start + i];
        uint32_t b0, b1, b2, b3;
        const uint8_t *pb = (const uint8_t *)(v + 4u * i);
        memcpy(&b0, pb, 4); memcpy(&b1, pb + 4, 4); memcpy(&b2, pb + 8, 4); memcpy(&b3, pb + 12, 4);
        int ch = ((da[0] ^ b0) | (da[1] ^ b1) | (da[2] ^ b2) | (da[3] ^ b3)) != 0u;
        COUNT_SET(d, ch);
        if (ch) { PMF(d, PMR_STATE); da[0] = b0; da[1] = b1; da[2] = b2; da[3] = b3; dirty[(start + i) >> 5] |= 1u << ((start + i) & 31u); d->st.dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF; d->cgen[ps ? 1 : 0][start + i]++; if (!ps && NCE_LREG(start + i)) sa2v_d3d9_nce_lver++; }
    }
}
/* neon6 + rv1214x: direct 1-register VS constant setter for cd_n_41f4e0 (reg is 0x42/0x43, never overlaps dl_obj c0-3/c12-15) */
int sa2v_d3d9_chao_vsf1(uint32_t reg, uint32_t n0, uint32_t n1, uint32_t n2, uint32_t n3) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap || reg >= SA2V_GFX_VS_F) return 0;
    if (__builtin_expect(reg < 16u, 0)) SA2V_DLO_FLUSH_OV(0, reg, 1u, __LINE__);
    uint32_t *dst = (uint32_t *)(void *)d->st.vsf[reg];
    if (((dst[0] ^ n0) | (dst[1] ^ n1) | (dst[2] ^ n2) | (dst[3] ^ n3)) == 0u) {
        COUNT_SET(d, 0);
        return 1;
    }
    COUNT_SET(d, 1);
    PMF(d, PMR_STATE);
    dst[0] = n0; dst[1] = n1; dst[2] = n2; dst[3] = n3;
    d->st.vsf_dirty[reg >> 5] |= 1u << (reg & 31u);
    d->st.dirty |= SA2V_DIRTY_VSF;
    d->cgen[0][reg]++;
    if (NCE_LREG(reg)) sa2v_d3d9_nce_lver++;
    return 1;
}
/* neon7 + rv1214x: direct 1-register VS constant setter for 0x4241E0 (regs 0x28..0x5A never overlap dl_obj c0-3/c12-15) */
static inline void d3d9_chao_vsf1_mem(sa2v_d3d9 *d, uint32_t reg, const uint8_t *src) {
    uint32_t n0, n1, n2, n3;
    memcpy(&n0, src, 4); memcpy(&n1, src + 4, 4); memcpy(&n2, src + 8, 4); memcpy(&n3, src + 12, 4);
    uint32_t *dst = (uint32_t *)(void *)d->st.vsf[reg];
    if (((dst[0] ^ n0) | (dst[1] ^ n1) | (dst[2] ^ n2) | (dst[3] ^ n3)) == 0u) {
        COUNT_SET(d, 0);
        return;
    }
    COUNT_SET(d, 1);
    PMF(d, PMR_STATE);
    dst[0] = n0; dst[1] = n1; dst[2] = n2; dst[3] = n3;
    d->st.vsf_dirty[reg >> 5] |= 1u << (reg & 31u);
    d->st.dirty |= SA2V_DIRTY_VSF;
    d->cgen[0][reg]++;
    if (NCE_LREG(reg)) sa2v_d3d9_nce_lver++;
}
int sa2v_d3d9_chao_4241e0(uint8_t *g, uint32_t slot, const uint32_t a[6], const uint32_t p4[4]) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap || slot >= 4u) return 0;
    uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    memcpy(g + rs + 0x258u + 4u * slot, &a[2], 4);
    memcpy(g + rs + 0x288u + 4u * slot, &a[0], 4);
    d3d9_chao_vsf1_mem(d, slot + 0x28u, g + rs + 0x258u + 4u * slot);
    d3d9_chao_vsf1_mem(d, slot + 0x34u, g + rs + 0x288u + 4u * slot);
    float x, y; memcpy(&x, g + 0x0165DFD4u, 4); memcpy(&y, &a[0], 4);
    if (x < y) {
        memcpy(g + rs + 0x268u + 4u * slot, &a[1], 4);
        memcpy(g + rs + 0x278u + 4u * slot, &a[4], 4);
        memcpy(g + rs + 0x298u + 4u * slot, &a[5], 4);
        memcpy(g + rs + 0x2A8u + 16u * slot, p4, 16);
        d3d9_chao_vsf1_mem(d, slot + 0x2Cu, g + rs + 0x268u + 4u * slot);
        d3d9_chao_vsf1_mem(d, slot + 0x30u, g + rs + 0x278u + 4u * slot);
        d3d9_chao_vsf1_mem(d, slot + 0x38u, g + rs + 0x298u + 4u * slot);
        for (uint32_t k = 0; k < 4u; k++) d3d9_chao_vsf1_mem(d, 4u * slot + 0x46u + k, g + rs + 0x2A8u + 16u * slot + 4u * k);
    }
    return 1;
}
/* rv1215c: direct 0x56E470 (VS c155.x = [0x8AF004], PS c0.x = [0x104DD30]) for Chao strip draws */
int sa2v_d3d9_chao_e470(uint8_t *g) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t v0, p0;
    memcpy(&v0, g + 0x008AF004u, 4);
    memcpy(&p0, g + 0x0104DD30u, 4);
    uint32_t *vd = (uint32_t *)(void *)d->st.vsf[0x9Bu];
    if (vd[0] != v0) {
        COUNT_SET(d, 1); PMF(d, PMR_STATE);
        vd[0] = v0;
        d->st.vsf_dirty[0x9Bu >> 5] |= 1u << (0x9Bu & 31u);
        d->st.dirty |= SA2V_DIRTY_VSF;
        d->cgen[0][0x9Bu]++;
    } else {
        COUNT_SET(d, 0);
    }
    uint32_t *pd = (uint32_t *)(void *)d->st.psf[0];
    if (pd[0] != p0) {
        COUNT_SET(d, 1); PMF(d, PMR_STATE);
        pd[0] = p0;
        d->st.psf_dirty[0] |= 1u;
        d->st.dirty |= SA2V_DIRTY_PSF;
        d->cgen[1][0]++;
    } else {
        COUNT_SET(d, 0);
    }
    return 1;
}
/* rv1215d: direct 0x56E4D0 (VS c155.x=1.0, PS c0.x=[0x8AF004], [rs+0x5E8]=0, VS c160..163=[rs+0x3E8]) */
static inline void d3d9_chao_mat4(sa2v_d3d9 *d, int ps, uint32_t reg0, const uint32_t m[16]) {
    float (*regs)[4] = ps ? d->st.psf : d->st.vsf;
    uint32_t *dirty = ps ? d->st.psf_dirty : d->st.vsf_dirty;
    for (uint32_t i = 0; i < 4u; i++) {
        const uint32_t r = reg0 + i;
        uint32_t *dst = (uint32_t *)(void *)regs[r];
        const uint32_t b0 = m[4u * i], b1 = m[4u * i + 1u], b2 = m[4u * i + 2u], b3 = m[4u * i + 3u];
        if (((dst[0] ^ b0) | (dst[1] ^ b1) | (dst[2] ^ b2) | (dst[3] ^ b3)) == 0u) {
            COUNT_SET(d, 0);
            continue;
        }
        COUNT_SET(d, 1); PMF(d, PMR_STATE);
        dst[0] = b0; dst[1] = b1; dst[2] = b2; dst[3] = b3;
        dirty[r >> 5] |= 1u << (r & 31u);
        d->st.dirty |= ps ? SA2V_DIRTY_PSF : SA2V_DIRTY_VSF;
        d->cgen[ps ? 1 : 0][r]++;
        if (!ps && NCE_LREG(r)) sa2v_d3d9_nce_lver++;
    }
}
int sa2v_d3d9_chao_e4d0(uint8_t *g) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    const uint32_t v0 = 0x3F800000u;
    uint32_t p0; memcpy(&p0, g + 0x008AF004u, 4);
    if ((p0 & 0x7F800000u) == 0x7F800000u && (p0 & 0x007FFFFFu)) p0 |= 0x00400000u;
    uint32_t *vd = (uint32_t *)(void *)d->st.vsf[0x9Bu];
    if (vd[0] != v0) {
        COUNT_SET(d, 1); PMF(d, PMR_STATE);
        vd[0] = v0;
        d->st.vsf_dirty[0x9Bu >> 5] |= 1u << (0x9Bu & 31u);
        d->st.dirty |= SA2V_DIRTY_VSF;
        d->cgen[0][0x9Bu]++;
    } else { COUNT_SET(d, 0); }
    uint32_t *pd = (uint32_t *)(void *)d->st.psf[0];
    if (pd[0] != p0) {
        COUNT_SET(d, 1); PMF(d, PMR_STATE);
        pd[0] = p0;
        d->st.psf_dirty[0] |= 1u;
        d->st.dirty |= SA2V_DIRTY_PSF;
        d->cgen[1][0]++;
    } else { COUNT_SET(d, 0); }
    const uint32_t z0 = 0u; memcpy(g + rs + 0x5E8u, &z0, 4);
    uint32_t m[16]; memcpy(m, g + rs + 0x3E8u, 64);
    d3d9_chao_mat4(d, 0, 0xA0u, m);
    return 1;
}
int sa2v_d3d9_chao_424480(uint8_t *g, uint32_t slot, uint32_t arg, uint32_t mtx_va) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || slot > 3u || arg > 2u || mtx_va < 0x10000u || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    /* Wave 12: fast-skip constant identity texture matrix (0x01AF1A10, slot 0, arg 2) when guest+FE already match */
    if (__builtin_expect(slot == 0u && mtx_va == 0x01AF1A10u, 1)) {
        static const uint32_t ID44[16] = {
            0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
            0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
        };
        if (memcmp(g + mtx_va, ID44, 64) == 0) {
            const float f = (float)((double)(int32_t)arg + 0.5);
            uint32_t fb; memcpy(&fb, &f, 4);
            const uint32_t *vd = (const uint32_t *)(const void *)d->st.vsf[0x8Cu];
            if (vd[0] == fb && memcmp(g + rs + 0x3E8u, ID44, 64) == 0 &&
                memcmp(d->st.vsf[0xA0u], ID44, 64) == 0 && memcmp(d->st.psf[0xA0u], ID44, 64) == 0) {
                return 1;
            }
        }
    }
    uint32_t m[16];
    for (uint32_t k = 0; k < 4u; k++) {
        for (uint32_t j = 0; j < 4u; j++) {
            uint32_t v; memcpy(&v, g + mtx_va + 16u * j + 4u * k, 4);
            if ((v & 0x7F800000u) == 0x7F800000u && (v & 0x007FFFFFu)) v |= 0x00400000u;
            m[4u * k + j] = v;
        }
    }
    memcpy(g + rs + 0x3E8u + (slot << 6), m, 64);
    d3d9_chao_mat4(d, 0, 4u * slot + 0xA0u, m);
    d3d9_chao_mat4(d, 1, 4u * slot + 0xA0u, m);
    if (slot == 0u) {
        const float f = (float)((double)(int32_t)arg + 0.5);
        uint32_t fb; memcpy(&fb, &f, 4);
        uint32_t *vd = (uint32_t *)(void *)d->st.vsf[0x8Cu];
        if (vd[0] != fb) {
            COUNT_SET(d, 1); PMF(d, PMR_STATE);
            vd[0] = fb;
            d->st.vsf_dirty[0x8Cu >> 5] |= 1u << (0x8Cu & 31u);
            d->st.dirty |= SA2V_DIRTY_VSF;
            d->cgen[0][0x8Cu]++;
        } else { COUNT_SET(d, 0); }
    }
    return 1;
}
/* Wave 14: fused sa2v_d3d9_chao_e4d0 + sa2v_d3d9_chao_424480(0, 2, 0x01AF1A10) with 1-entry cgen memo
 * Eliminates 256B memcmp + 64B memcpy + 4x4 transpose per textured Chao limb on the 8-Chao river. */
static struct {
    uint32_t presents, rs, p0, cgen_v9b, cgen_p0, cgen_v8c;
    uint32_t cgen_va[4], cgen_pa[4];
    uint32_t walk_gen;
    uint8_t valid;
} s_chao_e4d0_m;
int sa2v_d3d9_chao_e4d0_4480(uint8_t *g, uint32_t walk_gen) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t rs; memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    uint32_t p0; memcpy(&p0, g + 0x008AF004u, 4);
    if ((p0 & 0x7F800000u) == 0x7F800000u && (p0 & 0x007FFFFFu)) p0 |= 0x00400000u;
    if (__builtin_expect(s_chao_e4d0_m.valid &&
        s_chao_e4d0_m.presents == d->stats.presents && s_chao_e4d0_m.rs == rs && s_chao_e4d0_m.p0 == p0 &&
        s_chao_e4d0_m.cgen_v9b == d->cgen[0][0x9Bu] && s_chao_e4d0_m.cgen_p0 == d->cgen[1][0] &&
        s_chao_e4d0_m.cgen_v8c == d->cgen[0][0x8Cu] &&
        s_chao_e4d0_m.cgen_va[0] == d->cgen[0][0xA0u] && s_chao_e4d0_m.cgen_va[1] == d->cgen[0][0xA1u] &&
        s_chao_e4d0_m.cgen_va[2] == d->cgen[0][0xA2u] && s_chao_e4d0_m.cgen_va[3] == d->cgen[0][0xA3u] &&
        s_chao_e4d0_m.cgen_pa[0] == d->cgen[1][0xA0u] && s_chao_e4d0_m.cgen_pa[1] == d->cgen[1][0xA1u] &&
        s_chao_e4d0_m.cgen_pa[2] == d->cgen[1][0xA2u] && s_chao_e4d0_m.cgen_pa[3] == d->cgen[1][0xA3u], 1)) {
        if (__builtin_expect(s_chao_e4d0_m.walk_gen == walk_gen, 1)) {
            const uint32_t z0 = 0u; memcpy(g + rs + 0x5E8u, &z0, 4);
            return 1;
        }
        static const uint32_t ID44[16] = {
            0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
            0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
        };
        if (memcmp(g + 0x01AF1A10u, ID44, 64) == 0 && memcmp(g + rs + 0x3E8u, ID44, 64) == 0) {
            s_chao_e4d0_m.walk_gen = walk_gen;
            const uint32_t z0 = 0u; memcpy(g + rs + 0x5E8u, &z0, 4);
            return 1;
        }
    }
    if (!sa2v_d3d9_chao_e4d0(g) || !sa2v_d3d9_chao_424480(g, 0u, 2u, 0x01AF1A10u)) {
        s_chao_e4d0_m.valid = 0;
        return 0;
    }
    static const uint32_t ID44[16] = {
        0x3F800000u, 0u, 0u, 0u,  0u, 0x3F800000u, 0u, 0u,
        0u, 0u, 0x3F800000u, 0u,  0u, 0u, 0u, 0x3F800000u
    };
    if (memcmp(g + 0x01AF1A10u, ID44, 64) == 0 && memcmp(g + rs + 0x3E8u, ID44, 64) == 0) {
        s_chao_e4d0_m.presents = d->stats.presents; s_chao_e4d0_m.rs = rs; s_chao_e4d0_m.p0 = p0;
        s_chao_e4d0_m.cgen_v9b = d->cgen[0][0x9Bu]; s_chao_e4d0_m.cgen_p0 = d->cgen[1][0];
        s_chao_e4d0_m.cgen_v8c = d->cgen[0][0x8Cu];
        for (unsigned k = 0; k < 4u; k++) { s_chao_e4d0_m.cgen_va[k] = d->cgen[0][0xA0u + k]; s_chao_e4d0_m.cgen_pa[k] = d->cgen[1][0xA0u + k]; }
        s_chao_e4d0_m.walk_gen = walk_gen;
        s_chao_e4d0_m.valid = 1;
    } else {
        s_chao_e4d0_m.valid = 0;
    }
    return 1;
}
/* rv1215d: direct 0x4240D0 (SetLight: copies 68B to [rs+0x38+0x44*slot] and sets 5 VS float regs slot+0x14/18/1C/20/24) */
int sa2v_d3d9_set_light_4240d0(uint8_t *g, uint32_t slot, uint32_t src_va) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || slot > 3u || src_va < 0x10000u || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t self, vt, fn, rs;
    memcpy(&self, g + 0x01A557C0u, 4);
    if (self < 0x10000u) return 0;
    memcpy(&vt, g + self, 4);
    if (vt < 0x10000u) return 0;
    memcpy(&fn, g + vt + 0xF4u, 4);
    if (fn != 0x00866E30u) return 0;
    memcpy(&rs, g + 0x01A557BCu, 4);
    if (rs < 0x10000u) return 0;
    memcpy(g + rs + 0x38u + 0x44u * slot, g + src_va, 68u);
    d3d9_chao_vsf1_mem(d, slot + 0x14u, g + src_va + 0x00u);
    d3d9_chao_vsf1_mem(d, slot + 0x18u, g + src_va + 0x0Cu);
    d3d9_chao_vsf1_mem(d, slot + 0x1Cu, g + src_va + 0x18u);
    d3d9_chao_vsf1_mem(d, slot + 0x20u, g + src_va + 0x28u);
    d3d9_chao_vsf1_mem(d, slot + 0x24u, g + src_va + 0x38u);
    return 1;
}
/* Wave 29A: direct viewport + scissor + projection VS c8..11 for native 0x4EB550 (zero CALLI) */
__attribute__((hot))
int sa2v_d3d9_cam_apply_vp_proj(uint32_t vp_x, uint32_t vp_y, uint32_t vp_w, uint32_t vp_h,
                                int32_t sc_l, int32_t sc_t, int32_t sc_r, int32_t sc_b,
                                const float proj16[16]) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped ||
        sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    const sa2v_gfx_viewport vp = { vp_x, vp_y, vp_w, vp_h, 0.0f, 1.0f };
    const int vp_ch = memcmp(&vp, &d->st.vp, sizeof vp) != 0;
    COUNT_SET(d, vp_ch);
    if (vp_ch) { PMF(d, PMR_STATE); d->st.vp = vp; d->st.dirty |= SA2V_DIRTY_VIEWPORT; }
    sa2v_d3d9_fe_set_rs(d, 0xAEu, (sc_r > sc_l && sc_b > sc_t) ? 1u : 0u);
    const sa2v_gfx_rect sc = { sc_l, sc_t, sc_r, sc_b };
    const int sc_ch = memcmp(&sc, &d->st.scissor, sizeof sc) != 0;
    COUNT_SET(d, sc_ch);
    if (sc_ch) { PMF(d, PMR_STATE); d->st.scissor = sc; d->st.dirty |= SA2V_DIRTY_SCISSOR; }
    sa2v_d3d9_fe_set_consts_host(d, 0, 8u, proj16, 4u);
    return 1;
}
/* Wave 30A: direct shadow-mask RT bind + clear & restore for native __wrap_sub_6bd1e0 / w27_6bd450_body (zero COM vtable dispatch) */
__attribute__((hot))
uint32_t sa2v_last_empty_shd_rt;
static uint64_t s_shd_rt_draws0;
static uint32_t s_shd_rt_tex;
int sa2v_d3d9_shd_rt_begin(uint8_t *g, uint32_t dev, uint32_t rt_tex_obj, uint32_t ds_obj) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped ||
        sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t vt = 0, fn30 = 0, fn3c = 0;
    memcpy(&vt, g + dev, 4);
    if (vt < 0x10000u) return 0;
    memcpy(&fn30, g + vt + 0x30u, 4);
    memcpy(&fn3c, g + vt + 0x3Cu, 4);
    if (fn30 != 0x00867BD0u || fn3c != 0x00867B20u) return 0;
    uint32_t mgr = 0;
    memcpy(&mgr, g + dev + 0x378u, 4);
    if (mgr) {
        uint32_t mdev = 0, idx_tab = 0;
        memcpy(&mdev, g + mgr + 4u, 4);
        memcpy(&idx_tab, g + 0x0174C1F8u, 4);
        if (mdev != dev || idx_tab < 0x10000u) return 0;
        uint32_t rti[4];
        for (unsigned i = 0; i < 4u; i++) {
            memcpy(&rti[i], g + idx_tab + 8u * i + 4u, 4);
            if (rti[i] >= SA2V_GFX_RTS) return 0;
        }
        uint32_t d3d_tex = 0, d3d_ds = 0;
        if (rt_tex_obj) memcpy(&d3d_tex, g + rt_tex_obj + 0x0Cu, 4);
        if (ds_obj) memcpy(&d3d_ds, g + ds_obj + 0x0Cu, 4);
        sa2v_com_obj *rt_surf = NULL;
        if (d3d_tex) {
            const int64_t tid = res_id(d, d3d_tex, SA2V_T_TEXTURE, SA2V_T_TEXTURE);
            if (tid <= 0) return 0;
            sa2v_com_obj *tex = obj_of_id(d, (uint32_t)tid);
            if (!tex || exposed_levels(RES(tex)) == 0u) return 0;
            rt_surf = level_surface(d, tex, 0u, 0u);
            if (!rt_surf) return 0;
        }
        int64_t ds_id = 0;
        if (d3d_ds) {
            ds_id = res_id(d, d3d_ds, SA2V_T_SURFACE, SA2V_T_SURFACE);
            if (ds_id < 0) return 0;
        }
        for (unsigned i = 0; i < 4u; i++) {
            uint32_t sv = 0;
            memcpy(&sv, g + mgr + 0x1Cu + 4u * i, 4);
            if (sv) {
                sa2v_com_obj *cur = obj_of_id(d, d->st.rt[rti[i]]);
                const uint32_t addr = cur ? cur->addr : 0u;
                memcpy(g + sv + 0x0Cu, &addr, 4);
                if (cur) owner_of(d, cur)->refs++;
            }
        }
        {
            uint32_t sv_ds = 0;
            memcpy(&sv_ds, g + mgr + 0x2Cu, 4);
            if (sv_ds) {
                sa2v_com_obj *cur = obj_of_id(d, d->st.ds);
                const uint32_t addr = cur ? cur->addr : 0u;
                memcpy(g + sv_ds + 0x0Cu, &addr, 4);
                if (cur) owner_of(d, cur)->refs++;
            }
        }
        if (rt_surf) {
            const uint32_t rtid = oidx(d, rt_surf) + 1u;
            const int ch = d->st.rt[rti[0]] != rtid;
            COUNT_SET(d, ch);
            if (ch) {
                PMF(d, PMR_STATE);
                bind_swap(d, &d->st.rt[rti[0]], rtid);
                d->st.dirty |= SA2V_DIRTY_TARGETS;
                rt_epoch_update(d);
                if (rti[0] == 0u) {
                    const sa2v_d3d_res *r = &d->res[rtid - 1u];
                    const sa2v_gfx_viewport v = { 0, 0, r->w, r->h, 0.0f, 1.0f };
                    const sa2v_gfx_rect sc = { 0, 0, (int32_t)r->w, (int32_t)r->h };
                    if (memcmp(&v, &d->st.vp, sizeof v) != 0) { d->st.vp = v; d->st.dirty |= SA2V_DIRTY_VIEWPORT; }
                    if (memcmp(&sc, &d->st.scissor, sizeof sc) != 0) { d->st.scissor = sc; d->st.dirty |= SA2V_DIRTY_SCISSOR; }
                }
            }
        }
        if (d3d_ds) {
            const int ch = d->st.ds != (uint32_t)ds_id;
            COUNT_SET(d, ch);
            if (ch) {
                PMF(d, PMR_STATE);
                bind_swap(d, &d->st.ds, (uint32_t)ds_id);
                d->st.dirty |= SA2V_DIRTY_TARGETS;
                rt_epoch_update(d);
            }
        }
        const uint32_t z = 0u;
        memcpy(g + mgr + 0x08u, &rt_tex_obj, 4);
        memcpy(g + mgr + 0x0Cu, &z, 4);
        memcpy(g + mgr + 0x10u, &z, 4);
        memcpy(g + mgr + 0x14u, &z, 4);
        memcpy(g + mgr + 0x18u, &ds_obj, 4);
    }
    DRAIN(d);
    s_shd_rt_draws0 = d->stats.draws;
    s_shd_rt_tex = rt_tex_obj;
    sa2v_last_empty_shd_rt = 0u;
    sa2v_gfx_clear c; memset(&c, 0, sizeof c);
    c.flags = 3u; c.color = 0u; c.z = 1.0f; c.stencil = 0u;
    d->stats.clears++;
    last_clear.have = 1; last_clear.flags = 3u; last_clear.color = 0u; last_clear.z = 1.0f; last_clear.stencil = 0u;
    BE(d, clear, &d->st, &c);
    clear_dirty(d);
    return 1;
}
__attribute__((hot))
int sa2v_d3d9_shd_rt_end(uint8_t *g, uint32_t dev) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped ||
        sa2v_fe_cap.on || sa2v_dlo_chk || sa2v_d3d9_l7c_cap) return 0;
    uint32_t vt = 0, fn34 = 0, mgr = 0;
    memcpy(&vt, g + dev, 4);
    if (vt < 0x10000u) return 0;
    memcpy(&fn34, g + vt + 0x34u, 4);
    if (fn34 != 0x00867B70u) return 0;
    memcpy(&mgr, g + dev + 0x378u, 4);
    if (!mgr) return 1;
    uint32_t mdev = 0, idx_tab = 0;
    memcpy(&mdev, g + mgr + 4u, 4);
    memcpy(&idx_tab, g + 0x0174C1F8u, 4);
    if (mdev != dev || idx_tab < 0x10000u) return 0;
    uint32_t rti[4], rt_addr[4], sv_obj[4];
    int64_t rt_ids[4];
    for (unsigned i = 0; i < 4u; i++) {
        memcpy(&rti[i], g + idx_tab + 8u * i + 4u, 4);
        if (rti[i] >= SA2V_GFX_RTS) return 0;
        memcpy(&sv_obj[i], g + mgr + 0x1Cu + 4u * i, 4);
        rt_addr[i] = 0u;
        if (sv_obj[i]) memcpy(&rt_addr[i], g + sv_obj[i] + 0x0Cu, 4);
        rt_ids[i] = rt_addr[i] ? res_id(d, rt_addr[i], SA2V_T_SURFACE, SA2V_T_SURFACE) : 0;
        if (rt_ids[i] < 0) return 0;
    }
    uint32_t sv_ds = 0, ds_addr = 0;
    memcpy(&sv_ds, g + mgr + 0x2Cu, 4);
    if (sv_ds) memcpy(&ds_addr, g + sv_ds + 0x0Cu, 4);
    const int64_t ds_id = ds_addr ? res_id(d, ds_addr, SA2V_T_SURFACE, SA2V_T_SURFACE) : 0;
    if (ds_id < 0) return 0;
    const uint32_t z = 0u;
    for (unsigned i = 0; i < 4u; i++) {
        if (!sv_obj[i] || !rt_addr[i]) continue;
        const int ch = d->st.rt[rti[i]] != (uint32_t)rt_ids[i];
        COUNT_SET(d, ch);
        if (ch) {
            PMF(d, PMR_STATE);
            bind_swap(d, &d->st.rt[rti[i]], (uint32_t)rt_ids[i]);
            d->st.dirty |= SA2V_DIRTY_TARGETS;
            rt_epoch_update(d);
            if (rti[i] == 0u) {
                const sa2v_d3d_res *r = &d->res[(uint32_t)rt_ids[i] - 1u];
                const sa2v_gfx_viewport v = { 0, 0, r->w, r->h, 0.0f, 1.0f };
                const sa2v_gfx_rect sc = { 0, 0, (int32_t)r->w, (int32_t)r->h };
                if (memcmp(&v, &d->st.vp, sizeof v) != 0) { d->st.vp = v; d->st.dirty |= SA2V_DIRTY_VIEWPORT; }
                if (memcmp(&sc, &d->st.scissor, sizeof sc) != 0) { d->st.scissor = sc; d->st.dirty |= SA2V_DIRTY_SCISSOR; }
            }
        }
        release_owner(d, owner_of(d, obj_of_id(d, (uint32_t)rt_ids[i])));
        memcpy(g + sv_obj[i] + 0x0Cu, &z, 4);
    }
    if (sv_ds && ds_addr) {
        const int ch = d->st.ds != (uint32_t)ds_id;
        COUNT_SET(d, ch);
        if (ch) {
            PMF(d, PMR_STATE);
            bind_swap(d, &d->st.ds, (uint32_t)ds_id);
            d->st.dirty |= SA2V_DIRTY_TARGETS;
            rt_epoch_update(d);
        }
        release_owner(d, owner_of(d, obj_of_id(d, (uint32_t)ds_id)));
        memcpy(g + sv_ds + 0x0Cu, &z, 4);
    }
    sa2v_last_empty_shd_rt = (s_shd_rt_tex && d->stats.draws == s_shd_rt_draws0) ? s_shd_rt_tex : 0u;
    s_shd_rt_tex = 0u;
    return 1;
}
/* neon16/18: expose current present count, Core 2 dl_obj matrix offload for 3D UP draws, and async Chao UP fill */
uint32_t sa2v_d3d9_frame_count(void) { return sa2v_d3d9_nce_dev ? sa2v_d3d9_nce_dev->stats.presents : 0u; }
int sa2v_d3d9_chao_draw_static(uint32_t k, uint32_t vb_base, uint32_t ib_start, uint32_t nv, uint32_t prim_count, uint32_t stride, uint32_t decl_addr, int set_decl) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (!d || k >= CM_MAXBLK || !cm_blk[k].vb || !cm_blk[k].ib || !nv || !prim_count || !stride) return 0;
    if (NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0 || sa2v_cpk_pending || sa2v_d1_cap || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up) return 0;
    if (sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) return 0;
    int64_t decl_id = 0;
    if (set_decl) {
        decl_id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (decl_id < 0) return 0;
    }
    if (d->be.draw_inst && d->be.draw_inst(d->be.ctx, NULL, NULL) && sa2v_d2_mode != 2 && !sa2v_dlo_chk) {
        sa2v_gfx_inst it; uint32_t fbm[16];
        const int tk = sa2v_dlo_pend ? (sa2v_dlo_take_fn ? sa2v_dlo_take_fn(it.m, fbm, 0) : -1) : 0;
        if (tk >= 0) {
            if (!(tk & 1) && d3d9_2d_matrix(&d->st)) return 0;
            if (tk & 4) { sa2v_gfx_inst f; memset(&f, 0, sizeof f); f.flags = SA2V_INST_FB; memcpy(f.m, fbm, 64); d->be.draw_inst(d->be.ctx, NULL, &f); sa2v_d2_n[2]++; }
            if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)decl_id);
            it.flags = (tk & 1 ? SA2V_INST_MTX : 0u) | (tk & 2 ? SA2V_INST_P24 : 0u);
            if ((tk & 1) && d3d9_ps_no_c100(d, d->st.ps)) it.flags |= SA2V_INST_NO_PS100;
            if (!(tk & 1)) memset(it.m, 0, sizeof it.m);
            it.vb = cm_blk[k].vb; it.ib = cm_blk[k].ib; it.stride = stride;
            it.base_vertex = vb_base; it.vertices = nv; it.start_index = ib_start; it.prim_count = prim_count;
            sa2v_gfx_state *s = &d->st;
            if (pm.n) PMF(d, PMR_STATE);
            if (tk & 1) { d3d9_strip_inst_dirty(s); }
            RV2I_CARRY(d);
            d->be.draw_inst(d->be.ctx, s, &it);
            ar_non_ar_gen++;
            d->stats.draws_up++; d->stats.draws++;
            clear_dirty(d);
            if (s->stream[0].vb) bind_swap_u(d, &s->stream[0].vb, 0);
            s->stream[0].offset = 0; s->stream[0].stride = 0;
            if (tk & 1) {
                s->vsf_dirty[0] |= 0xF00Fu; s->psf_dirty[3] |= 0xF0u; s->dirty |= SA2V_DIRTY_VSF | SA2V_DIRTY_PSF;
                for (uint32_t i = 0; i < 4; i++) { d->cgen[0][i]++; d->cgen[0][12u + i]++; d->cgen[1][100u + i]++; }
            }
            return 1;
        }
    }
    SA2V_DLO_FLUSH(__LINE__);
    if (d3d9_2d_matrix(&d->st)) return 0;
    if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)decl_id);
    const uint32_t vbid = cm_blk[k].vb, ibid = cm_blk[k].ib, old_ib = d->st.indices;
    PMF(d, PMR_STATE);
    if (d->st.stream[0].vb != vbid || d->st.stream[0].offset || d->st.stream[0].stride != stride) {
        bind_swap_u(d, &d->st.stream[0].vb, vbid); d->st.stream[0].offset = 0; d->st.stream[0].stride = stride;
        d->st.stream_dirty |= 1u; d->st.dirty |= SA2V_DIRTY_STREAMS;
    }
    if (old_ib != ibid) { bind_swap_u(d, &d->st.indices, ibid); d->st.dirty |= SA2V_DIRTY_INDICES; }
    sa2v_gfx_draw g; memset(&g, 0, sizeof g);
    g.prim = 5u; g.indexed = 1; g.base_vertex = vb_base; g.vertices = nv; g.start_index = ib_start; g.prim_count = prim_count;
    d->stats.draws_up++; d->stats.draws++;
    BE(d, draw, &d->st, &g);
    clear_dirty(d); unbind_stream0(d, 0);
    if (old_ib != ibid) { bind_swap_u(d, &d->st.indices, old_ib); d->st.dirty |= SA2V_DIRTY_INDICES; }
    return 1;
}
int sa2v_d3d9_chao_draw_up_fill(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, uint32_t bytes, const sa2v_gfx_fill *fill) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (!d || !d->be.draw_up_fill || !fill || !bytes || bytes > 65536u || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0 || sa2v_cpk_pending || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up) return 0;
    if (sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) return 0;
    if (prim3d == 3u || (prim3d == 2u && stride == 16u)) return 0;
    int64_t decl_id = 0;
    if (set_decl) {
        decl_id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (decl_id < 0) return 0;
    }
    sa2v_gfx_inst it;
    int taken = 0;
    if (sa2v_dlo_pend) {
        taken = dlo_take_up_try(d, &it, 1);
        if (!taken) {
            SA2V_DLO_FLUSH(__LINE__);
            if (d3d9_2d_matrix(&d->st)) return 0;
        }
    } else if (d3d9_2d_matrix(&d->st)) {
        return 0;
    }
    if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)decl_id);
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = prim3d; gz.s.prim_count = prim_count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
    d->stats.draws_up++; d->stats.draws++;
    if (taken) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (fj_thr && sa2v_gfx_thread_draw_up_fill_mtx(fj_thr, s, &gz.s, bytes, NULL, 0, fill, &it)) {
            ar_non_ar_gen++; clear_dirty(d);
            unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        d->be.draw_up_fill(d->be.ctx, NULL, &gz.s, bytes, NULL, 0, fill);
        unbind_stream0(d, 0);
        dlo_take_up_finish(d);
        return 1;
    }
    BE(d, draw_up_fill, &d->st, &gz.s, bytes, NULL, 0, fill);
    clear_dirty(d);
    unbind_stream0(d, 0);
    return 1;
}
uint8_t *sa2v_d3d9_chao_up_alloc(uint32_t prim3d, uint32_t stride, uint32_t bytes) {
    if (FJ_ON() && fj_cur()) return NULL;
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (!d || !fj_thr || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0 || sa2v_cpk_pending || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up) return NULL;
    if (sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) return NULL;
    if (!sa2v_dlo_pend && d3d9_2d_matrix(&d->st)) return NULL;
    if (prim3d == 3u || (prim3d == 2u && stride == 16u)) return NULL;
    return sa2v_gfx_thread_up_alloc_inplace(fj_thr, bytes);
}
int sa2v_d3d9_chao_draw_up_inplace(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d) return 0;
    sa2v_gfx_thread_up_dsb();
    if (set_decl) {
        const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (id < 0) return 0;
        sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    }
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = prim3d; gz.s.prim_count = prim_count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && fj_thr && dlo_take_up_try(d, &it, 0)) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, src, bytes, NULL, 0, &it)) {
            ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++;
            clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        d->stats.draws_up++; d->stats.draws++;
        BE(d, draw_up, &d->st, &gz.s, src, bytes, NULL, 0);
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    SA2V_DLO_FLUSH(__LINE__);
    d->stats.draws_up++; d->stats.draws++;
    BE(d, draw_up, &d->st, &gz.s, src, bytes, NULL, 0);
    clear_dirty(d);
    unbind_stream0(d, 0);
    return 1;
}
/* neon7/14: direct 3D Chao strip UP draw from L1D-hot sm_hot scratch buffer (bypasses cm_gx_end, 3x cm_com, 2D HUD/movie/overlay gates, and redundant SetStreamSource) */
int sa2v_d3d9_chao_draw_up(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0 || sa2v_cpk_pending || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up) return 0;
    if (sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) return 0;
    if (prim3d == 2u && stride == 16u) return 0;
    if (set_decl) {
        const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (id < 0) return 0;
        sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    }
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = prim3d; gz.s.prim_count = prim_count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && fj_thr && prim3d != 3u && dlo_take_up_try(d, &it, 0)) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, src, bytes, NULL, 0, &it)) {
            ar_non_ar_gen++; d->stats.draws_up++; d->stats.draws++;
            clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        d->stats.draws_up++; d->stats.draws++;
        BE(d, draw_up, &d->st, &gz.s, src, bytes, NULL, 0);
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    SA2V_DLO_FLUSH(__LINE__);
    if (d3d9_2d_matrix(&d->st)) return 0;
    d->stats.draws_up++; d->stats.draws++;
    if (__builtin_expect(sa2v_d3d9_pmerge != 0, 0) && bytes <= PM_MAX_BYTES && pm_take(d, &gz.s, (const uint8_t *)src, bytes)) {
        unbind_stream0(d, 0);
        return 1;
    }
    BE(d, draw_up, &d->st, &gz.s, src, bytes, NULL, 0);
    clear_dirty(d);
    unbind_stream0(d, 0);
    return 1;
}
/* rv1215a: EFXVC static GPU VB draw for byte-identical 0x41E650 draws (e.g. Chao Garden sky dome 67.8 KB/f -> 0 copy) */
int sa2v_d3d9_efx_draw_vb(uint32_t vb_id, uint32_t decl_addr, int set_decl, uint32_t prim, uint32_t count, uint32_t nv) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !vb_id || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0) return 0;
    if (set_decl) {
        const int64_t id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (id < 0) return 0;
        sa2v_d3d9_fe_set_decl_id(d, (uint32_t)id);
    }
    if (pm.n) PMF(d, PMR_STATE);
    if (d->st.stream[0].vb != vb_id || d->st.stream[0].offset != 0u || d->st.stream[0].stride != 36u) {
        bind_swap_u(d, &d->st.stream[0].vb, vb_id);
        d->st.stream[0].offset = 0u; d->st.stream[0].stride = 36u;
        d->st.stream_dirty |= 1u; d->st.dirty |= SA2V_DIRTY_STREAMS;
    }
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = prim; gz.s.prim_count = count; gz.s.vertices = nv;
    sa2v_gfx_inst it;
    if (sa2v_dlo_pend && fj_thr && dlo_take_up_try(d, &it, 0)) {
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_s_mtx(fj_thr, s, &gz.s, &it)) {
            ar_non_ar_gen++; d->stats.draws++; clear_dirty(d); unbind_stream0(d, 0);
            return 1;
        }
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        d->stats.draws++; BE(d, draw, &d->st, &gz.s); clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    SA2V_DLO_FLUSH(__LINE__);
    d->stats.draws++; BE(d, draw, &d->st, &gz.s); clear_dirty(d); unbind_stream0(d, 0);
    return 1;
}
/* neon14/20: direct 3D GX_End UP draw for cm_gx_end (414k calls/run in Neutral Garden; offloads pending dl_obj matrix
 * directly to Core 2 via d2_draw or fused R_DRAW_UPO instead of flushing 161k 4x4 matrix inverses on Core 0!) */
int sa2v_d3d9_gx_draw_up(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t guest_ptr, uint32_t stride) {
    FJ_FOREIGN(0);
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    extern int sa2v_skinmenu_open __attribute__((weak));
    if (!d || NOD3D2() || d->rt->trace || d->rt->trapped || sa2v_fe_cap.on || sa2v_evdraw_frame >= 0 || sa2v_diag_quads || sa2v_longtri_n > 0 || sa2v_d3d9_lbk_tap || sa2v_d3d9_lbk_tap_up) return 0;
    if (prim3d < 1u || prim3d > 6u || !prim_count || !guest_ptr || !stride) return 0;
    if (sa2v_hud_corners && &sa2v_skinmenu_open && sa2v_skinmenu_open) return 0;
    if (sa2v_hud_corners && !sa2v_hud_need_2d) return 0;
    if (prim3d == 2u && stride == 16u) return 0;
    if (fe_up_src || fe_up_alias) return 0;
    const uint32_t nv = prim_verts(prim3d, prim_count);
    const uint64_t bytes = (uint64_t)nv * stride;
    if (bytes > 0x4000000u) return 0;
    const uint8_t *v = sa2v_gp(d->rt, guest_ptr, (uint32_t)bytes);
    if (!v) return 0;
    int64_t decl_id = 0;
    if (set_decl) {
        decl_id = sa2v_d3d9_fe_decl_id(d, decl_addr);
        if (decl_id < 0) return 0;
    }
    if (sa2v_cpk_pending) {
        sa2v_cpk_draw cd;
        if (sa2v_chunkpkt_take(guest_ptr, prim3d, prim_count, stride, &cd)) {
            if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)decl_id);
            if (cd.gpu && nce_draw_static(d, &cd)) return 1;
            union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
            gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
            gz.s.prim = prim3d; gz.s.prim_count = prim_count; gz.s.stride = stride;
            gz.s.indexed = 1; gz.s.index_format = 101; gz.s.min_vertex = 0; gz.s.vertices = cd.nvtx; gz.s.up = 2;
            const uint32_t cvs = cd.stride ? cd.stride : 32u;
            sa2v_gfx_inst it;
            int taken = 0;
            if (sa2v_dlo_pend && fj_thr && prim3d != 3u) taken = dlo_take_up_try(d, &it, 0);
            if (!taken) SA2V_DLO_FLUSH(__LINE__);
            d->stats.draws_up++; d->stats.draws++;
            if (taken) {
                if (pm.n) PMF(d, PMR_STATE);
                sa2v_gfx_state *s = &d->st;
                RV2I_CARRY(d);
                int ok = 0;
                if (cd.fill) ok = sa2v_gfx_thread_draw_up_fill_mtx(fj_thr, s, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill, &it);
                else ok = sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, &it);
                if (!ok) {
                    d3d9_strip_inst_dirty(s);
                    d->be.draw_inst(d->be.ctx, s, &it);
                    clear_dirty(d);
                    if (cd.fill) d->be.draw_up_fill(d->be.ctx, NULL, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill);
                    else BE(d, draw_up, &d->st, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                    clear_dirty(d);
                    dlo_take_up_finish(d);
                } else { ar_non_ar_gen++; clear_dirty(d); }
                unbind_stream0(d, 0);
                return 1;
            }
            if (cd.fill) {
                PMF(d, PMR_BE);
                RV2I_CARRY(d);
                if (d->be.draw_up_fill) d->be.draw_up_fill(d->be.ctx, &d->st, &gz.s, cd.nvtx * cvs, cd.idx, cd.nexp * 2u, cd.fill);
                else {
                    uint8_t *fs = sa2v_cpk_scratch();
                    const uint32_t tk_ = cd.fill->post(cd.fill, fs);
                    sa2v_d3d9_fill_wait(cd.fill, tk_);
                    BE(d, draw_up, &d->st, &gz.s, fs, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
                }
            } else BE(d, draw_up, &d->st, &gz.s, cd.vtx, cd.nvtx * cvs, cd.idx, cd.nexp * 2u);
            clear_dirty(d);
            unbind_stream0(d, 0);
            return 1;
        }
    }
    const int is_3d = d3d9_vs_is_3d(d);
    if (!is_3d) {
        if (sa2v_hud_corners && bytes <= 192u && (stride == 16u || stride == 24u)) return 0;
        if (sa2v_ws_overlay && stride == 24u && bytes <= 192u) return 0;
        if (sa2v_movie_stretch && bytes <= 192u) return 0;
    }
    sa2v_gfx_inst it;
    int taken = 0;
    if (sa2v_dlo_pend && fj_thr && prim3d != 3u && bytes <= 262144u) {
        taken = dlo_take_up_try(d, &it, !is_3d);
    }
    if (!taken) {
        SA2V_DLO_FLUSH(__LINE__);
        if (!is_3d && d3d9_2d_matrix(&d->st)) return 0;
    }
    if (set_decl) sa2v_d3d9_fe_set_decl_id(d, (uint32_t)decl_id);
    union { sa2v_gfx_draw s; uint32_t w[10]; } gz;
    gz.w[0] = 0; gz.w[1] = 0; gz.w[2] = 0; gz.w[3] = 0; gz.w[4] = 0; gz.w[5] = 0; gz.w[6] = 0; gz.w[7] = 0; gz.w[8] = 0; gz.w[9] = 0;
    gz.s.prim = prim3d; gz.s.prim_count = prim_count; gz.s.vertices = nv; gz.s.stride = stride; gz.s.up = 1;
    d->stats.draws_up++; d->stats.draws++;
    if (taken) {
        if (pm.n) PMF(d, PMR_STATE);
        sa2v_gfx_state *s = &d->st;
        RV2I_CARRY(d);
        if (sa2v_gfx_thread_draw_up_mtx(fj_thr, s, &gz.s, v, (uint32_t)bytes, NULL, 0, &it)) {
            ar_non_ar_gen++; clear_dirty(d);
            unbind_stream0(d, 0);
            return 1;
        }
        /* fallback if UP slice full */
        d3d9_strip_inst_dirty(s);
        d->be.draw_inst(d->be.ctx, s, &it);
        clear_dirty(d);
        BE(d, draw_up, &d->st, &gz.s, v, (uint32_t)bytes, NULL, 0);
        clear_dirty(d); unbind_stream0(d, 0); dlo_take_up_finish(d);
        return 1;
    }
    if (__builtin_expect(sa2v_d3d9_pmerge != 0, 0) && bytes <= PM_MAX_BYTES && pm_take(d, &gz.s, v, (uint32_t)bytes)) {
        unbind_stream0(d, 0);
        return 1;
    }
    BE(d, draw_up, &d->st, &gz.s, v, (uint32_t)bytes, NULL, 0);
    clear_dirty(d);
    unbind_stream0(d, 0);
    return 1;
}
/* ---- anim replay class A, v2 path (ce60-animrp 2026-12-05, native/sa2v_animreplay.c): what sa2v_d3d9_ncx_draw_up checks and binds, for a program built once.
 * ar_v2_prep: the NCX vertex shader + an accepted pixel shader (returns the pixel-shader class 1 / 2, 0 = not drawable there) and the static block's front-end
 * vb / ib ids (nce_blk, object index + 1) for cd->gpu. ar_v2_rows: VS c12-14 as the front end holds them (their w lanes stay in the strip draws).
 * ar_v2_batch: v2_batch_x after the pending merged draws are closed (as every front-end draw does first), then stream 0 unbound as nce_draw_static leaves it. */
int sa2v_d3d9_ar_v2_prep(uint32_t vs, uint32_t ps, uint32_t gpu, uint32_t *vb, uint32_t *ib) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !vs || !ps || vs > d->com->nobjs || ps > d->com->nobjs) return 0;
    const sa2v_d3d_res *rv = RES(&d->com->objs[vs - 1u]), *rp = RES(&d->com->objs[ps - 1u]);
    static uint32_t vok_id, vok_store; static struct { uint32_t id, store; int cls; } pc[8]; static unsigned pn;   /* (checked once per object: per-strip calls stay cheap) */
    if (vs != vok_id || rv->store != vok_store) {
        if (rv->aux != NCX_VS_LEN || ncx_fnv(d->rt->mem + rv->store, rv->aux) != NCX_VS_HASH) return 0;
        vok_id = vs; vok_store = rv->store;
    }
    int cls = -1;
    for (unsigned i = 0; i < 8u; i++) if (pc[i].id == ps && pc[i].store == rp->store) { cls = pc[i].cls; break; }
    if (cls < 0) { cls = ncx_ps_ok(d->rt->mem + rp->store, rp->aux); pc[pn & 7u].id = ps; pc[pn & 7u].store = rp->store; pc[pn & 7u].cls = cls; pn++; }
    if (!cls) return 0;
    if (!gpu) return cls;   /* (gpu 0: the shader check only) */
    const uint32_t bk = gpu - 1u;
    if (bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    *vb = nce_blk[bk].vb; *ib = nce_blk[bk].ib;
    return cls;
}
int sa2v_d3d9_ar_v2_blk(uint32_t gpu, uint32_t *vb, uint32_t *ib) {
    if (!gpu) return 0;
    const uint32_t bk = gpu - 1u;
    if (bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    *vb = nce_blk[bk].vb; *ib = nce_blk[bk].ib;
    return 1;
}
int sa2v_d3d9_ar_v2_prep_f29(uint32_t vs, uint32_t ps, uint32_t gpu, uint32_t *vb, uint32_t *ib) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !vs || !ps || vs > d->com->nobjs || ps > d->com->nobjs) return 0;
    if (!gpu) return 1;
    const uint32_t bk = gpu - 1u;
    if (bk >= NCE_MAXBLK || !nce_blk[bk].vb || !nce_blk[bk].ib) return 0;
    *vb = nce_blk[bk].vb; *ib = nce_blk[bk].ib;
    return 1;
}
void sa2v_d3d9_ar_v2_rows(float (*o)[4]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; if (__builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(__LINE__); memcpy(o, d->st.vsf[12], 48); }   /* (the deferred matrix upload first, as the first strip draw does it: VS c0-3 / c12-15, PS c100-103, none of them a walk slot) */
void sa2v_d3d9_ar_v2_c12w(float w3[3]) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return; if (__builtin_expect(sa2v_dlo_pend, 0)) sa2v_dlo_flush_fn(__LINE__); w3[0] = d->st.vsf[12][3]; w3[1] = d->st.vsf[13][3]; w3[2] = d->st.vsf[14][3]; }
void sa2v_d3d9_ar_post_mark(int clean_post) { ar_last_clean_post = clean_post; ar_expect_gen = ar_non_ar_gen; }
int sa2v_d3d9_ar_chain_clean(void) { return ar_non_ar_gen == ar_expect_gen && pm.n == 0u; }
uint32_t sa2v_d3d9_fe_epoch(void) { return ar_non_ar_gen; }
int sa2v_d3d9_ar_v2_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !sa2v_d3d9_v2_ok() || !d->be.v2_batch_x) return 0;
    const int can_append = (ar_last_clean_post && !ar_last_was_mtx && ar_non_ar_gen == ar_expect_gen && pm.n == 0u);
    PMF(d, PMR_STATE);
    if (d->be.ar_v2_batch) {
        const int rc = d->be.ar_v2_batch(d->be.ctx, &d->st, h, it, x, can_append);
        if (!rc) return 0;
        d->stats.draws += h->n;
        if (rc == 1 && d->st.dirty) clear_dirty(d);   /* rc==2 (appended): keep d->st.dirty accumulating post-state union! */
    } else {
        if (!sa2v_d3d9_v2_batch_x(h, it, x)) return 0;
    }
    sa2v_d3d9_nce_fe_draws += h->n;
    if (h->n) {
        const uint32_t old_decl = d->st.decl;
        sa2v_d3d9_fe_set_decl_id(d, it[h->n - 1u].decl);   /* (the last strip's declaration stays bound, as ncx_draw_up's set_decl leaves it) */
        if (sa2v_ar_acc_on && d->st.decl != old_decl) ar_acc.cat |= SA2V_DIRTY_DECL;
    }
    unbind_stream0(d, 0);
    ar_last_was_mtx = 0;
    ar_v2_gen = ar_non_ar_gen;
    return 1;
}
int sa2v_d3d9_ar_v2_batch_mtx(const sa2v_v2_hdr *h, const sa2v_v2_item *it, const sa2v_v2_iext *x) {
    sa2v_d3d9 *d = sa2v_d3d9_nce_dev;
    if (!d || !sa2v_d3d9_mbk_ok() || !d->be.v2_batch_x) return 0;
    const int can_append = (ar_last_clean_post && ar_non_ar_gen == ar_expect_gen && pm.n == 0u && !sa2v_rv2i_carry_on);
    PMF(d, PMR_STATE);
    RV2I_CARRY(d);
    if (d->be.ar_v2_batch) {
        const int rc = d->be.ar_v2_batch(d->be.ctx, &d->st, h, it, x, can_append);
        if (!rc) return 0;
        d->stats.draws += h->n;
        if (rc == 1 && d->st.dirty) clear_dirty(d);   /* rc==2 (appended): keep d->st.dirty accumulating post-state union! */
    } else {
        if (!sa2v_d3d9_v2_batch_x(h, it, x)) return 0;
    }
    sa2v_d3d9_nce_fe_draws += h->n;
    if (h->n) {
        const uint32_t old_decl = d->st.decl;
        sa2v_d3d9_fe_set_decl_id(d, it[h->n - 1u].decl);
        if (sa2v_ar_acc_on && d->st.decl != old_decl) ar_acc.cat |= SA2V_DIRTY_DECL;
    }
    unbind_stream0(d, 0);
    ar_last_was_mtx = 1;
    ar_v2_gen = ar_non_ar_gen;
    return 1;
}
int64_t sa2v_d3d9_ar_decl_id(uint32_t decl_addr) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; return d ? sa2v_d3d9_fe_decl_id(d, decl_addr) : -1; }   /* (anim replay v2: the id set_decl would bind) */
uint32_t sa2v_d3d9_v2_why(void) { sa2v_d3d9 *d = sa2v_d3d9_nce_dev; if (!d) return 1u; return (d->be.v2_batch ? 0u : 2u) | (d->be.v2_def ? 0u : 4u) | (NOD3D2() ? 8u : 0u) | (sa2v_fe_cap.on ? 16u : 0u) | (sa2v_d3d9_lbk_tap ? 32u : 0u) | (d->rt->trace ? 64u : 0u) | (d->rt->trapped ? 128u : 0u) | (sa2v_dlo_pend ? 256u : 0u) | (FJ_ON() ? 512u : 0u) | (d->be.v2_batch_x ? 0u : 1024u); }   /* (host diagnosis: which sa2v_d3d9_v2_ok condition fails) */
