/* sa2v_frametrace.c: compact per-frame trace (run.cfg frametrace=N, default 0 = off; N = seconds per summary window).
 *
 * Why (2026-11-05, branch chao-draw): Chao garden runs 9 fps with 5 Chao. Before touching rendering we need to know where a drawn
 * frame's wall time goes and whether the tick catch-up (sa2v_frameskip.c auto: ticks = real time since the previous frame, capped)
 * is working as designed, and whether the main thread waits on anything avoidable.
 *
 * Per drawn frame (one Present = one frame, measured on the game thread; the three hooks cost one clock read each):
 *   ticks    logic ticks run for the frame (delta of sa2v_frameskip_ticks)
 *   tick ms  first stage-frame entry (0x43CE20 / 0x43CC20) -> entry of the display pass: the whole logic loop
 *   disp ms  the display pass 0x4704B0 / 0x470840 (inclusive: game display callbacks + D3D front end + recording)
 *   pres ms  inside m_Present: backend Present (EndScene record, display-queue add, wait for the worker: frames_ahead) + yield
 *   wait ms  the part of the frame the main thread was blocked on the GXM worker (ring space + Present + fence waits, from
 *            sa2v_gfx_thread_stats), over the whole frame and (second figure) only inside Present; counted inside tick/disp/pres
 *   other ms wall minus tick, disp, pres: BeginScene, input, sound, menu code, scheduler yields
 *   wall ms  previous Present exit -> this Present exit
 * Window summary (printed by the app's TICK thread through sa2v_frametrace_drain, so the game thread only formats text):
 *   line 1: frames, fps, means and maxima of the fields above; ticks per second (game speed: 60 expected) and how many frames got
 *           the ticks the catch-up rule predicts from the previous frame's wall time (round(wall / 16.68 ms), capped to 1..max)
 *   line 2: histograms: ticks per frame 0..8+; wall time in vblanks 1..6+; display ms in 10 ms buckets (0-10 .. 70+)
 *   line 3: display-queue thread (GXM callbacks, per displayed frame): GPU ms, vblank wait ms, submit->done latency ms, and the
 *           last 24 frames as ticks:wall_ms
 * Exact: only reads clocks and counters; the game, the pacing and the renderer see no change. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_plat.h"
#include "../gxm/sa2v_gfx_thread.h"
#include "../gxm/sa2v_gfx_gxm.h"

int sa2v_frametrace;                                      /* run.cfg frametrace=N (seconds per window; 0 = off) */
const sa2v_gfx_thread_stats *sa2v_ft_gst;                 /* set by the app once the GXM thread exists (NULL: no wait split) */
extern uint32_t sa2v_frameskip_ticks __attribute__((weak));
extern uint32_t sa2v_menucatch_calls __attribute__((weak));   /* Auto 30 lock: menu-mode GameModeHandler calls (sa2v_bootstage.c): counted as ticks so FRAMETRACE shows the menu logic rate */
extern int sa2v_frameskip_max __attribute__((weak));
extern void (*sa2v_present_trace)(int phase);

#define FT_SLOTS 4
#define FT_SLOT_BYTES 1400
#define FT_LAST 24

typedef struct {
    uint32_t frames;
    uint64_t wall, tick, disp, pres, wait, wait_p, other, ticks;
    uint32_t wall_max, tick_max, disp_max, pres_max, wait_max, wait_p_max, other_max;
    uint32_t h_ticks[9], h_vb[6], h_disp[8];
    uint32_t pred_ok, pred_n;
    uint32_t cb0[4];
    uint64_t t0;
} ft_win;

static ft_win W;
static uint64_t t_stage0, t_disp0, t_pres0, t_prev_exit;
static uint32_t disp_us, wait0, wait_prev, ticks_prev, prev_wall;
static int depth_tracked;
static uint16_t last_ticks[FT_LAST]; static uint32_t last_wall[FT_LAST]; static unsigned last_n;
static char slot[FT_SLOTS][FT_SLOT_BYTES];
static volatile uint32_t slot_head, slot_tail;

static inline uint64_t now_us(void) { return sa2v_plat_mono_us(); }
static uint32_t wait_cum(void) {
    if (!sa2v_ft_gst) return 0;
    return sa2v_ft_gst->wait_us_space + sa2v_ft_gst->wait_us_present + sa2v_ft_gst->wait_us_fence;
}

