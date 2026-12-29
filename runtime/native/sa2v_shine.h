/* sa2v_shine.h: the SHINE + lens-flare effect of special costumes (Jast 2026-11-20, round 4 mock tools/rewardmock/make_rw4.py fx_g + make_rw4_pause.py).
 * ONE shared module for the Stage Select REWARD window (sa2v_rewardui.c) and the reward UI (sa2v_shopui.c: tiles and the big preview).
 * Pure and header-only (plain C99, no game calls), so every file that lists items can use it without a new link line. Host-tested in runtime/tests/test_shine.c.
 *
 * Given the portrait rectangle (screen px), the elapsed time in ms (a clock, never a frame count) and a phase offset (so tiles are staggered), the layout
 * returns sprites (art ids below, mapped to the pack's own sprite by the caller):
 *  - BAND: a diagonal glint band sweeping left -> right across the portrait. The art is one pre-blurred sprite; where it leaves the portrait rectangle it is CROPPED
 *    (cl/ct/cr/cb = the part cut off each side in 1/256 of the sprite, applied by sa2v_shop_game_map as a UV sub-rectangle), so the band never leaves the portrait (no scissor).
 *  - STAR: the pure-white four-point lens flare at the portrait's top-left corner, peaking while the band passes it, plus a smaller pop at the bottom-right corner;
 *    full size only: an anamorphic streak (the star squashed), an expanding RING and three soft GLOW ghosts towards the centre.
 * Cycle: it plays SA2V_SHINE_PLAY_MS (1200 ms), then nothing is drawn for SA2V_SHINE_PAUSE_MS (800 ms), then it repeats. Standard costumes get no call at all.
 * Everything is designed on a SA2V_SHINE_DESIGN px (84) portrait and scaled by k (the reward window: pw / 84; shop tiles: frame / 92, like the approved shop mock
 * tools/rewardmock/make_rw4_shop.py, Jast 2026-11-20). Every sprite is cropped to the art rectangle expanded by `margin` px (the band to the art itself), so the
 * glint never reaches the text round a tile. Shop tiles all shine IN SYNC (one global phase, SA2V_SHINE_STAGGER_MS 0, pt121) through sa2v_shine_ripple_phase;
 * the detail-bar portrait uses the selected tile's phase. */
#ifndef SA2V_SHINE_H
#define SA2V_SHINE_H
#include <math.h>
#include <stdint.h>

#define SA2V_SHINE_PLAY_MS 1200u
#define SA2V_SHINE_PAUSE_MS 800u
#define SA2V_SHINE_CYCLE_MS (SA2V_SHINE_PLAY_MS + SA2V_SHINE_PAUSE_MS)
#define SA2V_SHINE_DESIGN 84
#define SA2V_SHINE_MAX 12           /* sprites of one portrait at most */
#define SA2V_SHINE_STAR_K 1.45f     /* the mock's global sparkle size factor */
/* art ids (the caller maps them to its own pack) and their baked sizes (tools/shop/make_shop_pak.py shine_band / star_white / glow_disc / ring_fx) */
enum { SA2V_SHINE_BAND = 0, SA2V_SHINE_STAR, SA2V_SHINE_GLOW, SA2V_SHINE_RING, SA2V_SHINE_KINDS };
#define SA2V_SHINE_BAND_W 80
#define SA2V_SHINE_BAND_H 92
#define SA2V_SHINE_STAR_N 64
#define SA2V_SHINE_GLOW_N 32
#define SA2V_SHINE_RING_N 72

typedef struct {
    uint8_t kind;               /* SA2V_SHINE_* */
    int16_t x, y, w, h;         /* screen px of the (already cropped) piece */
    uint8_t cl, ct, cr, cb;     /* 1/256 of the art cut off at the left / top / right / bottom (BAND only; 0 = whole sprite) */
    uint32_t argb;              /* white with the fade in the alpha byte */
} sa2v_shine_sprite;

/* progress of the play phase 0..1 at time ms + phase_ms, or -1 during the pause */
static inline float sa2v_shine_t(unsigned ms, unsigned phase_ms) {
    const unsigned c = (ms + phase_ms) % SA2V_SHINE_CYCLE_MS;
    return c < SA2V_SHINE_PLAY_MS ? (float)c / (float)SA2V_SHINE_PLAY_MS : -1.0f;
}
static inline float sa2v_shine_pulse(float p) { return sinf(3.14159265f * (p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p)); }

