/* sa2v_dxtmip.c: mip generation for block-compressed (DXT1/3/5) textures, pure C, no runtime dependencies.
 * Why: the game loads many costume/mod textures from 1-level DDS files into a full mip chain (TEXORIGIN "levels 7" for a
 * 64x64 file). Real D3DX generates the missing levels (also for DXT: decode, box filter, re-compress); this front end left them
 * zero and the GXM backend then dropped them (sa2v_gfx_gxm.c tex_with_sampler), so every such texture is sampled WITHOUT mips:
 * minified outline texels of cel-shaded costumes shimmer as thin lines (Uekawa Shadow muzzle, playtest 2026-11-13) .
 * What: one call makes level N+1 from level N: each 2x2 source texels are averaged (as gen_mips does for 32-bit formats) and the
 * 4x4 result is re-encoded with a bounding-box (range fit) endpoint choice. Edge clamping matches gen_mips. */
#include <stdint.h>
#include <string.h>

#define F_DXT1 0x31545844u
#define F_DXT3 0x33545844u
#define F_DXT5 0x35545844u

static void c565(uint16_t v, uint8_t *o) {
    unsigned r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    o[0] = (uint8_t)((r << 3) | (r >> 2)); o[1] = (uint8_t)((g << 2) | (g >> 4)); o[2] = (uint8_t)((b << 3) | (b >> 2));
}
/* decode one 4x4 block to RGBA (16 texels, row-major) */
static void dec_block(uint32_t fmt, const uint8_t *p, uint8_t px[16][4]) {
    const uint8_t *cb = fmt == F_DXT1 ? p : p + 8;
    uint16_t c0 = (uint16_t)(cb[0] | cb[1] << 8), c1 = (uint16_t)(cb[2] | cb[3] << 8);
    uint8_t pal[4][4]; c565(c0, pal[0]); c565(c1, pal[1]); pal[0][3] = pal[1][3] = pal[2][3] = pal[3][3] = 255;
    if (c0 > c1 || fmt != F_DXT1) {
        for (int i = 0; i < 3; i++) { pal[2][i] = (uint8_t)((2 * pal[0][i] + pal[1][i]) / 3); pal[3][i] = (uint8_t)((pal[0][i] + 2 * pal[1][i]) / 3); }
    } else {
        for (int i = 0; i < 3; i++) { pal[2][i] = (uint8_t)((pal[0][i] + pal[1][i]) / 2); pal[3][i] = 0; }
        pal[3][3] = 0;
    }
    uint32_t idx = (uint32_t)(cb[4] | cb[5] << 8 | cb[6] << 16 | (uint32_t)cb[7] << 24);
    uint8_t al[16];
    if (fmt == F_DXT3) { for (int i = 0; i < 16; i++) { unsigned a = (p[i >> 1] >> ((i & 1) * 4)) & 15u; al[i] = (uint8_t)(a * 17u); } }
    else if (fmt == F_DXT5) {
        uint8_t t[8]; t[0] = p[0]; t[1] = p[1];
        if (t[0] > t[1]) for (int i = 1; i < 7; i++) t[1 + i] = (uint8_t)(((7 - i) * t[0] + i * t[1]) / 7);
        else { for (int i = 1; i < 5; i++) t[1 + i] = (uint8_t)(((5 - i) * t[0] + i * t[1]) / 5); t[6] = 0; t[7] = 255; }
        uint64_t bits = 0; for (int i = 0; i < 6; i++) bits |= (uint64_t)p[2 + i] << (8 * i);
        for (int i = 0; i < 16; i++) al[i] = t[(bits >> (3 * i)) & 7u];
    }
    for (int i = 0; i < 16; i++) {
        const uint8_t *c = pal[(idx >> (2 * i)) & 3u];
        px[i][0] = c[0]; px[i][1] = c[1]; px[i][2] = c[2];
        px[i][3] = fmt == F_DXT1 ? c[3] : al[i];
    }
}
static inline uint16_t q565(int r, int g, int b) {
    /* Wave 34B: exact multiply-shift /255 (bit-exact for all x in [0, 65535]) */
    const unsigned xr = (unsigned)(r * 31 + 127), xg = (unsigned)(g * 63 + 127), xb = (unsigned)(b * 31 + 127);
    const unsigned R = (xr + 1u + (xr >> 8)) >> 8;
    const unsigned G = (xg + 1u + (xg >> 8)) >> 8;
    const unsigned B = (xb + 1u + (xb >> 8)) >> 8;
    return (uint16_t)(R << 11 | G << 5 | B);
}
/* nearest palette entry for every texel with endpoints c0/c1; returns the squared error, idx = the 16 two-bit indices */
static long assign(uint32_t fmt, const uint8_t px[16][4], uint16_t c0, uint16_t c1, int four, uint32_t *idx) {
    uint8_t pal[4][3]; c565(c0, pal[0]); c565(c1, pal[1]);
    if (four) for (int i = 0; i < 3; i++) {
        pal[2][i] = (uint8_t)(((unsigned)(2 * pal[0][i] + pal[1][i]) * 21846u) >> 16);
        pal[3][i] = (uint8_t)(((unsigned)(pal[0][i] + 2 * pal[1][i]) * 21846u) >> 16);
    }
    else for (int i = 0; i < 3; i++) { pal[2][i] = (uint8_t)((pal[0][i] + pal[1][i]) >> 1); pal[3][i] = 0; }
    long err = 0; uint32_t out_idx = 0;
    const int p0r = pal[0][0], p0g = pal[0][1], p0b = pal[0][2];
    const int p1r = pal[1][0], p1g = pal[1][1], p1b = pal[1][2];
    const int p2r = pal[2][0], p2g = pal[2][1], p2b = pal[2][2];
    const int p3r = pal[3][0], p3g = pal[3][1], p3b = pal[3][2];
    for (int i = 0; i < 16; i++) {
        uint32_t k = 0;
        if (!four && fmt == F_DXT1 && px[i][3] < 128) k = 3;
        else {
            const int r = px[i][0], g_ = px[i][1], b = px[i][2];
            int dr = r - p0r, dg = g_ - p0g, db = b - p0b;
            int best = dr * dr + dg * dg + db * db;
            dr = r - p1r; dg = g_ - p1g; db = b - p1b;
            int d = dr * dr + dg * dg + db * db; if (d < best) { best = d; k = 1u; }
            dr = r - p2r; dg = g_ - p2g; db = b - p2b;
            d = dr * dr + dg * dg + db * db; if (d < best) { best = d; k = 2u; }
            if (four) {
                dr = r - p3r; dg = g_ - p3g; db = b - p3b;
                d = dr * dr + dg * dg + db * db; if (d < best) { best = d; k = 3u; }
            }
            err += best;
        }
        out_idx |= k << (2 * i);
    }
    *idx = out_idx;
    return err;
}
static void enc_color(uint32_t fmt, const uint8_t px[16][4], uint8_t *o) {
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0}, n = 0, transp = 0;
    for (int i = 0; i < 16; i++) {
        if (fmt == F_DXT1 && px[i][3] < 128) { transp = 1; continue; }
        n++;
        const int r = px[i][0], g_ = px[i][1], b = px[i][2];
        if (r < lo[0]) lo[0] = r; if (r > hi[0]) hi[0] = r;
        if (g_ < lo[1]) lo[1] = g_; if (g_ > hi[1]) hi[1] = g_;
        if (b < lo[2]) lo[2] = b; if (b > hi[2]) hi[2] = b;
    }
    if (!n) { memset(o, 0, 8); o[4] = o[5] = o[6] = o[7] = 0xFF; return; }   /* all transparent: c0 == c1 == 0, every index 3 */
    /* Wave 34B: exact flat-block fast path (skips diagonal scan, both assign() calls, and least-squares!) */
    if (!transp && lo[0] == hi[0] && lo[1] == hi[1] && lo[2] == hi[2]) {
        const uint16_t c0 = q565(hi[0], hi[1], hi[2]);
        o[0] = (uint8_t)c0; o[1] = (uint8_t)(c0 >> 8); o[2] = (uint8_t)c0; o[3] = (uint8_t)(c0 >> 8);
        o[4] = 0; o[5] = 0; o[6] = 0; o[7] = 0;
        return;
    }
    int mid[3], cxz = 0, cyz = 0;      /* which diagonal of the box the colours lie along (van Waveren, "Real-Time DXT Compression") */
    for (int c = 0; c < 3; c++) mid[c] = (lo[c] + hi[c]) >> 1;
    for (int i = 0; i < 16; i++) {
        if (fmt == F_DXT1 && px[i][3] < 128) continue;
        const int dz = px[i][2] - mid[2];
        cxz += (px[i][0] - mid[0]) * dz; cyz += (px[i][1] - mid[1]) * dz;
    }
    for (int c = 0; c < 3; c++) { int in = (hi[c] - lo[c]) >> 4; lo[c] += in; hi[c] -= in; }   /* inset the box: the range fit overshoots otherwise */
    if (cxz < 0) { int t = lo[0]; lo[0] = hi[0]; hi[0] = t; }
    if (cyz < 0) { int t = lo[1]; lo[1] = hi[1]; hi[1] = t; }
    const int four = !transp;                                                 /* 4-colour mode needs c0 > c1, 3-colour + transparent needs c0 <= c1 */
    uint16_t c0 = q565(hi[0], hi[1], hi[2]), c1 = q565(lo[0], lo[1], lo[2]);
    if (four ? c0 < c1 : c0 > c1) { uint16_t t = c0; c0 = c1; c1 = t; }
    if (c0 == c1 && four) {
        o[0] = (uint8_t)c0; o[1] = (uint8_t)(c0 >> 8); o[2] = (uint8_t)c1; o[3] = (uint8_t)(c1 >> 8);
        o[4] = 0; o[5] = 0; o[6] = 0; o[7] = 0;
        return;
    }
    uint32_t idx; long err = assign(fmt, px, c0, c1, four, &idx);
    if (err > 0) {          /* one least-squares refinement of the endpoints for the chosen indices (integer accumulation + 1 float invert) */
        static const int iw4[4] = {3, 0, 2, 1}, iw3[4] = {2, 0, 1, 0};
        const int *iw = four ? iw4 : iw3;
        const int scale = four ? 3 : 2;
        int aa = 0, ab = 0, bb = 0, ax[3] = {0, 0, 0}, bx[3] = {0, 0, 0};
        for (int i = 0; i < 16; i++) {
            const unsigned k = (idx >> (2 * i)) & 3u;
            if (!four && k == 3u) continue;
            const int a = iw[k], b = scale - a;
            aa += a * a; ab += a * b; bb += b * b;
            ax[0] += a * px[i][0]; ax[1] += a * px[i][1]; ax[2] += a * px[i][2];
            bx[0] += b * px[i][0]; bx[1] += b * px[i][1]; bx[2] += b * px[i][2];
        }
        const int idet = aa * bb - ab * ab;
        if (idet > 0) {
            const float inv = (float)scale / (float)idet;
            int e0[3], e1[3];
            for (int c = 0; c < 3; c++) {
                const float x0 = (float)(ax[c] * bb - bx[c] * ab) * inv;
                const float x1 = (float)(bx[c] * aa - ax[c] * ab) * inv;
                e0[c] = x0 < 0.0f ? 0 : x0 > 255.0f ? 255 : (int)(x0 + 0.5f);
                e1[c] = x1 < 0.0f ? 0 : x1 > 255.0f ? 255 : (int)(x1 + 0.5f);
            }
            uint16_t d0 = q565(e0[0], e0[1], e0[2]), d1 = q565(e1[0], e1[1], e1[2]);
            if (four ? d0 < d1 : d0 > d1) { uint16_t t = d0; d0 = d1; d1 = t; }
            if (d0 != c0 || d1 != c1) {
                uint32_t idx2; long err2 = assign(fmt, px, d0, d1, four, &idx2);
                if (err2 < err) { c0 = d0; c1 = d1; idx = idx2; err = err2; }
            }
        }
    }
    if (c0 == c1 && four) idx = 0;                                            /* flat block: colour 0 for every texel */
    o[0] = (uint8_t)c0; o[1] = (uint8_t)(c0 >> 8); o[2] = (uint8_t)c1; o[3] = (uint8_t)(c1 >> 8);
    o[4] = (uint8_t)idx; o[5] = (uint8_t)(idx >> 8); o[6] = (uint8_t)(idx >> 16); o[7] = (uint8_t)(idx >> 24);
}
static void enc_alpha5(const uint8_t px[16][4], uint8_t *o) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; i++) { if (px[i][3] < lo) lo = px[i][3]; if (px[i][3] > hi) hi = px[i][3]; }
    uint8_t t[8]; t[0] = (uint8_t)hi; t[1] = (uint8_t)lo;
    for (int i = 1; i < 7; i++) t[1 + i] = (uint8_t)(((7 - i) * hi + i * lo) / 7);
    uint64_t bits = 0;
    if (hi != lo) for (int i = 0; i < 16; i++) {
        int best = 1 << 30; unsigned k = 0;
        for (unsigned j = 0; j < 8; j++) { int d = px[i][3] - t[j]; d *= d; if (d < best) { best = d; k = j; } }
        bits |= (uint64_t)k << (3 * i);
    }
    o[0] = (uint8_t)hi; o[1] = (uint8_t)lo;                                   /* hi > lo (or equal with every index 0): the 8-value mode */
    for (int i = 0; i < 6; i++) o[2 + i] = (uint8_t)(bits >> (8 * i));
}

