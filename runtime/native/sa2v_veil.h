/* sa2v_veil.h: the blurred, blue-tinted copy of the page behind the character pickers (pt1205j S3d, Jast-approved mock-up "V1": tint (20, 80, 170) at 0.62
 * over a Gaussian blur of radius 22 px at 960 x 544; mockups_pt1205j/src/bars.py veil()).
 *
 * Header-only and plain C99 so the Vita backend (runtime/gxm/sa2v_gfx_gxm.c), the game side (sa2v_cselui_game.c) and the host tests share one copy.
 *
 * How the picture gets to the screen:
 *   1. The game side loads a one-texture PAK "sa2v_veil" (240 x 136 A8R8G8B8, written by sa2v_veil_pak_make when the card has none) next to the picker's pack. The
 *      first two texels are a recognisable marker.
 *   2. The GXM backend sees that texture's first upload (sa2v_veil_is_marker) and remembers its resource id.
 *   3. When a picker opens, sa2v_gxm_veil_request() makes the backend take the frame of the next Present: its low-priority writer thread waits for the GPU, reads a
 *      sparse sample of the frame (sa2v_veil_build: 4 samples per output texel, 1/2 of the cache lines), blurs, tints, and the Present path copies the result into
 *      the texture. Nothing runs per frame afterwards: the picker draws the texture as one full-screen sprite (csu_draw's CSU_SPR_VEIL).
 *   4. sa2v_gxm_veil_ready() turns 1 once the texture holds the picture; until then the picker draws its old flat dim and cross-fades (csu_state.veil_k). */
#ifndef SA2V_VEIL_HDR
#define SA2V_VEIL_HDR
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define SA2V_VEIL_W 240u                 /* the texture: the 960 x 544 screen / 4 */
#define SA2V_VEIL_H 136u
#define SA2V_VEIL_SRC_W 960u
#define SA2V_VEIL_SRC_H 544u
#define SA2V_VEIL_GBIX 0x5A3B00u         /* tools/paks/gbix_ranges.txt */
#define SA2V_VEIL_MAGIC0 0x7E5A1D00u     /* texel (0, 0) / (1, 0) of the placeholder the pak ships with (A8R8G8B8 dwords) */
#define SA2V_VEIL_MAGIC1 0x31F00B2Cu
#define SA2V_VEIL_BOX 5                  /* Option D (Jast 12-06): subtle frosted-glass blur (box=5, 3 passes = radius ~9 px at 960) */
#define SA2V_VEIL_TINT_R 20u
#define SA2V_VEIL_TINT_G 80u
#define SA2V_VEIL_TINT_B 170u
#define SA2V_VEIL_TINT_A 82u             /* Option D (Jast 12-06): 0.32 * 256 */

/* the marker the backend looks for in a texture's first upload (A8R8G8B8 bytes, little-endian dwords) */
static inline int sa2v_veil_is_marker(const void *data, uint32_t bytes) {
    uint32_t m[2];
    if (!data || bytes < 8u) return 0;
    memcpy(m, data, 8);
    return m[0] == SA2V_VEIL_MAGIC0 && m[1] == SA2V_VEIL_MAGIC1;
}

/* one separable box pass over the 3 colour channels of a W x H ARGB image (edges replicate), window n (odd), src -> dst */
static inline void sa2v_veil_box(const uint32_t *src, uint32_t *dst, int vertical, int n) {
    const int vw = (int)SA2V_VEIL_W, vh = (int)SA2V_VEIL_H, r = n / 2;
    const int len = vertical ? vh : vw, lines = vertical ? vw : vh;
    const int step = vertical ? vw : 1, lstep = vertical ? 1 : vw;
    for (int l = 0; l < lines; l++) {
        const uint32_t *s = src + (size_t)l * (size_t)lstep;
        uint32_t *d = dst + (size_t)l * (size_t)lstep;
        for (int c = 0; c < 24; c += 8) {
            int sum = 0;
            for (int k = -r; k <= r; k++) { const int i = k < 0 ? 0 : k >= len ? len - 1 : k; sum += (int)(s[(size_t)i * (size_t)step] >> c & 255u); }
            for (int i = 0; i < len; i++) {
                const uint32_t v = (uint32_t)((sum + n / 2) / n);
                d[(size_t)i * (size_t)step] = c == 0 ? v : (d[(size_t)i * (size_t)step] | v << c);
                const int a = i - r < 0 ? 0 : i - r, b = i + r + 1 >= len ? len - 1 : i + r + 1;
                sum += (int)(s[(size_t)b * (size_t)step] >> c & 255u) - (int)(s[(size_t)a * (size_t)step] >> c & 255u);
            }
        }
    }
}

