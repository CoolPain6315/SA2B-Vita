/* Host micro-benchmark for hot ARGB texture uploads (Chao World Black Market: six whole 512x512 A8R8G8B8 levels
 * relocked every frame). Measures, per 1 MB level and per "shop frame" of six:
 *   - the 4x4-tile swizzle the GXM backend does per upload (sa2v_gxm_swizzle_argb), memcpy of 1 MB (ring copy),
 *   - the upload fingerprint (runtime/d3d9/sa2v_upload_cache.h) and the earlier draft's fingerprint,
 *   - the MAIN thread's upload-path cost per frame of six updates: no thread; GXM submission thread with a 1 MB ring
 *     (update > half the ring: fence + swizzle on the caller) or a 4 MB ring (copied into the ring, swizzled by the
 *     worker); lent (zero-copy, upload_borrow=1); each with and without the de-duplication fingerprint.
 * Host numbers only: x86 multiplies and stores are relatively much cheaper than on the Vita's Cortex-A9 (compare ARM
 * instruction counts, PERFORMANCE.md). Build + run: make -C runtime bench-upload */
#include "sa2v_upload_cache.h"
#include "sa2v_gxm_util.h"
#include "sa2v_gfx_thread.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define W 512u
#define H 512u
#define BYTES (W * H * 4u)
#define NTEX 6u

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* the uncommitted first draft (Codex): xxHash32-style round, no cross-lane mixing */
static inline uint32_t old_round(uint32_t h, uint32_t w) { h += w * 2246822519u; return ((h << 13) | (h >> 19)) * 2654435761u; }
static void old_fingerprint(const uint8_t *p, uint32_t bytes, uint32_t out[4]) {
    uint32_t a = 0x9e3779b1u + bytes, b = 0x85ebca77u + bytes, c = 0xc2b2ae3du + bytes, d = 0x27d4eb2fu + bytes;
    while (bytes >= 16u) { uint32_t w[4]; memcpy(w, p, 16); a = old_round(a, w[0]); b = old_round(b, w[1]); c = old_round(c, w[2]); d = old_round(d, w[3]); p += 16; bytes -= 16; }
    out[0] = a; out[1] = b; out[2] = c; out[3] = d;
}

/* inner "GXM" backend: swizzles every update into its own destination, as tex_update does for whole ARGB levels */
static uint8_t *g_dst[NTEX];
static void in_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    (void)c; sa2v_gxm_swizzle_argb(g_dst[r->id % NTEX], W, H, u->data, W, H, u->pitch, 0);
}
static void in_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; }
static void in_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void in_res(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; }

static uint8_t *g_src[NTEX];
static volatile uint32_t g_sink;
static void game_work(double ms) { const double t0 = now_ms(); while (now_ms() - t0 < ms) g_sink++; }

enum { M_COPY, M_DEDUP, M_LEND, M_LEND_DEDUP };
/* MAIN-thread ms per shop frame spent in the upload path only (LockRect wait + fingerprint + resource_update / lend), as the
 * front end does it; between frames the "game" works `work` ms so a worker thread can keep up (as on the Vita, where the
 * main thread is the bottleneck). change: one texel per texture differs every frame. */
static double frame_cost(sa2v_gfx_backend *be, sa2v_gfx_thread *t, int change, int mode, unsigned frames, double work) {
    static sa2v_gfx_state st;
    sa2v_upload_cache cache[NTEX]; memset(cache, 0, sizeof cache);
    uint32_t ticket[NTEX] = {0};
    double best = 1e30;
    for (unsigned rep = 0; rep < 3; rep++) {
        double in_upload = 0;
        for (unsigned f = 0; f < frames; f++) {
            for (unsigned k = 0; k < NTEX; k++) {
                double t0 = now_ms();
                if (ticket[k]) { be->upload_wait(be->ctx, ticket[k]); ticket[k] = 0; }    /* LockRect: the store may be rewritten */
                in_upload += now_ms() - t0;
                if (change) g_src[k][(f * 4099u + k * 131u) % BYTES] ^= 0x5A;          /* the game writes */
                t0 = now_ms();
                sa2v_gfx_resource r; memset(&r, 0, sizeof r); r.id = k + 1u; r.kind = SA2V_RES_TEXTURE; r.width = W; r.height = H; r.format = 21;
                sa2v_gfx_update u; memset(&u, 0, sizeof u); u.w = W; u.h = H; u.pitch = W * 4u; u.rows = H; u.bytes = BYTES; u.data = g_src[k];
                uint32_t scanned; int same = 0;
                if (mode == M_DEDUP || mode == M_LEND_DEDUP) same = sa2v_upload_unchanged(&cache[k], g_src[k], BYTES, &scanned);
                if (!same) {
                    if (mode >= M_LEND) ticket[k] = be->resource_update_borrowed(be->ctx, &r, &u);
                    else be->resource_update(be->ctx, &r, &u);
                }
                in_upload += now_ms() - t0;
            }
            const double t0 = now_ms(); be->present(be->ctx, &st); in_upload += now_ms() - t0;
            game_work(work);
        }
        for (unsigned k = 0; k < NTEX; k++) if (ticket[k]) { be->upload_wait(be->ctx, ticket[k]); ticket[k] = 0; }
        if (t) sa2v_gfx_thread_fence(t);
        if (in_upload / frames < best) best = in_upload / frames;
    }
    return best;
}

