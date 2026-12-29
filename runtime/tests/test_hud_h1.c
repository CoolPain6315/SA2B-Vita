#include "../d3d9/sa2v_d3d9.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
int sa2v_skinmenu_open;   /* sa2v_skinmenu.c is not linked here; macOS needs weak references defined */
int sa2v_hud_hidden;      /* the pause-list HUD toggle (sa2v_skinmenu.c) */
int sa2v_skinmenu_drawing; /* 1 while the menu's own sprites are drawn (sa2v_skinmenu.c) */
const void *sa2v_hud_chao_menu(const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, void *, uint32_t);

const void *sa2v_hud_adjust_state(const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, uint32_t, uint16_t, void *, uint32_t);
const void *sa2v_hud_chao(const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, int32_t, uint16_t, void *, uint32_t);
const void *sa2v_hud_adjust(const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *,
                            uint32_t, uint32_t, void *, uint32_t);

int sa2v_hud_skinmenu_hides(float z0, float w, float h);
int sa2v_hud_toggle_hides(float z0, float w, float h, int left_hud, int right_hud, int row_or_pickup, int mech, float umin, float umax, float vmin, float vmax);

static void make_quad(float quad[24], float u0, float v0, float u1, float v1) {
    const float uv[4][2] = {{u0,v0}, {u0,v1}, {u1,v0}, {u1,v1}};
    for (int i = 0; i < 4; ++i) {
        quad[6*i] = uv[i][0] * -1.0f;
        quad[6*i+1] = uv[i][1] * -1.0f;
        quad[6*i+2] = -1.0f;
    }
}

static int check_quad(sa2v_gfx_state *state, sa2v_gfx_draw *draw, float u0, float v0,
                      float u1, float v1, uint32_t frame, int should_move) {
    float quad[24], moved[24];
    make_quad(quad, u0, v0, u1, v1);
    const float *result = sa2v_hud_adjust(state, draw, quad, sizeof quad, frame, moved, sizeof moved);
    if (!should_move) return result == quad;
    return result != quad && fabsf(result[0] / result[2] - u0) < 0.01f &&
           fabsf(result[1] / result[2] - (v0 - 10.0f)) < 0.01f;
}

extern int sa2v_hud_trick_draw;   /* sa2v_hud.c; set by sa2v_hudhide_game.c while the game's trick-word display 0x44D360 runs */
int sa2v_hud_toggle_popup_hides(float z0, float umin, float umax, float vmin, float vmax, int glyph, int trick);
int sa2v_hud_toggle_mech_area(float z0, float umin, float umax, float vmin, float vmax);
int sa2v_hud_piece_card(int level, uint32_t frame, int card_live, char *out, unsigned cap);
int sa2v_hud_piece_step(int level, uint16_t state, uint32_t frame, uint32_t stride, uint32_t n, float z0, float umin, float umax, float vmin, float vmax,
                        int held, int gated, char *out, unsigned cap);
/* one stride-24 / 16 quad (u, v box at depth z) through sa2v_hud_adjust_state: 1 if every vertex ended at the first one (collapsed = hidden) */
static int quad_collapsed(const sa2v_gfx_state *state, const sa2v_gfx_draw *draw, uint32_t stride, float z, float u0, float v0, float u1, float v1,
                          uint16_t stt, int hidden, int trick, uint32_t frame) {
    float in[24], out[24]; const uint32_t f = stride / 4;
    for (int i = 0; i < 4; i++) {
        const float uu = (i & 2) ? u1 : u0, vv = (i & 1) ? v1 : v0;
        in[i * f] = uu * z; in[i * f + 1] = vv * z; in[i * f + 2] = z; in[i * f + 3] = 0.0f;
        if (f > 4) in[i * f + 4] = in[i * f + 5] = 0.0f;
    }
    sa2v_gfx_draw dd = *draw; dd.stride = stride; dd.vertices = 4;
    sa2v_hud_hidden = hidden; sa2v_hud_trick_draw = trick;
    const float *r = sa2v_hud_adjust_state(state, &dd, in, 4 * stride, frame, stt, out, sizeof out);
    sa2v_hud_hidden = 0; sa2v_hud_trick_draw = 0;
    int c = 1; for (int i = 1; i < 4; i++) if (r[i * f] != r[0] || r[i * f + 1] != r[1]) c = 0;
    return c;
}

