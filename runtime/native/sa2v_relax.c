/* sa2v_relax.c: see sa2v_relax.h / docs/RELAX_OPTIONS.md.
 *
 * relax_cull: a task's display callback (DisplaySub +0x14, Delayed1..6 +0x1C..+0x30, the sorted display's Delayed2, and
 * with relax_cull_q the draw-queue enqueue) is skipped when the task's work (Data1 = task+0x34) position (+0x14) is more
 * than N units from the nearest player (*0x1DEA6C0 / *0x1DEA6C4, the camera follows the player: no camera position read).
 * Never skipped: a task without Data1 (HUD, 2D), a task whose Data1 is a player, a Data1 whose position is exactly (0,0,0)
 * or not finite, a task whose DisplaySub target or MainSub (+0x10) is in the exclusion list. Children are walked by the
 * walkers separately and judged on their own position. Hook: runtime/native/sa2v_walknat.c (CALLI, chunkdraw bit 262144
 * is REQUIRED for relax_cull to act) and sa2v_sortdisp.c (0x47111A). */
#include "sa2v_relax.h"
#include "sa2v_nshadow.h"
#include <math.h>
#include <stdio.h>

float sa2v_relax_cull2;
int sa2v_relax_shadow_reuse; extern uint32_t sa2v_relax_shadow_passes, sa2v_relax_shadow_reused __attribute__((weak));
int sa2v_relax_deform, sa2v_relax_chao_pose; extern uint32_t sa2v_relax_def_seen[3], sa2v_relax_def_skip[3] __attribute__((weak));
int sa2v_relax_shadow_res; unsigned sa2v_relax_shadow_res_n;
int sa2v_relax_cull, sa2v_relax_cull_q, sa2v_relax_ptcl;
int sa2v_relax_folia, sa2v_relax_bfly;

#define RX_LO 0x00010000u
#define RX_HI 0x0C000000u
#define RX_P1 0x01DEA6C0u
#define RX_P2 0x01DEA6C4u
static inline uint32_t rx32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float rxf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline int rx_ok(uint32_t a) { return a >= RX_LO && a < RX_HI; }

/* exclusions: callback target (display fn) or MainSub. Sonic_Display 0x720090 (Sonic/Shadow share it). Extend with run.cfg relax_cull_ex=0xADDR. */
enum { RX_NEX = 32 };
static uint32_t rx_ex[RX_NEX] = { 0x00720090u, 0x00717840u };
static unsigned rx_nex = 2;
void sa2v_relax_exclude(uint32_t a) { if (rx_nex < RX_NEX) rx_ex[rx_nex++] = a; }

/* counters */
typedef struct { uint32_t tgt, main, n; } rx_ent;
enum { RX_NT = 128 };
static rx_ent rx_t[RX_NT];
enum { RX_NC = 512 };
typedef struct { uint32_t main, tgt, n, pos; } rx_cent;
static rx_cent rx_c[RX_NC];
static uint64_t rx_considered, rx_skipped, rx_skipped_q, rx_frames;
static uint64_t rx_hist[8], rx_nopos;   /* distance bins of the callbacks that have a position: <250 <500 <750 <1000 <1500 <2000 <2500 2500+ */

void sa2v_relax_set_cull(int units) {
    if (units < 0) units = 0;
    sa2v_relax_cull = units;
    sa2v_relax_cull2 = units > 0 ? (float)units * (float)units : 0.0f;
}

/* relax_folia=N (fps-relax, Jast 2026-11-27 DL plan): the display callback of 1 in N Dry Lagoon foliage plants is skipped. The pick is a hash of the plant's
 * Data1 position bits (task+0x34 -> +0x14..+0x1C), so the same plants stay hidden while the camera moves and after a ClipObject reload (a task address can
 * change, the set position does not); no Data1 -> the task address. The three displays only draw (0x6475A0 / 0x6458A0 / 0x640730, sa2v_objd.c header: push,
 * translate, rotate, texlist, one model draw, pop). Render-only (Decision B), default off. */
