/* Host test of sa2v_gxm_util.c:  cc -std=c99 -Wall -Wextra -I. test_gxm_util.c sa2v_gxm_util.c -o /tmp/t && /tmp/t [cache dir with .map files] */
#include "sa2v_gxm_util.h"
#include "test_near_clip_cases.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int main(int argc, char **argv) {
    char h[13];
    sa2v_gxm_sha12("abc", 3, h);  CHECK(!strcmp(h, "ba7816bf8f01"));                          /* FIPS 180 vector */
    sa2v_gxm_sha12("", 0, h);     CHECK(!strcmp(h, "e3b0c44298fc"));
    char big[200]; memset(big, 'a', sizeof big);
    sa2v_gxm_sha12(big, 200, h);  CHECK(strlen(h) == 12);
    sa2v_gxm_sha12("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h); CHECK(!strcmp(h, "248d6a61d206")); /* two-block padding path */
    /* morton: bijection on square and non-square grids, y in the even bits */
    for (int g = 0; g < 4; g++) {
        uint32_t bw = g == 0 ? 8 : g == 1 ? 16 : g == 2 ? 2 : 1, bh = g == 0 ? 8 : g == 1 ? 4 : 16, n = bw * bh;
        uint8_t *seen = calloc(n, 1); int ok = 1;
        for (uint32_t y = 0; y < bh; y++) for (uint32_t x = 0; x < bw; x++) { uint32_t m = sa2v_gxm_morton(x, y, bw, bh); if (m >= n || seen[m]) ok = 0; else seen[m] = 1; }
        CHECK(ok); free(seen);
    }
    CHECK(sa2v_gxm_morton(1, 0, 8, 8) == 2); CHECK(sa2v_gxm_morton(0, 1, 8, 8) == 1);        /* y even bit, x odd bit */
    /* Axis tables exactly reproduce full Morton addresses, including the Vita's padded 960x544 backbuffer texture. */
    {
        const uint32_t dims[][2] = {{8,8}, {16,4}, {2,16}, {1,8}, {1024,1024}, {1024,512}, {16,32}};
        for (unsigned k = 0; k < sizeof dims / sizeof dims[0]; k++) {
            const uint32_t bw = dims[k][0], bh = dims[k][1];
            uint32_t *xa = malloc((size_t)bw * sizeof *xa), *ya = malloc((size_t)bh * sizeof *ya);
            int same = xa && ya;
            if (same) sa2v_gxm_morton_axes(xa, 0, bw, ya, 0, bh, bw, bh);
            for (uint32_t y = 0; same && y < bh; y++) for (uint32_t x = 0; x < bw; x++)
                if ((xa[x] | ya[y]) != sa2v_gxm_morton(x, y, bw, bh)) { same = 0; break; }
            CHECK(same);
            if (xa && ya) {
                sa2v_gxm_morton_axes(xa, bw / 3, bw - bw / 3, ya, bh / 4, bh - bh / 4, bw, bh);
                for (uint32_t y = bh / 4; same && y < bh; y++) for (uint32_t x = bw / 3; x < bw; x++)
                    if ((xa[x - bw / 3] | ya[y - bh / 4]) != sa2v_gxm_morton(x, y, bw, bh)) { same = 0; break; }
                CHECK(same);
            }
            free(xa); free(ya);
        }
    }
    /* argb swizzle replicates tiny textures and forces alpha */
    uint8_t src[4] = {1, 2, 3, 0}, dst[8 * 8 * 4];
    sa2v_gxm_swizzle_argb(dst, 8, 8, src, 1, 1, 4, 1);
    int rep = 1; for (int i = 0; i < 64; i++) if (dst[4 * i] != 1 || dst[4 * i + 3] != 255) rep = 0;
    CHECK(rep);
    /* whole-level fast path (4x4 tiles in Morton order) == the per-texel Morton definition, square and non-square,
     * padded pitch, unaligned source, forced alpha */
    {
        const uint32_t dims[][2] = {{4,4}, {8,8}, {4,64}, {64,4}, {8,256}, {512,128}, {64,32}, {128,512}, {256,256}};
        int same = 1;
        for (unsigned k = 0; k < sizeof dims / sizeof dims[0]; k++) for (int fa = 0; fa < 2; fa++) {
            const uint32_t w = dims[k][0], h = dims[k][1], pitch = w * 4 + 12;
            uint8_t *sb = malloc((size_t)pitch * h + 1), *o = malloc((size_t)w * h * 4), *s = sb + 1;
            for (size_t i = 0; i < (size_t)pitch * h; i++) s[i] = (uint8_t)(i * 2654435761u >> 13);
            sa2v_gxm_swizzle_argb(o, w, h, s, w, h, pitch, fa);
            for (uint32_t y = 0; y < h && same; y++) for (uint32_t x = 0; x < w; x++) {
                const uint8_t *e = s + (size_t)y * pitch + 4u * x, *g = o + 4u * sa2v_gxm_morton(x, y, w, h);
                if (g[0] != e[0] || g[1] != e[1] || g[2] != e[2] || g[3] != (fa ? 255 : e[3])) { same = 0; printf("swizzle %ux%u fa %d differs at %u,%u\n", w, h, fa, x, y); break; }
            }
            free(sb); free(o);
        }
        CHECK(same);
    }
    uint8_t blk[8 * 4]; for (int i = 0; i < 32; i++) blk[i] = (uint8_t)i;
    uint8_t out[32]; sa2v_gxm_swizzle_blocks(out, 2, 2, 8, blk, 16);
    CHECK(!memcmp(out + 8 * sa2v_gxm_morton(1, 1, 2, 2), blk + 16 + 8, 8));
    /* declarations */
    uint8_t decl[] = {0,0, 0,0, 2, 0, 0, 0,   0,0, 12,0, 4, 0, 10, 0,   0,0, 16,0, 1, 0, 5, 0,   0xFF,0, 0,0, 17, 0, 0, 0};
    sa2v_gxm_layout l; CHECK(sa2v_gxm_layout_from_decl(&l, decl, sizeof decl) == 0 && l.n == 3 && l.end == 24 && l.el[1].usage == 10);
    decl[8] = 1; CHECK(sa2v_gxm_layout_from_decl(&l, decl, sizeof decl) == -1 && l.n == -1);    /* stream 1 */
    CHECK(sa2v_gxm_layout_from_fvf(&l, 0x2 | 0x40 | (1 << 8)) == 0 && l.n == 3 && l.end == 24);
    CHECK(sa2v_gxm_layout_from_fvf(&l, 0x4) == -1);
    CHECK(sa2v_gxm_index_count(5, 10) == 12 && sa2v_gxm_index_count(4, 10) == 30 && sa2v_gxm_index_count(2, 10) == 20);
    CHECK(sa2v_gxm_index_count(3, 3) == 4); /* three connected segments consume four source vertices */
    {
        uint16_t in16[] = { 2, 7, 9 }, out16[4] = {0};
        uint32_t in32[] = { 40000, 12, 70000 }, out32[4] = {0};
        CHECK(sa2v_gxm_expand_line_strip(out16, sizeof out16, in16, 3, 2) == 4 &&
              out16[0] == 2 && out16[1] == 7 && out16[2] == 7 && out16[3] == 9);
        CHECK(sa2v_gxm_expand_line_strip(out32, sizeof out32, in32, 3, 4) == 4 &&
              out32[0] == 40000 && out32[1] == 12 && out32[2] == 12 && out32[3] == 70000);
        CHECK(sa2v_gxm_expand_line_strip(out16, sizeof out16, NULL, 3, 2) == 4 &&
              out16[0] == 0 && out16[1] == 1 && out16[2] == 1 && out16[3] == 2);
        CHECK(sa2v_gxm_expand_line_strip(out16, 2, in16, 3, 2) == 0);
        CHECK(sa2v_gxm_expand_line_strip(out16, sizeof out16, in16, 1, 2) == 0);
    }
    /* split of a non-indexed draw longer than the sequential index list: the chunks reproduce exactly the primitives (and, for
     * strips, the winding) of one unsplit draw. A "primitive" is the vertex triple/pair in draw order; strip triangle t is
     * (t, t+1, t+2), reversed when t is odd. */
    {
        static const uint32_t maxes[] = { 8, 10, 12, 16384 };
        for (unsigned mi = 0; mi < sizeof maxes / sizeof maxes[0]; mi++) {
            const uint32_t max = maxes[mi];
            static const uint32_t prims[] = { 1, 2, 4, 5 };
            for (unsigned pi = 0; pi < 4; pi++) {
                const uint32_t prim = prims[pi];
                static const uint32_t extra[] = { 0, 1, 2, 3, 4, 5, 6, 7, 11, 17, 1435, 1436, 1438 };
                for (unsigned ei = 0; ei < sizeof extra / sizeof extra[0]; ei++) {
                    for (int mult = 1; mult <= 3; mult++) {
                        uint32_t total = max * (uint32_t)mult + extra[ei];
                        if (total <= max) continue;
                        if (prim == 2) total &= ~1u;
                        if (prim == 4) total -= total % 3u;
                        if (total <= max) continue;
                        /* expected: primitives of one draw */
                        uint32_t nexp = prim == 1 ? total : prim == 2 ? total / 2 : prim == 4 ? total / 3 : total - 2;
                        uint32_t got = 0, first = 0, n, prev_end = 0, k;
                        int ok = 1;
                        for (k = 0; (n = sa2v_gxm_seq_chunk(prim, total, max, k, &first)) != 0; k++) {
                            if (n > max || first + n > total) ok = 0;
                            if (prim == 5) {
                                if (first & 1u) ok = 0;                                  /* even start = winding kept */
                                if (n < 3u) ok = 0;
                                if (k && first != prev_end - 2u) ok = 0;                 /* 2-vertex overlap */
                                for (uint32_t j = 0; j + 2 < n; j++) {                   /* local tri j == global tri first+j, same winding */
                                    uint32_t gt = first + j;
                                    if (gt != got || ((j & 1u) != (gt & 1u))) ok = 0;
                                    got++;
                                }
                            } else {
                                uint32_t per = prim == 4 ? 3u : prim == 2 ? 2u : 1u;
                                if (n % per || first != prev_end) ok = 0;                /* contiguous, whole primitives */
                                for (uint32_t j = 0; j < n / per; j++) { if (first / per + j != got) ok = 0; got++; }
                            }
                            prev_end = first + n;
                        }
                        if (!ok || got != nexp || prev_end != total) printf("split prim %u total %u max %u: ok %d got %u want %u end %u\n", prim, total, max, ok, got, nexp, prev_end);
                        CHECK(ok && got == nexp && prev_end == total);
                    }
                }
            }
        }
        uint32_t f = 0, n;
        /* the OVA-hat head shadow: 17820 vertices (17818 triangles) in a 16384 list -> two chunks */
        CHECK((n = sa2v_gxm_seq_chunk(5, 17820, 16384, 0, &f)) == 16384 && f == 0);
        CHECK((n = sa2v_gxm_seq_chunk(5, 17820, 16384, 1, &f)) == 17820 - 16382 && f == 16382);
        CHECK(sa2v_gxm_seq_chunk(5, 17820, 16384, 2, &f) == 0);
        CHECK(sa2v_gxm_seq_chunk(6, 20000, 16384, 0, &f) == 0 && sa2v_gxm_seq_chunk(3, 20000, 16384, 0, &f) == 0);   /* fans / line strips: refused as before */
        CHECK(sa2v_gxm_seq_chunk(5, 16386, 16384, 1, &f) == 0 + 4 && f == 16382);       /* strip of exactly one chunk + 2 triangles */
        CHECK(sa2v_gxm_seq_chunk(5, 16384, 16384, 1, &f) == 0);                          /* total == max: no second chunk */
        CHECK(sa2v_gxm_seq_chunk(5, 100, 3, 0, &f) == 0);                                /* max too small for a strip */
    }
    /* maps */
    sa2v_gxm_map m;
    CHECK(sa2v_gxm_map_parse(&m, "C 5\nR 0 4 0\nR 10 1 4\nS 0\nS 5\nI 0 0 a_v0\nD 4 1 2 3 4\nK 3 1\n") == 0 && m.nrange == 2 && m.nsamp == 2 && m.nsel == 1 && m.ndef == 1);
    CHECK(sa2v_gxm_map_parse(&m, "C 2\nR 0 4 0\n") == -1);
    /* linked specialisation lines (ps_ivar / vs_prune) */
    {
        sa2v_gxm_map vs, ps; static float vsf[256][4], psf[256][4]; uint32_t key[SA2V_GXM_MAXSEL + SA2V_GXM_MAXJ], keep = 0;
        CHECK(sa2v_gxm_map_parse(&vs, "C 1\nR 155 1 0\nL 1\nQ 5 3\nQ 5 4\nQ 5 6\nQ 5 7\nQ 4 0\nO 5 6 2 155 0\n") == 0 && vs.linked && vs.no == 1);
        CHECK(vs.out_mask == ((1u << 3) | (1u << 4) | (1u << 6) | (1u << 7)));          /* PSIZE has no bit: never pruned */
        CHECK(sa2v_gxm_map_parse(&ps, "C 1\nR 0 1 0\nK 0 0\nL 1\nP 5 4\nP 5 6\nP 5 7\nJ 5 6 2\n") == 0 && ps.nj == 1 && ps.in_mask == 0xD0);
        psf[0][0] = 1.0f; vsf[155][0] = 2.0f;
        CHECK(sa2v_gxm_ivar_key(&ps, (const float (*)[4])psf, &vs, (const float (*)[4])vsf, key) == 2 && key[0] == 0x3F800000u && key[1] == 0x40000000u);
        sa2v_gxm_map vs2; CHECK(sa2v_gxm_map_parse(&vs2, "C 0\nL 1\nQ 5 6\n") == 0);
        CHECK(sa2v_gxm_ivar_key(&ps, (const float (*)[4])psf, &vs2, (const float (*)[4])vsf, key) == -1);   /* no J lane is a draw constant */
        CHECK(sa2v_gxm_prune_mask(&vs, &ps, &keep) == 1 && keep == 0xD0);
        sa2v_gxm_map old; CHECK(sa2v_gxm_map_parse(&old, "C 1\nR 0 1 0\nK 0 0\n") == 0 && !old.linked);
        CHECK(sa2v_gxm_prune_mask(&vs, &old, &keep) == 0 && sa2v_gxm_ivar_key(&old, (const float (*)[4])psf, &vs, (const float (*)[4])vsf, key) == -1);
        CHECK(sa2v_gxm_map_parse(&ps, "C 0\nJ 5 6 7\n") == -1 && sa2v_gxm_map_parse(&vs, "C 0\nO 5 6 2 300 0\n") == -1);
    }
    if (argc > 1) {
        DIR *d = opendir(argv[1]); struct dirent *e; int nmaps = 0, bad = 0;
        while (d && (e = readdir(d))) {
            size_t n = strlen(e->d_name);
            if (n < 5 || strcmp(e->d_name + n - 4, ".map")) continue;
            char path[512]; snprintf(path, sizeof path, "%s/%s", argv[1], e->d_name);
            FILE *f = fopen(path, "rb"); char buf[16384]; size_t r = f ? fread(buf, 1, sizeof buf - 1, f) : 0; if (f) fclose(f); buf[r] = 0;
            nmaps++; if (sa2v_gxm_map_parse(&m, buf)) { bad++; printf("map %s: %s\n", e->d_name, m.err); }
        }
        if (d) closedir(d);
        printf("parsed %d generated maps, %d malformed\n", nmaps, bad); CHECK(nmaps > 0 && !bad);
    }
    {   /* near_clip: CLP0 = position z, byte-identical to tools/shaders/add_near_clip.py (vectors from tools/shaders/test_near_clip.py) */
        const char *in[3] = {NC_IN0, NC_IN1, NC_IN2}, *ex[3] = {NC_EXP0, NC_EXP1, NC_EXP2};
        for (int i = 0; i < 3; i++) {
            char *o = sa2v_gxm_near_clip_vs(in[i]);
            CHECK(o && !strcmp(o, ex[i]));
            CHECK(sa2v_gxm_near_clip_vs(ex[i]) == NULL);                       /* idempotent: already clipped */
            free(o);
        }
        CHECK(sa2v_gxm_near_clip_vs("void main(float3 a_v0, uniform float4 uC[8], float4 out out_o0 : POSITION) {\n  out_o0 = float4(a_v0, 1.0);\n}\n") == NULL);  /* no out_oN = oN copy */
        CHECK(sa2v_gxm_near_clip_vs("half4 main(half4 a_v0 : COLOR0) : COLOR {\n  return a_v0;\n}\n") == NULL);   /* pixel program */
        CHECK(sa2v_gxm_near_clip_vs(NULL) == NULL);
        /* pt1204 intro effects: the event effect quad's 2D VS 67664a33293a (o0.w constant, o0.z = (1 + z) / z = 0 at z = -1) is never clipped */
        static const char VS2D[] = "void main(float4 a_v0 : POSITION,\n          float4 a_v1 : COLOR0,\n          float4 out out_o0 : POSITION,\n          float4 out out_o1 : COLOR0,\n          uniform float4 uC[1]) {\n"
            "  float4 r0 = float4(0.0, 0.0, 0.0, 0.0);\n  const float4 c0 = float4((-0.5), 0.0031250000465661287, 0.004166666883975267, (-1.0));\n  float4 v0 = a_v0;\n"
            "  float4 o0 = float4(0.0, 0.0, 0.0, 0.0);\n  float4 o1 = float4(0.0, 0.0, 0.0, 0.0);\n  r0.x = (1.0 / v0.z);\n  o0.x = (r0.y * uC[0].w);\n  o0.y = (-r0.z);\n"
            "  r0.y = ((-c0.w) + v0.z);\n  o0.z = (r0.x * r0.y);\n  o0.w = (-c0.w);\n  o1 = a_v1;\n  out_o0 = o0;\n  out_o1 = o1;\n}\n";
        CHECK(sa2v_gxm_vs_const_w(VS2D, 0) == 1);
        CHECK(sa2v_gxm_near_clip_vs(VS2D) == NULL);
        for (int i = 0; i < 3; i++) CHECK(sa2v_gxm_vs_const_w(in[i], 0) == 0 && sa2v_gxm_vs_const_w(in[i], 1) == 0);   /* the 3D vectors stay clipped */
        CHECK(sa2v_gxm_vs_const_w("  o0.w = (r0.x * c1.y);\n", 0) == 0);          /* a register in w: perspective, clipped */
        CHECK(sa2v_gxm_vs_const_w("  o0.zw = (c0.xx);\n  o0 = r1;\n", 0) == 0);    /* written whole afterwards */
        CHECK(sa2v_gxm_vs_const_w("  o0.xyzw = float4(1.0e-3, 0.0, 0.0, 1.0);\n", 0) == 1);
    }
    {   /* rv2i instancing rewrite (sa2v_gxm_inst_vs): our own synthetic program text in the generator's dialect */
        static const int R[9] = {0, 1, 2, 3, 12, 13, 14, 15, 66}; int out[12], no = 0; char why[96];
        sa2v_gxm_map mm; CHECK(sa2v_gxm_map_parse(&mm, "C 15\nR 0 4 0\nR 8 7 4\nR 66 1 11\nR 20 3 12\nI 0 0 a_v0\n") == 0);
        const char *src = "void main(float4 a_v0 : POSITION,\n          float4 out out_o0 : POSITION,\n          uniform float4 uC[12]) {\n"
                          "  float4 r = float4(dot(a_v0, uC[0]), dot(a_v0, uC[1]), dot(a_v0, uC[2]), dot(a_v0, uC[3]));\n"
                          "  for (int lp0 = 0; lp0 < 3; lp0++) {\n    int aL = 0 + lp0 * 1;\n    r = r + uC[aL + 12] * uC[8].x + uC[11];\n  }\n  out_o0 = r + uC[10];\n}\n";
        char *o = sa2v_gxm_inst_vs(src, &mm, R, 9, 12, out, &no, why, sizeof why);
        CHECK(o && no == 8 && out[0] == 0 && out[4] == 12 && out[6] == 14 && out[7] == 66);   /* c0-3, c12-14 (c15 unread), c66 */
        CHECK(o && strstr(o, "void main(float4 i_c0,\n          float4 i_c1,") && strstr(o, "dot(a_v0, i_c3)") && strstr(o, "uC[aL + 12] * i_c12.x + i_c66") && strstr(o, "r + i_c14;"));
        CHECK(o && !strstr(o, "uC[0]") && !strstr(o, "uC[11]") && strstr(o, "uniform float4 uC[12]"));
        free(o);
        /* aL window reaching the instanced c12 (slot 8): refused */
        const char *bad1 = "void main(float4 a_v0 : POSITION,\n          uniform float4 uC[15]) {\n  for (int lp0 = 0; lp0 < 4; lp0++) {\n    int aL = 0 + lp0 * 1;\n    a_v0 = uC[aL + 12];\n  }\n}\n";
        o = sa2v_gxm_inst_vs(bad1, &mm, R, 9, 12, out, &no, why, sizeof why); CHECK(!o && strstr(why, "range"));
        /* aL inside a range that holds an instanced slot (c8-14 share one range with c12-14): refused even if the window misses them */
        const char *bad2 = "void main(float4 a_v0 : POSITION,\n          uniform float4 uC[12]) {\n  for (int lp0 = 0; lp0 < 2; lp0++) {\n    int aL = 0 + lp0 * 1;\n    a_v0 = uC[aL + 4];\n  }\n  a_v0 = uC[8];\n}\n";
        o = sa2v_gxm_inst_vs(bad2, &mm, R, 9, 12, out, &no, why, sizeof why); CHECK(!o && strstr(why, "shares range"));
        const char *bad3 = "void main(float4 a_v0 : POSITION,\n          uniform float4 uC[12]) {\n  a_v0 = uC[(int)a_v0.x + 9];\n}\n";
        o = sa2v_gxm_inst_vs(bad3, &mm, R, 9, 12, out, &no, why, sizeof why); CHECK(!o);   /* a0-style index: no static bound */
        sa2v_gxm_map mfull; CHECK(sa2v_gxm_map_parse(&mfull, "C 12\nR 0 4 0\nR 8 7 4\nR 66 1 11\nI 0 0 a_v0\nI 3 0 a_v1\nI 5 0 a_v2\nI 10 0 a_v3\nI 5 1 a_v4\nI 5 2 a_v5\nI 5 3 a_v6\n") == 0);
        o = sa2v_gxm_inst_vs(src, &mfull, R, 9, 12, out, &no, why, sizeof why); CHECK(!o && strstr(why, "inputs"));   /* 7 + 6 > 12 */
        /* real cache (argv[2]: a shader cache dir, game-derived text stays local; only counts printed): every <hash>.vs*.cg with its .map */
        if (argc > 2) {
            DIR *d = opendir(argv[2]); struct dirent *e; int nok = 0, nref = 0;
            while (d && (e = readdir(d))) {
                size_t n = strlen(e->d_name);
                if (n < 8 || strcmp(e->d_name + n - 3, ".cg") || !strstr(e->d_name, ".vs")) continue;
                if (argc > 3 && strncmp(e->d_name, argv[3], strlen(argv[3]))) continue;
                char path[512], buf[65536], mb[16384]; snprintf(path, sizeof path, "%s/%.*s.map", argv[2], (int)(n - 3), e->d_name);
                FILE *f = fopen(path, "rb"); size_t r = f ? fread(mb, 1, sizeof mb - 1, f) : 0; if (f) fclose(f); mb[r] = 0;
                if (!r || sa2v_gxm_map_parse(&mm, mb)) continue;
                snprintf(path, sizeof path, "%s/%s", argv[2], e->d_name);
                f = fopen(path, "rb"); r = f ? fread(buf, 1, sizeof buf - 1, f) : 0; if (f) fclose(f); buf[r] = 0;
                o = sa2v_gxm_inst_vs(buf, &mm, R, 9, SA2V_GXM_MAXIN, out, &no, why, sizeof why);
                if (o) { nok++; printf("INST ok %s: %d attributes (c%d..c%d)\n", e->d_name, no, out[0], out[no - 1]); free(o); } else { nref++; printf("INST refused %s: %s\n", e->d_name, why); }
            }
            if (d) closedir(d);
            printf("instancing rewrite: %d programs ok, %d refused\n", nok, nref);
        }
    }
    /* vs_fold (branch vs-fold): .fold file parse, key, wildcard match */
    {
        static sa2v_gxm_fold f;
        const char *txt = "# comment\nL c40.x c52.x c70.x c140.y\n"
                          "5507882cdba5.vs.f0 00000000 00000000 * 40200000\n"
                          "5507882cdba5.vs.f1 3f800000 3f800000 3f800000 40200000\r\n"
                          "bad.row 3f800000 3f800000\n"                    /* too few values: skipped */
                          "bad.row2 3f800000 zz 3f800000 40200000\n"        /* not hex: skipped */
                          "5507882cdba5.vs.f2 3f800000 3f800000 * *\n";
        CHECK(sa2v_gxm_fold_parse(&f, txt) == 3);
        CHECK(f.nl == 4 && f.reg[0] == 40 && f.lane[0] == 0 && f.reg[3] == 140 && f.lane[3] == 1);
        CHECK(!strcmp(f.row[1].name, "5507882cdba5.vs.f1") && f.row[0].any == 4u && f.row[2].any == 12u);
        static float regs[256][4];
        regs[40][0] = 0.0f; regs[52][0] = 0.0f; regs[70][0] = 1.0f; regs[140][1] = 2.5f;
        uint32_t key[SA2V_GXM_FOLD_LANES];
        sa2v_gxm_fold_key(&f, (const float (*)[4])regs, key);
        CHECK(key[3] == 0x40200000u && key[2] == 0x3f800000u);
        CHECK(sa2v_gxm_fold_match(&f, key) == 0);                  /* c70 is '*' in row 0 */
        regs[70][0] = 0.0f; sa2v_gxm_fold_key(&f, (const float (*)[4])regs, key); CHECK(sa2v_gxm_fold_match(&f, key) == 0);
        regs[40][0] = 1.0f; regs[52][0] = 1.0f; regs[70][0] = 1.0f; sa2v_gxm_fold_key(&f, (const float (*)[4])regs, key);
        CHECK(sa2v_gxm_fold_match(&f, key) == 1);
        regs[70][0] = 0.0f; regs[140][1] = 1.5f; sa2v_gxm_fold_key(&f, (const float (*)[4])regs, key);
        CHECK(sa2v_gxm_fold_match(&f, key) == 2);                  /* only c40 / c52 fixed */
        regs[52][0] = -0.0f; sa2v_gxm_fold_key(&f, (const float (*)[4])regs, key);
        CHECK(sa2v_gxm_fold_match(&f, key) == -1);                 /* bits, not values: -0 is not 0 (and not 1) */
        CHECK(sa2v_gxm_fold_parse(&f, "5507882cdba5.vs.f0 00000000\n") == -1);   /* no L line first */
        CHECK(sa2v_gxm_fold_parse(&f, "L c40.q\n") == -1);
        CHECK(sa2v_gxm_fold_parse(&f, "L c40.x\n") == 0);
    }
    /* near_clip default (pt28, R12: the fix was lost once because it lived in the card's run.cfg): the scoped clip is ON in code. Fails if the default
     * goes back to 0 / 1, the definition stops using the macro, the draw path loses its scope test or the event-scene flag is no longer set. */
    {
        CHECK(SA2V_NEAR_CLIP_DEFAULT == 2);
        const char *const gx[] = { "sa2v_gfx_gxm.c", "runtime/gxm/sa2v_gfx_gxm.c", "gxm/sa2v_gfx_gxm.c" };
        const char *const ms[] = { "../native/sa2v_moviesub.c", "runtime/native/sa2v_moviesub.c", "native/sa2v_moviesub.c" };
        char *bx = NULL, *bm = NULL;
        for (int i = 0; i < 3 && !bx; i++) { FILE *f = fopen(gx[i], "rb"); if (f) { bx = calloc(1, 1 << 22); size_t r = fread(bx, 1, (1 << 22) - 1, f); bx[r] = 0; fclose(f); } }
        for (int i = 0; i < 3 && !bm; i++) { FILE *f = fopen(ms[i], "rb"); if (f) { bm = calloc(1, 1 << 20); size_t r = fread(bm, 1, (1 << 20) - 1, f); bm[r] = 0; fclose(f); } }
        CHECK(bx != NULL && bm != NULL);                                                                  /* the sources must be found: no silent pass */
        if (bx) {
            CHECK(strstr(bx, "int sa2v_near_clip = SA2V_NEAR_CLIP_DEFAULT;") != NULL);
            CHECK(strstr(bx, "sa2v_near_clip == 2 && sa2v_near_clip_scene") != NULL);
            CHECK(strstr(bx, "if (ncs && vp->state == 1) vp = prog_nc(vp);") != NULL);
            CHECK(strstr(bx, "if (hit && pcs->nc != ncs) hit = 0;") != NULL);
            CHECK(strstr(bx, "is_vs && sa2v_near_clip == 1,") != NULL);                                   /* the global clip is only mode 1 */
        }
        if (bm) CHECK(strstr(bm, "sa2v_near_clip_scene = (m == 7u || m == 8u);") != NULL);
        free(bx); free(bm);
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
