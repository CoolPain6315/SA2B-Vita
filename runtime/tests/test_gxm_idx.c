/* Host test of gxm/sa2v_gxm_idx.h (idx_draw). make -C runtime test-gxm-idx [IDXE=file.idxe ...]
 *  1. sa2v_idx_dedup against a naive O(n^2) reference on random draws with planted duplicates (single-bit differences anywhere in a
 *     vertex, the last word included): out[i] = first j with equal bytes, distinct count equal; a mutant that compares only the first
 *     word must be caught.
 *  2. The cache rules on synthetic buffers: hit, update -> rebuild, append above / below the built range, dynamic buffers, budget,
 *     table / arena flushes, retire before reuse (retired chunks are poisoned).
 *  3. Replay of recorded vertex-buffer streams (tools/gpu/idx_events.py): every draw's list is checked against the buffer's CURRENT
 *     bytes (corner i and corner out[i] have identical stride bytes, out[i] <= i), in three modes: updates as recorded (0), every update
 *     treated as a NOOVERWRITE append (1, adversarial for the ihi rule) and a mutant that never bumps the generation (2, must fail if the
 *     stream rewrites a drawn buffer). Prints vertices / distinct vertices submitted. */
#include "sa2v_gxm_idx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t sa2v_idx_serial;
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; if (fails < 20) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* ---- allocator: chunks tracked, poisoned at retire (a list read after its chunk was retired then fails the byte check) */
static int live_chunks, retired_chunks;
static void *t_alloc(void *u, uint32_t bytes) { (void)u; live_chunks++; return malloc(bytes); }
static void t_retire(void *u, void *p, uint32_t bytes) { (void)u; memset(p, 0xEE, bytes); live_chunks--; retired_chunks++; /* leaked on purpose: stays poisoned */ }
static int fail_alloc;
static void *t_alloc_fail(void *u, uint32_t bytes) { (void)u; (void)bytes; fail_alloc++; return NULL; }

static uint32_t naive(const uint8_t *v, uint32_t stride, uint32_t n, uint16_t *out) {
    uint32_t nu = 0;
    for (uint32_t i = 0; i < n; i++) { uint32_t j = 0; while (memcmp(v + (size_t)j * stride, v + (size_t)i * stride, stride)) j++; out[i] = (uint16_t)j; nu += j == i; }
    return nu;
}
static uint32_t mutant_first_word(const uint8_t *v, uint32_t stride, uint32_t n, uint16_t *out) {
    uint32_t nu = 0;
    for (uint32_t i = 0; i < n; i++) { uint32_t j = 0; while (memcmp(v + (size_t)j * stride, v + (size_t)i * stride, 4)) j++; out[i] = (uint16_t)j; nu += j == i; }
    (void)stride; return nu;
}
static int lists_equal(const uint16_t *a, const uint16_t *b, uint32_t n) { return !memcmp(a, b, n * 2u); }

static void gen_draw(uint8_t *v, uint32_t stride, uint32_t n, int bits) {
    uint32_t pool = 1u + rnd() % n;
    for (uint32_t i = 0; i < n; i++) {
        if (i && rnd() % 3 == 0) {
            memcpy(v + (size_t)i * stride, v + (size_t)(rnd() % i) * stride, stride);   /* duplicate */
            if (bits && rnd() % 4 == 0) v[(size_t)i * stride + rnd() % stride] ^= (uint8_t)(1u << (rnd() % 8));   /* near-duplicate */
        } else for (uint32_t b = 0; b < stride; b++) v[(size_t)i * stride + b] = (uint8_t)(rnd() % (pool + 1u));
    }
}

static void test_dedup(void) {
    static uint8_t v[SA2V_IDX_MAXV * 64u]; static uint16_t a[SA2V_IDX_MAXV], b[SA2V_IDX_MAXV]; static uint32_t ht[2u * SA2V_IDX_MAXV];
    int mutant_caught = 0; long draws = 0;
    for (int it = 0; it < 3000; it++) {
        uint32_t stride = 4u * (1u + rnd() % 16u), n = 1u + rnd() % (it < 2900 ? 300u : SA2V_IDX_MAXV);
        gen_draw(v, stride, n, 1);
        uint32_t nu = sa2v_idx_dedup(v, stride, n, a, ht), nn = naive(v, stride, n, b);
        CHECK(nu == nn && lists_equal(a, b, n), "dedup stride %u n %u: %u vs %u distinct", stride, n, nu, nn);
        uint32_t nm = mutant_first_word(v, stride, n, b);
        if (nm != nn || !lists_equal(a, b, n)) mutant_caught = 1;
        draws++;
    }
    CHECK(mutant_caught, "the first-word mutant was never caught");
    /* all equal / all distinct / differences only in the last word */
    uint32_t stride = 24, n = 500;
    memset(v, 7, (size_t)n * stride);
    CHECK(sa2v_idx_dedup(v, stride, n, a, ht) == 1u && a[n - 1u] == 0u, "all equal");
    for (uint32_t i = 0; i < n; i++) { memset(v + i * stride, 0, stride); memcpy(v + i * stride + stride - 4u, &i, 4); }
    CHECK(sa2v_idx_dedup(v, stride, n, a, ht) == n, "last-word distinct");
    printf("dedup: %ld random draws vs naive, mutant caught %d\n", draws, mutant_caught);
}