static uint64_t rx_fseen[3], rx_fskip[3];
int sa2v_diag_skipcb;
uint32_t sa2v_diag_skipcb_n;
int sa2v_relax_cb_slow(const uint8_t *g, uint32_t task, uint32_t tgt, int queue) {
    if (sa2v_diag_skipcb && !queue && tgt == (uint32_t)sa2v_diag_skipcb) { sa2v_diag_skipcb_n++; return 1; }
    if (!rx_ok(task)) return 0;
    if (sa2v_relax_folia > 1 && !queue) { int sk; const int k = sa2v_relax_folia_pick(g, task, tgt, &sk); if (k >= 0) { rx_fseen[k]++; if (sk) { rx_fskip[k]++; return 1; } } }
    if (sa2v_relax_cull <= 0) return 0;
    rx_considered++;
    const uint32_t twp = rx32(g + task + 0x34);
    if (!queue) {   /* census: every display callback seen (main = the task's MainSub), per (MainSub, DisplaySub target) */
        const uint32_t m = rx32(g + task + 0x10);
        unsigned h = ((m ^ (tgt * 31u)) * 2654435761u >> 24) & (RX_NC - 1);
        for (unsigned k = 0; k < RX_NC; k++, h = (h + 1) & (RX_NC - 1)) {
            if (rx_c[h].main == m && rx_c[h].tgt == tgt) { rx_c[h].n++; rx_c[h].pos |= rx_ok(twp); break; }
            if (!rx_c[h].n) { rx_c[h].main = m; rx_c[h].tgt = tgt; rx_c[h].n = 1; rx_c[h].pos = rx_ok(twp); break; }
        }
    }
    if (!rx_ok(twp)) return 0;
    const uint32_t p1 = rx32(g + RX_P1), p2 = rx32(g + RX_P2);
    if (twp == p1 || twp == p2 || !rx_ok(p1)) return 0;
    const uint32_t mainsub = rx32(g + task + 0x10);
    for (unsigned i = 0; i < rx_nex; i++) if (rx_ex[i] == tgt || rx_ex[i] == mainsub) return 0;
    const float x = rxf(g + twp + 0x14), y = rxf(g + twp + 0x18), z = rxf(g + twp + 0x1C);
    if (!(fabsf(x) < 1.0e7f && fabsf(y) < 1.0e7f && fabsf(z) < 1.0e7f)) return 0;   /* NaN / inf: keep */
    if (x == 0.0f && y == 0.0f && z == 0.0f) return 0;                                /* unplaced (HUD / 2D): keep */
    float d2 = 3.0e38f;
    {
        const float dx = x - rxf(g + p1 + 0x14), dy = y - rxf(g + p1 + 0x18), dz = z - rxf(g + p1 + 0x1C);
        d2 = dx * dx + dy * dy + dz * dz;
    }
    if (rx_ok(p2)) {   /* 2P: the nearest player decides */
        const float dx = x - rxf(g + p2 + 0x14), dy = y - rxf(g + p2 + 0x18), dz = z - rxf(g + p2 + 0x1C);
        const float e2 = dx * dx + dy * dy + dz * dz;
        if (e2 < d2) d2 = e2;
    }
    if (!queue) {
        static const float lim[7] = { 250.f, 500.f, 750.f, 1000.f, 1500.f, 2000.f, 2500.f };
        unsigned b = 0; while (b < 7 && d2 > lim[b] * lim[b]) b++;
        rx_hist[b]++;
    }
    if (!(d2 > sa2v_relax_cull2)) return 0;
    if (queue) { rx_skipped_q++; return 1; }
    rx_skipped++;
    unsigned h = (tgt * 2654435761u >> 25) & (RX_NT - 1);
    for (unsigned k = 0; k < RX_NT; k++, h = (h + 1) & (RX_NT - 1)) {
        if (rx_t[h].tgt == tgt && rx_t[h].main == mainsub) { rx_t[h].n++; break; }
        if (!rx_t[h].tgt && !rx_t[h].main) { rx_t[h].tgt = tgt; rx_t[h].main = mainsub; rx_t[h].n = 1; break; }
    }
    return 1;
}

static uint64_t rx_pseen, rx_pskip;
int sa2v_relax_ptcl_skip(uint32_t particle) {
    /* particle structs are 0x40 bytes in a pool: (addr >> 6) mod N is a stable 1-in-N sample per particle (no flicker) */
    rx_pseen++;
    if ((particle >> 6) % (uint32_t)sa2v_relax_ptcl == 0) return 0;
    rx_pskip++;
    return 1;
}
/* relax_chao_pose=N: the Chao pose root 0x56FC20 (called from 0x56CCF0, by the Chao display 0x54FF80 / 0x53FC6C) is skipped for Chao that are out of view
 * (angle to the camera direction > ~70 degrees) or farther than relax_chao_far units from the camera (0 = no distance test), on N-1 of N calls per Chao;
 * the node matrices keep the last computed pose. Camera point 0x1DCFF0C, target 0x1DCFF30; Chao work = task+0x34, position +0x14. */
