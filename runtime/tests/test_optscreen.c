/* test_optscreen.c: host tests of the LiveArea options screen (runtime/native/sa2v_optscreen.c).
 *   make -C runtime test-optscreen            unit tests of the menu logic + save/load round trip
 *   build/test_optscreen OUTDIR               also writes OUTDIR/optscreen_*.png (the screen as the Vita draws it)
 * Part of `make -C runtime test`. */
#include "sa2v_optscreen.h"
#include "sa2v_drawdist.h"
#include "sa2v_optpack.h"
#include "optinc_common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------------------------------------------------ minimal PNG writer (stored deflate, no zlib) */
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
/* from the top menu: open the category page that holds `key` (pages are named by their label on the top menu) */
static int open_cat(sa2v_optscreen *s, const char *cat) {
    if (s->page != SA2V_OS_PAGE_TOP) sa2v_optscreen_input(s, SA2V_OS_CIRCLE);
    const int r = find_row(s, cat);
    if (r < 0) return -1;
    go_to(s, r); sa2v_optscreen_input(s, SA2V_OS_CROSS);
    return s->page;
}
static const char *const CATS[] = { "Graphics", "Gameplay", "Interface", "Enhancements", "Audio" };
/* the category that holds option `key`, opened; returns its row there (-1 if no page has it) */
static int find_option(sa2v_optscreen *s, const char *key) {
    for (unsigned c = 0; c < 5; c++) { if (open_cat(s, CATS[c]) < 0) continue; const int r = find_row(s, key); if (r >= 0) return r; }
    return -1;
}


/* ------------------------------------------------------------------ art pack (sa2v_optpack.c) */
static void w16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void w32(unsigned char *p, unsigned v) { w16(p, v); w16(p + 2, v >> 16); }
/* a tiny synthetic pack: font (solid cells, advance 12 = ink 1..11), "fontm", "msgbox" 16x8 */
static unsigned char *make_pack(size_t *out_n) {
    const unsigned nfont = 504 * 120, nmet = 95 * 3, nbox = 16 * 8 * 4, head = 16 + 32 * 3;
    const size_t total = head + nfont + nmet + nbox;
    unsigned char *b = calloc(1, total), *t = b + 16;
    w32(b, SA2V_OPTPACK_MAGIC); w32(b + 4, SA2V_OPTPACK_VERSION); w32(b + 8, 3); w32(b + 12, (unsigned)total);
    memcpy(t, "font", 4); w16(t + 16, 504); w16(t + 18, 120); w32(t + 20, 1); w32(t + 24, head); w32(t + 28, nfont);
    memcpy(t + 32, "fontm", 5); w32(t + 52, 2); w32(t + 56, head + nfont); w32(t + 60, nmet);
    memcpy(t + 64, "msgbox", 6); w16(t + 80, 16); w16(t + 82, 8); w32(t + 84, 0); w32(t + 88, head + nfont + nmet); w32(t + 92, nbox);
    memset(b + head, 0xFF, nfont);
    for (int g = 0; g < 95; g++) { b[head + nfont + g * 3] = 1; b[head + nfont + g * 3 + 1] = 11; b[head + nfont + g * 3 + 2] = 12; }
    for (unsigned i = 0; i < 16 * 8; i++) { unsigned char *q = b + head + nfont + nmet + i * 4; q[0] = 255; q[1] = 255; q[2] = 255; q[3] = 255; }
    *out_n = total;
    return b;
}

/* ------------------------------------------------------------------ nine-slice / rotated blits (sa2v_optpack.c) */
/* a pack with images only: "n" 16x16 opaque (corners red, edges green, middle blue), "h" 4x2 (left half red, right half blue), "t" 8x8 half transparent */
static sa2v_optpack *make_img_pack(void) {
    const unsigned nn = 16 * 16 * 4, nh = 4 * 2 * 4, nt = 8 * 8 * 4, head = 16 + 32 * 3, total = head + nn + nh + nt;
    unsigned char *b = calloc(1, total), *t = b + 16;
    w32(b, SA2V_OPTPACK_MAGIC); w32(b + 4, SA2V_OPTPACK_VERSION); w32(b + 8, 3); w32(b + 12, total);
    memcpy(t, "n", 1); w16(t + 16, 16); w16(t + 18, 16); w32(t + 20, 0); w32(t + 24, head); w32(t + 28, nn);
    memcpy(t + 32, "h", 1); w16(t + 48, 4); w16(t + 50, 2); w32(t + 52, 0); w32(t + 56, head + nn); w32(t + 60, nh);
    memcpy(t + 64, "t", 1); w16(t + 80, 8); w16(t + 82, 8); w32(t + 84, 0); w32(t + 88, head + nn + nh); w32(t + 92, nt);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        unsigned char *q = b + head + (y * 16 + x) * 4;
        const int cx = x < 4 || x >= 12, cy = y < 4 || y >= 12;
        q[0] = cx && cy ? 255 : 0; q[1] = cx != cy ? 255 : 0; q[2] = !cx && !cy ? 255 : 0; q[3] = 255;
    }
    for (int y = 0; y < 2; y++) for (int x = 0; x < 4; x++) { unsigned char *q = b + head + nn + (y * 4 + x) * 4; q[x < 2 ? 0 : 2] = 255; q[3] = 255; }
    for (int i = 0; i < 64; i++) { unsigned char *q = b + head + nn + nh + i * 4; q[0] = q[1] = q[2] = 200; q[3] = 128; }
    sa2v_optpack *p = sa2v_optpack_from_memory(b, total, NULL);
    free(b);
    return p;
}
static void test_nine(void) {
    sa2v_optpack *p = make_img_pack();
    CHECK(p != NULL);
    if (!p) return;
    const int W = 100, H = 80, G = 6, ST = W + 2 * G;
    uint32_t *buf = malloc(sizeof(uint32_t) * ST * (H + 2 * G));
    sa2v_canvas c = { buf + G * ST + G, W, H, ST };
#define RESET() for (int i_ = 0; i_ < ST * (H + 2 * G); i_++) buf[i_] = 0x12345678u
#define PX(x, y) (c.px[(y) * ST + (x)])
#define RED 0xFF0000FFu
#define GRN 0xFF00FF00u
#define BLU 0xFFFF0000u
    RESET();
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 10, 10, 64, 40, 0xFFFFFFFFu) == 0);
    CHECK(PX(10, 10) == RED && PX(73, 10) == RED && PX(10, 49) == RED && PX(73, 49) == RED);   /* the four corners, exact size */
    CHECK(PX(13, 13) == RED && PX(14, 14) == BLU && PX(69, 45) == BLU && PX(70, 46) == RED);
    CHECK(PX(40, 10) == GRN && PX(40, 49) == GRN && PX(10, 30) == GRN && PX(73, 30) == GRN && PX(40, 30) == BLU);   /* edges and middle: no colour bleed */
    CHECK(PX(9, 10) == 0x12345678u && PX(74, 10) == 0x12345678u && PX(10, 50) == 0x12345678u);                        /* nothing outside the rectangle */
    /* tiny destinations: corners shrink, nothing overlaps */
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 3, 3, 0xFFFFFFFFu) == 0);
    CHECK(PX(20, 20) == RED && PX(22, 22) == RED && PX(21, 21) == BLU && PX(21, 20) == GRN && PX(20, 21) == GRN);
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 2, 2, 0xFFFFFFFFu) == 0);
    CHECK(PX(20, 20) == RED && PX(21, 21) == RED && PX(22, 20) == 0x12345678u);
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 1, 1, 0xFFFFFFFFu) == 0);   /* only the middle: no corner fits */
    CHECK(PX(20, 20) == BLU && PX(21, 20) == 0x12345678u);
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 1, 30, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 0, 30, 0xFFFFFFFFu) == 0 && sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 20, 20, 30, -5, 0xFFFFFFFFu) == 0);
    /* a corner larger than the source: halves of the source are used (corner 100 = 8 px each side) */
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 100, 0, 0, 40, 40, 0xFFFFFFFFu) == 0);
    CHECK(PX(0, 0) == RED);
    /* corner 0 = plain stretch; negative corner the same */
    RESET(); CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 0, 0, 0, 32, 32, 0xFFFFFFFFu) == 0 && sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, -3, 0, 0, 32, 32, 0xFFFFFFFFu) == 0);
    /* a source rect partly or wholly outside the entry is clamped / ignored; missing entry = -1 */
    CHECK(sa2v_optpack_nine(&c, p, "n", -5, -5, 30, 30, 4, 0, 0, 20, 20, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 40, 40, 8, 8, 2, 0, 0, 20, 20, 0xFFFFFFFFu) == 0 && sa2v_optpack_nine(&c, p, "n", 0, 0, 0, 0, 2, 0, 0, 20, 20, 0) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "nope", 0, 0, 16, 16, 4, 0, 0, 20, 20, 0xFFFFFFFFu) == -1 && sa2v_optpack_nine(NULL, p, "n", 0, 0, 16, 16, 4, 0, 0, 20, 20, 0xFFFFFFFFu) == -1);
    /* partly or wholly outside the canvas, huge sizes: clipped, guard band untouched */
    RESET();
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, -30, -20, 80, 60, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 70, 60, 80, 60, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, -100000, -100000, 200100, 200100, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 2000000000, 5, 2000000000, 10, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, -2000000000, -2000000000, 100, 100, 0xFFFFFFFFu) == 0);
    CHECK(sa2v_optpack_nine_gain(&c, p, "n", 0, 0, 16, 16, 4, 5, 5, 50, 50, 0xFFFFFFFFu, 99999) == 0 && sa2v_optpack_nine_gain(&c, p, "n", 0, 0, 16, 16, 4, 5, 5, 50, 50, 0xFFFFFFFFu, -5) == 0);
    CHECK(sa2v_optpack_blit_rot(&c, p, "h", 1, -50, -50, 100, 100, 0xFFFFFFFFu) == 0 && sa2v_optpack_blit_rot(&c, p, "h", 3, 90, 70, 1000, 1000, 0xFFFFFFFFu) == 0);
    {
        int bad = 0;
        for (int y = 0; y < H + 2 * G; y++) for (int x = 0; x < ST; x++)
            if (!(y >= G && y < G + H && x >= G && x < G + W) && buf[y * ST + x] != 0x12345678u) bad++;
        CHECK(bad == 0);
    }
    /* gain and tint: x2 doubles (clamped), a half-alpha tint blends with what is there */
    RESET(); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) PX(x, y) = 0xFF000000u;
    sa2v_optpack_nine_gain(&c, p, "t", 0, 0, 8, 8, 2, 0, 0, 16, 16, 0xFFFFFFFFu, 512);   /* source 200 grey at alpha 128: 255 grey blended 50 % */
    { const unsigned r = PX(8, 8) & 0xFF; CHECK(r >= 126 && r <= 129); }
    sa2v_optpack_nine_gain(&c, p, "n", 0, 0, 16, 16, 4, 30, 30, 20, 20, 0xFFFFFFFFu, 128);   /* red corner at x0.5 */
    CHECK(PX(30, 30) == 0xFF00007Fu || PX(30, 30) == 0xFF000080u);
    RESET(); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) PX(x, y) = 0xFF000000u;
    sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 0, 0, 20, 20, 0x80FFFFFFu);               /* tint alpha 0x80 */
    { const unsigned r = PX(0, 0) & 0xFF; CHECK(r >= 127 && r <= 129 && (PX(0, 0) >> 24) == 0xFF); }
    sa2v_optpack_nine(&c, p, "n", 0, 0, 16, 16, 4, 40, 40, 20, 20, 0x000000FFu + 0x01000000u * 0);   /* tint alpha 0: nothing */
    CHECK(PX(40, 40) == 0xFF000000u);
    /* rotation: "h" = left half red, right half blue; a quarter turn clockwise puts red on top, counter-clockwise at the bottom */
    RESET(); CHECK(sa2v_optpack_blit_rot(&c, p, "h", 1, 10, 10, 2, 4, 0xFFFFFFFFu) == 0);
    CHECK(PX(10, 10) == RED && PX(11, 11) == RED && PX(10, 13) == BLU && PX(11, 12) == BLU);
    RESET(); CHECK(sa2v_optpack_blit_rot(&c, p, "h", 3, 10, 10, 2, 4, 0xFFFFFFFFu) == 0);
    CHECK(PX(10, 13) == RED && PX(10, 10) == BLU);
    RESET(); CHECK(sa2v_optpack_blit_rot(&c, p, "h", 2, 10, 10, 4, 2, 0xFFFFFFFFu) == 0);
    CHECK(PX(10, 10) == BLU && PX(13, 11) == RED);
    RESET(); CHECK(sa2v_optpack_blit_rot(&c, p, "h", 0, 10, 10, 4, 2, 0xFFFFFFFFu) == 0 && PX(10, 10) == RED && PX(13, 11) == BLU);
    CHECK(sa2v_optpack_blit_rot(&c, p, "h", 7, 10, 10, 0, 2, 0) == 0 && sa2v_optpack_blit_rot(&c, p, "x", 1, 0, 0, 2, 2, 0) == -1);
    /* draw caches: the same calls with the cache off and on (cold and warm) give identical pixels, also clipped */
    {
        static uint32_t ref[96 * 80], got[96 * 80];
        sa2v_canvas rc = { ref, 96, 80, 96 }, gc = { got, 96, 80, 96 };
        for (int pass = 0; pass < 3; pass++) {
            sa2v_canvas *t = pass ? &gc : &rc;
            sa2v_optpack_cache(p, pass != 0);
            for (int i = 0; i < 96 * 80; i++) t->px[i] = 0xFF203040u + (uint32_t)i * 7u;
            sa2v_optpack_nine_gain(t, p, "n", 0, 0, 16, 16, 4, -7, 5, 70, 30, 0xC0FFE0FFu, 307);
            sa2v_optpack_nine(t, p, "t", 0, 0, 8, 8, 2, 60, 50, 50, 40, 0xFFFFFFFFu);
            sa2v_optpack_blit_rect(t, p, "t", 1, 1, 6, 6, 20, -3, 33, 21, 0x80FFFFFFu);
            sa2v_optpack_blit(t, p, "h", 80, 70, 40, 30, 0xFFFFFFFFu);
            if (pass) { int d = 0; for (int i = 0; i < 96 * 80; i++) d += got[i] != ref[i]; CHECK(d == 0); }
        }
    }
    free(buf);
    sa2v_optpack_free(p);
