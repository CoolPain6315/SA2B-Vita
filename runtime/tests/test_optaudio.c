/* test_optaudio.c: host tests of the pre-boot screen's sound core (native/sa2v_optaudio.c, non-Vita part).
 *   make -C runtime test-optaudio
 * Optional real-data check (game-derived files under build/, never in git):
 *   test_optaudio build/optaudio/optscreen_audio.bin build/optaudio/music_ref.pcm
 * compares the C decoder with tools/ui/make_optscreen_audio.py's decoder on advsng_3.adx: the first 4096 frames, and
 * 4096 frames after the loop jump (which must equal the first pass at loop_start). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_optaudio.h"
#include "sa2v_optscreen.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void le32w(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* a synthetic ADX: nch channels, nframes 18-byte frames each, pseudo-random nibbles and scales, optional loop */
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 16; }
static uint8_t *make_adx(uint32_t nch, uint32_t nframes, uint32_t rate, int loop, uint32_t ls, uint32_t le, uint32_t *len) {
    const uint32_t off = 0x40;
    *len = off + nframes * nch * 18u;
    uint8_t *d = calloc(1, *len);
    d[0] = 0x80; put16(d + 2, off - 4); d[4] = 3; d[5] = 18; d[6] = 4; d[7] = (uint8_t)nch;
    put32(d + 8, rate); put32(d + 12, nframes * 32u); put16(d + 16, 500); d[0x12] = 3;
    if (loop) { put32(d + 0x18, 1); put32(d + 0x1C, ls); put32(d + 0x24, le); }
    for (uint32_t f = 0; f < nframes * nch; f++) {
        uint8_t *p = d + off + f * 18u;
        put16(p, 1 + rnd() % 40);
        for (int k = 2; k < 18; k++) p[k] = (uint8_t)rnd();
    }
    return d;
}

/* independent reference: the game decoder's model in double precision (sa2v_aud2_src.c frame_exact: nibble table,
 * scale * 2^-15, c1 = k1 / 4096, +K after each frame), scaled to 16 bits and clamped; returns interleaved samples */
static void ref_decode(const uint8_t *d, int16_t *out, uint32_t nsamp) {
    const uint32_t off = ((uint32_t)d[2] << 8 | d[3]) + 4, nch = d[7];
    const uint32_t rate = (uint32_t)d[8] << 24 | (uint32_t)d[9] << 16 | (uint32_t)d[10] << 8 | d[11];
    const double cut = (double)((uint32_t)d[16] << 8 | d[17]);
    const double x = sqrt(2.0) - cos(2.0 * 3.14159265358979323846 * cut / rate), y = sqrt(2.0) - 1.0;
    const double c = (x - sqrt((x + y) * (x - y))) / y;
    const double c1 = (double)(int)(c * 2 * 4096) / 4096.0, c2 = (double)(int)(-c * c * 4096) / 4096.0;
    static const double T[16] = { 0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1 };
    double p1[2] = { 0, 0 }, p2[2] = { 0, 0 };
    for (uint32_t s = 0; s < nsamp; s++)
        for (uint32_t ch = 0; ch < nch; ch++) {
            const uint8_t *p = d + off + ((s / 32) * nch + ch) * 18u;
            const double sc = (double)((((uint32_t)p[0] << 8 | p[1]) & 0x1FFF) + 1) / 32768.0;
            const uint32_t k = s % 32, b = p[2 + k / 2];
            double v = p1[ch] * c1 + p2[ch] * c2 + T[(k & 1) ? (b & 15) : (b >> 4)] * sc;   /* double, no rounding */
            p2[ch] = p1[ch]; p1[ch] = v;
            if (k == 31) { p1[ch] += 1.9074068404734135e-06; p2[ch] += 1.9074068404734135e-06; }
            v = v * 32768.0; v = v < -32768.0 ? -32768.0 : v > 32767.0 ? 32767.0 : v;
            out[s * nch + ch] = (int16_t)lrint(v);
        }
}