int sa2v_relax_chao_far;
static uint32_t rx_ctask[32], rx_cctr[32]; static uint64_t rx_cseen, rx_coff, rx_cfar, rx_cskip;
int sa2v_relax_chao_skip(const uint8_t *g, uint32_t task) {
    rx_cseen++;
    const uint32_t twp = rx32(g + task + 0x34);
    if (!rx_ok(twp)) return 0;
    const float px = rxf(g + twp + 0x14) - rxf(g + 0x1DCFF0Cu), py = rxf(g + twp + 0x18) - rxf(g + 0x1DCFF10u), pz = rxf(g + twp + 0x1C) - rxf(g + 0x1DCFF14u);
    const float fx = rxf(g + 0x1DCFF30u) - rxf(g + 0x1DCFF0Cu), fy = rxf(g + 0x1DCFF34u) - rxf(g + 0x1DCFF10u), fz = rxf(g + 0x1DCFF38u) - rxf(g + 0x1DCFF14u);
    const float pl2 = px * px + py * py + pz * pz, fl2 = fx * fx + fy * fy + fz * fz;
    if (!(pl2 < 1.0e12f) || !(fl2 > 1.0f)) return 0;
    const float dot = px * fx + py * fy + pz * fz;
    const int off = pl2 > 100.0f && dot < 0.34f * sqrtf(pl2 * fl2);   /* more than ~70 degrees off the view direction (a Chao within 10 units is always kept) */
    const int far = sa2v_relax_chao_far > 0 && pl2 > (float)sa2v_relax_chao_far * (float)sa2v_relax_chao_far;
    if (off) rx_coff++;
    if (far) rx_cfar++;
    if (!off && !far) return 0;
    unsigned i = 0; while (i < 32 && rx_ctask[i] && rx_ctask[i] != task) i++;
    if (i == 32) return 0;
    rx_ctask[i] = task;
    if ((rx_cctr[i]++ % (uint32_t)sa2v_relax_chao_pose) == 0) return 0;
    rx_cskip++;
    return 1;
}
void sa2v_relax_frame(void) { rx_frames++; }
uint64_t sa2v_relax_nframes(void) { return rx_frames; }   /* drawn frames since boot (ne_chao report) */

void sa2v_relax_boot_log(void (*sink)(const char *)) {
    char b[200];
    snprintf(b, sizeof b, "RELAX boot: relax_cull=%d relax_cull_q=%d relax_ptcl=%d relax_tick=%d relax_shadow_res=%d relax_folia=%d relax_bfly=%d (0 = off; cull needs chunkdraw bit 262144)",
             sa2v_relax_cull, sa2v_relax_cull_q, sa2v_relax_ptcl, sa2v_relax_tick, sa2v_relax_shadow_res, sa2v_relax_folia, sa2v_relax_bfly);
    sink(b);
    sa2v_relax_tick_boot_log(sink);
    sa2v_relax_blob_boot_log(sink);
    if (&sa2v_ne_shadow_boot_log) sa2v_ne_shadow_boot_log(sink);
}

