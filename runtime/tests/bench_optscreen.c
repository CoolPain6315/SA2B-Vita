/* bench_optscreen.c: host timing of one GAME SETTINGS frame with the real art pack (sa2v_optscreen_draw), and PNG shots.
 *   make -C runtime bench-optscreen [OPTPACK=../build/optpack/optscreen.pak] [OPTSHOTS=dir]
 * Prints the mean / max ms of a full redraw for the screens a key press produces (top menu, a category, confirm window)
 * and of the per-press cost the Vita driver pays. Host x86 numbers: compare before/after on the same Mac only. */
#define _POSIX_C_SOURCE 200809L
#include "sa2v_optscreen.h"
#include "sa2v_optpack.h"
#include "optinc_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t crc_tab[256];
static uint32_t crc(uint32_t c, const unsigned char *p, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crc_tab[i] = v; }
    c ^= 0xFFFFFFFFu; while (n--) c = crc_tab[(c ^ *p++) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFFu;
}
static void be32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *t, const unsigned char *d, size_t n) {
    unsigned char h[8]; be32(h, (uint32_t)n); memcpy(h + 4, t, 4); fwrite(h, 1, 8, f); if (n) fwrite(d, 1, n, f);
    uint32_t c = crc(0, (const unsigned char *)t, 4); c = crc(c, d, n); be32(h, c); fwrite(h, 1, 4, f);
}
static int write_png(const char *path, const sa2v_canvas *c) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    unsigned char ih[13]; be32(ih, (uint32_t)c->w); be32(ih + 4, (uint32_t)c->h); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    chunk(f, "IHDR", ih, 13);
    const size_t row = (size_t)c->w * 3 + 1, raw_n = row * c->h;
    unsigned char *raw = malloc(raw_n);
    for (int y = 0; y < c->h; y++) {
        unsigned char *r = raw + y * row; r[0] = 0;
        for (int x = 0; x < c->w; x++) { const uint32_t p = c->px[y * c->stride + x]; r[1 + 3 * x] = p & 0xFF; r[2 + 3 * x] = (p >> 8) & 0xFF; r[3 + 3 * x] = (p >> 16) & 0xFF; }
    }
    const size_t nblk = (raw_n + 65534) / 65535, z_n = 2 + raw_n + nblk * 5 + 4;
    unsigned char *z = malloc(z_n), *q = z;
    *q++ = 0x78; *q++ = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    for (size_t o = 0; o < raw_n; o += 65535) {
        const size_t n = raw_n - o < 65535 ? raw_n - o : 65535;
        *q++ = o + n == raw_n; *q++ = n & 0xFF; *q++ = n >> 8; *q++ = ~n & 0xFF; *q++ = (~n >> 8) & 0xFF;
        memcpy(q, raw + o, n); q += n;
    }
    be32(q, (b << 16) | a); q += 4;
    chunk(f, "IDAT", z, (size_t)(q - z));
    chunk(f, "IEND", NULL, 0);
    free(raw); free(z);
    return fclose(f);
}