static void test_decoder(void) {
    for (uint32_t nch = 1; nch <= 2; nch++) {
        uint32_t len; uint8_t *d = make_adx(nch, 64, 32000, 0, 0, 0, &len);
        sa2v_adx a;
        CHECK(sa2v_adx_open(&a, d, len) == 0, "open nch %u", nch);
        CHECK(!a.loop, "no loop");
        const uint32_t n = 64 * 32;
        int16_t *got = malloc(n * 4), *ref = malloc(n * 2 * nch);
        CHECK(sa2v_adx_read(&a, got, (int)n + 50) == (int)n, "non-looping stream stops at its end");
        ref_decode(d, ref, n);
        int worst = 0;
        for (uint32_t s = 0; s < n; s++)
            for (uint32_t ch = 0; ch < 2; ch++) {
                const int e = abs(got[2 * s + ch] - ref[s * nch + (nch == 2 ? ch : 0)]);
                if (e > worst) worst = e;
            }
        /* float32 (C, like the game) vs double: rounding only */
        CHECK(worst <= 2, "nch %u: max |C - reference| = %d LSB", nch, worst);
        printf("decoder nch %u: %u samples, max diff vs float reference %d LSB\n", nch, n, worst);
        free(got); free(ref); free(d);
    }
    uint32_t len; uint8_t *d = make_adx(2, 4, 32000, 0, 0, 0, &len);
    sa2v_adx a;
    d[5] = 36; CHECK(sa2v_adx_open(&a, d, len) < 0, "rejects 36-byte frames"); d[5] = 18;
    CHECK(sa2v_adx_open(&a, d, len - 1) < 0, "rejects a truncated stream");
    d[7] = 3; CHECK(sa2v_adx_open(&a, d, len) < 0, "rejects 3 channels");
    free(d);
}

static void test_loop(void) {
    const uint32_t ls = 100, le = 1500;            /* mid-frame loop points */
    uint32_t len; uint8_t *d = make_adx(2, 64, 32000, 1, ls, le, &len);
    sa2v_adx a;
    CHECK(sa2v_adx_open(&a, d, len) == 0 && a.loop && a.loop_start == ls && a.loop_end == le, "loop header");
    int16_t *first = malloc(le * 4), *again = malloc((le - ls) * 4 * 2);
    CHECK(sa2v_adx_read(&a, first, (int)le) == (int)le, "first pass");
    CHECK(sa2v_adx_read(&a, again, (int)(le - ls) * 2) == (int)(le - ls) * 2, "looping stream never ends");
    int same = 1;
    for (uint32_t i = 0; i < (le - ls) * 2 * 2; i++) if (again[i] != first[ls * 2 + i % ((le - ls) * 2)]) { same = 0; break; }
    CHECK(same, "after the loop jump the samples repeat the first pass from loop_start exactly (twice)");
    free(first); free(again); free(d);
}

/* SA2A file: music (optional) + clips of constant value */
static uint8_t *make_file(const uint8_t *adx, uint32_t alen, int nclip, const uint32_t *tags, const int16_t *vals,
                          const uint32_t *lens, uint32_t *flen) {
    const uint32_t n = (adx ? 1u : 0u) + (uint32_t)nclip;
    uint32_t off = 16 + 16 * n, total = off + ((alen + 3) & ~3u);
    for (int i = 0; i < nclip; i++) total += lens[i] * 2 + 4;
    uint8_t *b = calloc(1, total);
    memcpy(b, "SA2A", 4); le32w(b + 4, 1); le32w(b + 8, 32000); le32w(b + 12, n);
    uint8_t *e = b + 16;
    if (adx) { le32w(e, 0); le32w(e + 4, 0); le32w(e + 8, off); le32w(e + 12, alen); memcpy(b + off, adx, alen); off += (alen + 3) & ~3u; e += 16; }
    for (int i = 0; i < nclip; i++, e += 16) {
        le32w(e, 1); le32w(e + 4, tags[i]); le32w(e + 8, off); le32w(e + 12, lens[i] * 2);
        for (uint32_t k = 0; k < lens[i]; k++) memcpy(b + off + 2 * k, &vals[i], 2);
        off += (lens[i] * 2 + 3) & ~3u;
    }
    *flen = total;
    return b;
}

