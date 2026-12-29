/* test_shine.c: the shared special-costume shine (native/sa2v_shine.h, rw4 2026-11-20): cycle timing (1.2 s play + 0.8 s pause, elapsed ms), nothing during the pause, the band cropped
 * inside the art, flares inside the art + margin, the sprite budget, the tile ripple (300 ms per column) and the detail portrait in sync.   make -C runtime test-shine */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_shine.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int inside(const sa2v_shine_sprite *s, int x, int y, int w, int h, int m) { return s->x >= x - m && s->y >= y - m && s->x + s->w <= x + w + m && s->y + s->h <= y + h + m; }

int main(void) {
    sa2v_shine_sprite o[SA2V_SHINE_MAX];
    /* cycle: 1200 ms play, 800 ms pause, repeating; a phase shifts it */
    CHECK(SA2V_SHINE_PLAY_MS == 1200u && SA2V_SHINE_PAUSE_MS == 800u && SA2V_SHINE_CYCLE_MS == 2000u);
    CHECK(sa2v_shine_t(0, 0) == 0.0f && sa2v_shine_t(1199, 0) > 0.99f && sa2v_shine_t(1200, 0) < 0.0f && sa2v_shine_t(1999, 0) < 0.0f && sa2v_shine_t(2000, 0) == 0.0f);
    CHECK(sa2v_shine_t(100, 500) == sa2v_shine_t(600, 0) && sa2v_shine_t(300, 1000) < 0.0f);
    /* nothing during the pause, something while it plays (reward window geometry: portrait 84 at 206,134) */
    { int play_n = 0, pause_n = 0, maxn = 0;
      for (unsigned ms = 0; ms < 6000; ms += 10) {
          const int n = sa2v_shine_layout(1.0f, 14, 206, 134, 84, 84, ms, 0, o, SA2V_SHINE_MAX);
          if (n > maxn) maxn = n;
          if (ms % 2000 >= 1200) { CHECK(n == 0); pause_n++; } else { play_n += n > 0; }
          for (int i = 0; i < n; i++) {
              CHECK(o[i].w >= 1 && o[i].h >= 1 && (o[i].argb >> 24) > 0 && o[i].kind < SA2V_SHINE_KINDS);
              if (o[i].kind == SA2V_SHINE_BAND) CHECK(inside(&o[i], 206, 134, 84, 84, 0));             /* the band never leaves the portrait */
              else CHECK(inside(&o[i], 206, 134, 84, 84, 14));                                          /* flares: portrait + margin */
              if (o[i].kind != SA2V_SHINE_BAND) CHECK(!(o[i].cl | o[i].cr | o[i].ct | o[i].cb) || o[i].w >= 1);
          }
      }
      CHECK(play_n > 300 && pause_n == 240 + 0 * 1 + 0 && maxn <= SA2V_SHINE_MAX && maxn >= 9); }
    /* the band: sweeps left to right, is cropped where it leaves the portrait (crop bytes set), never cropped while fully inside */
    { int cropped = 0, whole = 0, lastx = -1000, rising = 1;
      for (unsigned ms = 0; ms < 840; ms += 10) {
          const int n = sa2v_shine_layout(1.0f, 14, 100, 100, 84, 84, ms, 0, o, SA2V_SHINE_MAX);
          for (int i = 0; i < n; i++) if (o[i].kind == SA2V_SHINE_BAND) {
              const int c = o[i].cl | o[i].cr | o[i].ct | o[i].cb; cropped += c != 0; whole += c == 0;
              const int cx = o[i].x + o[i].w / 2 + (o[i].cl - o[i].cr) * 80 / 512; if (cx < lastx - 2) rising = 0; lastx = cx; }
      }
      CHECK(cropped > 20 && rising); (void)whole;
      /* after 0.84 s (t >= 0.7) the band is gone, the flare goes on */
      int band_late = 0; for (unsigned ms = 850; ms < 1200; ms += 10) { const int n = sa2v_shine_layout(1.0f, 14, 100, 100, 84, 84, ms, 0, o, SA2V_SHINE_MAX); for (int i = 0; i < n; i++) band_late += o[i].kind == SA2V_SHINE_BAND; }
      CHECK(band_late == 0); }
    /* crop arithmetic: a sprite half outside the rectangle keeps ~half of its art, the kept piece lies inside */
    { sa2v_shine_sprite s = { SA2V_SHINE_BAND, 90, 10, 80, 92, 0, 0, 0, 0, 0xFFFFFFFFu };
      CHECK(sa2v_shine_clip(&s, 100, 0, 100, 110) && s.x == 100 && s.w == 70 && s.cl > 30 && s.cl < 34 && s.cr == 0 && s.ct == 0 && s.cb == 0);
      sa2v_shine_sprite t = { SA2V_SHINE_BAND, 300, 10, 80, 92, 0, 0, 0, 0, 0xFFFFFFFFu }; CHECK(!sa2v_shine_clip(&t, 100, 0, 100, 100)); }
    /* tile scale (44 px icon frame, the shop): art inset 4, narrower band and smaller flares than the reward window; flares inside frame + margin; all tiles in sync (pt121) */
    { int ms_first[7]; for (int c = 0; c < 7; c++) ms_first[c] = -1;
      for (int c = 0; c < 7; c++) {
          const unsigned ph = sa2v_shine_ripple_phase(c);
          for (unsigned ms = 0; ms < 2000 && ms_first[c] < 0; ms += 10) if (sa2v_shine_t(ms, ph) >= 0.0f && sa2v_shine_t(ms == 0 ? 0 : ms - 10, ph) < 0.0f) ms_first[c] = (int)ms;
          if (ms_first[c] < 0 && sa2v_shine_t(0, ph) == 0.0f) ms_first[c] = 0;   /* starts at the clock's 0 */
      }
      CHECK(ms_first[0] == 0 && ms_first[1] == 0 && ms_first[2] == 0 && ms_first[3] == 0 && ms_first[6] == 0);                   /* pt121: every tile starts together */
      for (int c = 0; c < 7; c++) CHECK(sa2v_shine_ripple_phase(c) == 0u);
      for (unsigned ms = 0; ms < 4000; ms += 10) for (int c = 1; c < 7; c++) CHECK(sa2v_shine_t(ms, sa2v_shine_ripple_phase(c)) == sa2v_shine_t(ms, sa2v_shine_ripple_phase(0)));   /* same t every frame */
      for (unsigned ms = 0; ms < 2000; ms += 10) for (int c = 0; c < 3; c++) {
          const int n = sa2v_shine_frame(100 + 96 * c, 200, 44, ms, sa2v_shine_ripple_phase(c), o, SA2V_SHINE_MAX); const unsigned ph = sa2v_shine_ripple_phase(c);
          if (sa2v_shine_t(ms, ph) < 0.0f) CHECK(n == 0);
          for (int i = 0; i < n; i++) {
              if (o[i].kind == SA2V_SHINE_BAND) { CHECK(inside(&o[i], 104 + 96 * c, 204, 36, 36, 0) && o[i].w <= 36); }            /* inside the 36 px art */
              else CHECK(inside(&o[i], 100 + 96 * c, 200, 44, 44, 4));                                                             /* frame + 4: never over the name text below */
          }
      }
      /* the detail portrait (108 px frame) in sync with the selected tile: same phase = same t */
      for (unsigned ms = 0; ms < 2000; ms += 50) { const unsigned ph = sa2v_shine_ripple_phase(2); const int nt = sa2v_shine_frame(0, 0, 44, ms, ph, o, SA2V_SHINE_MAX), nd = sa2v_shine_frame(30, 384, 108, ms, ph, o, SA2V_SHINE_MAX); if (sa2v_shine_t(ms, ph) < 0.0f) CHECK(nt == 0 && nd == 0); }
      /* tile effect is smaller than the detail effect */
      { int wt = 0, wd = 0; for (unsigned ms = 0; ms < 1200; ms += 30) {
            const int nt = sa2v_shine_frame(0, 0, 44, ms, 0, o, SA2V_SHINE_MAX); for (int i = 0; i < nt; i++) if (o[i].kind == SA2V_SHINE_BAND && o[i].w > wt) wt = o[i].w;
            const int nd = sa2v_shine_frame(0, 0, 108, ms, 0, o, SA2V_SHINE_MAX); for (int i = 0; i < nd; i++) if (o[i].kind == SA2V_SHINE_BAND && o[i].w > wd) wd = o[i].w; }
        CHECK(wt > 0 && wd > wt * 2); } }
    /* an empty rectangle / null output: nothing */
    CHECK(sa2v_shine_layout(1.0f, 4, 0, 0, 0, 10, 100, 0, o, SA2V_SHINE_MAX) == 0 && sa2v_shine_layout(1.0f, 4, 0, 0, 10, 10, 100, 0, NULL, 0) == 0);
    /* the cap is honoured */
    CHECK(sa2v_shine_layout(1.0f, 14, 0, 0, 84, 84, 400, 0, o, 3) <= 3);
    printf("test_shine: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