static inline int sa2v_shine_put(sa2v_shine_sprite *o, int n, int cap, int kind, int x, int y, int w, int h, float a) {
    if (n >= cap || w < 1 || h < 1 || a <= 0.01f) return n;
    const int al = a >= 1.0f ? 255 : (int)(a * 255.0f + 0.5f);
    sa2v_shine_sprite *s = &o[n];
    s->kind = (uint8_t)kind; s->x = (int16_t)x; s->y = (int16_t)y; s->w = (int16_t)w; s->h = (int16_t)h; s->cl = s->ct = s->cr = s->cb = 0;
    s->argb = ((uint32_t)al << 24) | 0x00FFFFFFu;
    return n + 1;
}
/* a star-like sprite centred on (cx, cy), w x h */
static inline int sa2v_shine_put_c(sa2v_shine_sprite *o, int n, int cap, int kind, float cx, float cy, float w, float h, float a) {
    const int iw = (int)lroundf(w), ih = (int)lroundf(h);
    return sa2v_shine_put(o, n, cap, kind, (int)lroundf(cx - (float)iw * 0.5f), (int)lroundf(cy - (float)ih * 0.5f), iw, ih, a);
}
/* crop sprite s to the rectangle (rx, ry, rw, rh): 1 = something visible is left (x/y/w/h/cl.. updated), 0 = nothing */
static inline int sa2v_shine_clip(sa2v_shine_sprite *s, int rx, int ry, int rw, int rh) {
    const int x0 = s->x > rx ? s->x : rx, y0 = s->y > ry ? s->y : ry;
    const int x1 = s->x + s->w < rx + rw ? s->x + s->w : rx + rw, y1 = s->y + s->h < ry + rh ? s->y + s->h : ry + rh;
    if (x1 <= x0 || y1 <= y0) return 0;
    const int cl = ((x0 - s->x) * 256 + s->w / 2) / s->w, cr = ((s->x + s->w - x1) * 256 + s->w / 2) / s->w;
    const int ct = ((y0 - s->y) * 256 + s->h / 2) / s->h, cb = ((s->y + s->h - y1) * 256 + s->h / 2) / s->h;
    if (cl + cr >= 255 || ct + cb >= 255) return 0;
    s->cl = (uint8_t)cl; s->cr = (uint8_t)cr; s->ct = (uint8_t)ct; s->cb = (uint8_t)cb;
    s->x = (int16_t)x0; s->y = (int16_t)y0; s->w = (int16_t)(x1 - x0); s->h = (int16_t)(y1 - y0);
    return 1;
}

/* The effect over the art rectangle (px, py, pw, ph) at time ms (+ phase_ms), design scale k, clip margin (px beyond the art for flares / ghosts; the band stays inside the
 * art). Returns the sprite count (<= SA2V_SHINE_MAX, 0 during the pause and for an empty rectangle), back to front. */