static int check_list(const uint8_t *buf, uint32_t off, uint32_t stride, uint32_t n, const uint16_t *ix) {
    for (uint32_t i = 0; i < n; i++) {
        if (ix[i] > i) return 0;
        if (memcmp(buf + off + (size_t)ix[i] * stride, buf + off + (size_t)i * stride, stride)) return 0;
    }
    return 1;
}

static void test_cache(void) {
    sa2v_idx_cache c; memset(&c, 0, sizeof c); c.alloc = t_alloc; c.retire = t_retire;
    static uint8_t buf[65536];
    sa2v_idx_buf b; sa2v_idx_buf_create(&b);
    const uint32_t stride = 24, n = 120;
    gen_draw(buf, stride, n, 0);
    c.budget = 1000000;
    const uint16_t *ix = sa2v_idx_get_buf(&c, &b, 0, stride, n, buf);
    CHECK(ix && check_list(buf, 0, stride, n, ix), "first build");
    CHECK(sa2v_idx_get_buf(&c, &b, 0, stride, n, buf) == ix && c.st.hits == 1, "hit");
    CHECK(b.ihi == n * stride, "ihi %u", b.ihi);
    /* append above: same generation, hit */
    uint32_t g0 = b.igen; sa2v_idx_buf_update(&b, n * stride, 1);
    CHECK(b.igen == g0 && sa2v_idx_get_buf(&c, &b, 0, stride, n, buf) == ix, "append above keeps the list");
    /* append below ihi: new generation, rebuilt from new bytes */
    gen_draw(buf, stride, n, 0); sa2v_idx_buf_update(&b, 10, 1);
    CHECK(b.igen != g0, "append below bumps");
    const uint16_t *ix2 = sa2v_idx_get_buf(&c, &b, 0, stride, n, buf);
    CHECK(!ix2 || check_list(buf, 0, stride, n, ix2), "rebuilt list");
    /* ordinary updates: after SA2V_IDX_DYN_UPDATES the buffer is dynamic */
    for (unsigned k = 0; k < SA2V_IDX_DYN_UPDATES; k++) { gen_draw(buf, stride, n, 0); sa2v_idx_buf_update(&b, 0, 0); const uint16_t *q = sa2v_idx_get_buf(&c, &b, 0, stride, n, buf); CHECK(!q || check_list(buf, 0, stride, n, q), "update %u", k); }
    CHECK(sa2v_idx_get_buf(&c, &b, 0, stride, n, buf) == NULL, "dynamic buffer stays sequential");
    /* initial fills before any list was built are free */
    sa2v_idx_buf b2; sa2v_idx_buf_create(&b2);
    for (int k = 0; k < 10; k++) sa2v_idx_buf_update(&b2, 0, 0);
    CHECK(b2.nupd == 0, "fills before use counted %u", b2.nupd);
    /* budget */
    sa2v_idx_buf b3; sa2v_idx_buf_create(&b3); c.budget = n - 1u;
    uint32_t bs = c.st.budget_skip;
    CHECK(sa2v_idx_get_buf(&c, &b3, 0, stride, n, buf) == NULL && c.st.budget_skip == bs + 1u, "budget");
    /* table flush: many distinct ranges; every returned list stays right, chunks get retired */
    c.budget = 0xFFFFFFFFu;
    gen_draw(buf, 8, 8000, 0);
    sa2v_idx_buf b4; sa2v_idx_buf_create(&b4);
    uint32_t fl = c.st.flushes;
    for (uint32_t k = 0; k < 3u * SA2V_IDX_TAB; k++) {
        uint32_t off = 8u * (rnd() % 7000u), m = SA2V_IDX_MINV + rnd() % 900u;
        const uint16_t *q = sa2v_idx_get_buf(&c, &b4, off, 8, m, buf + off);
        if (q) CHECK(check_list(buf, off, 8, m, q), "flush replay off %u n %u", off, m);
    }
    CHECK(c.st.flushes > fl && retired_chunks > 0, "flushes %u retired %d", c.st.flushes - fl, retired_chunks);
    /* no memory: sequential, nothing remembered */
    sa2v_idx_cache d; memset(&d, 0, sizeof d); d.alloc = t_alloc_fail; d.retire = t_retire; d.budget = 1000000;
    sa2v_idx_buf b5; sa2v_idx_buf_create(&b5); memset(buf, 3, (size_t)n * stride);   /* all equal: a list would be built */
    CHECK(sa2v_idx_get_buf(&d, &b5, 0, stride, n, buf) == NULL && d.used == 0, "alloc failure");
    sa2v_idx_free(&d);
    sa2v_idx_free(&c);
    CHECK(live_chunks == 0, "chunks not retired %d", live_chunks);
    printf("cache: rules ok, %u flushes, %d chunks retired\n", c.st.flushes, retired_chunks);
}