void sa2v_relax_report(void (*sink)(const char *)) {
    char b[420];
    const double nf = rx_frames ? (double)rx_frames : 1.0;
    snprintf(b, sizeof b, "RELAX cull: N=%d q=%d frames %llu considered %llu (%.1f/frame) skipped callbacks %llu (%.2f/frame) skipped enqueues %llu (%.2f/frame)",
             sa2v_relax_cull, sa2v_relax_cull_q, (unsigned long long)rx_frames, (unsigned long long)rx_considered, rx_considered / nf,
             (unsigned long long)rx_skipped, rx_skipped / nf, (unsigned long long)rx_skipped_q, rx_skipped_q / nf);
    sink(b);
    if (sa2v_relax_folia > 1 || rx_fseen[0] | rx_fseen[1] | rx_fseen[2]) { snprintf(b, sizeof b, "RELAX folia=%d: LEAF seen %llu skipped %llu | FLOWER seen %llu skipped %llu | SASA seen %llu skipped %llu (per frame skipped %.1f of %.1f)", sa2v_relax_folia,
        (unsigned long long)rx_fseen[0], (unsigned long long)rx_fskip[0], (unsigned long long)rx_fseen[1], (unsigned long long)rx_fskip[1], (unsigned long long)rx_fseen[2], (unsigned long long)rx_fskip[2],
        (rx_fskip[0] + rx_fskip[1] + rx_fskip[2]) / nf, (rx_fseen[0] + rx_fseen[1] + rx_fseen[2]) / nf); sink(b); }
    if ((sa2v_relax_shadow_reuse || sa2v_relax_shadow_passes) && &sa2v_relax_shadow_passes) { snprintf(b, sizeof b, "RELAX shadow_reuse=%d: passes %u reused %u", sa2v_relax_shadow_reuse, sa2v_relax_shadow_passes, sa2v_relax_shadow_reused); sink(b); }
    if (&sa2v_relax_def_seen[0] && (sa2v_relax_def_seen[1] || sa2v_relax_def_seen[2])) { snprintf(b, sizeof b, "RELAX deform: 0f loops %u skipped %u | 11 loops %u skipped %u", sa2v_relax_def_seen[1], sa2v_relax_def_skip[1], sa2v_relax_def_seen[2], sa2v_relax_def_skip[2]); sink(b); }
    sa2v_relax_tick_report(sink, nf);
    sa2v_relax_blob_report(sink, nf);
    if (&sa2v_ne_shadow_report) sa2v_ne_shadow_report(sink, nf);
    if (sa2v_relax_chao_pose > 1 || rx_cseen) { snprintf(b, sizeof b, "RELAX chao_pose=%d far=%d: pose calls %llu (%.2f/frame) off-view %llu far %llu skipped %llu (%.2f/frame)", sa2v_relax_chao_pose, sa2v_relax_chao_far, (unsigned long long)rx_cseen, rx_cseen / nf, (unsigned long long)rx_coff, (unsigned long long)rx_cfar, (unsigned long long)rx_cskip, rx_cskip / nf); sink(b); }
    if (sa2v_relax_shadow_res || sa2v_relax_shadow_res_n) { snprintf(b, sizeof b, "RELAX shadow_res=%d: %u render-target textures created smaller", sa2v_relax_shadow_res, sa2v_relax_shadow_res_n); sink(b); }
    snprintf(b, sizeof b, "RELAX cull dist/frame (callbacks with a position; no-position/player/excluded not counted): <250 %.1f <500 %.1f <750 %.1f <1000 %.1f <1500 %.1f <2000 %.1f <2500 %.1f 2500+ %.1f",
             rx_hist[0] / nf, rx_hist[1] / nf, rx_hist[2] / nf, rx_hist[3] / nf, rx_hist[4] / nf, rx_hist[5] / nf, rx_hist[6] / nf, rx_hist[7] / nf);
    sink(b);
    snprintf(b, sizeof b, "RELAX ptcl: keep 1 of %d, sprite particles considered %llu (%.1f/frame) not drawn %llu (%.1f/frame)", sa2v_relax_ptcl,
             (unsigned long long)rx_pseen, rx_pseen / nf, (unsigned long long)rx_pskip, rx_pskip / nf);
    sink(b);
    for (int pass = 0; pass < 40; pass++) {   /* census: the 40 most frequent display callbacks (MainSub = object), calls per frame */
        int best = -1; uint32_t bn = 0;
        for (int i = 0; i < RX_NC; i++) if (rx_c[i].n > bn) { bn = rx_c[i].n; best = i; }
        if (best < 0) break;
        snprintf(b, sizeof b, "RELAX census: main %08x display %08x calls %u (%.2f/frame) pos %u", rx_c[best].main, rx_c[best].tgt, rx_c[best].n, rx_c[best].n / nf, rx_c[best].pos);
        sink(b);
        rx_c[best].n = 0;
    }
    for (int pass = 0; pass < 12; pass++) {   /* top 12 skipped (DisplaySub, MainSub) pairs: review these for side effects */
        int best = -1; uint32_t bn = 0;
        for (int i = 0; i < RX_NT; i++) if (rx_t[i].n > bn) { bn = rx_t[i].n; best = i; }
        if (best < 0) break;
        snprintf(b, sizeof b, "RELAX cull top: display %08x main %08x skipped %u (%.2f/frame)", rx_t[best].tgt, rx_t[best].main, rx_t[best].n, rx_t[best].n / nf);
        sink(b);
        rx_t[best].n = 0;
    }
}