#undef RESET
#undef PX
}
static void render_shot(sa2v_optscreen *d, sa2v_canvas *c, int shot) {
    if (shot == 1) { open_cat(d, "Graphics"); go_to(d, find_row(d, "shadows")); sa2v_optscreen_input(d, SA2V_OS_LEFT); }
    if (shot == 2) { open_cat(d, "Enhancements"); go_to(d, find_row(d, "charsel")); }
    if (shot == 3) { sa2v_optscreen_input(d, SA2V_OS_CIRCLE); go_to(d, 0); sa2v_optscreen_input(d, SA2V_OS_RIGHT); }
    if (shot == 4) { sa2v_optscreen_input(d, SA2V_OS_LEFT); go_to(d, find_row(d, "@restore")); }
    if (shot == 5) { sa2v_optscreen_input(d, SA2V_OS_CROSS); }
    if (shot == 6) { const sa2v_options_t keep = d->o; sa2v_optscreen_init(d, &keep); go_to(d, find_row(d, "Credits")); sa2v_optscreen_input(d, SA2V_OS_CROSS); }   /* staff roll */
    if (shot == 7) { for (int i = 0; i < 6; i++) sa2v_optscreen_input(d, SA2V_OS_DOWN); }
    sa2v_optscreen_draw(d, c);
}
static void test_pack(const char *out) {
    const char *why = NULL;
    size_t n; unsigned char *b = make_pack(&n);
    sa2v_optpack *p = sa2v_optpack_from_memory(b, n, &why);
    CHECK(p && sa2v_optpack_has_font(p) && sa2v_optpack_size(p) == n);
    if (p) {
        CHECK(sa2v_optpack_text_w(p, "AB", 24) == 24 && sa2v_optpack_text_w(p, "AB", 48) == 48 && sa2v_optpack_text_w(p, "", 24) == 0);
        sa2v_optimg im; CHECK(sa2v_optpack_image(p, "msgbox", &im) && im.w == 16 && im.h == 8 && !sa2v_optpack_image(p, "font", &im) && !sa2v_optpack_image(p, "nope", &im));
        int x0, y0, x1, y1; CHECK(sa2v_optpack_bounds(p, "msgbox", &x0, &y0, &x1, &y1) && x0 == 0 && y1 == 8 && !sa2v_optpack_bounds(p, "nope", &x0, &y0, &x1, &y1));
        /* guard-band checks: text and blits partly or fully outside the canvas must not write outside it */
        const int W = 64, H = 40, G = 4, ST = W + 2 * G;
        uint32_t *buf = malloc(sizeof(uint32_t) * ST * (H + 2 * G));
        for (int i = 0; i < ST * (H + 2 * G); i++) buf[i] = 0x12345678u;
        sa2v_canvas c = { buf + G * ST + G, W, H, ST };
        sa2v_optpack_text(&c, p, -30, -10, "Hello world", 30, 0xFFFFFFFFu);
        sa2v_optpack_text(&c, p, 40, 25, "Hello world", 40, 0xFF0000FFu);
        sa2v_optpack_text(&c, p, 10, 10, "\x01\xFFz", 0, 0xFFFFFFFFu);
        CHECK(sa2v_optpack_blit(&c, p, "msgbox", -20, -10, 100, 60, 0xFFFFFFFFu) == 0);
        CHECK(sa2v_optpack_blit(&c, p, "msgbox", 500, 500, 100, 60, 0xFFFFFFFFu) == 0 && sa2v_optpack_blit(&c, p, "nope", 0, 0, 5, 5, 0) == -1);
        CHECK(sa2v_optpack_blit(&c, p, "msgbox", 2, 2, 0, 5, 0xFFFFFFFFu) == 0);
        int bad = 0;
        for (int y = 0; y < H + 2 * G; y++) for (int x = 0; x < ST; x++)
            if (!(y >= G && y < G + H && x >= G && x < G + W) && buf[y * ST + x] != 0x12345678u) bad++;
        CHECK(bad == 0);
        free(buf);
        sa2v_optpack_free(p);
    }
    /* rejected files: truncated, bad magic, bad version, bad count, blob outside the file, size mismatch, missing font = images only */
    for (size_t cut = 0; cut < n; cut += (cut < 200 ? 7 : 9973)) CHECK(sa2v_optpack_from_memory(b, cut, &why) == NULL);
    CHECK(sa2v_optpack_from_memory(b, n - 1, &why) == NULL && why);
    { unsigned char *m = malloc(n); memcpy(m, b, n); m[0] ^= 1; CHECK(!sa2v_optpack_from_memory(m, n, &why) && !strcmp(why, "bad magic")); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); m[4] = 2; CHECK(!sa2v_optpack_from_memory(m, n, &why) && !strcmp(why, "bad version")); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); m[8] = 0; CHECK(!sa2v_optpack_from_memory(m, n, NULL)); m[8] = 65; CHECK(!sa2v_optpack_from_memory(m, n, NULL)); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); w32(m + 16 + 24, (unsigned)n - 10); CHECK(!sa2v_optpack_from_memory(m, n, &why) && !strcmp(why, "blob outside file")); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); w16(m + 16 + 16, 500); CHECK(!sa2v_optpack_from_memory(m, n, &why) && !strcmp(why, "A8 size mismatch")); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); w32(m + 16 + 32 + 20, 9); CHECK(!sa2v_optpack_from_memory(m, n, NULL)); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); w32(m + 12, (unsigned)n + 1); CHECK(!sa2v_optpack_from_memory(m, n, NULL)); free(m); }
    { unsigned char *m = malloc(n); memcpy(m, b, n); m[16 + 96 + 504 * 120] = 30; m[16 + 96 + 504 * 120 + 1] = 5;   /* ink left > right: font dropped, images kept */
      sa2v_optpack *q = sa2v_optpack_from_memory(m, n, NULL); CHECK(q && !sa2v_optpack_has_font(q)); sa2v_optpack_free(q); free(m); }
    CHECK(sa2v_optpack_load("build/does_not_exist.pak", &why) == NULL);
    /* file round trip + truncated file on disk */
    {
        const char *pf = "build/test_optpack.pak";
        FILE *f = fopen(pf, "wb"); fwrite(b, 1, n, f); fclose(f);
        sa2v_optpack *q = sa2v_optpack_load(pf, &why); CHECK(q && sa2v_optpack_has_font(q)); sa2v_optpack_free(q);
        f = fopen(pf, "wb"); fwrite(b, 1, n / 2, f); fclose(f);
        CHECK(sa2v_optpack_load(pf, &why) == NULL && !sa2v_optscreen_use_pack(pf));
        f = fopen(pf, "wb"); fwrite("junk", 1, 4, f); fclose(f);
        CHECK(sa2v_optpack_load(pf, &why) == NULL);
    }
    /* the screen: a bad pack path draws exactly the fallback; a pack changes the picture and stays inside the canvas */
    {
        const int W = 960, H = 544;
        uint32_t *a = malloc(sizeof(uint32_t) * W * H), *bb = malloc(sizeof(uint32_t) * W * H);
        sa2v_canvas ca = { a, W, H, W }, cb = { bb, W, H, W };
        sa2v_options_t def; sa2v_options_defaults(&def, SA2V_MODE_MODERN);
        for (int shot = 0; shot < 6; shot += 5) {   /* the plain page and the confirm window */
            sa2v_optscreen d1, d2; sa2v_optscreen_init(&d1, &def); sa2v_optscreen_init(&d2, &def);
            sa2v_optscreen_free_pack();
            for (int k = 1; k <= shot; k += 4) { render_shot(&d1, &ca, k); render_shot(&d2, &cb, k); }
            if (shot == 5) { open_cat(&d1, "Graphics"); open_cat(&d2, "Graphics"); render_shot(&d1, &ca, 5); render_shot(&d2, &cb, 5); }
            sa2v_optscreen_draw(&d1, &ca);
            CHECK(sa2v_optscreen_use_pack("build/does_not_exist.pak") == 0);
            sa2v_optscreen_draw(&d2, &cb);
            CHECK(!memcmp(a, bb, sizeof(uint32_t) * W * H));
            sa2v_optscreen_set_pack(p = sa2v_optpack_from_memory(b, n, NULL));
            sa2v_optscreen_draw(&d2, &cb);
            CHECK(memcmp(a, bb, sizeof(uint32_t) * W * H) != 0);
            sa2v_optscreen_set_pack(NULL); sa2v_optpack_free(p);
            sa2v_optscreen_draw(&d2, &cb);
            CHECK(!memcmp(a, bb, sizeof(uint32_t) * W * H));
        }
        /* the real baked pack (build/optpack/optscreen.pak, game-derived, never in git): pack vs fallback renders */
        const char *real = getenv("SA2V_OPTPACK");
        if (real && *real) {
            CHECK(sa2v_optscreen_use_pack(real) == 1);
            sa2v_optscreen d; sa2v_optscreen_init(&d, &def);
            for (int shot = 0; shot < 8; shot++) {
                render_shot(&d, &ca, shot);
                if (out) { char pp[512]; snprintf(pp, sizeof pp, "%s/optscreen_pack_%d.png", out, shot); CHECK(write_png(pp, &ca) == 0); printf("wrote %s\n", pp); }
            }
            /* incremental redraw vs full redraw after every input over all pages (tests/optinc_common.h) */
            {
                const long steps = getenv("SA2V_OPTINC_STEPS") ? atol(getenv("SA2V_OPTINC_STEPS")) : 600;
                uint32_t *pa = calloc((size_t)W * H, 4), *pb = calloc((size_t)W * H, 4);
                sa2v_canvas ia = { pa, W, H, W }, ib = { pb, W, H, W };
                optinc_stats ss, sr; memset(&ss, 0, sizeof ss); memset(&sr, 0, sizeof sr);
                optinc_scripted(&ia, &ib, &ss); optinc_report("optscreen incremental scripted", &ss);
                optinc_random(&ia, &ib, &sr, steps, 777u, 12); optinc_report("optscreen incremental random", &sr);
                CHECK(ss.diff_px == 0 && sr.diff_px == 0);
                CHECK(ss.inc_draws > 100 && sr.inc_draws > 100);   /* the incremental path was really exercised */
                free(pa); free(pb); free(ss.t_inc); free(ss.t_full); free(sr.t_inc); free(sr.t_full);
            }
            sa2v_optscreen_free_pack();
        }
        free(a); free(bb);
    }
    free(b);
}