static void test_parse_and_mix(void) {
    CHECK(sa2v_oa_clip_for_sound(SA2V_OS_SND_MOVE) == SA2V_OA_CLIP_MOVE && sa2v_oa_clip_for_sound(SA2V_OS_SND_CHANGE) == SA2V_OA_CLIP_MOVE &&
          sa2v_oa_clip_for_sound(SA2V_OS_SND_SELECT) == SA2V_OA_CLIP_SELECT && sa2v_oa_clip_for_sound(SA2V_OS_SND_BACK) == SA2V_OA_CLIP_BACK &&
          sa2v_oa_clip_for_sound(SA2V_OS_SND_NONE) == -1, "SA2V_OS_SND_* -> clip");
    CHECK(sa2v_oa_clip_for_tag(0x8000) == 0 && sa2v_oa_clip_for_tag(0x8001) == 1 && sa2v_oa_clip_for_tag(0x8009) == 2 &&
          sa2v_oa_clip_for_tag(0x800A) == 3 && sa2v_oa_clip_for_tag(0x8002) == -1, "game id -> clip");
    sa2v_oa_core c;
    CHECK(sa2v_oa_init(&c, NULL, 0) == 0 && c.done, "no file: silent");
    int16_t out[2 * 256];
    CHECK(sa2v_oa_mix(&c, out, 256) == 0 && out[0] == 0 && out[511] == 0, "silent core outputs zeros");

    const uint32_t tags[3] = { 0x8000, 0x8001, 0x7777 };
    const int16_t vals[3] = { 1000, 30000, 5 };
    const uint32_t lens[3] = { 10, 300, 4 };
    uint32_t flen; uint8_t *f = make_file(NULL, 0, 3, tags, vals, lens, &flen);
    CHECK(sa2v_oa_init(&c, f, flen) == 2, "two usable clips (unknown tag ignored)");
    memcpy(f, "XXXX", 4); CHECK(sa2v_oa_init(&c, f, flen) == 0, "bad magic rejected"); memcpy(f, "SA2A", 4);
    CHECK(sa2v_oa_init(&c, f, 20) == 0, "table past the end rejected");
    sa2v_oa_init(&c, f, flen);
    CHECK(sa2v_oa_mix(&c, out, 16) == 1 && out[0] == 0, "nothing asked: silence while running");
    sa2v_oa_play(&c, SA2V_OA_CLIP_MOVE);
    sa2v_oa_play(&c, SA2V_OA_CLIP_REFUSED);       /* not in the file: ignored */
    sa2v_oa_mix(&c, out, 16);
    CHECK(out[0] == (1000 * c.sfx_q8) >> 8 && out[1] == out[0] && out[2 * 9] == out[0] && out[2 * 10] == 0, "move clip: 10 frames at sfx gain (%d)", out[0]);
    sa2v_oa_play(&c, SA2V_OA_CLIP_SELECT); sa2v_oa_play(&c, SA2V_OA_CLIP_SELECT);
    sa2v_oa_mix(&c, out, 4);
    CHECK(out[0] == (30000 * c.sfx_q8) >> 8, "two asks in one buffer start one voice (%d)", out[0]);
    sa2v_oa_play(&c, SA2V_OA_CLIP_SELECT);
    sa2v_oa_mix(&c, out, 4);
    CHECK(out[0] == 32767, "two overlapping voices sum and clamp (%d)", out[0]);
    for (int i = 0; i < 6; i++) sa2v_oa_play(&c, SA2V_OA_CLIP_SELECT), sa2v_oa_mix(&c, out, 1);
    int busy = 0;
    for (int v = 0; v < SA2V_OA_VOICES; v++) busy += c.voice[v].clip >= 0;
    CHECK(busy == SA2V_OA_VOICES, "voices capped at %d (oldest replaced)", SA2V_OA_VOICES);

    /* fade: everything ramps to zero over the asked frames, then the mixer reports done (the driver's thread ends) */
    sa2v_oa_init(&c, f, flen);
    sa2v_oa_play(&c, SA2V_OA_CLIP_SELECT);
    sa2v_oa_fade_out(&c, 100);
    const int more = sa2v_oa_mix(&c, out, 150);
    int mono = 1;
    for (int i = 1; i < 100; i++) if (out[2 * i] > out[2 * i - 2]) mono = 0;
    CHECK(more == 0 && c.done, "fade ended: done");
    CHECK(mono && out[0] > 0 && out[2 * 100] == 0 && out[2 * 149] == 0, "fade is monotonic and ends silent (%d .. %d)", out[0], out[200]);
    CHECK(sa2v_oa_mix(&c, out, 8) == 0 && out[0] == 0, "after done: zeros");
    free(f);

    /* music + clip mixed */
    uint32_t alen; uint8_t *adx = make_adx(2, 16, 32000, 1, 0, 512, &alen);
    f = make_file(adx, alen, 1, tags, vals, lens, &flen);
    CHECK(sa2v_oa_init(&c, f, flen) == 2 && c.have_music, "music + clip");
    sa2v_adx ref; sa2v_adx_open(&ref, adx, alen);
    int16_t m[2 * 64];
    sa2v_adx_read(&ref, m, 64);
    sa2v_oa_play(&c, SA2V_OA_CLIP_MOVE);
    sa2v_oa_mix(&c, out, 64);
    int ok = 1;
    for (int i = 0; i < 64; i++) {
        int32_t e = (m[2 * i] * c.music_q8 + (i < 10 ? 1000 * c.sfx_q8 : 0)) >> 8;
        e = e > 32767 ? 32767 : e < -32768 ? -32768 : e;
        if (out[2 * i] != e) { ok = 0; printf("  frame %d: %d != %d\n", i, out[2 * i], e); break; }
    }
    CHECK(ok, "mix = music*gain + clip*gain");
    sa2v_oa_init(&c, f, 16 + 32 + 8);           /* music entry past the end: skipped, clip too */
    CHECK(!c.have_music, "truncated music entry ignored");
    free(f); free(adx);
}

