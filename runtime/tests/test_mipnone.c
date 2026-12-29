/* test_mipnone.c: the Stage Select stage-name strip (rel43-int16, Vita shot 2026-11-13-152535-3: "CITY ESCAPE" drawn as a white strip with
 * ~8 dark columns = a tiny mip level, V collapsed to 1-2 texels, U to 8-16).
 * Chain modelled here (host; the GXM sampling itself is Vita-only):
 *  1. sa2v_dxtmip.c (9099978d, in rel43) fills every level of a 1-level DDS loaded into a full chain, so the backend's upload check
 *     (tex_update: a level that is all zero bytes is not "uploaded") keeps all levels and tex_with_sampler keeps gx_levels > 1.
 *     Before it (rel28) only level 0 held data: `have` = 1, the descriptor had one level and the sprite was crisp.
 *  2. The game samples such sprites with MIPFILTER NONE. Without mip_none (2128036e, NOT in rel43) a descriptor with several levels
 *     and the mip filter disabled is GXM nearest-mip selection; with mip_none=1 the sampled copy is cut to level 0 (D3D semantics).
 * Checked: (1) for a 256x32 DXT1 strip every generated level 1..5 is non-zero, so the backend would keep 6 levels; (2) the decision
 * helper sa2v_gxm_mip_mode (used by tex_with_sampler) gives level-0-only for MIPFILTER NONE by default and nearest-mip for mip_none=0. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../gxm/sa2v_gxm_util.h"

int sa2v_dxt_mip_next(uint32_t fmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh);
#define F_DXT1 0x31545844u
static unsigned fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static int all_zero(const uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (p[i]) return 0; return 1; }

int main(void) {
    /* (1) a 256x32 DXT1 "name strip": white letter blocks (c0 = 0xFFFF, indices 0) on transparent gaps (3-colour mode, index 3) */
    enum { W = 256, H = 32 };
    static uint8_t lv[6][(W / 4) * (H / 4) * 8];
    uint32_t bw = W / 4, bh = H / 4;
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++) {
            uint8_t *b = lv[0] + (by * bw + bx) * 8;
            if ((bx % 6) < 4 && by > 0 && by < bh - 1) { b[0] = 0xFF; b[1] = 0xFF; b[2] = 0; b[3] = 0; memset(b + 4, 0, 4); }   /* opaque white */
            else { memset(b, 0, 4); memset(b + 4, 0xFF, 4); }                                                                     /* transparent */
        }
    /* the backend's chain for 256x32 DXT: levels while both sides > 0 (tex_create `full`) = 6 (256x32 .. 8x1) */
    uint32_t full = 1; while ((W >> full) && (H >> full)) full++;
    CHECK(full == 6, "gx levels for 256x32: %u, want 6", full);
    unsigned uploaded = 1u;          /* level 0 has data */
    for (uint32_t l = 1; l < full; l++) {
        uint32_t sw = W >> (l - 1), sh = H >> (l - 1), dw = W >> l, dh = H >> l;
        CHECK(sa2v_dxt_mip_next(F_DXT1, lv[l - 1], sw, sh, lv[l], dw, dh) == 1, "dxt_mip_next level %u", l);
        uint32_t bytes = ((dw + 3) / 4) * ((dh + 3) / 4) * 8;
        if (!all_zero(lv[l], bytes)) uploaded |= 1u << l;
    }
    int have = 0; while (have < (int)full && (uploaded >> have & 1u)) have++;      /* tex_with_sampler's `have` */
    CHECK(have == 6, "levels kept by the backend with generated mips: %d (uploaded %x), want 6", have, uploaded);
    printf("256x32 DXT1 strip: generated levels uploaded %x -> descriptor keeps %d levels (rel28 without dxtmip: 1)\n", uploaded, have);

    /* (2) the sampler decision: MIPFILTER NONE (0), POINT (1), LINEAR (2) x mip_none 0 / 1 / 2 */
    int lv0, mip;
    mip = sa2v_gxm_mip_mode(have, 0, 1, &lv0);
    CHECK(!mip && lv0, "MIPFILTER NONE, mip_none=1: mip %d level0 %d, want 0 1 (D3D: level 0 only)", mip, lv0);
    mip = sa2v_gxm_mip_mode(have, 0, 0, &lv0);
    CHECK(!mip && !lv0, "MIPFILTER NONE, mip_none=0: mip %d level0 %d, want 0 0 (old nearest-mip = the rel43 strip)", mip, lv0);
    mip = sa2v_gxm_mip_mode(have, 0, 2, &lv0);
    CHECK(mip && !lv0, "MIPFILTER NONE, mip_none=2: mip %d level0 %d, want 1 0 (trilinear experiment)", mip, lv0);
    mip = sa2v_gxm_mip_mode(have, 2, 1, &lv0);
    CHECK(mip && !lv0, "MIPFILTER LINEAR: mip %d level0 %d, want 1 0", mip, lv0);
    mip = sa2v_gxm_mip_mode(have, 1, 1, &lv0);
    CHECK(mip && !lv0, "MIPFILTER POINT: mip %d level0 %d, want 1 0", mip, lv0);
    mip = sa2v_gxm_mip_mode(1, 0, 1, &lv0);
    CHECK(!mip && !lv0, "one level (rel28 case): mip %d level0 %d, want 0 0", mip, lv0);
    mip = sa2v_gxm_mip_mode(1, 2, 1, &lv0);
    CHECK(!mip && !lv0, "one level, MIPFILTER LINEAR: mip %d level0 %d, want 0 0", mip, lv0);

    /* (3) tex_bilin (gpu-trims): every (levels, MIPFILTER, mip_none) case; off = unchanged, on = nearest-mip only for POINT/LINEAR on a chain */
    for (int levels = 1; levels <= 6; levels += 5)
        for (uint32_t mf = 0; mf <= 2; mf++)
            for (int mn = 0; mn <= 2; mn++) {
                int l0, m = sa2v_gxm_mip_mode(levels, mf, mn, &l0);
                CHECK(sa2v_gxm_mip_bilin(m, levels, mf, 0) == m, "tex_bilin=0 changed levels %d mf %u mip_none %d", levels, mf, mn);
                const int want = (levels > 1 && mf != 0) ? 0 : m;
                CHECK(sa2v_gxm_mip_bilin(m, levels, mf, 1) == want, "tex_bilin=1 levels %d mf %u mip_none %d: %d want %d", levels, mf, mn,
                      sa2v_gxm_mip_bilin(m, levels, mf, 1), want);
                if (levels > 1 && mf == 0) CHECK(sa2v_gxm_mip_bilin(m, levels, mf, 1) == m, "tex_bilin=1 touched MIPFILTER NONE (mip_none %d)", mn);
            }

    printf("test_mipnone: %s (%u failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