static int find_row(const sa2v_optscreen *s, const char *key) {
    for (int i = 0; i < s->nrows; i++) { const char *k; sa2v_optscreen_row_key(s, i, &k); if (!strcmp(k, key)) return i; }
    return -1;
}
static void go_to(sa2v_optscreen *s, int row) { if (row < 0 || row >= s->nrows) return; while (s->sel != row) sa2v_optscreen_input(s, SA2V_OS_DOWN); }

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int main(int argc, char **argv) {
    const char *pack = argc > 1 ? argv[1] : "../build/optpack/optscreen.pak", *out = argc > 2 ? argv[2] : NULL;
    const char *why = NULL;
    sa2v_optpack *pk = sa2v_optpack_load(pack, &why);
    if (!pk || !sa2v_optpack_has_font(pk)) { printf("bench_optscreen: no usable pack at %s (%s)\n", pack, why ? why : "no font"); return 1; }
    sa2v_optscreen_set_pack(pk);
    const int W = 960, H = 544, N = getenv("BENCH_N") ? atoi(getenv("BENCH_N")) : 40;
    uint32_t *px = calloc((size_t)W * H, 4);
    sa2v_canvas c = { px, W, H, W };
    sa2v_options_t def; sa2v_options_defaults(&def, SA2V_MODE_MODERN);
    static const char *const names[] = { "top", "top_down", "graphics", "graphics_change", "confirm", "credits" };
    double total = 0;
    for (int k = 0; k < 6; k++) {
        sa2v_optscreen s; sa2v_optscreen_init(&s, &def);
        if (k == 1) sa2v_optscreen_input(&s, SA2V_OS_DOWN);
        if (k == 2 || k == 3) { sa2v_optscreen_input(&s, SA2V_OS_DOWN); sa2v_optscreen_input(&s, SA2V_OS_CROSS); }
        if (k == 3) sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
        if (k == 4) sa2v_optscreen_input(&s, SA2V_OS_TRIANGLE);
        if (k == 5) { for (int i = 0; i < s.nrows; i++) { const char *key; sa2v_optscreen_row_key(&s, i, &key); if (!strcmp(key, "Credits")) { while (s.sel != i) sa2v_optscreen_input(&s, SA2V_OS_DOWN); sa2v_optscreen_input(&s, SA2V_OS_CROSS); break; } } }
        { const double t0 = now_ms(); sa2v_optscreen_draw(&s, &c); printf("%-16s first draw %7.3f ms\n", names[k], now_ms() - t0); }   /* warm-up: fills the caches */
        double mx = 0, sum = 0;
        for (int i = 0; i < N; i++) {
            /* alternate the selection like a user moving up/down: each frame is a real redraw */
            if (k < 4) sa2v_optscreen_input(&s, i & 1 ? SA2V_OS_UP : SA2V_OS_DOWN);
            const double t0 = now_ms();
            sa2v_optscreen_draw(&s, &c);
            const double dt = now_ms() - t0;
            sum += dt; if (dt > mx) mx = dt;
        }
        printf("%-16s mean %7.3f ms  max %7.3f ms\n", names[k], sum / N, mx);
        total += sum / N;
        if (out) { char p[512]; snprintf(p, sizeof p, "%s/bench_%s.png", out, names[k]); sa2v_optscreen_draw(&s, &c); write_png(p, &c); }
    }
    printf("average of screens %.3f ms per redraw (host)\n", total / 6);
    /* exactness: every screen drawn with the caches off and on (warm) must be bit-identical */
    {
        uint32_t *ref = calloc((size_t)W * H, 4);
        sa2v_canvas r = { ref, W, H, W };
        int diff = 0;
        for (int k = 0; k < 8; k++) {
            sa2v_optscreen s; sa2v_optscreen_init(&s, &def);
            for (int i = 0; i < k; i++) sa2v_optscreen_input(&s, SA2V_OS_DOWN);
            if (k >= 4) sa2v_optscreen_input(&s, SA2V_OS_CROSS);
            if (k == 6) sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
            if (k == 7) sa2v_optscreen_input(&s, SA2V_OS_TRIANGLE);
            sa2v_optpack_cache(pk, 0); sa2v_optscreen_draw(&s, &r);
            sa2v_optpack_cache(pk, 1); sa2v_optscreen_draw(&s, &c); sa2v_optscreen_draw(&s, &c);
            for (int i = 0; i < W * H; i++) diff += px[i] != ref[i];
        }
        printf("cache exactness: %d differing pixels over 8 screens (must be 0)\n", diff);
        free(ref);
        if (diff) return 2;
    }
    /* incremental redraw: pixel-identical to the full redraw after every input (the proof) + timing of both */
    {
        const long steps = getenv("BENCH_INC_STEPS") ? atol(getenv("BENCH_INC_STEPS")) : 6000;
        uint32_t *pa = calloc((size_t)W * H, 4), *pb = calloc((size_t)W * H, 4);
        sa2v_canvas ca = { pa, W, H, W }, cb = { pb, W, H, W };
        optinc_stats ss, sr, sb; memset(&ss, 0, sizeof ss); memset(&sr, 0, sizeof sr); memset(&sb, 0, sizeof sb);
        optinc_scripted(&ca, &cb, &ss);
        optinc_report("incremental scripted    ", &ss);
        optinc_random(&ca, &cb, &sb, steps, 4242u, 4);    /* browsing: cursor moves and value changes, a page change now and then */
        optinc_report("incremental random-browse", &sb);
        optinc_random(&ca, &cb, &sr, steps, 12345u, 20);  /* mixed: 20 % page changes / confirm window */
        optinc_report("incremental random-mixed ", &sr);
        const long bad = ss.diff_px + sr.diff_px + sb.diff_px;
        free(pa); free(pb);
        if (bad) { printf("INCREMENTAL MISMATCH: %ld pixels\n", bad); return 3; }
    }
    sa2v_optscreen_set_pack(NULL);
    sa2v_optpack_free(pk);
    free(px);
    return 0;
}