int main(int argc, char **argv) {
    const unsigned N = argc > 1 ? (unsigned)atoi(argv[1]) : 200;
    for (unsigned k = 0; k < NTEX; k++) {
        g_src[k] = malloc(BYTES); g_dst[k] = malloc(BYTES);
        for (uint32_t i = 0; i < BYTES; i++) g_src[k][i] = (uint8_t)(i * 2654435761u >> 24 ^ k);
        memset(g_dst[k], 0, BYTES);
    }
    uint8_t *tmp = malloc(BYTES);
    double best;
    printf("per 1 MB level (512x512 ARGB), best of %u:\n", N);
#define TIME(label, stmt) do { best = 1e30; for (unsigned i = 0; i < N; i++) { const double t0 = now_ms(); stmt; const double ms = now_ms() - t0; if (ms < best) best = ms; } \
                               printf("  %-44s %7.3f ms  (x6 = %6.2f ms per frame)\n", label, best, best * 6); } while (0)
    TIME("4x4-tile swizzle (backend upload)", sa2v_gxm_swizzle_argb(g_dst[0], W, H, g_src[0], W, H, W * 4u, 0));
    TIME("memcpy 1 MB (ring copy)", (memcpy(tmp, g_src[1], BYTES), g_sink += tmp[17]));
    { uint32_t h[4]; TIME("fingerprint (sa2v_upload_cache.h)", (sa2v_upload_fingerprint(g_src[2], BYTES, h), g_sink += h[0])); }
    { uint32_t h[4]; TIME("fingerprint (first draft)", (old_fingerprint(g_src[2], BYTES, h), g_sink += h[0])); }
    TIME("memcmp 1 MB vs a copy (byte compare)", (g_sink += (uint32_t)memcmp(tmp, g_src[1], BYTES)));

    sa2v_gfx_backend in; memset(&in, 0, sizeof in);
    in.resource_update = in_update; in.present = in_present; in.device_create = in_dev; in.resource_create = in_res; in.resource_destroy = in_res;
    const unsigned F = N > 40 ? N / 4 : 10;
    const double WORK = 4.0;   /* ms of "game" per frame on the main thread (host scale: six swizzles take ~1 ms here) */
    printf("main thread, upload path only, per shop frame (six 1 MB levels; %.0f ms of game work between frames), best of 3 x %u:\n", WORK, F);
    static const char *const cname[2] = {"unchanged", "1 texel changes"};
    for (int ch = 0; ch < 2; ch++) {
        printf("  [%s]\n", cname[ch]);
        printf("    %-56s %7.2f ms\n", "gxm_thread=0: copy + swizzle on main (before)", frame_cost(&in, NULL, ch, M_COPY, F, WORK));
        printf("    %-56s %7.2f ms\n", "gxm_thread=0: dedup", frame_cost(&in, NULL, ch, M_DEDUP, F, WORK));
        unsigned rings[2] = {1024, 4096};
        for (unsigned i = 0; i < 2; i++) {
            sa2v_gfx_thread *t = NULL; sa2v_gfx_thread_cfg cfg; sa2v_gfx_thread_cfg_default(&cfg); cfg.core = -1; cfg.ring_kb = rings[i];
            sa2v_gfx_backend be = sa2v_gfx_thread_backend(&in, &cfg, &t);
            if (!t) { printf("thread backend failed\n"); return 1; }
            sa2v_gfx_device_desc dd; memset(&dd, 0, sizeof dd); dd.width = 960; dd.height = 544; be.device_create(be.ctx, &dd);
            char l[96];
            snprintf(l, sizeof l, "ring %u KB: copy (%s)", rings[i], i ? "into the ring" : "direct call: fence + swizzle"); printf("    %-56s %7.2f ms\n", l, frame_cost(&be, t, ch, M_COPY, F, WORK));
            snprintf(l, sizeof l, "ring %u KB: dedup, then copy", rings[i]); printf("    %-56s %7.2f ms\n", l, frame_cost(&be, t, ch, M_DEDUP, F, WORK));
            if (!i) {
                printf("    %-56s %7.2f ms\n", "ring 1024 KB: lend (upload_borrow=1, default)", frame_cost(&be, t, ch, M_LEND, F, WORK));
                printf("    %-56s %7.2f ms\n", "ring 1024 KB: dedup, then lend (upload_dedup=2)", frame_cost(&be, t, ch, M_LEND_DEDUP, F, WORK));
                char line[600]; sa2v_gfx_thread_stats_line(t, line, sizeof line); printf("      %s\n", line);
            }
            sa2v_gfx_thread_shutdown(t);
        }
    }
    return (int)(g_sink & 0);
}