static int ntb_lines, ntb_ok;
static void ntb_log(const char *l) { ntb_lines++; if (strstr(l, "options: unknown key ignored:") && strstr(l, "new_tricks_ball=1")) ntb_ok++; }
int main(int argc, char **argv) {
    sa2v_options_t def; sa2v_options_defaults(&def, SA2V_MODE_MODERN);
    sa2v_optscreen s; sa2v_optscreen_init(&s, &def);
    CHECK(sa2v_opt_count < SA2V_OPT_MAX);

    /* top menu: Test Cheats is hidden by default until L+R+SELECT (SA2V_OS_CHEAT_COMBO) unlocks it (Jast 2026-12-22) */
    static const char *top_hidden[] = { "mode", "Graphics", "Gameplay", "Interface", "Enhancements", "Audio", "Chao World", "Credits", "@restore" };
    CHECK(s.page == SA2V_OS_PAGE_TOP && s.nrows == 9);
    for (int i = 0; i < 9 && i < s.nrows; i++) { const char *k; sa2v_optscreen_row_key(&s, i, &k); CHECK(!strcmp(k, top_hidden[i])); }
    CHECK(!strcmp(sa2v_optscreen_row_label(&s, 0), "Game Version"));
    CHECK(!strcmp(sa2v_optscreen_row_value(&s, 0), "SA2B-Vita"));
    /* secret combo reveals Test Cheats and jumps highlight onto it */
    sa2v_optscreen_input(&s, SA2V_OS_CHEAT_COMBO);
    static const char *top[] = { "mode", "Graphics", "Gameplay", "Interface", "Enhancements", "Audio", "Chao World", "Test Cheats", "Credits", "@restore" };
    CHECK(s.page == SA2V_OS_PAGE_TOP && s.nrows == 10 && s.cheats_unlocked == 1 && s.sel == 7 && s.sound == SA2V_OS_SND_SELECT);
    for (int i = 0; i < 10 && i < s.nrows; i++) { const char *k; sa2v_optscreen_row_key(&s, i, &k); CHECK(!strcmp(k, top[i])); }
    /* re-entering combo hides Test Cheats again cleanly */
    sa2v_optscreen_input(&s, SA2V_OS_CHEAT_COMBO);
    CHECK(s.page == SA2V_OS_PAGE_TOP && s.nrows == 9 && s.cheats_unlocked == 0 && s.sound == SA2V_OS_SND_BACK);
    /* unlocking from inside a subpage jumps straight to Top with Test Cheats highlighted */
    s.sel = 1; sa2v_optscreen_input(&s, SA2V_OS_CROSS);   /* enter Graphics */
    CHECK(s.page == SA2V_OS_PAGE_GRAPHICS);
    sa2v_optscreen_input(&s, SA2V_OS_CHEAT_COMBO);
    CHECK(s.page == SA2V_OS_PAGE_TOP && s.nrows == 10 && s.cheats_unlocked == 1 && s.sel == 7 && s.sound == SA2V_OS_SND_SELECT);
    /* verify all 6 Test Cheats default to OFF (0) across all 3 modes */
    for (int m = 0; m < SA2V_MODE_COUNT; m++) {
        sa2v_options_t dm; sa2v_options_defaults(&dm, m);
        CHECK(!dm.cheat_unlock_all && !dm.cheat_shop_open && !dm.cheat_shop_free && !dm.emerald_force && !dm.cheat_emeralds && !dm.cheat_emblems);
    }

    /* every option row sits in its category, in the user's order */
    static const struct { const char *cat, *key; } where[] = {
        { "Graphics", "gfx_profile" }, { "Graphics", "frame_rate" }, { "Gameplay", "chao_spindash" }, { "Gameplay", "light_dash_tri" }, { "Gameplay", "modern_grind" }, { "Gameplay", "no_low_bounce" }, { "Gameplay", "homing_teleport" }, { "Gameplay", "snap_col" }, { "Gameplay", "Somersault Colour" }, { "Gameplay", "Ancient Light Colour" }, { "Gameplay", "Homing Reticle" }, { "Gameplay", "grind_input_fix" }, { "Gameplay", "wall_smooth" }, { "Gameplay", "super_music" }, { "Gameplay", "dc_board_anims" }, { "Gameplay", "new_tricks" }, { "Gameplay", "better_rail" }, { "Gameplay", "drop_dash" }, { "Gameplay", "afterimages" }, { "Gameplay", "mech_walker_physics" }, { "Gameplay", "metal_less_slide" }, { "Gameplay", "infinite_lives" }, { "Test Cheats", "cheat_unlock_all" }, { "Test Cheats", "cheat_shop_open" }, { "Test Cheats", "cheat_shop_free" }, { "Test Cheats", "emerald_force" }, { "Test Cheats", "cheat_emeralds" }, { "Test Cheats", "cheat_emblems" }, { "Interface", "no_dlc" }, { "Interface", "show_arank" }, { "Interface", "hide_loading" }, { "Interface", "dc_life_icons" }, { "Interface", "dc_item_boxes" }, { "Interface", "dc_hud_icons" }, { "Interface", "dc_kart_icons" }, { "Interface", "dc_press_start" }, { "Interface", "dc_options_icons" }, { "Interface", "dc_file_select" }, { "Interface", "blue_bar" }, { "Interface", "better_radar" },
        { "Chao World", "chao_race_prize" }, { "Chao World", "chao_karate_prize" }, { "Chao World", "chao_lose_prize" }, { "Chao World", "chao_prize_preview" }, { "Chao World", "chao_drive_power" }, { "Chao World", "chao_drive_lucky" }, { "Chao World", "chao_drive_magnet" }, { "Chao World", "chao_immortal" }, { "Chao World", "chao_hud" },
        { "Enhancements", "emblem_shop" }, { "Enhancements", "jp_story" }, { "Enhancements", "cutscene_fix" }, { "Enhancements", "eng_subfix" }, { "Enhancements", "movie_subtitles" }, { "Enhancements", "stage_fix" }, { "Enhancements", "fast_load" },
    };
    for (unsigned i = 0; i < sizeof where / sizeof where[0]; i++) {
        CHECK(open_cat(&s, where[i].cat) > 0);
        CHECK(find_row(&s, where[i].key) >= 0);
        if (i && !strcmp(where[i].cat, where[i - 1].cat)) CHECK(find_row(&s, where[i].key) == find_row(&s, where[i - 1].key) + 1);
    }
    {   /* Somersault Colour sub-page (Jast 2026-12-08): a colour per character, Circle returns to Gameplay on the same row; every Gameplay row fits */
        CHECK(open_cat(&s, "Gameplay") > 0);
        CHECK(s.nrows < SA2V_OS_MAX_ROWS && find_row(&s, "infinite_lives") >= 0);
        const int sr = find_row(&s, "Somersault Colour");
        CHECK(sr >= 0);
        go_to(&s, sr); sa2v_optscreen_input(&s, SA2V_OS_CROSS);
        CHECK(s.page == SA2V_OS_PAGE_SOMERSAULT && s.nrows == 4 && !strcmp(sa2v_optscreen_page_name(s.page), "SOMERSAULT COLOUR"));
        CHECK(find_row(&s, "som_col_sonic") == 0 && find_row(&s, "som_col_shadow") == 1 && find_row(&s, "som_col_amy") == 2 && find_row(&s, "som_col_metal") == 3);
        static const char *const names[8] = { "Default", "Blue", "Yellow", "Pink", "Dark Purple", "Green", "Light Blue", "Orange" };
        go_to(&s, 3);
        for (int i = 0; i < 8; i++) { CHECK(s.o.som_col_metal == i && !strcmp(sa2v_optscreen_row_value(&s, 3), names[i])); sa2v_optscreen_input(&s, SA2V_OS_RIGHT); }
        CHECK(s.o.som_col_metal == 0 && s.o.som_col_sonic == 0);
        sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);
        CHECK(s.page == SA2V_OS_PAGE_GAMEPLAY && s.sel == sr);
        sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);
    }
    {   /* Ancient Light Colour sub-page (Jast 2026-12-22): built like Somersault Colour */
        CHECK(open_cat(&s, "Gameplay") > 0);
        CHECK(s.nrows < SA2V_OS_MAX_ROWS);
        const int ar = find_row(&s, "Ancient Light Colour");
        CHECK(ar >= 0);
        go_to(&s, ar); sa2v_optscreen_input(&s, SA2V_OS_CROSS);
        CHECK(s.page == SA2V_OS_PAGE_ALIGHT && s.nrows == 4 && !strcmp(sa2v_optscreen_page_name(s.page), "ANCIENT LIGHT COLOUR"));
        CHECK(find_row(&s, "alc_col_sonic") == 0 && find_row(&s, "alc_col_shadow") == 1 && find_row(&s, "alc_col_amy") == 2 && find_row(&s, "alc_col_metal") == 3);
        static const char *const names[9] = { "Default", "Blue", "Red", "Pink", "Purple", "Yellow", "Green", "Orange", "Stock" };
        go_to(&s, 1);
        for (int i = 0; i < 9; i++) { CHECK(s.o.alc_col_shadow == i && !strcmp(sa2v_optscreen_row_value(&s, 1), names[i])); sa2v_optscreen_input(&s, SA2V_OS_RIGHT); }
        CHECK(s.o.alc_col_shadow == 0 && s.o.alc_col_sonic == 0);
        sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);
        CHECK(s.page == SA2V_OS_PAGE_GAMEPLAY && s.sel == ar);
        sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);
    }
    {   /* Homing Reticle sub-page (Jast 2026-12-04): on/off + a colour per character, Circle returns to Gameplay on the same row */
        CHECK(open_cat(&s, "Gameplay") > 0);
        const int hr = find_row(&s, "Homing Reticle");
        CHECK(hr >= 0);
        go_to(&s, hr); sa2v_optscreen_input(&s, SA2V_OS_CROSS);
        CHECK(s.page == SA2V_OS_PAGE_HOMING && s.nrows == 6);
        CHECK(find_row(&s, "homing_reticle") == 0 && find_row(&s, "ret_sound") == 1 && find_row(&s, "ret_col_sonic") == 2 && find_row(&s, "ret_col_metal") == 5);
        CHECK(!strcmp(sa2v_optscreen_row_value(&s, 1), "On"));
        go_to(&s, 3); CHECK(!strcmp(sa2v_optscreen_row_value(&s, 3), "Green"));
        sa2v_optscreen_input(&s, SA2V_OS_CROSS); CHECK(!strcmp(sa2v_optscreen_row_value(&s, 3), "Red"));
        for (int k = 0; k < 6; k++) sa2v_optscreen_input(&s, SA2V_OS_CROSS);   /* wraps back to Green (the later custom-count checks expect defaults) */
        CHECK(!strcmp(sa2v_optscreen_row_value(&s, 3), "Green"));
        sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);
        CHECK(s.page == SA2V_OS_PAGE_GAMEPLAY && s.sel == hr);
        CHECK(open_cat(&s, "Enhancements") > 0);
    }
    CHECK(!strcmp(sa2v_optscreen_page_name(s.page), "ENHANCEMENTS"));
    sa2v_optscreen_input(&s, SA2V_OS_CIRCLE);   /* back to the top menu, cursor on the category it came from */
    CHECK(s.page == SA2V_OS_PAGE_TOP && s.sel == find_row(&s, "Enhancements") && s.result == 0);


    /* Chao World page (Chao prizes): 8 rows, defaults on in SA2B-Vita and off in the other versions, Credits stays last */
    {
        sa2v_optscreen c; sa2v_optscreen_init(&c, &def);
        CHECK(SA2V_OS_PAGE_ENHANCEMENTS < SA2V_OS_PAGE_CHAO && SA2V_OS_PAGE_CHAO < SA2V_OS_PAGE_CHAOE && SA2V_OS_PAGE_CHAOE < SA2V_OS_PAGE_CHAOX && SA2V_OS_PAGE_CHAOX < SA2V_OS_PAGE_TEST && SA2V_OS_PAGE_TEST < SA2V_OS_PAGE_CREDITS && SA2V_OS_PAGE_CREDITS == SA2V_OS_PAGE_COUNT - 2 && SA2V_OS_PAGE_ALIGHT == SA2V_OS_PAGE_COUNT - 1);   /* Ancient Light last: its title picture is plate_13 */
        CHECK(open_cat(&c, "Chao World") == SA2V_OS_PAGE_CHAO && c.nrows == 11 && !strcmp(sa2v_optscreen_page_name(c.page), "CHAO WORLD"));
        for (int m = 0; m < SA2V_MODE_COUNT; m++) {
            sa2v_options_t o; sa2v_options_defaults(&o, m);
            const int de = m == SA2V_MODE_MODERN;
            CHECK(o.chao_race_prize == de && o.chao_karate_prize == de && o.chao_lose_prize == de && o.chao_prize_preview == de);
            CHECK(o.chao_drive_power == de && o.chao_drive_lucky == de && o.chao_drive_magnet == de && o.chao_hud == de);
            CHECK(o.cx_rename == de && o.cx_tabs == de && o.cx_doctor == de && o.cx_lifespan == de && o.cx_dna == de && o.cx_fruit == de && o.cx_charchao == de && !o.cx_chaosnorm && !o.cx_emotions && !o.cx_fruit_keep && !o.cx_reinc20 && !o.cx_trees && !o.cx_fruit_grow && !o.cx_drives && !o.cx_nohate);
        }
        { sa2v_options_t v; sa2v_options_defaults(&v, SA2V_MODE_VANILLA); sa2v_optscreen b; sa2v_optscreen_init(&b, &v);   /* classic version: no Chao Extras rows */
          CHECK(open_cat(&b, "Chao World") == SA2V_OS_PAGE_CHAO && b.nrows == 9 && find_row(&b, "Easy Codes") < 0 && find_row(&b, "Chao Extras") < 0); }
        CHECK(!strcmp(sa2v_optscreen_row_label(&c, 4), "Chaos Drive Power") && !strcmp(sa2v_optscreen_row_value(&c, 4), "x2"));
        go_to(&c, 4); sa2v_optscreen_input(&c, SA2V_OS_RIGHT); CHECK(c.o.chao_drive_power == 2 && !strcmp(sa2v_optscreen_row_value(&c, 4), "x3"));
        sa2v_optscreen_input(&c, SA2V_OS_RIGHT); CHECK(c.o.chao_drive_power == 0 && !strcmp(sa2v_optscreen_row_value(&c, 4), "Normal"));   /* wraps */
        CHECK(sa2v_options_set(&c.o, "chao_drive_power", "3") == -1 && c.o.chao_drive_power == 0);
        go_to(&c, 0); sa2v_optscreen_input(&c, SA2V_OS_RIGHT); CHECK(c.o.chao_race_prize == 0 && !strcmp(sa2v_optscreen_row_value(&c, 0), "Off"));
    }
    /* Audio sliders (volume controls): defaults per version, "76 %" display, 5 % steps snapping to multiples of 5, limits 0 / 100,
     * persisted through save/load, no row for the hidden cutscene SFX value */
    {
        static const int dm[3][3] = { { 76, 42, 68 }, { 100, 100, 100 }, { 100, 100, 100 } };   /* music, sfx, voice per mode */
        for (int m = 0; m < SA2V_MODE_COUNT; m++) {
            sa2v_options_t o; sa2v_options_defaults(&o, m);
            CHECK(o.music_vol == dm[m][0] && o.sfx_vol == dm[m][1] && o.voice_vol == dm[m][2]);
            CHECK(o.sfx_vol_cut == (m == SA2V_MODE_MODERN ? 75 : 100));
            CHECK(o.unstretched_ark == 1);   /* default on in all three versions */
        }
        sa2v_optscreen a; sa2v_optscreen_init(&a, &def);
        CHECK(open_cat(&a, "Audio") == SA2V_OS_PAGE_AUDIO && a.nrows == 4 && !strcmp(sa2v_optscreen_page_name(a.page), "AUDIO"));
        CHECK(find_row(&a, "sfx_vol_cut") < 0);
        CHECK(!strcmp(sa2v_optscreen_row_value(&a, 0), "76 %") && !strcmp(sa2v_optscreen_row_value(&a, 1), "42 %") && !strcmp(sa2v_optscreen_row_value(&a, 2), "68 %"));
        sa2v_optscreen_input(&a, SA2V_OS_RIGHT);            /* 76 -> 80 */
        CHECK(a.o.music_vol == 80 && !strcmp(sa2v_optscreen_row_value(&a, 0), "80 %") && a.sound == SA2V_OS_SND_CHANGE);
        sa2v_optscreen_input(&a, SA2V_OS_LEFT); sa2v_optscreen_input(&a, SA2V_OS_LEFT);   /* 80 -> 75 -> 70 */
        CHECK(a.o.music_vol == 70);
        sa2v_optscreen_input(&a, SA2V_OS_DOWN); sa2v_optscreen_input(&a, SA2V_OS_LEFT);   /* sfx 42 -> 40 */
        CHECK(a.o.sfx_vol == 40);
        for (int i = 0; i < 30; i++) sa2v_optscreen_input(&a, SA2V_OS_LEFT);
        CHECK(a.o.sfx_vol == 0 && a.sound == SA2V_OS_SND_BACK && !strcmp(sa2v_optscreen_row_value(&a, 1), "0 %"));   /* stops at 0, no wrap */
        sa2v_optscreen_input(&a, SA2V_OS_DOWN);
        for (int i = 0; i < 30; i++) sa2v_optscreen_input(&a, SA2V_OS_RIGHT);
        CHECK(a.o.voice_vol == 100);
        sa2v_optscreen_input(&a, SA2V_OS_RIGHT); CHECK(a.o.voice_vol == 100);               /* stops at 100 */
        char text[8192]; CHECK(sa2v_options_format(&a.o, text, sizeof text) > 0);
        sa2v_options_t back; sa2v_options_defaults(&back, SA2V_MODE_MODERN);
        CHECK(sa2v_options_parse_text(&back, text, NULL) > 0 && back.music_vol == 70 && back.sfx_vol == 0 && back.voice_vol == 100);
        CHECK(sa2v_options_set(&back, "sa2.music_vol", "55") == 1 && sa2v_options_set(&back, "music_vol", "101") == -1);
        sa2v_optscreen_input(&a, SA2V_OS_TRIANGLE); sa2v_optscreen_input(&a, SA2V_OS_LEFT); sa2v_optscreen_input(&a, SA2V_OS_CROSS);   /* restore: Yes */
        CHECK(a.o.music_vol == 76 && a.o.sfx_vol == 42 && a.o.voice_vol == 68);
    }

    /* Version defaults are reversible; explicit choices survive a format-2 save/load. */
    {
        sa2v_options_t o;
        for (int m = 0; m < SA2V_MODE_COUNT; m++) {
            sa2v_options_defaults(&o, m);
            CHECK(o.boss_select == (m == SA2V_MODE_MODERN));
            CHECK(o.hide_loading == (m == SA2V_MODE_MODERN ? 2 : m == SA2V_MODE_SA2 ? 1 : 0));   /* Hybrid in Definitive, On in SA2 (pt28 U6), Off in Battle */
        }
        sa2v_options_defaults(&o, SA2V_MODE_MODERN);
        CHECK(sa2v_options_parse_text(&o, "version=2\nmode=modern\nboss_select=0\n", NULL) > 0 && o.boss_select == 1);
        CHECK(sa2v_options_set(&o, "boss_select", "0") == 1);
        CHECK(sa2v_options_set(&o, "hide_loading", "1") == 1);
        char text[8192]; CHECK(sa2v_options_format(&o, text, sizeof text) > 0);
        sa2v_options_t loaded; sa2v_options_defaults(&loaded, SA2V_MODE_MODERN);
        CHECK(sa2v_options_parse_text(&loaded, text, NULL) > 0);
        CHECK(loaded.boss_select == 0 && loaded.hide_loading == 1);
        CHECK(sa2v_options_set(&loaded, "mode", "sa2") == 1 && loaded.boss_select == 0 && loaded.hide_loading == 1);
        CHECK(sa2v_options_set(&loaded, "hide_loading", "0") == 1);
        CHECK(sa2v_options_set(&loaded, "mode", "modern") == 1 && loaded.boss_select == 0 && loaded.hide_loading == 1);
        sa2v_options_reset_version(&loaded);
        CHECK(loaded.boss_select == 1 && loaded.hide_loading == 2);
        CHECK(sa2v_options_set(&loaded, "mode", "sa2") == 1 && loaded.hide_loading == 0);
    }

    /* fast_load: OFF by default in every version (user, 2026-10-27); Cross and Right both change; wraps */
    {
        const int rf = find_option(&s, "fast_load");
        CHECK(rf >= 0 && s.o.fast_load == 0 && !strcmp(sa2v_optscreen_row_value(&s, rf), "Off"));
        for (int m = 0; m < SA2V_MODE_COUNT; m++) { sa2v_options_t o; sa2v_options_defaults(&o, m); CHECK(o.fast_load == 0); }
        go_to(&s, rf); sa2v_optscreen_input(&s, SA2V_OS_CROSS);
        CHECK(s.o.fast_load == 1 && !strcmp(sa2v_optscreen_row_value(&s, rf), "On") && s.sound == SA2V_OS_SND_CHANGE);
        sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
        CHECK(s.o.fast_load == 0);
        CHECK(sa2v_options_set(&s.o, "fast_load", "2") == -1 && s.o.fast_load == 0);
    }
    /* draw_dist: the row is gone (pt28 U8); the key still parses and derive forces the game's own distance; the level mapping of sa2v_drawdist.c stays */
    {
        CHECK(find_option(&s, "draw_dist") < 0 && find_option(&s, "shadows") < 0);
        for (int m = 0; m < SA2V_MODE_COUNT; m++) { sa2v_options_t o; sa2v_options_defaults(&o, m); CHECK(o.draw_dist == 0 && o.shadows == 2); }
        sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN);
        CHECK(sa2v_options_set(&o, "draw_dist", "2") == 1 && sa2v_options_set(&o, "shadows", "0") == 1 && o.draw_dist == 2 && o.shadows == 0);
        sa2v_options_derive(&o); CHECK(o.draw_dist == 0 && o.shadows == 2);
        CHECK(sa2v_options_set(&o, "draw_dist", "3") == -1);
        CHECK(sa2v_draw_dist_units(0) == 0 && sa2v_draw_dist_units(1) == 2000 && sa2v_draw_dist_units(2) == 1500 && sa2v_draw_dist_units(3) == 0);
    }
    /* Hide Loading Screen (Hybrid, 2026-11-13): Definitive default 2 (Hybrid). A format-2 file with the custom modern.hide_loading=0
     * (Jast's card, evidence/playtest-1113e/ig-A/options.before.cfg) is Off; a plain hide_loading=0 line in a format-2 file is only a
     * mirror and stays Hybrid (pt13/opt-hl0.cfg). The boot-log helper names the custom with its default. */
    {
        sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN); CHECK(o.hide_loading == 2);
        char cb[256];
        CHECK(sa2v_options_format_customs(&o, cb, sizeof cb) == 0 && cb[0] == 0);
        sa2v_options_defaults(&o, SA2V_MODE_MODERN);
        sa2v_options_parse_text(&o, "version=2\nmode=modern\nhide_loading=0\nfast_load=0\n", NULL);
        CHECK(o.hide_loading == 2 && !sa2v_options_is_custom(&o, "hide_loading"));
        sa2v_options_defaults(&o, SA2V_MODE_MODERN);
        sa2v_options_parse_text(&o, "version=2\nmode=modern\nhide_loading=0\nmodern.hide_loading=0\nmodern.fast_load=1\n", NULL);
        CHECK(o.hide_loading == 0 && sa2v_options_is_custom(&o, "hide_loading"));
        CHECK(sa2v_options_format_customs(&o, cb, sizeof cb) == 2);
        CHECK(strstr(cb, "hide_loading=0 (default 2)") != NULL && strstr(cb, "fast_load=1 (default 0)") != NULL);
        char small[24];
        CHECK(sa2v_options_format_customs(&o, small, sizeof small) == 2 && strlen(small) < sizeof small && strstr(small, "...") != NULL);
        CHECK(sa2v_options_set(&o, "hide_loading", "2") == 1 && !sa2v_options_is_custom(&o, "hide_loading"));   /* back to Hybrid: custom dropped */
        CHECK(sa2v_options_format_customs(&o, cb, sizeof cb) == 1 && !strstr(cb, "hide_loading"));
        const int rh = find_option(&s, "hide_loading");
        CHECK(rh >= 0 && !strcmp(sa2v_optscreen_row_label(&s, rh), "Hide Loading Screen"));
    }
    /* Light Dash on Triangle: on in Definitive only; classic versions keep the original controls unless the player opts in */
    {
        sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN); CHECK(o.light_dash_tri == 1);
        sa2v_options_defaults(&o, SA2V_MODE_VANILLA); CHECK(o.light_dash_tri == 0);
        sa2v_options_defaults(&o, SA2V_MODE_SA2); CHECK(o.light_dash_tri == 0);
        CHECK(sa2v_options_set(&o, "light_dash_tri", "1") == 1 && o.light_dash_tri == 1 && sa2v_options_is_custom(&o, "light_dash_tri"));
        const int rl = find_option(&s, "light_dash_tri");
        CHECK(rl >= 0 && !strcmp(sa2v_optscreen_row_label(&s, rl), "Light Dash on Triangle") && !strcmp(sa2v_optscreen_row_value(&s, rl), "On"));
    }
    /* Reworked Afterimages (GameBanana 331030): On in SA2B-Vita only, Off in Battle and SA2; a GAME SETTINGS (Gameplay) row; an options.cfg
     * from before the option existed loads fine and takes the version's default; the key round-trips in the <mode>. form */
    {
        sa2v_options_t o, back; static char text[16384];
        sa2v_options_defaults(&o, SA2V_MODE_MODERN); CHECK(o.afterimages == 1);
        sa2v_options_defaults(&o, SA2V_MODE_VANILLA); CHECK(o.afterimages == 0);
        sa2v_options_defaults(&o, SA2V_MODE_SA2); CHECK(o.afterimages == 0);
        const int ra = find_option(&s, "afterimages");
        CHECK(ra >= 0 && !strcmp(sa2v_optscreen_row_label(&s, ra), "Reworked Afterimages") && !strcmp(sa2v_optscreen_row_value(&s, ra), "On"));
        sa2v_options_defaults(&o, SA2V_MODE_VANILLA);
        CHECK(sa2v_options_set(&o, "afterimages", "1") == 1 && o.afterimages == 1 && sa2v_options_is_custom(&o, "afterimages"));
        CHECK(sa2v_options_format(&o, text, sizeof text) > 0 && strstr(text, "vanilla.afterimages=1"));
        sa2v_options_defaults(&back, SA2V_MODE_MODERN); back.afterimages = 0;
        sa2v_options_parse_text(&back, "version=2\nmode=modern\nmodern.afterimages=0\n", NULL); CHECK(back.mode == SA2V_MODE_MODERN && back.afterimages == 0);
        sa2v_options_defaults(&back, SA2V_MODE_MODERN);
        sa2v_options_parse_text(&back, "version=2\nmode=modern\nmodern.new_tricks=1\n", NULL); CHECK(back.mode == SA2V_MODE_MODERN && back.afterimages == 1 && back.new_tricks == 1);   /* old file: default stays */
        sa2v_options_defaults(&back, SA2V_MODE_VANILLA);
        sa2v_options_parse_text(&back, "version=2\nmode=vanilla\nvanilla.hide_loading=0\n", NULL); CHECK(back.mode == SA2V_MODE_VANILLA && back.afterimages == 0);
    }
    /* Better Rail Switching (4 values): Off in every version; Mania Drop Dash: On in Definitive only (Circle, ctl-voice 2026-11-27); rows on the Gameplay page, saved and loaded (sa2v_nmtoggles.c) */
    {
        sa2v_options_t o, back; static char text[16384];
        for (int m = 0; m < SA2V_MODE_COUNT; m++) { sa2v_options_defaults(&o, m); CHECK(o.better_rail == 0 && o.drop_dash == (m == SA2V_MODE_MODERN)); }
        sa2v_options_defaults(&o, SA2V_MODE_MODERN);
        CHECK(sa2v_options_set(&o, "better_rail", "3") == 1 && o.better_rail == 3 && sa2v_options_set(&o, "drop_dash", "0") == 1 && o.drop_dash == 0);
        CHECK(sa2v_options_set(&o, "better_rail", "4") != 1 || o.better_rail <= 3);                       /* out of range: not accepted as is */
        sa2v_options_set(&o, "better_rail", "3");
        CHECK(sa2v_options_format(&o, text, sizeof text) > 0 && strstr(text, "modern.better_rail=3") && strstr(text, "modern.drop_dash=0"));
        sa2v_options_defaults(&back, SA2V_MODE_MODERN); sa2v_options_parse_text(&back, text, NULL);
        CHECK(back.better_rail == 3 && back.drop_dash == 0);
        CHECK(open_cat(&s, "Gameplay") > 0 && find_row(&s, "better_rail") >= 0 && find_row(&s, "drop_dash") >= 0);
        s.o.better_rail = 3; CHECK(!strcmp(sa2v_optscreen_row_value(&s, find_row(&s, "better_rail")), "Bumper only"));
        s.o.better_rail = 1; CHECK(!strcmp(sa2v_optscreen_row_value(&s, find_row(&s, "better_rail")), "Default + Bumper"));
        s.o.better_rail = 0; s.o.drop_dash = 0;
    }
    /* New Tricks: Off by default in every version; the removed SA1 Jump Ball key (new_tricks_ball) in an old options.cfg loads without
     * error (only the "unknown key ignored" log line, in the plain and the <mode>. form) and sets nothing */
    {
        sa2v_options_t o, back; static char text[16384];
        for (int m = 0; m < SA2V_MODE_COUNT; m++) { sa2v_options_defaults(&o, m); CHECK(o.new_tricks == (m == SA2V_MODE_MODERN)); }
        CHECK(find_option(&s, "new_tricks") >= 0 && find_option(&s, "new_tricks_ball") < 0);
        sa2v_options_defaults(&o, SA2V_MODE_VANILLA);
        CHECK(sa2v_options_set(&o, "new_tricks", "1") == 1 && o.new_tricks == 1 && sa2v_options_set(&o, "new_tricks_ball", "1") == 0);
        CHECK(sa2v_options_format(&o, text, sizeof text) > 0 && strstr(text, "vanilla.new_tricks=1") && !strstr(text, "new_tricks_ball"));
        static const char *const old[] = { "version=2\nmode=modern\nmodern.new_tricks_ball=1\nmodern.new_tricks=1\n", "mode=modern\nnew_tricks_ball=1\n" };
        for (int i = 0; i < 2; i++) {
            sa2v_options_defaults(&back, SA2V_MODE_MODERN);
            ntb_lines = 0; ntb_ok = 0;
            sa2v_options_parse_text(&back, old[i], ntb_log);
            CHECK(ntb_ok == 1 && ntb_lines == 1 && back.mode == SA2V_MODE_MODERN && back.new_tricks == 1);
        }
    }
    /* navigation wraps inside a page */
    go_to(&s, 0); sa2v_optscreen_input(&s, SA2V_OS_UP); CHECK(s.sel == s.nrows - 1);
    sa2v_optscreen_input(&s, SA2V_OS_DOWN); CHECK(s.sel == 0 && s.sound == SA2V_OS_SND_MOVE);

    /* pt28 U3-U5: Super Forms, Character Select and Boss Select follow the reward UI switch (no rows), Trophies are always on */
    for (int k = 0; k < 4; k++) {
        static const char *const gone[] = { "charsel", "boss_select", "super_forms", "trophies" };
        CHECK(find_option(&s, gone[k]) < 0);
    }
    {
        sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN); o.emblem_shop = 0; o.trophies = 0; sa2v_options_derive(&o);
        CHECK(o.charsel == 0 && o.boss_select == 0 && o.super_forms == 0 && o.trophies == 1 && o.skins == 0 && o.skin_menu == 0 && o.xchar_upgrades == 0 && o.metal_moves == 0);
        sa2v_options_defaults(&o, SA2V_MODE_MODERN); sa2v_options_derive(&o);
        CHECK(o.charsel == 1 && o.boss_select == 1 && o.super_forms == 1 && o.trophies == 1 && o.skins == 1 && o.skin_menu == 1 && o.xchar_upgrades == 1 && o.metal_moves == 1);
        sa2v_options_defaults(&o, SA2V_MODE_VANILLA); sa2v_options_derive(&o);
        CHECK(o.charsel == 0 && o.boss_select == 0 && o.super_forms == 0 && o.trophies == 1 && o.infinite_lives == 0);
        sa2v_options_defaults(&o, SA2V_MODE_MODERN); CHECK(o.infinite_lives == 1);   /* U4: on by default in Definitive only */
        sa2v_options_defaults(&o, SA2V_MODE_SA2); CHECK(o.infinite_lives == 0);
    }
    {   /* U3-U8 migration: an old file's pinned values for the removed rows are ignored and dropped (cfgver < 2) */
        const char *old = "version=2\ncfgver=1\nmode=modern\nmodern.charsel=0\nmodern.boss_select=0\nmodern.super_forms=0\nmodern.trophies=0\nmodern.shadows=0\nmodern.draw_dist=2\nmodern.hide_loading=1\n";
        const char *op = "build/test_optscreen_old.cfg";
        FILE *f = fopen(op, "w"); fputs(old, f); fclose(f);
        CHECK(sa2v_options_load(op, NULL) > 0);
        CHECK(sa2v_opt.charsel == 1 && sa2v_opt.boss_select == 1 && sa2v_opt.super_forms == 1 && sa2v_opt.trophies == 1 && sa2v_opt.shadows == 2 && sa2v_opt.draw_dist == 0
              && sa2v_opt.hide_loading == 1 && sa2v_options_custom_count(&sa2v_opt, SA2V_MODE_MODERN) == 1 && sa2v_opt.cfg_version == SA2V_OPT_CFGVER);
    }
    /* show_arank: Off / On, the vehicle for the version-switch customs below (Definitive's custom) */
    const int rc = find_option(&s, "show_arank"); go_to(&s, rc);
    CHECK(!strcmp(sa2v_optscreen_row_value(&s, rc), "On"));
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT); CHECK(s.o.show_arank == 0 && !strcmp(sa2v_optscreen_row_value(&s, rc), "Off"));
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT); CHECK(s.o.show_arank == 1);
    sa2v_optscreen_input(&s, SA2V_OS_LEFT);  CHECK(s.o.show_arank == 0);
    CHECK(sa2v_options_set(&s.o, "show_arank", "2") == -1 && s.o.show_arank == 0);
    CHECK(sa2v_options_is_custom(&s.o, "show_arank") && !sa2v_options_is_custom(&s.o, "skins"));

    /* game versions are reversible presets: Definitive (charsel 2 = a custom) -> Battle -> SA2 -> Definitive gives the
     * custom back; each version has its own customs; skins are kept */
    strcpy(s.o.skin[SA2V_CH_SONIC], "245274-sa2-trial-sonic/Trial Sonic");
    sa2v_optscreen_input(&s, SA2V_OS_CIRCLE); go_to(&s, 0);
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
    CHECK(s.o.mode == SA2V_MODE_VANILLA && s.o.show_arank == 0 && s.o.skins == 0 && s.o.hud_corners == 1 && s.o.ps_buttons == 1);
    CHECK(!strcmp(sa2v_optscreen_row_value(&s, 0), "Sonic Adventure 2: Battle"));
    CHECK(!strcmp(s.o.skin[SA2V_CH_SONIC], "245274-sa2-trial-sonic/Trial Sonic"));
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT); CHECK(s.o.mode == SA2V_MODE_SA2 && !strcmp(sa2v_optscreen_row_value(&s, 0), "Sonic Adventure 2"));
    { const int rs = find_option(&s, "blue_bar"); go_to(&s, rs); sa2v_optscreen_input(&s, SA2V_OS_LEFT); CHECK(s.o.blue_bar == 0); }   /* SA2 custom */
    sa2v_optscreen_input(&s, SA2V_OS_CIRCLE); go_to(&s, 0);
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT);
    CHECK(s.o.mode == SA2V_MODE_MODERN && s.o.show_arank == 0 && s.o.skins == 1 && s.o.blue_bar == 1);   /* Definitive's own again */
    sa2v_optscreen_input(&s, SA2V_OS_LEFT); CHECK(s.o.mode == SA2V_MODE_SA2 && s.o.blue_bar == 0 && s.o.show_arank == 0);
    sa2v_optscreen_input(&s, SA2V_OS_RIGHT); CHECK(s.o.mode == SA2V_MODE_MODERN);
    CHECK(sa2v_options_custom_count(&s.o, SA2V_MODE_MODERN) == 1 && sa2v_options_custom_count(&s.o, SA2V_MODE_SA2) == 1);
    /* setting a value back to the version default drops the custom */
    { sa2v_options_t o = s.o; sa2v_options_set(&o, "show_arank", "1"); CHECK(!sa2v_options_is_custom(&o, "show_arank") && sa2v_options_custom_count(&o, 0) == 0); }

    /* save (format 2) -> load: same effective values, customs per version; plain keys mirror the effective values for
     * older builds and main.c's sa2v_optfile_get_int; prefixed keys are not seen by sa2v_optfile_get_int */
    const char *path = "build/test_optscreen_options.cfg";
    { const int rm = find_option(&s, "fast_load"); go_to(&s, rm); sa2v_optscreen_input(&s, SA2V_OS_RIGHT); CHECK(s.o.fast_load == 1); }
    CHECK(sa2v_options_save(&s.o, path) == 0);
    CHECK(sa2v_options_load(path, NULL) > 0);
    CHECK(sa2v_opt.mode == s.o.mode && sa2v_opt.show_arank == 0 && sa2v_opt.fast_load == 1 && sa2v_opt.blue_bar == 1 && !strcmp(sa2v_opt.skin[SA2V_CH_SONIC], s.o.skin[SA2V_CH_SONIC]));
    CHECK(sa2v_options_custom_count(&sa2v_opt, SA2V_MODE_MODERN) == 2 && sa2v_options_custom_count(&sa2v_opt, SA2V_MODE_SA2) == 1);
    { sa2v_options_t o = sa2v_opt; sa2v_options_set(&o, "mode", "sa2"); CHECK(o.blue_bar == 0 && o.show_arank == 0); }
    int v = -7;
    CHECK(sa2v_optfile_get_int(path, "fast_load", &v) == 1 && v == 1);
    CHECK(sa2v_optfile_get_int(path, "blue_bar", &v) == 1 && v == 1);    /* Definitive's value, not sa2.blue_bar=0 */
    CHECK(sa2v_optfile_get_int(path, "no_such_key", &v) == 0);
    CHECK(sa2v_optfile_get_int("build/does_not_exist.cfg", "skins", &v) == -1);
    {   /* last line wins; spaces allowed; prefix keys do not match */
        const char *p2 = "build/test_optscreen_get.cfg";
        FILE *f = fopen(p2, "w"); fputs("shadows = 2\nshadows_x=5\n shadows=1\n", f); fclose(f);
        CHECK(sa2v_optfile_get_int(p2, "shadows", &v) == 1 && v == 1);
    }
    {   /* a format-1 file (older builds): plain keys become customs only where they differ from the mode default */
        sa2v_options_t o; sa2v_options_defaults(&o, 0);
        CHECK(sa2v_options_parse_text(&o, "mode=modern\ncharsel=1\nskins=0\nshadows=2\nskin.Sonic=a/b\n", NULL) == 5);
        CHECK(o.skins == 0 && o.charsel == 1 && sa2v_options_custom_count(&o, 0) == 1 && sa2v_options_is_custom(&o, "skins"));
        CHECK(!strcmp(o.skin[SA2V_CH_SONIC], "a/b"));
        /* format 2: plain keys are a mirror and skipped; aliases accepted */
        sa2v_options_defaults(&o, 0);
        sa2v_options_parse_text(&o, "version=2\nmode=battle\nskins=1\ndefinitive.skins=0\nbattle.better_radar=1\n", NULL);
        CHECK(o.mode == SA2V_MODE_VANILLA && o.skins == 0 && o.better_radar == 1);
        sa2v_options_set(&o, "mode", "definitive"); CHECK(o.skins == 0 && o.better_radar == 1 && o.charsel == 1);
        CHECK(sa2v_options_set(&o, "nosuch.skins", "1") == 0 && sa2v_options_set(&o, "sa2.skins", "7") == -1);
    }

    /* persist (in-game costume choice): written back to the file that was loaded, customs and other keys kept */
    {
        CHECK(sa2v_options_load(path, NULL) > 0);
        strcpy(sa2v_opt.skin[SA2V_CH_SHADOW], "245339-heroes-shadow/heroesshadowv15/HeroesShadow");
        CHECK(sa2v_options_persist() == 0);
        CHECK(sa2v_options_load(path, NULL) > 0);
        CHECK(!strcmp(sa2v_opt.skin[SA2V_CH_SHADOW], "245339-heroes-shadow/heroesshadowv15/HeroesShadow") && sa2v_opt.show_arank == 0 &&
              sa2v_options_custom_count(&sa2v_opt, SA2V_MODE_SA2) == 1);
        sa2v_options_load(NULL, NULL); CHECK(sa2v_options_persist() == -1);   /* no file read: nothing written */
        CHECK(sa2v_options_load(path, NULL) > 0);
    }

    /* Credits: staff roll from the credits table; scroll clamps; Circle returns to the Credits row */
    {
        sa2v_optscreen t; sa2v_optscreen_init(&t, &def);
        const int rc2 = find_row(&t, "Credits");
        CHECK(rc2 >= 0); go_to(&t, rc2); sa2v_optscreen_input(&t, SA2V_OS_CROSS);
        CHECK(t.page == SA2V_OS_PAGE_CREDITS && t.scroll == 0 && !strcmp(sa2v_optscreen_page_name(t.page), "CREDITS"));
        const char *tx; CHECK(sa2v_optscreen_credit_line(0, &tx) == 0 && tx[0]);   /* starts with a category heading */
        const int n = sa2v_optscreen_credit_lines();
        CHECK(n >= 2 && sa2v_optscreen_credit_line(n, &tx) == -1);
        for (int i = 0; i < n + 5; i++) sa2v_optscreen_input(&t, SA2V_OS_DOWN);
        CHECK(t.scroll == (n > SA2V_OS_CREDIT_VISIBLE ? n - SA2V_OS_CREDIT_VISIBLE : 0));
        for (int i = 0; i < n + 5; i++) sa2v_optscreen_input(&t, SA2V_OS_UP);
        CHECK(t.scroll == 0);
        sa2v_optscreen_input(&t, SA2V_OS_CIRCLE); CHECK(t.page == SA2V_OS_PAGE_TOP && t.sel == rc2 && t.result == 0);
    }

    /* Restore Defaults: confirm window, No keeps, Yes drops this version's customs only */
    sa2v_optscreen t; sa2v_optscreen_init(&t, &sa2v_opt);
    go_to(&t, find_row(&t, "@restore")); sa2v_optscreen_input(&t, SA2V_OS_CROSS);
    CHECK(t.confirm && t.confirm_sel == 1);
    sa2v_optscreen_input(&t, SA2V_OS_CROSS); CHECK(!t.confirm && t.o.show_arank == 0);           /* No */
    sa2v_optscreen_input(&t, SA2V_OS_TRIANGLE); CHECK(t.confirm);
    sa2v_optscreen_input(&t, SA2V_OS_LEFT); CHECK(t.confirm_sel == 0);
    sa2v_optscreen_input(&t, SA2V_OS_CROSS);                                                    /* Yes */
    CHECK(!t.confirm && t.o.show_arank == 1 && t.o.skin_menu == 1 && sa2v_options_custom_count(&t.o, 0) == 0 && sa2v_options_custom_count(&t.o, 2) == 1);
    CHECK(t.result == 0);

    /* START starts from any page, Circle on the top menu exits; no input after a result */
    sa2v_optscreen_init(&t, &def);
    CHECK(sa2v_optscreen_input(&t, SA2V_OS_CROSS) == 0);   /* Cross on Game Version: changes it, does not start */
    CHECK(sa2v_optscreen_input(&t, SA2V_OS_STARTBTN) == SA2V_OS_START);
    sa2v_optscreen_init(&t, &def); open_cat(&t, "Graphics");
    CHECK(sa2v_optscreen_input(&t, SA2V_OS_STARTBTN) == SA2V_OS_START);
    sa2v_optscreen_init(&t, &def);
    CHECK(sa2v_optscreen_input(&t, SA2V_OS_CIRCLE) == SA2V_OS_EXIT);
    CHECK(sa2v_optscreen_input(&t, SA2V_OS_DOWN) == SA2V_OS_EXIT && t.sel == 0);

    /* drawing: full frame, no out-of-bounds writes (ASan), and a guard band around the canvas stays untouched */
    {
        const int W = 960, H = 544, G = 8, ST = W + 2 * G;
        uint32_t *buf = malloc(sizeof(uint32_t) * ST * (H + 2 * G));
        for (int i = 0; i < ST * (H + 2 * G); i++) buf[i] = 0x12345678u;
        sa2v_canvas c = { buf + G * ST + G, W, H, ST };
        sa2v_optscreen d; sa2v_optscreen_init(&d, &def);
        const char *out = argc > 1 ? argv[1] : NULL;
        char p[512];
        for (int shot = 0; shot < 10; shot++) {
            if (shot == 1) { open_cat(&d, "Graphics"); go_to(&d, find_row(&d, "shadows")); sa2v_optscreen_input(&d, SA2V_OS_LEFT); }   /* a custom */
            if (shot == 2) { open_cat(&d, "Enhancements"); go_to(&d, find_row(&d, "charsel")); }
            if (shot == 3) { sa2v_optscreen_input(&d, SA2V_OS_CIRCLE); go_to(&d, 0); sa2v_optscreen_input(&d, SA2V_OS_RIGHT); }      /* Battle */
            if (shot == 4) { sa2v_optscreen_input(&d, SA2V_OS_LEFT); go_to(&d, find_row(&d, "@restore")); }
            if (shot == 5) { sa2v_optscreen_input(&d, SA2V_OS_CROSS); }                                                                /* confirm window */
            if (shot == 6) { sa2v_optscreen_input(&d, SA2V_OS_CIRCLE); open_cat(&d, "Audio"); sa2v_optscreen_input(&d, SA2V_OS_RIGHT); }   /* Audio sliders */
            if (shot == 7) open_cat(&d, "Chao World");    /* 15 rows: prizes and the easy codes */
            if (shot == 8) { go_to(&d, find_row(&d, "Easy Codes")); sa2v_optscreen_input(&d, SA2V_OS_CROSS); CHECK(d.page == SA2V_OS_PAGE_CHAOE && d.nrows == 6); }
            if (shot == 9) { sa2v_optscreen_input(&d, SA2V_OS_CIRCLE); CHECK(d.page == SA2V_OS_PAGE_CHAO && d.sel == find_row(&d, "Easy Codes")); go_to(&d, find_row(&d, "Chao Extras")); sa2v_optscreen_input(&d, SA2V_OS_CROSS); CHECK(d.page == SA2V_OS_PAGE_CHAOX); }
            sa2v_optscreen_draw(&d, &c);
            int bad = 0;
            for (int y = 0; y < H + 2 * G; y++) for (int x = 0; x < ST; x++) {
                const int in = y >= G && y < G + H && x >= G && x < G + W;
                if (!in && buf[y * ST + x] != 0x12345678u) bad++;
            }
            CHECK(bad == 0);
            if (out) { snprintf(p, sizeof p, "%s/optscreen_%d.png", out, shot); CHECK(write_png(p, &c) == 0); printf("wrote %s\n", p); }
        }
        free(buf);
    }
    test_nine();
    test_pack(argc > 1 ? argv[1] : NULL);
    printf("test_optscreen: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