static inline int sa2v_shine_layout(float k, int margin, int px, int py, int pw, int ph, unsigned ms, unsigned phase_ms, sa2v_shine_sprite *o, int cap) {
    int n = 0;
    const float t = sa2v_shine_t(ms, phase_ms);
    if (t < 0.0f || pw <= 0 || ph <= 0 || !o || k <= 0.0f) return 0;
    const float star_k = (0.55f + 0.45f * k) * SA2V_SHINE_STAR_K;       /* the flare shrinks less than the band so it still reads on a tile */
    const int m4 = (int)lroundf(4.0f * k) < 1 ? 1 : (int)lroundf(4.0f * k);
#define SHINE_ADD(kind_, cx_, cy_, w_, h_, a_) do { sa2v_shine_sprite q_; \
        if (sa2v_shine_put_c(&q_, 0, 1, kind_, cx_, cy_, w_, h_, a_) && sa2v_shine_clip(&q_, px - margin, py - margin, pw + 2 * margin, ph + 2 * margin) && n < cap) o[n++] = q_; } while (0)
    if (t < 0.7f) {                                         /* the glint band: sweeps from 30 design px left of the art to 30 right of it */
        const float cx = (float)px - 30.0f * k + (t / 0.7f) * ((float)pw + 60.0f * k);
        sa2v_shine_sprite b;
        if (sa2v_shine_put(&b, 0, 1, SA2V_SHINE_BAND, (int)lroundf(cx - 40.0f * k), py - m4, (int)lroundf(80.0f * k), ph + 2 * m4, 1.0f)
            && sa2v_shine_clip(&b, px, py, pw, ph) && n < cap) o[n++] = b;
    }
    const float fx0 = (float)px + 8.0f * k, fy0 = (float)py + 8.0f * k;
    const float kf = t < 0.55f ? sa2v_shine_pulse((t - 0.05f) / 0.5f) : 0.0f;
    if (kf > 0.0f) {                                        /* lens flare at the top-left corner while the band passes it */
        static const float gd[3] = { 0.35f, 0.6f, 0.85f }, gs[3] = { 9.0f, 14.0f, 7.0f };
        for (int i = 0; i < 3; i++) {                       /* ghosts towards the centre */
            const float gx = fx0 + ((float)px + (float)pw * 0.5f - fx0) * gd[i] * 1.6f, gy = fy0 + ((float)py + (float)ph * 0.5f - fy0) * gd[i] * 1.6f;
            const float d = (float)SA2V_SHINE_GLOW_N * gs[i] / 11.0f * k;
            SHINE_ADD(SA2V_SHINE_GLOW, gx, gy, d, d, 70.0f / 255.0f * kf);
        }
        const float rr = (10.0f + 26.0f * kf) * k * 2.0f;   /* the expanding ring */
        SHINE_ADD(SA2V_SHINE_RING, fx0, fy0, rr, rr, 150.0f / 255.0f * kf);
        const float sl = (float)((int)(110.0f * kf) + 4) * k * SA2V_SHINE_STAR_K, sh = sl * 0.1f < 2.0f ? 2.0f : sl * 0.1f;   /* anamorphic streak (the mock composites it twice) */
        SHINE_ADD(SA2V_SHINE_STAR, fx0, fy0, sl, sh, 0.9f * kf);
        SHINE_ADD(SA2V_SHINE_STAR, fx0, fy0, sl, sh, 0.9f * kf);
        const float sz = (float)((int)(50.0f * kf) + 6) * star_k;
        SHINE_ADD(SA2V_SHINE_STAR, fx0, fy0, sz, sz, kf);
        SHINE_ADD(SA2V_SHINE_STAR, fx0, fy0, sz, sz, kf);
    }
    const float k2 = t >= 0.5f && t < 0.9f ? sa2v_shine_pulse((t - 0.5f) / 0.4f) : 0.0f;
    if (k2 > 0.0f) {                                        /* the smaller pop at the bottom-right corner (the mock's 45 degree turn is not drawn) */
        const float sz = (float)((int)(30.0f * k2) + 5) * sqrtf(k) * SA2V_SHINE_STAR_K;
        SHINE_ADD(SA2V_SHINE_STAR, (float)(px + pw) - 10.0f * k, (float)(py + ph) - 10.0f * k, sz, sz, k2);
        SHINE_ADD(SA2V_SHINE_STAR, (float)(px + pw) - 10.0f * k, (float)(py + ph) - 10.0f * k, sz, sz, k2);
    }
#undef SHINE_ADD
    return n;
}

/* reward UI: the effect on a portrait FRAME (fx, fy, side fs: the 44 px tile icon, the 108 px detail portrait) the way the approved shop mock does it: the art is the
 * frame inset by max(3, 10 %), design scale fs / 92, flares clipped to the frame + max(4, 8 * k) px. */
/* pt121 (Jast 2026-11-21: "it would be better if they ALL did it at the same time instead of in a periodic/staggered shine"): every tile uses ONE
 * global phase (the same elapsed-time clock, no per-column offset), so all special-costume tiles and the detail portrait pulse together. The old
 * left-to-right ripple was 300 ms per column; set SA2V_SHINE_STAGGER_MS back to 300u to get it again. */
#define SA2V_SHINE_STAGGER_MS 0u
static inline unsigned sa2v_shine_ripple_phase(int col) {   /* tile `col` starts col * STAGGER ms after column 0 (0 = all in sync): its phase is the cycle minus that */
    const unsigned d = ((unsigned)(col < 0 ? 0 : col) * SA2V_SHINE_STAGGER_MS) % SA2V_SHINE_CYCLE_MS;
    return d ? SA2V_SHINE_CYCLE_MS - d : 0u;
}
static inline int sa2v_shine_frame(int fx, int fy, int fs, unsigned ms, unsigned phase_ms, sa2v_shine_sprite *o, int cap) {
    const float k = (float)fs / 92.0f;
    int ins = (int)lroundf((float)fs * 0.1f); if (ins < 3) ins = 3;
    int mg = (int)lroundf(8.0f * k); if (mg < 4) mg = 4;
    return sa2v_shine_layout(k, ins + mg, fx + ins, fy + ins, fs - 2 * ins, fs - 2 * ins, ms, phase_ms, o, cap);
}
#endif