/* Level N+1 (dw x dh texels, dst block pitch ((dw+3)/4)*block bytes) from level N (sw x sh). 1 = done, 0 = format not handled. */
int sa2v_dxt_mip_next(uint32_t fmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh) {
    if (fmt != F_DXT1 && fmt != F_DXT3 && fmt != F_DXT5) return 0;
    const uint32_t bs = fmt == F_DXT1 ? 8u : 16u, sbw = (sw + 3) / 4, sbh = (sh + 3) / 4, dbw = (dw + 3) / 4, dbh = (dh + 3) / 4;
    for (uint32_t by = 0; by < dbh; by++)
        for (uint32_t bx = 0; bx < dbw; bx++) {
            uint8_t reg[8][8][4];                                             /* the 8x8 source texels under this destination block (blocks past the edge stay unused) */
            for (uint32_t j = 0; j < 2; j++)
                for (uint32_t i = 0; i < 2; i++) {
                    uint32_t sbx = bx * 2 + i, sby = by * 2 + j;
                    uint8_t b[16][4];
                    if (sbx >= sbw || sby >= sbh) { memset(b, 0, sizeof b); }
                    else dec_block(fmt, src + ((size_t)sby * sbw + sbx) * bs, b);
                    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) memcpy(reg[j * 4 + y][i * 4 + x], b[y * 4 + x], 4);
                }
            uint8_t px[16][4];
            for (uint32_t y = 0; y < 4; y++)
                for (uint32_t x = 0; x < 4; x++) {
                    uint32_t X = bx * 4 + x, Y = by * 4 + y;
                    if (X >= dw) X = dw - 1;                                   /* padding texels of a < 4 level repeat the last real one */
                    if (Y >= dh) Y = dh - 1;
                    uint32_t x0 = X * 2 < sw ? X * 2 : sw - 1, x1 = X * 2 + 1 < sw ? X * 2 + 1 : sw - 1;
                    uint32_t y0 = Y * 2 < sh ? Y * 2 : sh - 1, y1 = Y * 2 + 1 < sh ? Y * 2 + 1 : sh - 1;
                    x0 -= bx * 8; x1 -= bx * 8; y0 -= by * 8; y1 -= by * 8;
                    for (int c = 0; c < 4; c++)
                        px[y * 4 + x][c] = (uint8_t)((reg[y0][x0][c] + reg[y0][x1][c] + reg[y1][x0][c] + reg[y1][x1][c] + 2) / 4);
                }
            uint8_t *o = dst + ((size_t)by * dbw + bx) * bs;
            if (fmt == F_DXT1) enc_color(fmt, px, o);
            else if (fmt == F_DXT3) { for (int i = 0; i < 8; i++) o[i] = (uint8_t)(((px[2 * i][3] + 8) / 17) | ((px[2 * i + 1][3] + 8) / 17) << 4); enc_color(fmt, px, o + 8); }
            else { enc_alpha5(px, o); enc_color(fmt, px, o + 8); }
        }
    return 1;
}