static uint8_t *slurp(const char *p, long *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)*n);
    if (fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = NULL; }
    fclose(f); return b;
}

static void test_real(const char *bin, const char *refp) {
    long bn = 0, rn = 0;
    uint8_t *b = slurp(bin, &bn), *r = slurp(refp, &rn);
    if (!b || !r) { printf("real-data check skipped (%s / %s missing)\n", bin, refp); free(b); free(r); return; }
    sa2v_oa_core c;
    const int parts = sa2v_oa_init(&c, b, (uint32_t)bn);
    CHECK(parts == 5 && c.have_music, "real pack: music + 4 clips (%d parts)", parts);
    for (int k = 0; k < SA2V_OA_NCLIP; k++) CHECK(c.clip[k].pcm && c.clip[k].n > 100, "clip %d present", k);
    CHECK(rn == 4096 * 4 * 2, "reference size");
    const int16_t *ref = (const int16_t *)(const void *)r;
    sa2v_adx a = c.music;
    int16_t *buf = malloc(4096 * 4);
    sa2v_adx_read(&a, buf, 4096);
    int diff = 0;
    for (int i = 0; i < 4096 * 2; i++) if (buf[i] != ref[i]) diff++;
    CHECK(diff == 0, "advsng_3 first 4096 frames: %d samples differ from the python decoder", diff);
    /* run to the loop end, jump, then compare with the reference decoded from loop_start */
    uint32_t left = a.loop_end - a.pos;
    while (left) { const int k = left > 4096 ? 4096 : (int)left; sa2v_adx_read(&a, buf, k); left -= (uint32_t)k; }
    sa2v_adx_read(&a, buf, 4096);
    diff = 0;
    for (int i = 0; i < 4096 * 2; i++) if (buf[i] != ref[4096 * 2 + i]) diff++;
    CHECK(diff == 0, "advsng_3 after the loop jump: %d samples differ from the python decode at loop_start", diff);
    printf("real data: %s %ld bytes, music %u Hz %u ch %u samples loop %u..%u; first 4096 frames + 4096 after the loop jump match\n",
           bin, bn, (unsigned)a.rate, (unsigned)a.nch, (unsigned)a.ns, (unsigned)a.loop_start, (unsigned)a.loop_end);
    free(buf); free(b); free(r);
}

int main(int argc, char **argv) {
    test_decoder();
    test_loop();
    test_parse_and_mix();
    if (argc >= 3) test_real(argv[1], argv[2]);
    printf("test_optaudio: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