int main(void) {
    sa2v_gfx_state state;
    sa2v_gfx_draw draw;
    memset(&state, 0, sizeof state);
    memset(&draw, 0, sizeof draw);
    state.vsf[104][3] = 1.0f / 1.3235f;
    draw.up = 1;
    draw.stride = 24;
    draw.prim = 5;
    draw.vertices = 4;

    if (!check_quad(&state, &draw, 240, 420, 399, 440, 1, 1) ||
        !check_quad(&state, &draw, 250, 421, 330, 439, 2, 1) ||
        !check_quad(&state, &draw, 258, 424, 264, 434, 4, 1) ||   /* thin fill of a nearly empty bar */
        !check_quad(&state, &draw, 240, 390, 399, 410, 3, 0)) {
        fprintf(stderr, "H1 placement regression failed\n");
        return 1;
    }
    {   /* Real stream (host recording, Iron Gate as Eggman and Prison Lane as Tails, 2026-11-13): the gauge is at z -1.1, not -1.0:
         * stride-16 bar background, a degenerate stride-16 quad (empty bar), the 18-vertex stride-24 frame, the stride-24 fill. */
        struct { uint32_t stride, n; float u0, v0, u1, v1; } g[] = {
            {16, 4, 244, 419, 396, 424}, {16, 4, 244, 419, 244, 424}, {24, 18, 240, 418, 400, 440}, {24, 4, 244, 426, 396, 436},
            {24, 4, 244, 426, 262, 436} /* nearly empty bar */ };
        for (unsigned k = 0; k < sizeof g / sizeof g[0]; k++) {
            float in[24 * 6], out[24 * 6];
            const uint32_t f = g[k].stride / 4;
            for (uint32_t i = 0; i < g[k].n; i++) {   /* corners of the box, repeated for the 18-vertex strip */
                const float uu = (i & 2) ? g[k].u1 : g[k].u0, vv = (i & 1) ? g[k].v1 : g[k].v0;
                in[i * f] = uu * -1.1f; in[i * f + 1] = vv * -1.1f; in[i * f + 2] = -1.1f;
                if (f > 4) { in[i * f + 3] = 0.0f; in[i * f + 4] = 0.0f; in[i * f + 5] = 0.0f; } else in[i * f + 3] = 0.0f;
            }
            sa2v_gfx_draw dd = draw; dd.stride = g[k].stride; dd.vertices = g[k].n;
            const float *r = sa2v_hud_adjust(&state, &dd, in, g[k].n * g[k].stride, 20 + k, out, sizeof out);
            if (r == in || fabsf(r[1] / r[2] - (g[k].v0 - 10.0f)) > 0.01f || fabsf(r[0] / r[2] - g[k].u0) > 0.01f) {
                fprintf(stderr, "mech gauge piece %u (stride %u, %u vertices, z -1.1) not lifted 10 v\n", k, g[k].stride, g[k].n);
                return 1;
            }
        }
        /* Neighbours at the same depth stay put: hunting radar icons (32 x 32, u 264..376, v 408..440) and a long
         * 2D-depth strip that is not the gauge (18 vertices at z -1.1 elsewhere on screen). */
        struct { uint32_t stride, n; float u0, v0, u1, v1; } stay[] = {
            {24, 4, 264, 408, 296, 440}, {24, 4, 304, 408, 336, 440}, {24, 4, 344, 408, 376, 440}, {24, 18, 300, 100, 500, 140} };
        for (unsigned k = 0; k < sizeof stay / sizeof stay[0]; k++) {
            float in[24 * 6], out[24 * 6];
            const uint32_t f = stay[k].stride / 4;
            for (uint32_t i = 0; i < stay[k].n; i++) {
                const float uu = (i & 2) ? stay[k].u1 : stay[k].u0, vv = (i & 1) ? stay[k].v1 : stay[k].v0;
                in[i * f] = uu * -1.1f; in[i * f + 1] = vv * -1.1f; in[i * f + 2] = -1.1f; in[i * f + 3] = in[i * f + 4] = in[i * f + 5] = 0.0f;
            }
            sa2v_gfx_draw dd = draw; dd.stride = stay[k].stride; dd.vertices = stay[k].n;
            const float *r = sa2v_hud_adjust(&state, &dd, in, stay[k].n * stay[k].stride, 30 + k, out, sizeof out);
            if (r != in) { fprintf(stderr, "neighbour %u at z -1.1 was moved but is not the mech gauge\n", k); return 1; }
        }
        /* A collected-item square (stride 16, z -1.099, 28 x 28) inside the gauge's u range moves with its row (down), never up with the gauge. */
        float sq[16], so[16];
        const float su[4] = {244, 244, 272, 272}, sv[4] = {410, 438, 410, 438};
        for (int i = 0; i < 4; i++) { sq[4 * i] = su[i] * -1.099f; sq[4 * i + 1] = sv[i] * -1.099f; sq[4 * i + 2] = -1.099f; sq[4 * i + 3] = 0.0f; }
        sa2v_gfx_draw d16 = draw; d16.stride = 16; d16.vertices = 4;
        const float *rs = sa2v_hud_adjust(&state, &d16, sq, sizeof sq, 40, so, sizeof so);
        if (rs == sq || rs[1] / rs[2] < 410.0f + 20.0f) { fprintf(stderr, "pickup square in the gauge's u range moved up with the gauge\n"); return 1; }
    }
    {   /* paused: a 640 x 480 blended colour quad is stretched over the whole layer (u -120..760, v -8..500); textured / unpaused stay */
        float q[16], out[16]; sa2v_gfx_draw d16 = draw; d16.stride = 16; d16.vertices = 4;
        const float uv[4][2] = {{0,0},{0,480},{640,0},{640,480}};
        for (int i = 0; i < 4; ++i) { q[4*i] = uv[i][0] * -1.0f; q[4*i+1] = uv[i][1] * -1.0f; q[4*i+2] = -1.0f; q[4*i+3] = 0.0f; }
        state.rs[27] = 1;
        const float *r = sa2v_hud_adjust_state(&state, &d16, q, sizeof q, 9, 17u, out, sizeof out);
        int ok = r != q && fabsf(r[0] / r[2] - -120.0f) < 0.01f && fabsf(r[1] / r[2] - -8.0f) < 0.01f && fabsf(r[12] / r[14] - 760.0f) < 0.01f && fabsf(r[13] / r[14] - 500.0f) < 0.01f;
        const float *r2 = sa2v_hud_adjust_state(&state, &d16, q, sizeof q, 10, 16u, out, sizeof out);
        ok = ok && !(r2 != q && fabsf(r2[0] / r2[2] - -120.0f) < 0.01f);
        state.rs[27] = 0;
        if (!ok) { fprintf(stderr, "pause dimmer widening regression failed\n"); return 1; }
    }
    {   /* O12: paused Chaos Drive row, ten slots at z -1.001001 - 0.001*i, 32 x 32, u 348 + 35.8 i, v 408 (Vita log_prev HUDCHAOMENU): slot 0 sits in the title-card
         * band (-1.0015..-1.0005) and used to stay at the 4:3 place; every slot must move by the same amount as slot 1 */
        float dus[10]; int ok = 1;
        for (int k = 0; k < 10; k++) {
            const float z = -(1.001001f + 0.001f * (float)k), u0 = 348.1f + 35.8f * (float)k;
            float in[24], out[24];
            for (int i = 0; i < 4; i++) {
                const float uu = (i & 2) ? u0 + 32.0f : u0, vv = (i & 1) ? 440.0f : 408.0f;
                in[i * 6] = uu * z; in[i * 6 + 1] = vv * z; in[i * 6 + 2] = z; in[i * 6 + 3] = 0.0f; in[i * 6 + 4] = in[i * 6 + 5] = 0.0f;
            }
            sa2v_gfx_draw dd = draw; dd.stride = 24; dd.vertices = 4;
            const float *r = sa2v_hud_adjust_state(&state, &dd, in, sizeof in, 50 + k, 17u, out, sizeof out);
            dus[k] = r[0] / r[2] - u0;
            if (r == in || dus[k] < 1.0f) { fprintf(stderr, "paused drive slot %d not moved (du %f)\n", k, dus[k]); ok = 0; }
        }
        for (int k = 1; ok && k < 10; k++) if (fabsf(dus[k] - dus[0]) > 0.01f) { fprintf(stderr, "paused drive slot %d du %f != slot 0 du %f\n", k, dus[k], dus[0]); ok = 0; }
        if (!ok) return 1;
    }
    /* Costumes screen hides all HUD depths (incl. Shadow's -2.0 icon, timer/score strips) but keeps full-screen fades */
    if (!sa2v_hud_skinmenu_hides(-1.1f, 200, 30) || !sa2v_hud_skinmenu_hides(-1.0f, 400, 60) ||
        !sa2v_hud_skinmenu_hides(-2.0f, 40, 40) || !sa2v_hud_skinmenu_hides(-1.0101f, 32, 32) ||
        sa2v_hud_skinmenu_hides(-1.0f, 640, 480) || sa2v_hud_skinmenu_hides(-5.0f, 40, 40) ||
        sa2v_hud_skinmenu_hides(-50.0f, 40, 40)) {
        fprintf(stderr, "Costumes HUD-hide predicate regression failed\n");
        return 1;
    }
    {   /* Clearance (Jast 2026-11-13, rel56 shots playtest-1113g 14 / 22): subtitle band ends at v ~406, the Chaos Drive row starts at v 432 */
        const float top = 418.0f - 10.0f, bottom = 440.0f - 10.0f;
        if (!(top >= 407.0f && bottom <= 431.0f)) { fprintf(stderr, "gauge v %.0f..%.0f does not clear the subtitle band (406) and the drive row (432)\n", top, bottom); return 1; }
    }
    {   /* Boss intro info text (Big Foot, Jast 2026-11-13 shots 234440..234443): glyphs (~10 x 14 u) in the bottom band right of u 520 are text, not the
         * collected-item row: they must not move ("Walke" + a displaced "rs"). A 32 x 32 icon in the same place (the row) still moves. */
        for (int k = 0; k < 3; k++) {
            float in[24], out[24]; const float u0 = 524.0f + 12.0f * k, v0 = 340.0f, u1 = u0 + 10.0f, v1 = v0 + 14.0f;
            make_quad(in, u0, v0, u1, v1); for (int i = 0; i < 4; i++) { in[6*i] *= 1.1f; in[6*i+1] *= 1.1f; in[6*i+2] = -1.1f; }
            const float *r = sa2v_hud_adjust(&state, &draw, in, sizeof in, 60 + k, out, sizeof out);
            if (r != in) { fprintf(stderr, "boss info glyph %d (u %.0f, v 340) was moved like the collected row\n", k, u0); return 1; }
        }
        /* rel67: the card's wider pieces (underline ~225 x 3 u, a 28 x 20 'rs' piece) at the evidence positions, z -1.1 and -1.0 */
        const float pc[][4] = { { 417, 338, 642, 341 }, { 560, 322, 588, 342 }, { 380, 300, 640, 316 } };
        for (int k = 0; k < 3; k++) for (int zz = 0; zz < 2; zz++) {
            float in[24], out[24]; make_quad(in, pc[k][0], pc[k][1], pc[k][2], pc[k][3]);
            for (int i = 0; i < 4; i++) { const float z = zz ? -1.0f : -1.1f; in[6*i] *= -z; in[6*i+1] *= -z; in[6*i+2] = z; }
            const float *r = sa2v_hud_adjust(&state, &draw, in, sizeof in, 80 + k, out, sizeof out);
            if (r != in) { fprintf(stderr, "boss card piece %d (z %d) was moved\n", k, zz); return 1; }
        }
        float in[24], out[24]; make_quad(in, 600, 400, 632, 432);
        const float *r = sa2v_hud_adjust(&state, &draw, in, sizeof in, 70, out, sizeof out);
        if (r == in) { fprintf(stderr, "a 32 x 32 bottom-right icon no longer moves\n"); return 1; }
    }
    {   /* pt53 kart HUD (host HUDALL capture, boot_stage 71, tex 605 z -1.0): the place pieces go to the bottom right, "LAP 1/3" moves 12 u left of where the mover
         * alone puts it, the ring counter (z -1.1, same band) stays in the left cluster; other levels keep the place where the left cluster puts it */
        extern int sa2v_hud_gameplay(uint32_t, uint16_t, int16_t, uint32_t);
        const float pl[][4] = { { -23, 110, 21, 145 }, { 26, 126, 60, 144 }, { -23, 136, 65, 146 } };
        const float lp[][4] = { { 586, 88, 603, 117 }, { 616, 88, 645, 117 }, { 646, 88, 679, 117 } };
        float place_du[3], lap_du[3], other_du[3];
        for (int pass = 0; pass < 2; pass++) {
            sa2v_hud_gameplay(5u, 16u, pass ? 13 : 71, 0);                      /* the level the mover sees (HUDTRACE context) */
            for (int k = 0; k < 3; k++) {
                float in[24], out[24];
                make_quad(in, pl[k][0], pl[k][1], pl[k][2], pl[k][3]); for (int i = 0; i < 4; i++) { in[6*i] *= 1.0f; in[6*i+2] = -1.0f; }
                const float *r = sa2v_hud_adjust_state(&state, &draw, in, sizeof in, 3000 + 10 * pass + k, 16u, out, sizeof out);
                const float du = r == in ? 0.0f : r[0] / r[2] - pl[k][0], dv = r == in ? 0.0f : r[1] / r[2] - pl[k][1];
                if (pass == 0) { place_du[k] = du; if (!(du > 560.0f && dv > 250.0f)) { fprintf(stderr, "kart place piece %d not at the bottom right (du %.1f dv %.1f)\n", k, du, dv); return 1; } }
                else { other_du[k] = du; if (du > 100.0f || dv > 100.0f) { fprintf(stderr, "level 13: place-like piece %d moved to the bottom right\n", k); return 1; } }
                make_quad(in, lp[k][0], lp[k][1], lp[k][2], lp[k][3]); for (int i = 0; i < 4; i++) in[6*i+2] = -1.0f;
                r = sa2v_hud_adjust_state(&state, &draw, in, sizeof in, 3100 + 10 * pass + k, 16u, out, sizeof out);
                const float ldu = r == in ? 0.0f : r[0] / r[2] - lp[k][0];
                if (pass == 0) lap_du[k] = ldu; else if (fabsf(ldu - lap_du[k] - 12.0f) > 0.01f) { fprintf(stderr, "LAP piece %d: kart du %.2f, other level du %.2f (expected 12 apart)\n", k, lap_du[k], ldu); return 1; }
            }
        }
        if (fabsf(place_du[0] - place_du[1]) > 0.01f || fabsf(place_du[0] - place_du[2]) > 0.01f || fabsf(lap_du[0] - lap_du[1]) > 0.01f || fabsf(lap_du[0] - lap_du[2]) > 0.01f) {
            fprintf(stderr, "kart place / LAP pieces do not move as one group\n"); return 1;
        }
        (void)other_du;
        float in[24], out[24];                                                   /* the ring counter digit (z -1.1, v 112..128) is not the place */
        make_quad(in, -1, 112, 15, 128); for (int i = 0; i < 4; i++) { in[6*i] *= 1.1f; in[6*i+1] *= 1.1f; in[6*i+2] = -1.1f; }
        sa2v_hud_gameplay(5u, 16u, 71, 0);
        const float *r = sa2v_hud_adjust_state(&state, &draw, in, sizeof in, 3200, 16u, out, sizeof out);
        if (r != in && r[0] / r[2] - -1.0f > 100.0f) { fprintf(stderr, "ring counter digit went to the bottom right\n"); return 1; }
        sa2v_hud_gameplay(5u, 16u, 13, 0);
    }
    {   /* Kart race results page (Jast 2026-11-19): the kart rule widening the left HUD cut to u 220 moved the results page's left pieces ("1st", headline start, TIME label)
         * like HUD. While the TIME results display (0x450B10, sa2v_hudhide_game.c) runs, sa2v_hud_results_draw is set and they stay in place; the kart HUD still widens otherwise. */
        extern int sa2v_hud_gameplay(uint32_t, uint16_t, int16_t, uint32_t);
        extern int sa2v_hud_results_draw;
        const float rs[][4] = { { 128, 66, 176, 94 }, { 150, 150, 214, 176 }, { 130, 110, 170, 140 } };   /* "1st", TIME label, headline piece: all u < 220, top band (v < 200) */
        for (int lev = 70; lev >= 13; lev -= 57) for (int res = 0; res < 2; res++) {
            sa2v_hud_gameplay(5u, 16u, (int16_t)lev, 0);
            sa2v_hud_results_draw = res;
            for (int k = 0; k < 3; k++) {
                float in[24], out[24];
                make_quad(in, rs[k][0], rs[k][1], rs[k][2], rs[k][3]); for (int i = 0; i < 4; i++) in[6*i+2] = -1.0f;
                const float *r = sa2v_hud_adjust_state(&state, &draw, in, sizeof in, 3400 + k, 16u, out, sizeof out);
                const int moved = r != in;
                const int want = (lev == 70 && !res);   /* kart HUD (results display not running): widened cut moves it; results page and other levels: stays */
                if (moved != want) { fprintf(stderr, "kart results piece %d: level %d results_draw %d moved %d, wanted %d\n", k, lev, res, moved, want); return 1; }
            }
            sa2v_hud_results_draw = 0;
        }
        sa2v_hud_gameplay(5u, 16u, 13, 0);
    }
    {   /* pt53: the mech health gauge stays hidden while the stage's title card is alive (it flashed at the start of the mech stages), shows after */
        extern int sa2v_hud_gameplay_draw(uint32_t, uint16_t, int16_t, uint32_t, uint32_t, uint32_t, float);
        for (int card = 1; card >= 0; card--) {
            sa2v_hud_gameplay_draw(5u, 7u, 13, card ? 0x12345678u : 0u, 24u, 96u, -1.1f);   /* the draw gate the front end calls just before the mover */
            float in[24], out[24];
            make_quad(in, 244, 426, 396, 436); for (int i = 0; i < 4; i++) { in[6*i] *= 1.1f; in[6*i+1] *= 1.1f; in[6*i+2] = -1.1f; }
            const float *r = sa2v_hud_adjust_state(&state, &draw, in, sizeof in, 3300 + card, 7u, out, sizeof out);
            int collapsed = 1; for (int i = 1; i < 4; i++) if (r[6*i] != r[0] || r[6*i+1] != r[1]) collapsed = 0;
            if (collapsed != card) { fprintf(stderr, "mech gauge with the title card %s: collapsed %d\n", card ? "alive" : "gone", collapsed); return 1; }
        }
    }
    {   /* HUD toggle (pause list Triangle): every HUD class is collapsed (all vertices at the first one) while hidden; centred UI, fades and the
         * pause menu / costume art (z -5..-2) are untouched; showing it again restores the normal placement */
        struct { const char *name; uint32_t stride, n; float z, u0, v0, u1, v1; int hide; } c[] = {
            {"score/time/rings (left top)", 24, 4, -1.1f, -20, 40, 90, 70, 1},
            {"lives (left bottom, z -1.0)", 24, 4, -1.0f, -30, 400, 40, 440, 1},
            {"Shadow lives icon (z -2.0)", 24, 4, -2.0f, -30, 400, 40, 440, 1},
            {"timer digits (top, u > 400)", 24, 4, -1.1f, 420, 40, 450, 70, 1},
            {"action window / boss gauge (right top)", 24, 4, -1.1f, 560, 47, 650, 79, 1},
            {"Chaos Drive row icon (bottom right)", 24, 4, -1.099f, 600, 400, 632, 432, 1},
            {"drive row square (stride 16)", 16, 4, -1.099f, 600, 400, 628, 428, 1},
            {"paused drive row (z -1.01, state 17)", 24, 4, -1.01f, 560, 410, 592, 442, 1},
            {"mech gauge frame piece", 24, 4, -1.1f, 240, 418, 400, 440, 1},
            {"boss bar 'Enemy:' text (top right)", 24, 4, -1.1f, 640, 42, 722, 56, 1},
            {"boss bar fill (top right, stride 16)", 16, 4, -1.1f, 584, 30, 700, 42, 1},
            {"top-centre HUD-depth sprite (top-centre band rule)", 24, 4, -1.1f, 250, 30, 280, 52, 1},
            {"mid-band pop-up without the trick flag (kept)", 24, 4, -1.1f, 250, 180, 390, 220, 0},
            {"results title (mid band)", 24, 4, -1.1f, 220, 90, 420, 130, 0},
            {"Knuckles/Rouge radar icon", 24, 4, -1.1f, 264, 408, 296, 440, 1},
            {"subtitle line (centred, mid-bottom)", 24, 4, -1.0f, 150, 380, 490, 406, 0},
            {"results panel piece (centre)", 24, 4, -1.1f, 200, 150, 440, 330, 0},
            {"pause menu art (z -5)", 24, 4, -5.0f, 160, 112, 480, 368, 0},
            {"costume view prompt (z -3)", 24, 4, -3.0f, 380, 400, 560, 430, 0},
            {"full-screen fade (z -1.0)", 24, 4, -1.0f, 0, 0, 640, 480, 0},
        };
        for (unsigned k = 0; k < sizeof c / sizeof c[0]; k++) {
            float in[24], out[24], out2[24];
            const uint32_t f = c[k].stride / 4;
            for (int i = 0; i < 4; i++) {
                in[i * f + 2] = c[k].z; in[i * f + 3] = 0.0f;
                if (f > 4) in[i * f + 4] = in[i * f + 5] = 0.0f;
            }
            /* x = u * z (z negative) */
            for (int i = 0; i < 4; i++) { const float uu = (i & 2) ? c[k].u1 : c[k].u0, vv = (i & 1) ? c[k].v1 : c[k].v0; in[i * f] = uu * c[k].z; in[i * f + 1] = vv * c[k].z; }
            sa2v_gfx_draw dd = draw; dd.stride = c[k].stride; dd.vertices = 4;
            const uint16_t stt = k == 7 ? 17u : 16u;
            sa2v_hud_hidden = 0;
            const float *shown = sa2v_hud_adjust_state(&state, &dd, in, 4 * c[k].stride, 200 + 4 * k, stt, out, sizeof out);
            int shown_ok = 1; for (int i = 1; i < 4; i++) if (shown[i * f] != shown[0] || shown[i * f + 1] != shown[1]) shown_ok = 0;
            sa2v_hud_hidden = 1;
            const float *hid = sa2v_hud_adjust_state(&state, &dd, in, 4 * c[k].stride, 201 + 4 * k, stt, out2, sizeof out2);
            int collapsed = 1; for (int i = 1; i < 4; i++) if (hid[i * f] != hid[0] || hid[i * f + 1] != hid[1]) collapsed = 0;
            if (c[k].hide && (shown_ok || !collapsed)) { fprintf(stderr, "HUD toggle: '%s' should be hidden when the HUD is hidden (shown_collapsed %d hidden_collapsed %d)\n", c[k].name, shown_ok, collapsed); return 1; }
            if (!c[k].hide && collapsed) { fprintf(stderr, "HUD toggle: '%s' must never be hidden\n", c[k].name); return 1; }
            sa2v_hud_hidden = 0;   /* toggled back: normal placement again */
            const float *back = sa2v_hud_adjust_state(&state, &dd, in, 4 * c[k].stride, 202 + 4 * k, stt, out, sizeof out);
            int again = 1; for (int i = 1; i < 4; i++) if (back[i * f] != back[0] || back[i * f + 1] != back[1]) again = 0;
            if (again && c[k].hide) { fprintf(stderr, "HUD toggle: '%s' still hidden after showing the HUD\n", c[k].name); return 1; }
        }
        {   /* boss bar frame: a rounded outline of 18 vertices (more than 8) in the top right corner; it used to be dropped before classification */
            float in[18 * 6], out[18 * 6]; const float z = -1.1f;
            for (int i = 0; i < 18; i++) { in[i*6] = (586.0f + 8.0f * i) * -z; in[i*6+1] = ((i & 1) ? 22.0f : 8.0f) * -z; in[i*6+2] = z; in[i*6+3] = 0; in[i*6+4] = in[i*6+5] = 0; }
            sa2v_gfx_draw dd = draw; dd.stride = 24; dd.vertices = 18;
            sa2v_hud_hidden = 0;
            const float *a = sa2v_hud_adjust_state(&state, &dd, in, sizeof in, 900, 16u, out, sizeof out);
            int shown_collapsed = 1; for (int i = 1; i < 18; i++) if (a[i*6] != a[0] || a[i*6+1] != a[1]) shown_collapsed = 0;
            sa2v_hud_hidden = 1;
            const float *b = sa2v_hud_adjust_state(&state, &dd, in, sizeof in, 901, 16u, out, sizeof out);
            int hid_collapsed = 1; for (int i = 1; i < 18; i++) if (b[i*6] != b[0] || b[i*6+1] != b[1]) hid_collapsed = 0;
            sa2v_hud_hidden = 0;
            if (shown_collapsed || !hid_collapsed) { fprintf(stderr, "boss bar 18-vertex frame: shown_collapsed %d hidden_collapsed %d\n", shown_collapsed, hid_collapsed); return 1; }
        }
        sa2v_hud_hidden = 0;
        /* persistence is the flag itself (sa2v_skinmenu.c keeps it across unpause); the predicate rejects fades and wrong depths */
        if (sa2v_hud_toggle_hides(-1.0f, 640, 480, 1, 0, 0, 0, 0, 640, 0, 480) || sa2v_hud_toggle_hides(-5.0f, 40, 40, 1, 0, 0, 0, 0, 40, 0, 40) ||
            sa2v_hud_toggle_hides(-1.1f, 100, 20, 0, 0, 0, 0, 100, 200, 100, 120) || !sa2v_hud_toggle_hides(-1.1f, 32, 32, 0, 0, 0, 0, 264, 296, 408, 440)) {
            fprintf(stderr, "HUD toggle predicate regression failed\n"); return 1;
        }
        printf("HUD toggle passed: 10 HUD classes hidden, subtitle / results / pause art / costume prompt / fade kept, restores when shown\n");
    }
    {   /* HUD toggle, pop-ups measured on the host harness (tools/hudhide/run_hudhide.sh, 2026-11-14 HUDALL streams). Each case: hidden while
         * the HUD is hidden, never collapsed while it is shown; the "keep" cases share depth / band / size with a hidden one and must stay. */
        struct { const char *name; uint32_t stride; float z, u0, v0, u1, v1; int trick, hide; } p[] = {
            /* trick / combo words (DispTechniqueScore_DispDelay3 0x44D360, flag set by its wrapper): sliding in, at rest, a stacked second word */
            {"trick word sliding in (u 200..341, z -1.0)", 24, -1.0f, 200.9f, 108, 341.2f, 132, 1, 1},
            {"trick word at rest (left, u -37..116)", 24, -1.0f, -37.3f, 108, 116.2f, 132, 1, 1},
            {"stacked trick word (v 136..156)", 24, -1.0f, 150, 136, 237, 156, 1, 1},
            /* results screen: same depth / band / size as a trick word, drawn by the results tasks (no trick flag) */
            {"results label (z -1.0, u 128..196 v 159..176)", 24, -1.0f, 128, 159, 196, 176, 0, 0},
            {"results title row (z -1.0, u 207..334 v 69..87)", 24, -1.0f, 207, 69, 334, 87, 0, 0},
            {"results panel strip (z -1.0, u 108..532 v 141..149)", 24, -1.0f, 108, 141, 532, 149, 0, 0},
            {"results digit (z -1.0, u 360..444 v 135..199)", 24, -1.0f, 360.8f, 135, 444, 199, 0, 0},
            /* Big Foot boss gauge (BossPowerGauge 0x761D80): 16 x 16 tiles at z -1.5 (frame + label row), -1.49 (red fill) */
            {"boss gauge frame tile (z -1.5, u 524.5)", 24, -1.5f, 524.5f, 37, 540.5f, 53, 0, 1},
            {"boss gauge frame tile (z -1.5, u 668.5)", 24, -1.5f, 668.5f, 37, 684.5f, 53, 0, 1},
            {"boss gauge label tile (z -1.5, v 53..69)", 24, -1.5f, 604.5f, 53, 620.5f, 69, 0, 1},
            {"boss gauge fill tile (z -1.49, v 40..50)", 24, -1.49f, 540.5f, 40, 556.5f, 50, 0, 1},
            /* Big Foot intro card at the same depth (middle / bottom band): kept */
            {"boss intro card text (z -1.5, u 362..426 v 312..330)", 24, -1.5f, 362, 312, 426, 330, 0, 0},
            {"boss intro card line (z -1.5, u 370..626 v 400..413)", 24, -1.5f, 370, 400, 626, 413, 0, 0},
            {"boss intro card glyph (z -1.47, u 370..383 v 280..312)", 24, -1.47f, 370, 280, 383, 312, 0, 0},
            /* checkpoint time (Checkpoint display 0x6D9DA0): 22.4 x 22.4 digits at z -1.1, u 574..683, v 425.8..448.2 */
            {"checkpoint time digit (u 573.8)", 24, -1.1f, 573.8f, 425.8f, 596.2f, 448.2f, 0, 1},
            {"checkpoint time digit (u 660.2)", 24, -1.1f, 660.2f, 425.8f, 682.6f, 448.2f, 0, 1},
            /* boss intro info glyphs in the bottom band (rel67 rule): kept */
            {"boss info glyph (u 524 v 340, z -1.1)", 24, -1.1f, 524, 340, 534, 354, 0, 0},
            {"boss info glyph low (u 560 v 400..414, z -1.1)", 24, -1.1f, 560, 400, 570, 414, 0, 0},
        };
        for (unsigned k = 0; k < sizeof p / sizeof p[0]; k++) {
            const int shown = quad_collapsed(&state, &draw, p[k].stride, p[k].z, p[k].u0, p[k].v0, p[k].u1, p[k].v1, 16u, 0, p[k].trick, 1000 + 3 * k);
            const int hid = quad_collapsed(&state, &draw, p[k].stride, p[k].z, p[k].u0, p[k].v0, p[k].u1, p[k].v1, 16u, 1, p[k].trick, 1001 + 3 * k);
            if (shown) { fprintf(stderr, "HUD pop-ups: '%s' collapsed while the HUD is shown\n", p[k].name); return 1; }
            if (hid != p[k].hide) { fprintf(stderr, "HUD pop-ups: '%s' hidden %d, expected %d\n", p[k].name, hid, p[k].hide); return 1; }
        }
        /* a full-screen fade is never hidden, even if one were drawn while the trick flag is set */
        if (quad_collapsed(&state, &draw, 24, -1.0f, 0, 0, 640, 480, 16u, 1, 1, 1200) || sa2v_hud_toggle_popup_hides(-1.0f, 0, 640, 0, 480, 0, 1)) {
            fprintf(stderr, "HUD pop-ups: a full-screen fade drawn under the trick flag was hidden\n"); return 1;
        }
        if (sa2v_hud_toggle_popup_hides(-1.5f, 524, 540, 37, 53, 0, 0) != 1 || sa2v_hud_toggle_popup_hides(-1.5f, 362, 426, 312, 330, 0, 0) ||
            sa2v_hud_toggle_popup_hides(-1.1f, 574, 596, 426, 448, 0, 0) || !sa2v_hud_toggle_popup_hides(-1.1f, 574, 596, 426, 448, 1, 0) ||
            sa2v_hud_toggle_popup_hides(-1.1f, 524, 534, 340, 354, 1, 0) || sa2v_hud_toggle_popup_hides(-1.0f, 128, 196, 159, 176, 0, 0)) {
            fprintf(stderr, "HUD pop-up predicate regression failed\n"); return 1;
        }
        /* mech gauge thin shadow line (Jast 2026-11-14): any height inside the gauge area is hidden while the HUD is hidden; subtitle glyphs are not */
        if (!quad_collapsed(&state, &draw, 16, -1.1f, 244, 419, 396, 421, 16u, 1, 0, 1300) || quad_collapsed(&state, &draw, 16, -1.1f, 244, 419, 396, 421, 16u, 0, 0, 1303) ||
            !quad_collapsed(&state, &draw, 24, -1.1f, 240, 440, 400, 442, 16u, 1, 0, 1306) || !sa2v_hud_toggle_mech_area(-1.0f, 244, 396, 409, 410) ||
            sa2v_hud_toggle_mech_area(-1.1f, 300, 316, 390, 406) || sa2v_hud_toggle_mech_area(-1.1f, 100, 600, 420, 430)) {
            fprintf(stderr, "HUD toggle: mech gauge shadow line rule failed\n"); return 1;
        }
        printf("HUD pop-ups passed: trick words (flag), boss gauge tiles (z -1.5 / -1.49), checkpoint digits hidden; results text, boss intro card / glyphs kept\n");
    }
    {   /* Chao World (Jast 2026-11-16): the stat panel's bars on the right (here a quad at z -1.1, u 500..560, v 220..232) are collapsed while the Costumes menu is open,
         * untouched after it closes; a sprite at the menu's own depth (z -3) and a full-screen fade are never touched */
        float in[24], out[24];
        #define CHAOQ(z_, u0_, v0_, u1_, v1_) do { for (int i_ = 0; i_ < 4; i_++) { const float uu_ = (i_ & 2) ? (u1_) : (u0_), vv_ = (i_ & 1) ? (v1_) : (v0_); \
            in[i_ * 6] = uu_ * (z_); in[i_ * 6 + 1] = vv_ * (z_); in[i_ * 6 + 2] = (z_); in[i_ * 6 + 3] = 0; in[i_ * 6 + 4] = in[i_ * 6 + 5] = 0; } } while (0)
        #define COLLAPSED(r_) ((r_)[6] == (r_)[0] && (r_)[7] == (r_)[1] && (r_)[12] == (r_)[0] && (r_)[13] == (r_)[1] && (r_)[18] == (r_)[0] && (r_)[19] == (r_)[1])
        sa2v_skinmenu_open = 0; CHAOQ(-1.1f, 500, 220, 560, 232);
        const float *r = sa2v_hud_chao(&state, &draw, in, sizeof in, 1, 5, out, sizeof out);
        if (COLLAPSED(r)) { fprintf(stderr, "Chao stat bar hidden with the menu closed\n"); return 1; }
        sa2v_skinmenu_open = 1;
        r = sa2v_hud_chao(&state, &draw, in, sizeof in, 1, 5, out, sizeof out);
        if (!COLLAPSED(r)) { fprintf(stderr, "Chao stat bar still drawn with the menu open\n"); return 1; }
        CHAOQ(-3.0f, 500, 220, 560, 232);
        r = sa2v_hud_chao(&state, &draw, in, sizeof in, 1, 5, out, sizeof out);
        if (COLLAPSED(r)) { fprintf(stderr, "menu-depth sprite hidden\n"); return 1; }
        CHAOQ(-1.1f, -100, 0, 740, 480);
        r = sa2v_hud_chao(&state, &draw, in, sizeof in, 1, 5, out, sizeof out);
        if (COLLAPSED(r)) { fprintf(stderr, "full-screen fade hidden\n"); return 1; }
        sa2v_skinmenu_open = 0;
        printf("Chao World stat panel: hidden while the Costumes menu is open, kept otherwise\n");
    }
    {   /* pt48 follow-up: sa2v_hud_chao_menu (called before the matrix / alpha gates) hides EVERY other equal-z 2D sprite of Chao World in the band -5.0..-0.5 while a Costumes
         * menu is open, whatever its depth, matrix or colour alpha; the menu's own sprites (sa2v_skinmenu_drawing) and full-screen fades stay; closed menu: untouched */
        float in[24], out[24];
        #define CHAOQ2(z_, u0_, v0_, u1_, v1_) do { for (int i_ = 0; i_ < 4; i_++) { const float uu_ = (i_ & 2) ? (u1_) : (u0_), vv_ = (i_ & 1) ? (v1_) : (v0_); \
            in[i_ * 6] = uu_ * (z_); in[i_ * 6 + 1] = vv_ * (z_); in[i_ * 6 + 2] = (z_); in[i_ * 6 + 3] = 0; in[i_ * 6 + 4] = in[i_ * 6 + 5] = 0; } } while (0)
        #define COLL2(r_) ((r_)[6] == (r_)[0] && (r_)[7] == (r_)[1] && (r_)[12] == (r_)[0] && (r_)[13] == (r_)[1] && (r_)[18] == (r_)[0] && (r_)[19] == (r_)[1])
        state.vsf[104][3] = 0.0f;                          /* the alpha gate of sa2v_hud_chao would let this draw through: the new path must not care */
        sa2v_skinmenu_open = 0; sa2v_skinmenu_drawing = 0; CHAOQ2(-1.5f, 500, 220, 560, 232);
        const float *r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
        if (COLL2(r)) { fprintf(stderr, "chao_menu hid a sprite with the menu closed\n"); return 1; }
        sa2v_skinmenu_open = 1;
        const float zs[] = { -0.6f, -1.1f, -1.5f, -1.95f, -2.5f, -3.0f, -4.9f };
        for (unsigned k = 0; k < sizeof zs / sizeof zs[0]; k++) {
            CHAOQ2(zs[k], 640 - 120, 220, 640 - 20, 232);                    /* a stat bar: any depth of the band */
            r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
            if (!COLL2(r)) { fprintf(stderr, "chao_menu left a stat sprite at z %.2f\n", zs[k]); return 1; }
        }
        CHAOQ2(-3.0f, 500, 220, 560, 232); sa2v_skinmenu_drawing = 1;
        r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
        if (COLL2(r)) { fprintf(stderr, "chao_menu hid the menu's own sprite\n"); return 1; }
        sa2v_skinmenu_drawing = 0;
        CHAOQ2(-1.1f, -100, 0, 740, 480);
        r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
        if (COLL2(r)) { fprintf(stderr, "chao_menu hid a full-screen fade\n"); return 1; }
        CHAOQ2(-1.5f, 500, 220, 560, 232); in[2 * 6 + 2] = -1.6f;           /* vertex z differs: a 3D draw */
        r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
        if (COLL2(r)) { fprintf(stderr, "chao_menu hid a 3D draw\n"); return 1; }
        CHAOQ2(-8.0f, 500, 220, 560, 232);                                   /* behind the band */
        r = sa2v_hud_chao_menu(&state, &draw, in, sizeof in, out, sizeof out);
        if (COLL2(r)) { fprintf(stderr, "chao_menu hid a sprite beyond the band\n"); return 1; }
        sa2v_skinmenu_open = 0; state.vsf[104][3] = 1.0f / 1.3235f;
        printf("Chao World menu cover: stat sprites at z -0.6..-4.9 hidden under either costume menu (any matrix / alpha), own sprites, fades, 3D and a closed menu untouched\n");
    }
    {   /* PT5c item 3: HUDPIECE bookkeeping (run.cfg hud_dump=2): one "card gone" line, one line per piece the first frame it is visible */
        char ln[256];
        int ok = !sa2v_hud_piece_card(8, 100, 1, ln, sizeof ln);                                         /* Security Hall, card up */
        ok &= !sa2v_hud_piece_step(8, 7, 100, 24, 4, -1.1f, 300, 332, 410, 442, 1, 1, ln, sizeof ln);    /* radar icon held under the card: no line */
        ok &= sa2v_hud_piece_card(8, 140, 0, ln, sizeof ln) && strstr(ln, "card gone at frame 140") && strstr(ln, "1 of them held");
        ok &= !sa2v_hud_piece_card(8, 141, 0, ln, sizeof ln);                                            /* once */
        ok &= sa2v_hud_piece_step(8, 16, 141, 24, 4, -1.1f, 300, 332, 410, 442, 0, 1, ln, sizeof ln) && strstr(ln, "first drawn f100 visible f141 (+1 frames after the card)");
        ok &= !sa2v_hud_piece_step(8, 16, 142, 24, 4, -1.1f, 300, 332, 410, 442, 0, 1, ln, sizeof ln);   /* same piece: once */
        ok &= sa2v_hud_piece_step(8, 16, 380, 16, 4, -1.1f, 240, 400, 392, 414, 0, 0, ln, sizeof ln) && strstr(ln, "ungated piece") && strstr(ln, "(+240 frames after the card)");   /* a late gauge piece */
        ok &= !sa2v_hud_piece_step(8, 16, 140 + 1801, 24, 4, -1.1f, 10, 40, 20, 50, 0, 1, ln, sizeof ln);   /* past the 30 s window */
        ok &= !sa2v_hud_piece_card(5, 10, 1, ln, sizeof ln) && sa2v_hud_piece_card(5, 20, 0, ln, sizeof ln) && strstr(ln, "level 5") && strstr(ln, "0 pieces");   /* next stage: new count */
        sa2v_hud_piece_card(5, 30, 1, ln, sizeof ln);                                                    /* a restart: the card again */
        ok &= sa2v_hud_piece_step(5, 7, 31, 24, 4, -1.1f, 10, 40, 20, 50, 0, 1, ln, sizeof ln) && strstr(ln, "(card still up)");
        if (!ok) { fprintf(stderr, "HUDPIECE bookkeeping failed: %s\n", ln); return 1; }
        printf("HUDPIECE (hud_dump=2): card-gone line once per card, one line per piece at its first visible frame, ungated pieces tagged, 30 s window\n");
    }
    {   /* H1 Chao Race for 16:9 (Jast 2026-11-28, Vita measurements r10c-chaorace2): minimap top left (default), name + stamina under TIME / C.R. (bit 2), rest untouched */
        extern int sa2v_hud_chao_race;
        float in[24], out[24];
        #define RQ(z_, u0_, v0_, u1_, v1_) do { for (int i_ = 0; i_ < 4; i_++) { const float uu_ = (i_ & 2) ? (u1_) : (u0_), vv_ = (i_ & 1) ? (v1_) : (v0_); \
            in[i_ * 6] = uu_ * (z_); in[i_ * 6 + 1] = vv_ * (z_); in[i_ * 6 + 2] = (z_); in[i_ * 6 + 3] = 0; in[i_ * 6 + 4] = in[i_ * 6 + 5] = 0; } } while (0)
        #define RMOVED(du_, dv_, u0_, v0_, z_) (fabsf(r[0] / r[2] - ((u0_) + (du_))) < 0.01f && fabsf(r[1] / r[2] - ((v0_) + (dv_))) < 0.01f && r != in)
        state.vsf[104][3] = 1.0f / 1.3235f; sa2v_skinmenu_open = 0; sa2v_hud_hidden = 0;
        const float *r;
        if (sa2v_hud_chao_race != 3) { fprintf(stderr, "chao_race_hud default is %d, want 3 (map + name/stamina)\n", sa2v_hud_chao_race); return 1; }
        sa2v_hud_chao_race = 1;
        const struct { float z, u0, v0, u1, v1; int map; } mm[] = {
            {-1.5f, 20, 30, 148, 158, 1}, {-1.4f, 20, 30, 148, 158, 1}, {-1.1f, 81.2f, 70, 93.2f, 82, 1}, {-1.37f, 80.7f, 83, 88.7f, 91, 1}, {-1.31f, 82.9f, 80, 90.9f, 88, 1},
            {-1.0f, 240, 40, 300, 80, 0},        /* "1/8" position digit: stays centred */
            {-1.0f, 397, 117, 556, 130, 0},      /* stamina bar: only with bit 2 */
            {-1.15f, 396, 40, 452, 56, 0},       /* TIME: its own rule (not the map's) */
        };
        for (unsigned i = 0; i < sizeof mm / sizeof mm[0]; i++) {
            RQ(mm[i].z, mm[i].u0, mm[i].v0, mm[i].u1, mm[i].v1);
            r = sa2v_hud_chao(&state, &draw, in, sizeof in, 4, 16, out, sizeof out);
            if (mm[i].map ? !RMOVED(-116.0f, -18.0f, mm[i].u0, mm[i].v0, 0) : (i == 7 ? !RMOVED(176.5f, -26.0f, 396, 40, 0) : r != in)) {
                fprintf(stderr, "Chao Race map rule: sprite %u (z %.2f) wrong\n", i, mm[i].z); return 1;
            }
        }
        RQ(-1.1f, 81.2f, 70, 93.2f, 82); r = sa2v_hud_chao(&state, &draw, in, sizeof in, 5, 16, out, sizeof out);   /* not the race course */
        if (r != in) { fprintf(stderr, "Chao Race map rule leaked into area 5\n"); return 1; }
        sa2v_hud_chao_race = 0; RQ(-1.5f, 20, 30, 148, 158); r = sa2v_hud_chao(&state, &draw, in, sizeof in, 4, 16, out, sizeof out);
        if (r != in) { fprintf(stderr, "chao_race_hud=0 still moved the map\n"); return 1; }
        sa2v_hud_chao_race = 3;
        { const struct { float z, u0, v0, u1, v1; } st3[] = { {-1.0f, 396, 104, 468, 116}, {-1.0f, 397, 117, 556, 130}, {-1.0f, 405, 118, 549, 130}, {-1.163f, 397, 118, 498, 129}, {-1.0f, 396, 88, 450, 100} };
          for (unsigned i = 0; i < 5; i++) {
              RQ(st3[i].z, st3[i].u0, st3[i].v0, st3[i].u1, st3[i].v1);
              r = sa2v_hud_chao(&state, &draw, in, sizeof in, 4, 16, out, sizeof out);
              if (!RMOVED(172.5f, -30.0f, st3[i].u0, st3[i].v0, 0)) { fprintf(stderr, "Chao Race stamina rule: piece %u wrong\n", i); return 1; }
          }
          /* bar right edge lands on the TIME rows' right edge (552 + 176.5 = 728.5 -> bar 556 + 172.5 = 728.5) and starts below C.R. (v 58 - 26 + 16 = 48) */
          if (!(556.0f + 172.5f == 728.5f && 88.0f - 30.0f >= 48.0f + 8.0f)) { fprintf(stderr, "Chao Race stamina block misaligned with TIME\n"); return 1; }
          RQ(-1.0f, 240, 40, 300, 80); r = sa2v_hud_chao(&state, &draw, in, sizeof in, 4, 16, out, sizeof out);
          if (r != in) { fprintf(stderr, "Chao Race stamina rule moved the position digit\n"); return 1; }
        }
        {   /* 2026-12-03 race block mover (sa2v_hud_chao_race_block): the NAME, whatever draw carries it, moves with the bar */
            extern const void *sa2v_hud_chao_race_block(const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, int, void *, uint32_t);
            static float bi[64 * 7], bo[64 * 7];
            sa2v_gfx_draw bd = draw; const float *br;
            #define GQ(buf_, st_, k_, z_, u0_, v0_, u1_, v1_) do { for (int i_ = 0; i_ < 4; i_++) { float *q_ = (buf_) + ((k_) * 4 + i_) * (st_); \
                q_[0] = ((i_ & 2) ? (u1_) : (u0_)) * (z_); q_[1] = ((i_ & 1) ? (v1_) : (v0_)) * (z_); q_[2] = (z_); } } while (0)
            #define AT(buf_, st_, k_, du_, dv_, u0_, v0_) (fabsf((buf_)[(k_) * 4 * (st_)] / (buf_)[(k_) * 4 * (st_) + 2] - ((u0_) + (du_))) < 0.01f && \
                fabsf((buf_)[(k_) * 4 * (st_) + 1] / (buf_)[(k_) * 4 * (st_) + 2] - ((v0_) + (dv_))) < 0.01f)
            int ok = 1;
            sa2v_hud_chao_race = 3;
            memset(bi, 0, sizeof bi); bd.stride = 28; bd.prim = 6; bd.up = 1; bd.indexed = 0;   /* one glyph, stride 28, a depth the old rule refused (-0.3) */
            GQ(bi, 7, 0, -0.3f, 405, 88, 417, 100);
            br = sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 28, 0, bo, sizeof bo);
            ok &= br == bo && AT(br, 7, 0, 172.5f, -30.0f, 405, 88);
            memset(bi, 0, sizeof bi); bd.stride = 24; bd.prim = 5;   /* flat strip batch: two name glyphs + the 1/8 digit: only the glyphs move */
            GQ(bi, 6, 0, -1.2f, 405, 88, 417, 100); GQ(bi, 6, 1, -1.2f, 425, 88, 437, 100); GQ(bi, 6, 2, -1.2f, 240, 40, 300, 80);
            br = sa2v_hud_chao_race_block(&state, &bd, bi, 12 * 24, 0, bo, sizeof bo);
            ok &= br == bo && AT(br, 6, 0, 172.5f, -30.0f, 405, 88) && AT(br, 6, 1, 172.5f, -30.0f, 425, 88) && AT(br, 6, 2, 0, 0, 240, 40);
            br = sa2v_hud_chao_race_block(&state, &bd, bi, 12 * 24, 1, bo, sizeof bo);   /* same as an indexed vertex array */
            ok &= br == bo && AT(br, 6, 0, 172.5f, -30.0f, 405, 88) && AT(br, 6, 2, 0, 0, 240, 40);
            memset(bi, 0, sizeof bi); bd.prim = 4;   /* triangle list, mixed depths: the flat in-box triangles move, a 3D triangle through the box does not */
            for (int i = 0; i < 3; i++) { const float uu = 405 + 10 * (i & 1), vv = 88 + 10 * (i >> 1), z = -1.0f; bi[i * 6] = uu * z; bi[i * 6 + 1] = vv * z; bi[i * 6 + 2] = z; }
            for (int i = 3; i < 6; i++) { const float z = -1.0f - 0.2f * (float)(i - 3), uu = 450, vv = 95; bi[i * 6] = uu * z; bi[i * 6 + 1] = vv * z; bi[i * 6 + 2] = z; }
            br = sa2v_hud_chao_race_block(&state, &bd, bi, 6 * 24, 0, bo, sizeof bo);
            ok &= br == bo && fabsf(br[0] / br[2] - 577.5f) < 0.01f && fabsf(br[3 * 6] / br[3 * 6 + 2] - 450.0f) < 0.01f;
            memset(bi, 0, sizeof bi); bd.prim = 5;   /* a non-flat strip (3D) is left alone */
            GQ(bi, 6, 0, -1.0f, 405, 88, 417, 100); bi[2 * 6 + 2] = -1.3f;
            ok &= sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 24, 0, bo, sizeof bo) == bi && sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 24, 1, bo, sizeof bo) == bi;
            memset(bi, 0, sizeof bi);   /* the C.R. row on the podium (z -1.15, v 84..100) keeps its own rule */
            GQ(bi, 6, 0, -1.15f, 396, 84, 552, 100);
            ok &= sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 24, 0, bo, sizeof bo) == bi;
            GQ(bi, 6, 0, -1.0f, 405, 88, 417, 100); sa2v_hud_chao_race = 1;   /* bit 2 off: nothing moves */
            ok &= sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 24, 0, bo, sizeof bo) == bi;
            sa2v_hud_chao_race = 3; sa2v_hud_hidden = 1;   /* HUD hidden: a whole block draw collapses */
            br = sa2v_hud_chao_race_block(&state, &bd, bi, 4 * 24, 0, bo, sizeof bo);
            ok &= br == bo && br[6] == br[0] && br[18] == br[0];
            sa2v_hud_hidden = 0;
            {   /* the real name letter (crh1203d RACESEQ): stride 20 fan, view space z -2.21, x 0.41..0.481, y 0.669..0.74 */
                float gi[20], go[20]; memset(gi, 0, sizeof gi);
                const float gx[4] = {0.41f, 0.481f, 0.481f, 0.41f}, gy[4] = {0.74f, 0.74f, 0.669f, 0.669f};
                for (int i = 0; i < 4; i++) { gi[i * 5] = gx[i]; gi[i * 5 + 1] = gy[i]; gi[i * 5 + 2] = -2.21f; }
                sa2v_gfx_draw gd = draw; gd.stride = 20; gd.prim = 6; gd.up = 1; gd.indexed = 0;
                const float *gr = sa2v_hud_chao_race_block(&state, &gd, gi, sizeof gi, 0, go, sizeof go);
                ok &= gr == go && fabsf(gr[0] - (0.41f + 0.8396f)) < 0.001f && fabsf(gr[1] - (0.74f + 0.1457f)) < 0.001f && gr[2] == -2.21f;
                gi[0] = 0.05f;   /* a letter-like quad elsewhere (left half) stays */
                ok &= sa2v_hud_chao_race_block(&state, &gd, gi, sizeof gi, 0, go, sizeof go) == gi;
            }
            if (!ok) { fprintf(stderr, "Chao Race block mover (name with the bar) failed\n"); return 1; }
            printf("Chao Race block mover: name glyphs at any depth / stride / batch / indexed move with the bar; 3D, C.R. rows, other sprites stay\n");
        }
        sa2v_hud_chao_race = 1;
        printf("Chao Race 16:9: minimap (z -1.5..-1.1, u 20..148) -> top left (-116 u, -18 v), bit 2 name + stamina -> under TIME (+172.5 u, -30 v), digits / TIME / area 5 / key 0 untouched\n");
    }
    {   /* pt1205j 8e / 8f: Chao World carried items to the bottom left, first icon at screen x 48 */
        float in[24], out[24];
        #define IQ(z_, u0_, v0_) do { for (int i_ = 0; i_ < 4; i_++) { const float uu_ = (u0_) + ((i_ & 2) ? 32.0f : 0.0f), vv_ = (v0_) + ((i_ & 1) ? 32.0f : 0.0f); \
            in[i_ * 6] = uu_ * (z_); in[i_ * 6 + 1] = vv_ * (z_); in[i_ * 6 + 2] = (z_); in[i_ * 6 + 3] = 0; in[i_ * 6 + 4] = in[i_ * 6 + 5] = 0; } } while (0)
        state.vsf[104][3] = 1.0f / 1.3235f; sa2v_skinmenu_open = 0; sa2v_hud_hidden = 0;
        sa2v_gfx_draw id = draw; id.stride = 24; id.prim = 6; id.up = 1; id.indexed = 0;
        const float PX = 544.0f / 480.0f, X0 = -103.53f;
        int ok = 1;
        for (int i = 0; i < 5; i++) {   /* 8f pause row: every slot moves by the same amount, first icon -> screen x 48, y unchanged */
            IQ(-1.5f, 48.0f + 40.0f * i, 408.0f);
            const float *r = sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out);
            ok &= r == out && fabsf((r[0] / r[2] - X0) * PX - (48.0f + 45.33f * i)) < 0.6f && fabsf(r[1] / r[2] - 408.0f) < 0.01f; if (!ok) { fprintf(stderr, "pause %d: %d %f %f\n", i, r == out, (r[0] / r[2] - X0) * PX, r[1] / r[2]); return 1; }
        }
        for (int i = 0; i < 5; i++) {   /* 8e shop row: x 534 + 45 i -> 48 + 45 i, y 36 -> 499 */
            IQ(-1.5f, 368.0f + 40.0f * i, 32.0f);
            const float *r = sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out);
            ok &= r == out && fabsf((r[0] / r[2] - X0) * PX - (48.0f + 45.33f * i)) < 0.6f && fabsf(r[1] / r[2] * PX - 499.0f) < 0.6f;
        }
        IQ(-1.5f, 48.0f, 408.0f); sa2v_hud_hidden = 1;   /* HUD hidden: still drawn (as before), only moved */
        { const float *r = sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out); ok &= r == out && r[12] != r[0]; }
        sa2v_hud_hidden = 0;
        IQ(-1.5f, 48.0f, 408.0f); ok &= sa2v_hud_chao(&state, &id, in, sizeof in, 4, 17, out, sizeof out) == in;   /* race course: untouched */
        IQ(-1.5f, 48.0f, 380.0f); ok &= sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out) == in;    /* other row: untouched */
        IQ(-1.001f, 348.0f, 408.0f); ok &= sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out) == in; /* Chaos Drive pause row (right): untouched */
        IQ(-1.5f, 500.0f, 32.0f); ok &= sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out) != in;
        IQ(-1.1f, 368.0f, 32.0f); ok &= sa2v_hud_chao(&state, &id, in, sizeof in, 7, 17, out, sizeof out) == in;   /* ring HUD depth: untouched */
        if (!ok) { fprintf(stderr, "Chao World carried-item row (8e / 8f) failed\n"); return 1; }
        printf("Chao World carried items (8e shop, 8f pause): both rows start at screen x 48, shop y 499, pause y unchanged; race, Chaos Drive row, ring HUD untouched\n");
    }
    printf("H1 placement passed: bar and fill move -10v (up) at z -1.0 and at the real z -1.1 (18-vertex frame too); radar, strips and pickup squares stay out\n");
    return 0;
}