void sa2v_ft_stage_enter(void) { if (!t_stage0) t_stage0 = now_us(); }
void sa2v_ft_disp(int leave) {
    if (!leave) { t_disp0 = now_us(); return; }
    disp_us += (uint32_t)(now_us() - t_disp0);
}

static void flush_window(uint64_t now) {
    ft_win *w = &W;
    const uint32_t n = w->frames ? w->frames : 1u;
    const double secs = (double)(now - w->t0) / 1e6;
    uint32_t cb[4]; sa2v_gxm_cb_snapshot(cb);
    const uint32_t cn = cb[0] - w->cb0[0];
    const double dn = cn ? (double)cn : 1.0;
    const double nf = (double)n;
    char *b = slot[slot_head % FT_SLOTS]; int o = 0;
    const int cap = FT_SLOT_BYTES;
#define P(...) do { if (o < cap - 1) o += snprintf(b + o, (size_t)(cap - o), __VA_ARGS__); } while (0)
    P("FRAMETRACE %.1f s: %u frames = %.2f fps | ms per frame mean/max: wall %.1f/%.1f, tick %.1f/%.1f, display %.1f/%.1f, present %.1f/%.1f, "
      "main thread blocked on the GXM worker %.1f/%.1f (inside the others; %.1f/%.1f of it in Present), other %.1f/%.1f | ticks %.2f/frame = %.1f/s (game speed, 60 expected) | catch-up rule matched %u of %u frames\n",
      secs, w->frames, secs > 0 ? w->frames / secs : 0.0,
      w->wall / 1000.0 / nf, w->wall_max / 1000.0, w->tick / 1000.0 / nf, w->tick_max / 1000.0, w->disp / 1000.0 / nf, w->disp_max / 1000.0,
      w->pres / 1000.0 / nf, w->pres_max / 1000.0, w->wait / 1000.0 / nf, w->wait_max / 1000.0, w->wait_p / 1000.0 / nf, w->wait_p_max / 1000.0, w->other / 1000.0 / nf, w->other_max / 1000.0,
      (double)w->ticks / nf, secs > 0 ? (double)w->ticks / secs : 0.0, w->pred_ok, w->pred_n);
    P("FRAMETRACE hist ticks 0..8+:");
    for (int i = 0; i < 9; i++) P(" %u", w->h_ticks[i]);
    P(" | wall vblanks 1..6+:");
    for (int i = 0; i < 6; i++) P(" %u", w->h_vb[i]);
    P(" | display 0-10..70+ ms:");
    for (int i = 0; i < 8; i++) P(" %u", w->h_disp[i]);
    P("\n");
    P("FRAMETRACE display-queue thread per displayed frame (%u): GPU %.1f ms, vblank wait %.1f ms, submit->done %.1f ms | last frames ticks:wall_ms",
      cn, (cb[1] - w->cb0[1]) / 1000.0 / dn, (cb[2] - w->cb0[2]) / 1000.0 / dn, (cb[3] - w->cb0[3]) / 1000.0 / dn);
    { const unsigned k = last_n < FT_LAST ? last_n : FT_LAST;
      for (unsigned i = 0; i < k; i++) { const unsigned j = (last_n - k + i) % FT_LAST; P(" %u:%.0f", last_ticks[j], last_wall[j] / 1000.0); } }
    P("\n");
#undef P
    __sync_synchronize();
    if (slot_head - slot_tail < FT_SLOTS) slot_head++;   /* else the oldest unprinted window is overwritten next time: never blocks */
    memset(w, 0, sizeof *w);
    w->t0 = now; w->cb0[0] = cb[0]; w->cb0[1] = cb[1]; w->cb0[2] = cb[2]; w->cb0[3] = cb[3];
}