/* ---- stream replay */
typedef struct { uint32_t id, len; uint8_t *mem; sa2v_idx_buf b; } VB;
static uint32_t rd32(const uint8_t *q) { uint32_t x; memcpy(&x, q, 4); return x; }
static VB *vbs; static uint32_t nvb, cvb;
static VB *vb_find(uint32_t id) { for (uint32_t i = nvb; i-- > 0;) if (vbs[i].id == id) return &vbs[i]; return NULL; }
static int replay(const char *path, int mode, uint32_t budget) {
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)sz); if (fread(d, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return -1; } fclose(f);
    if (sz < 8 || memcmp(d, "IDXE0001", 8)) { printf("%s: not an idx event file\n", path); return -1; }
    sa2v_idx_cache c; memset(&c, 0, sizeof c); c.alloc = t_alloc; c.retire = t_retire;
    nvb = 0;
    long p = 8; uint32_t frames = 0, draws = 0, idx_draws = 0, bad = 0, upd = 0, upd_drawn = 0; uint64_t verts = 0, sub = 0;
    c.budget = budget;
#define U32(o) rd32(d + p + (o))
    while (p < sz) {
        const uint8_t k = d[p++];
        if (k == 'F') { frames++; c.budget = budget; continue; }
        if (k == 'C') {
            if (nvb == cvb) { cvb = cvb ? 2u * cvb : 256u; vbs = realloc(vbs, cvb * sizeof *vbs); }
            VB *v = &vbs[nvb++]; v->id = U32(0); v->len = U32(4); v->mem = calloc(v->len + 16u, 1); sa2v_idx_buf_create(&v->b);
            p += 8; continue;
        }
        if (k == 'U') {
            uint32_t id = U32(0), off = U32(4), n = U32(8); const uint8_t *src = d + p + 12; p += 12 + ((n + 3u) & ~3u);
            VB *v = vb_find(id); if (!v) continue;
            if (off + n > v->len) { v->mem = realloc(v->mem, off + n + 16u); memset(v->mem + v->len, 0, off + n + 16u - v->len); v->len = off + n; }
            upd++; if (v->b.ihi) upd_drawn++;
            memcpy(v->mem + off, src, n);
            if (mode == 0) sa2v_idx_buf_update(&v->b, off, 0);
            else if (mode == 1) sa2v_idx_buf_update(&v->b, off, 1);
            continue;
        }
        if (k == 'D') {
            uint32_t id = U32(0), off = U32(4), stride = U32(8), n = U32(12), prim = U32(16); p += 20;
            VB *v = vb_find(id); draws++;
            if (!v || prim < 4u || (uint64_t)off + (uint64_t)n * stride > v->len) { sub += n; verts += n; continue; }
            const uint16_t *ix = sa2v_idx_get_buf(&c, &v->b, off, stride, n, v->mem + off);
            verts += n;
            if (ix) {
                idx_draws++;
                if (!check_list(v->mem, off, stride, n, ix)) { bad++; if (bad <= 3 && mode != 2) printf("  BAD draw %u (vb %08x off %u stride %u n %u)\n", draws, id, off, stride, n); }
                uint32_t nu = 0; for (uint32_t i = 0; i < n; i++) nu += ix[i] == i; sub += nu;
            } else sub += n;
            continue;
        }
        printf("%s: bad record %c at %ld\n", path, k, p - 1); return -1;
    }
    printf("replay %s mode %d budget %u: %u frames, %u draws (%u indexed), %u updates (%u of drawn buffers), %u builds, %u flushes, bad %u;"
           " vertices %.0f/frame -> shaded at most %.0f/frame (%.1f %%)\n", path, mode, budget, frames, draws, idx_draws, upd, upd_drawn, c.st.builds,
           c.st.flushes, bad, (double)verts / (frames ? frames : 1), (double)sub / (frames ? frames : 1), 100.0 * (double)sub / (double)(verts ? verts : 1));
    sa2v_idx_free(&c);
    for (uint32_t i = 0; i < nvb; i++) free(vbs[i].mem);
    free(d);
    return (int)bad;
}

int main(int argc, char **argv) {
    test_dedup();
    test_cache();
    for (int i = 1; i < argc; i++) {
        int b0 = replay(argv[i], 0, 4096), b1 = replay(argv[i], 1, 0xFFFFFFFFu), b2 = replay(argv[i], 2, 0xFFFFFFFFu);
        CHECK(b0 == 0 && b1 == 0, "%s: bad lists (%d recorded, %d append mode)", argv[i], b0, b1);
        if (b2 > 0) printf("  mutant (no generation bump) caught: %d bad lists\n", b2);
        else printf("  mutant not caught: the stream never rewrites a drawn buffer (the synthetic cache test covers updates)\n");
    }
    printf(fails ? "test_gxm_idx: %d FAILED\n" : "test_gxm_idx: all passed\n", fails);
    return fails != 0;
}