/* fb: the 960 x 544 colour surface (A8B8G8R8 dwords, `stride` dwords per row); out / tmp: SA2V_VEIL_W x SA2V_VEIL_H dwords each (tmp is scratch).
 * out = ARGB, opaque: the blur mixed 0.62 with the tint, ready to be drawn with a plain alpha (the open fade). Reads rows 4y + 1 and 4y + 2 only, 2 texels each. */
static inline void sa2v_veil_build(const uint32_t *fb, uint32_t stride, uint32_t *out, uint32_t *tmp) {
    for (uint32_t y = 0; y < SA2V_VEIL_H; y++) {
        const uint32_t *r1 = fb + (size_t)(4u * y + 1u) * stride, *r2 = r1 + stride;
        for (uint32_t x = 0; x < SA2V_VEIL_W; x++) {
            const uint32_t p[4] = { r1[4u * x + 1u], r1[4u * x + 2u], r2[4u * x + 1u], r2[4u * x + 2u] };
            uint32_t r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; i++) { r += p[i] & 255u; g += p[i] >> 8 & 255u; b += p[i] >> 16 & 255u; }
            out[y * SA2V_VEIL_W + x] = (r + 2u) / 4u << 16 | (g + 2u) / 4u << 8 | (b + 2u) / 4u;
        }
    }
    for (int pass = 0; pass < 3; pass++) { sa2v_veil_box(out, tmp, 0, SA2V_VEIL_BOX); sa2v_veil_box(tmp, out, 1, SA2V_VEIL_BOX); }
    for (uint32_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++) {
        const uint32_t p = out[i];
        const uint32_t r = ((p >> 16 & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_R * SA2V_VEIL_TINT_A + 128u) >> 8;
        const uint32_t g = ((p >> 8 & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_G * SA2V_VEIL_TINT_A + 128u) >> 8;
        const uint32_t b = ((p & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_B * SA2V_VEIL_TINT_A + 128u) >> 8;
        out[i] = 0xFF000000u | r << 16 | g << 8 | b;
    }
}
/* pt1205j CW veil grab: the two halves of sa2v_veil_build. sample = the sparse read of the colour surface (the only part that touches the
 * frame buffer); finish = blur + tint. sa2v_veil_sample + sa2v_veil_finish == sa2v_veil_build (tests/test_veil.c). */
static inline void sa2v_veil_sample(const uint32_t *fb, uint32_t stride, uint32_t *out) {
    for (uint32_t y = 0; y < SA2V_VEIL_H; y++) {
        const uint32_t *r1 = fb + (size_t)(4u * y + 1u) * stride, *r2 = r1 + stride;
        for (uint32_t x = 0; x < SA2V_VEIL_W; x++) {
            const uint32_t p[4] = { r1[4u * x + 1u], r1[4u * x + 2u], r2[4u * x + 1u], r2[4u * x + 2u] };
            uint32_t r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; i++) { r += p[i] & 255u; g += p[i] >> 8 & 255u; b += p[i] >> 16 & 255u; }
            out[y * SA2V_VEIL_W + x] = (r + 2u) / 4u << 16 | (g + 2u) / 4u << 8 | (b + 2u) / 4u;
        }
    }
}
/* the Chao World grab's own look (Jast 12-06 options A/B/C): tint alpha a (0..256, 159 = the stock 0.62) over the blur brightened by gain/256 */
static inline void sa2v_veil_finish_k(uint32_t *out, uint32_t *tmp, uint32_t a, uint32_t gain) {
    for (int pass = 0; pass < 3; pass++) { sa2v_veil_box(out, tmp, 0, SA2V_VEIL_BOX); sa2v_veil_box(tmp, out, 1, SA2V_VEIL_BOX); }
    if (a > 256u) a = 256u;
    for (uint32_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++) {
        const uint32_t p = out[i];
        uint32_t c[3] = { p >> 16 & 255u, p >> 8 & 255u, p & 255u };
        const uint32_t t[3] = { SA2V_VEIL_TINT_R, SA2V_VEIL_TINT_G, SA2V_VEIL_TINT_B };
        for (int k = 0; k < 3; k++) {
            uint32_t v = (c[k] * gain + 128u) >> 8; if (v > 255u) v = 255u;
            c[k] = (v * (256u - a) + t[k] * a + 128u) >> 8;
        }
        out[i] = 0xFF000000u | c[0] << 16 | c[1] << 8 | c[2];
    }
}
static inline void sa2v_veil_finish(uint32_t *out, uint32_t *tmp) {
    for (int pass = 0; pass < 3; pass++) { sa2v_veil_box(out, tmp, 0, SA2V_VEIL_BOX); sa2v_veil_box(tmp, out, 1, SA2V_VEIL_BOX); }
    for (uint32_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++) {
        const uint32_t p = out[i];
        const uint32_t r = ((p >> 16 & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_R * SA2V_VEIL_TINT_A + 128u) >> 8;
        const uint32_t g = ((p >> 8 & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_G * SA2V_VEIL_TINT_A + 128u) >> 8;
        const uint32_t b = ((p & 255u) * (256u - SA2V_VEIL_TINT_A) + SA2V_VEIL_TINT_B * SA2V_VEIL_TINT_A + 128u) >> 8;
        out[i] = 0xFF000000u | r << 16 | g << 8 | b;
    }
}

/* ---- the PAK the game loads the texture from (same bytes as tools/ui/make_veil_pak.py; tests/test_veil.c compares them) */
#define SA2V_VEIL_DDS_BYTES (128u + SA2V_VEIL_W * SA2V_VEIL_H * 4u)
static inline void sa2v_veil_w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
/* returns the PAK's size, or 0 when `cap` is too small; call with out = NULL for the size */
static inline size_t sa2v_veil_pak_make(uint8_t *out, size_t cap) {
    static const char lp[] = "..\\..\\..\\sonic2\\resource\\gd_pc\\prs\\";
    static const char n_inf[] = "sa2v_veil\\sa2v_veil.inf", n_dds[] = "sa2v_veil\\sa2v_veil.dds";
    const uint32_t inf_len = 0x3Cu, dds_len = SA2V_VEIL_DDS_BYTES;
    const size_t lpl = sizeof lp - 1, il = sizeof n_inf - 1, dl = sizeof n_dds - 1;
    const size_t head = 0x3Du + (4 + lpl + il + 4 + il + 8) + (4 + lpl + dl + 4 + dl + 8);   /* the long path is the prefix + the short name */
    const size_t total = head + inf_len + dds_len;
    if (!out) return total;
    if (cap < total) return 0;
    memset(out, 0, total);
    out[0] = 1; memcpy(out + 1, "pak", 3);
    sa2v_veil_w32(out + 37, 2); sa2v_veil_w32(out + 41, inf_len + dds_len); sa2v_veil_w32(out + 45, inf_len + dds_len); sa2v_veil_w32(out + 57, 2);
    uint8_t *p = out + 0x3D;
    const struct { const char *name; uint32_t len; } e[2] = { { n_inf, inf_len }, { n_dds, dds_len } };
    for (int i = 0; i < 2; i++) {
        const size_t nl = i ? dl : il;
        sa2v_veil_w32(p, (uint32_t)(lpl + nl)); p += 4; memcpy(p, lp, lpl); memcpy(p + lpl, e[i].name, nl); p += lpl + nl;
        sa2v_veil_w32(p, (uint32_t)nl); p += 4; memcpy(p, e[i].name, nl); p += nl;
        sa2v_veil_w32(p, e[i].len); sa2v_veil_w32(p + 4, e[i].len); p += 8;
    }
    /* sa2v_veil.inf: name[0x1C], global index, type 5, 0, 5, width, height, 16-bit size, 0x80000000 */
    memcpy(p, "sa2v_veil", 9);
    sa2v_veil_w32(p + 0x1C, SA2V_VEIL_GBIX); sa2v_veil_w32(p + 0x20, 5); sa2v_veil_w32(p + 0x24, 0); sa2v_veil_w32(p + 0x28, 5);
    sa2v_veil_w32(p + 0x2C, SA2V_VEIL_W); sa2v_veil_w32(p + 0x30, SA2V_VEIL_H); sa2v_veil_w32(p + 0x34, SA2V_VEIL_W * SA2V_VEIL_H * 2u); sa2v_veil_w32(p + 0x38, 0x80000000u);
    p += inf_len;
    /* sa2v_veil.dds: the 124-byte A8R8G8B8 header of make_skinmenu_pak.dds_argb, then BGRA texels: the marker, then the plain tint */
    memcpy(p, "DDS ", 4); sa2v_veil_w32(p + 4, 124); sa2v_veil_w32(p + 8, 0x1007); sa2v_veil_w32(p + 12, SA2V_VEIL_H); sa2v_veil_w32(p + 16, SA2V_VEIL_W);
    sa2v_veil_w32(p + 76, 32); sa2v_veil_w32(p + 80, 0x41); sa2v_veil_w32(p + 88, 32);
    sa2v_veil_w32(p + 92, 0xFF0000); sa2v_veil_w32(p + 96, 0xFF00); sa2v_veil_w32(p + 100, 0xFF); sa2v_veil_w32(p + 104, 0xFF000000u); sa2v_veil_w32(p + 108, 0x1000);
    uint8_t *t = p + 128;
    for (uint32_t i = 0; i < SA2V_VEIL_W * SA2V_VEIL_H; i++)
        sa2v_veil_w32(t + 4u * i, i == 0 ? SA2V_VEIL_MAGIC0 : i == 1 ? SA2V_VEIL_MAGIC1 : (0xFF000000u | SA2V_VEIL_TINT_R << 16 | SA2V_VEIL_TINT_G << 8 | SA2V_VEIL_TINT_B));
    return total;
}

#endif