static void present_hook(int phase) {
    const uint64_t t = now_us();
    if (phase == 0) { t_pres0 = t; wait0 = wait_cum(); return; }
    /* Present exit: the frame is complete */
    ft_win *w = &W;
    if (!w->t0) { uint32_t cb[4]; sa2v_gxm_cb_snapshot(cb); w->t0 = t; memcpy(w->cb0, cb, sizeof cb); }
    const uint32_t tk_now = (&sa2v_frameskip_ticks ? sa2v_frameskip_ticks : 0u) + (&sa2v_menucatch_calls ? sa2v_menucatch_calls : 0u);
    if (t_prev_exit) {
        const uint32_t wall = (uint32_t)(t - t_prev_exit);
        const uint32_t ticks = tk_now - ticks_prev;
        const uint32_t tick = t_stage0 && t_disp0 >= t_stage0 ? (uint32_t)(t_disp0 - t_stage0) : 0u;
        const uint32_t pres = (uint32_t)(t - t_pres0);
        const uint32_t wait = wait_cum() - wait_prev, wait_p = wait_cum() - wait0;   /* whole frame / inside Present */
        uint32_t other = wall > tick + disp_us + pres ? wall - tick - disp_us - pres : 0u;
        w->frames++; w->wall += wall; w->tick += tick; w->disp += disp_us; w->pres += pres; w->wait += wait; w->wait_p += wait_p; w->other += other; w->ticks += ticks;
        if (wall > w->wall_max) w->wall_max = wall;
        if (tick > w->tick_max) w->tick_max = tick;
        if (disp_us > w->disp_max) w->disp_max = disp_us;
        if (pres > w->pres_max) w->pres_max = pres;
        if (wait > w->wait_max) w->wait_max = wait;
        if (wait_p > w->wait_p_max) w->wait_p_max = wait_p;
        if (other > w->other_max) w->other_max = other;
        w->h_ticks[ticks > 8u ? 8u : ticks]++;
        { uint32_t vb = (uint32_t)((wall + 8341u) / 16683u); vb = vb < 1u ? 1u : vb > 6u ? 6u : vb; w->h_vb[vb - 1u]++; }
        { uint32_t db = disp_us / 10000u; w->h_disp[db > 7u ? 7u : db]++; }
        if (ticks && prev_wall) {   /* the catch-up rule: round(previous wall / one tick), 1..max */
            const uint32_t mx = &sa2v_frameskip_max && sa2v_frameskip_max >= 1 ? (uint32_t)sa2v_frameskip_max : 4u;
            uint32_t want = (prev_wall + 8341u) / 16683u; want = want < 1u ? 1u : want > mx ? mx : want;
            w->pred_n++; if (want == ticks) w->pred_ok++;
        }
        last_ticks[last_n % FT_LAST] = (uint16_t)ticks; last_wall[last_n % FT_LAST] = wall; last_n++;
        prev_wall = wall;
    }
    ticks_prev = tk_now; wait_prev = wait_cum(); t_prev_exit = t; t_stage0 = 0; t_disp0 = 0; disp_us = 0;
    { const uint64_t win = (uint64_t)(sa2v_frametrace < 1 ? 1 : sa2v_frametrace) * 1000000u;
      if (t - w->t0 >= win) flush_window(t); }
#ifdef SA2V_TICKPROF
    { extern int sa2v_tickprof; extern void sa2v_tp_frame_end(uint64_t, int); if (sa2v_tickprof) sa2v_tp_frame_end(t, sa2v_frametrace); }
#endif
}

/* app: after run.cfg parsing (and once the GXM thread exists) */
void sa2v_frametrace_start(const sa2v_gfx_thread_stats *gst) {
    sa2v_ft_gst = gst;
    if (sa2v_frametrace > 0) sa2v_present_trace = present_hook;
    (void)depth_tracked;
}
/* the TICK thread: print finished windows; returns the number of lines handed to the sink */
int sa2v_frametrace_drain(void (*sink)(const char *line)) {
    int lines = 0;
    while (slot_tail != slot_head) {
        char tmp[FT_SLOT_BYTES]; memcpy(tmp, slot[slot_tail % FT_SLOTS], sizeof tmp); tmp[sizeof tmp - 1] = 0;
        __sync_synchronize(); slot_tail++;
        for (char *p = tmp; *p;) { char *e = strchr(p, '\n'); if (e) *e = 0; sink(p); lines++; if (!e) break; p = e + 1; }
    }
#ifdef SA2V_TICKPROF
    { extern int sa2v_tickprof; extern int sa2v_tp_drain(void (*)(const char *)); if (sa2v_tickprof) lines += sa2v_tp_drain(sink); }
#endif
    return lines;
}
