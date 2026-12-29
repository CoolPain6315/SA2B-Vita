/* test_png_subbyte: sa2v_png_decode on 4-bit palette and 2-bit grey PNGs (Heroes Egg Mobile en_em00 was black: bit depth 4 was rejected).
 * The PNGs are built here with stored (uncompressed) deflate blocks, so no data files are needed. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
int sa2v_png_decode(const uint8_t *s, uint32_t n, uint8_t *dst, uint32_t cap);
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static uint8_t buf[4096]; static uint32_t n;
static void be(uint32_t v) { buf[n++] = v >> 24; buf[n++] = v >> 16; buf[n++] = v >> 8; buf[n++] = v; }
static void chunk(const char *t, const uint8_t *d, uint32_t l) { be(l); memcpy(buf + n, t, 4); n += 4; if (l) memcpy(buf + n, d, l); n += l; be(0); /* CRC not checked */ }
static void png(uint32_t w, uint32_t h, int bd, int ct, const uint8_t *pal, uint32_t np, const uint8_t *raw, uint32_t rl) {
    n = 0; memcpy(buf, "\x89PNG\r\n\x1a\n", 8); n = 8;
    uint8_t ih[13] = { 0, 0, 0, (uint8_t)w, 0, 0, 0, (uint8_t)h, (uint8_t)bd, (uint8_t)ct, 0, 0, 0 };
    chunk("IHDR", ih, 13);
    if (pal) chunk("PLTE", pal, np);
    uint8_t z[64]; uint32_t zl = 0; z[zl++] = 0x78; z[zl++] = 1; z[zl++] = 1; z[zl++] = rl; z[zl++] = rl >> 8; z[zl++] = ~rl; z[zl++] = (~rl) >> 8;
    memcpy(z + zl, raw, rl); zl += rl; for (int i = 0; i < 4; i++) z[zl++] = 0;   /* adler not checked */
    chunk("IDAT", z, zl); chunk("IEND", 0, 0);
}
int main(void) {
    uint8_t out[4 * 4 * 4];
    const uint8_t pal[] = { 255,0,0, 0,255,0, 0,0,255, 10,20,30 };
    const uint8_t raw4[] = { 0, 0x01, 0x23, 0, 0x32, 0x10 };     /* 4x2, 4-bit: row0 = 0 1 2 3, row1 = 3 2 1 0 */
    png(4, 2, 4, 3, pal, sizeof pal, raw4, sizeof raw4);
    CHECK(sa2v_png_decode(buf, n, out, sizeof out) == 0);
    CHECK(out[0] == 0 && out[1] == 0 && out[2] == 255 && out[3] == 255);          /* B G R A of index 0 = red */
    CHECK(out[4] == 0 && out[5] == 255 && out[6] == 0);                           /* index 1 = green */
    CHECK(out[12] == 30 && out[13] == 20 && out[14] == 10);                       /* index 3 */
    CHECK(out[16] == 30 && out[28] == 0 && out[30] == 255);                       /* row 1: 3 2 1 0 -> last pixel red */
    const uint8_t raw2[] = { 0, 0x1B };                                           /* 4x1, 2-bit grey: 0 1 2 3 */
    png(4, 1, 2, 0, 0, 0, raw2, sizeof raw2);
    CHECK(sa2v_png_decode(buf, n, out, sizeof out) == 0);
    CHECK(out[0] == 0 && out[4] == 85 && out[8] == 170 && out[12] == 255 && out[3] == 255);
    printf("test_png_subbyte: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
