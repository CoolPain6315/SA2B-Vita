/* d3dx9_42 imports for the D3D9 front end: texture creation, image decode (DDS / TGA / BMP, PNG header only), mip generation,
 * D3DXGetShaderConstantTable with a CTAB parser and the ID3DXConstantTable COM object, plus d3d9.dll!Direct3DCreate9.
 *
 * Argument counts and the D3DX_DEFAULT rules follow OpenSA2 (runtime/sa2_d3d9.c and sa2_imports.c; GPL-3.0, (C) 2026 kittycache),
 * which checked them against the image's call sites. Unlike OpenSA2's recording device this one decodes pixels, because the
 * Vita renderer needs them: DDS levels are copied, BMP/TGA are decoded to A8R8G8B8/X8R8G8B8, missing mip levels of 32-bit
 * textures are box-filtered. PNG and JPEG are NOT decoded yet (header only; the texture exists with the right size and zero
 * pixels, counted in stats.d3dx_header_only); every unsupported conversion traps by name instead of guessing.
 */
#include "sa2v_d3d9.h"
#include "sa2v_d3d9_int.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define D3DX_DEFAULT 0xFFFFFFFFu
#define UNU __attribute__((unused))
#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)

/* ----------------------------------------------------------------------------------------- image containers */
static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

static uint32_t dds_format(uint32_t pf_flags, uint32_t fourcc, uint32_t bits, uint32_t rm, uint32_t gm, uint32_t bm, uint32_t am) {
    if (pf_flags & 0x4u) return (sa2v_fmt_block(fourcc) || fourcc == 111 || fourcc == 112 || fourcc == 113 || fourcc == 114 || fourcc == 115 || fourcc == 116) ? fourcc : 0u;
    if (pf_flags & 0x20000u && bits == 8) return 0;                                  /* luminance/alpha forms: not named */
    if (!(pf_flags & 0x40u)) {
        if ((pf_flags & 0x2u) && bits == 8) return 28;                              /* DDPF_ALPHA only: A8 */
        if ((pf_flags & 0x20000u) && bits == 8) return 50;
        return 0u;
    }
    int alpha = (pf_flags & 0x1u) != 0;
    if (bits == 32) {
        if (rm == 0x00FF0000u && gm == 0x0000FF00u && bm == 0x000000FFu) return alpha && am == 0xFF000000u ? 21u : 22u;
        if (rm == 0x000000FFu && gm == 0x0000FF00u && bm == 0x00FF0000u) return alpha && am == 0xFF000000u ? 32u : 33u;
        return 0u;
    }
    if (bits == 24 && rm == 0x00FF0000u) return 20u;
    if (bits == 16) {
        if (rm == 0xF800u && gm == 0x07E0u && bm == 0x001Fu) return 23u;
        if (rm == 0x7C00u && gm == 0x03E0u && bm == 0x001Fu) return alpha && am == 0x8000u ? 25u : 24u;
        if (rm == 0x0F00u && gm == 0x00F0u && bm == 0x000Fu) return alpha && am == 0xF000u ? 26u : 30u;
        return 0u;
    }
    return 0u;
}

static int looks_like_tga(const uint8_t *p, uint32_t n) {
    if (n < 18) return 0;
    uint32_t cmt = p[1], typ = p[2], w = rd16(p + 12), h = rd16(p + 14), bpp = p[16];
    if (cmt > 1 || !w || !h) return 0;
    if (typ != 1 && typ != 2 && typ != 3 && typ != 9 && typ != 10 && typ != 11) return 0;
    if (bpp != 8 && bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) return 0;
    if ((typ == 1 || typ == 9) != (cmt == 1)) return 0;
    return 1;
}

const char *sa2v_image_parse(const uint8_t *s, uint32_t n, sa2v_image *im) {
    memset(im, 0, sizeof *im);
    im->src = s; im->src_bytes = n; im->depth = 1; im->levels = 1;
    if (n < 16) return "blob too short for any image header";
    if (!memcmp(s, "DDS ", 4)) {
        im->container = SA2V_TEXC_DDS;
        if (n < 128 || rd32(s + 4) != 124u) return "DDS header size is not 124";
        uint32_t flags = rd32(s + 8);
        im->h = rd32(s + 12); im->w = rd32(s + 16);
        im->depth = (flags & 0x800000u) && rd32(s + 24) ? rd32(s + 24) : 1u;
        im->levels = (flags & 0x20000u) && rd32(s + 28) ? rd32(s + 28) : 1u;
        uint32_t pf = rd32(s + 80), fourcc = rd32(s + 84), bits = rd32(s + 88);
        if ((pf & 0x4u) && fourcc == 0x30315844u) return "DDS DX10 extension header is not supported";
        im->fmt = dds_format(pf, fourcc, bits, rd32(s + 92), rd32(s + 96), rd32(s + 100), rd32(s + 104));
        uint32_t caps2 = rd32(s + 112);
        im->cubemap = (caps2 & 0x200u) != 0; im->volume = (caps2 & 0x200000u) != 0;
        if (!im->w || !im->h || !im->fmt) return "DDS pixel format is not one this runtime names";
        im->data = s + 128; im->data_bytes = n - 128;
        im->pixels_decoded = 1;
        im->has_alpha = im->fmt == 21 || im->fmt == 32 || sa2v_fmt_block(im->fmt) >= 16;
        return NULL;
    }
    if (n >= 8 && !memcmp(s, "\x89PNG\r\n\x1a\n", 8)) {
        im->container = SA2V_TEXC_PNG;
        if (n < 33 || memcmp(s + 12, "IHDR", 4)) return "PNG does not start with an IHDR chunk";
        im->w = (rd16(s + 16) << 16 | rd16(s + 18)) ; /* big endian */
        im->w = (uint32_t)s[16] << 24 | (uint32_t)s[17] << 16 | (uint32_t)s[18] << 8 | s[19];
        im->h = (uint32_t)s[20] << 24 | (uint32_t)s[21] << 16 | (uint32_t)s[22] << 8 | s[23];
        im->png_bit_depth = s[24]; im->png_colour_type = s[25];
        /* tRNS walk over the chunk index (no compressed byte touched) */
        uint32_t off = 8; im->png_trns = 0;
        for (unsigned g = 0; g < 64 && off + 12 <= n; g++) {
            uint32_t len = (uint32_t)s[off] << 24 | (uint32_t)s[off + 1] << 16 | (uint32_t)s[off + 2] << 8 | s[off + 3];
            if (!memcmp(s + off + 4, "tRNS", 4)) { im->png_trns = 1; break; }
            if (!memcmp(s + off + 4, "IDAT", 4) || !memcmp(s + off + 4, "IEND", 4)) break;
            if (len > n - off - 12) break;
            off += 12 + len;
        }
        im->has_alpha = im->png_colour_type == 4 || im->png_colour_type == 6 || im->png_trns;
        im->fmt = im->has_alpha ? 21u : 22u;
        if (!im->w || !im->h || im->w > 16384 || im->h > 16384) return "PNG size is out of range";
        im->pixels_decoded = 1;
        return NULL;
    }
    if (s[0] == 'B' && s[1] == 'M') {
        im->container = SA2V_TEXC_BMP;
        if (n < 54) return "BMP too short";
        uint32_t off = rd32(s + 10), hs = rd32(s + 14);
        if (hs < 40) return "BMP: only BITMAPINFOHEADER and later are supported";
        int32_t w = (int32_t)rd32(s + 18), h = (int32_t)rd32(s + 22);
        uint32_t bpp = rd16(s + 28), comp = rd32(s + 30);
        if (w <= 0 || h == 0 || w > 16384 || (h < 0 ? -h : h) > 16384) return "BMP size is out of range";
        if (comp != 0 && !(comp == 3 && bpp == 32)) return "BMP: compressed bitmaps are not supported";
        if (bpp != 8 && bpp != 24 && bpp != 32) return "BMP: only 8, 24 and 32 bits per pixel are supported";
        im->w = (uint32_t)w; im->h = (uint32_t)(h < 0 ? -h : h);
        uint32_t pitch = ((im->w * bpp + 31u) / 32u) * 4u;
        if (off > n || (uint64_t)pitch * im->h > n - off) return "BMP pixel data runs past the blob";
        im->data = s + off; im->data_bytes = n - off;
        im->has_alpha = 0;
        if (bpp == 32) {                        /* HYPOTHESIS: D3DX keeps alpha only when the file has non-zero alpha bytes */
            for (uint32_t y = 0; y < im->h && !im->has_alpha; y++)
                for (uint32_t x = 0; x < im->w; x++) if (im->data[(size_t)y * pitch + 4u * x + 3]) { im->has_alpha = 1; break; }
        }
        im->fmt = im->has_alpha ? 21u : 22u;
        im->pixels_decoded = 1;
        return NULL;
    }
    if (s[0] == 0xFF && s[1] == 0xD8 && s[2] == 0xFF) { im->container = SA2V_TEXC_JPEG; return "JPEG is not supported (no decoder)"; }
    if (looks_like_tga(s, n)) {
        im->container = SA2V_TEXC_TGA;
        uint32_t idlen = s[0], cmt = s[1], typ = s[2], cmlen = rd16(s + 5), cmbits = s[7], w = rd16(s + 12), h = rd16(s + 14), bpp = s[16], desc = s[17];
        uint32_t cmbytes = cmt ? cmlen * ((cmbits + 7u) / 8u) : 0;
        if (18u + idlen + cmbytes > n) return "TGA colour map runs past the blob";
        im->w = w; im->h = h;
        im->data = s + 18 + idlen; im->data_bytes = n - 18 - idlen;
        im->has_alpha = (bpp == 32 && (desc & 0xF) != 0) || (typ == 1 && cmbits == 32);
        if (bpp == 32 && (desc & 0xF) == 0) {            /* declared no alpha bits: still treat a non-zero alpha as alpha (D3DX reads the bytes) */
            im->has_alpha = 1;
        }
        im->fmt = im->has_alpha ? 21u : 22u;
        im->pixels_decoded = 1;
        return NULL;
    }
    return "image container not recognised (not DDS, PNG, BMP, TGA)";
}

int sa2v_png_decode(const uint8_t *s, uint32_t n, uint8_t *dst, uint32_t cap);     /* runtime/d3d9/sa2v_png.c */
int sa2v_image_decode_to(const sa2v_image *im, uint8_t *dst, uint32_t cap) {
    uint32_t w = im->w, h = im->h;
    if ((uint64_t)w * h * 4u > cap) return -1;
    const uint8_t *s = im->src;
    if (im->container == SA2V_TEXC_PNG) return sa2v_png_decode(s, im->src_bytes, dst, cap);
    if (im->container == SA2V_TEXC_BMP) {
        uint32_t off = rd32(s + 10), hs = rd32(s + 14), bpp = rd16(s + 28);
        int32_t hh = (int32_t)rd32(s + 22);
        uint32_t pitch = ((w * bpp + 31u) / 32u) * 4u;
        const uint8_t *pal = s + 14 + hs;
        for (uint32_t y = 0; y < h; y++) {
            const uint8_t *row = s + off + (size_t)(hh > 0 ? h - 1u - y : y) * pitch;
            uint8_t *o = dst + (size_t)y * w * 4u;
            for (uint32_t x = 0; x < w; x++, o += 4) {
                if (bpp == 8) { const uint8_t *e = pal + 4u * row[x]; o[0] = e[0]; o[1] = e[1]; o[2] = e[2]; o[3] = 0xFF; }
                else if (bpp == 24) { o[0] = row[3 * x]; o[1] = row[3 * x + 1]; o[2] = row[3 * x + 2]; o[3] = 0xFF; }
                else { o[0] = row[4 * x]; o[1] = row[4 * x + 1]; o[2] = row[4 * x + 2]; o[3] = im->has_alpha ? row[4 * x + 3] : 0xFF; }
            }
        }
        return 0;
    }
    if (im->container == SA2V_TEXC_TGA) {
        uint32_t typ = s[2], cmlen = rd16(s + 5), cmbits = s[7], bpp = s[16], desc = s[17], first = rd16(s + 3);
        uint32_t bypp = (bpp + 7u) / 8u, cmbyp = (cmbits + 7u) / 8u;
        const uint8_t *cm = s + 18 + s[0];
        const uint8_t *p = cm + (s[1] ? cmlen * cmbyp : 0), *end = s + im->src_bytes;
        int rle = typ >= 9;
        uint32_t total = w * h, i = 0;
        uint32_t run = 0, rawrun = 0; uint8_t pix[4] = {0, 0, 0, 0};
        while (i < total) {
            uint8_t px[4] = {0, 0, 0, 0};
            if (rle) {
                if (!run && !rawrun) {
                    if (p >= end) return -1;
                    uint8_t c = *p++;
                    if (c & 0x80) { run = (c & 0x7Fu) + 1u; if (p + bypp > end) return -1; memcpy(pix, p, bypp); p += bypp; }
                    else rawrun = (c & 0x7Fu) + 1u;
                }
                if (run) { memcpy(px, pix, bypp); run--; }
                else { if (p + bypp > end) return -1; memcpy(px, p, bypp); p += bypp; rawrun--; }
            } else { if (p + bypp > end) return -1; memcpy(px, p, bypp); p += bypp; }
            uint8_t b, g, r, al = 0xFF;
            if (typ == 1 || typ == 9) {
                uint32_t idx = px[0] >= first ? px[0] - first : 0;
                if (idx >= cmlen) return -1;
                const uint8_t *e = cm + idx * cmbyp;
                b = e[0]; g = cmbyp > 1 ? e[1] : e[0]; r = cmbyp > 2 ? e[2] : e[0]; if (cmbyp == 4) al = e[3];
            } else if (typ == 3 || typ == 11) { b = g = r = px[0]; if (bpp == 16) al = px[1]; }
            else if (bpp == 16 || bpp == 15) {
                uint32_t v = px[0] | (uint32_t)px[1] << 8;
                b = (uint8_t)(((v & 31u) * 255u + 15u) / 31u); g = (uint8_t)((((v >> 5) & 31u) * 255u + 15u) / 31u); r = (uint8_t)((((v >> 10) & 31u) * 255u + 15u) / 31u);
                al = (bpp == 16 && (v & 0x8000u)) ? 0xFF : (bpp == 16 && im->has_alpha ? 0 : 0xFF);
            } else { b = px[0]; g = px[1]; r = px[2]; if (bpp == 32) al = px[3]; }
            if (!im->has_alpha) al = 0xFF;
            uint32_t y = i / w, x = i % w;
            uint32_t oy = (desc & 0x20u) ? y : h - 1u - y;
            uint32_t ox = (desc & 0x10u) ? w - 1u - x : x;
            uint8_t *o = dst + ((size_t)oy * w + ox) * 4u;
            o[0] = b; o[1] = g; o[2] = r; o[3] = al;
            i++;
        }
        return 0;
    }
    return -1;
}

/* ----------------------------------------------------------------------------------------- mip generation (32-bit formats) */
int sa2v_dxt_mip_next(uint32_t fmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh);   /* sa2v_dxtmip.c */
static int gen_mips(sa2v_d3d9 *d, sa2v_com_obj *t, uint32_t face, uint32_t from) {
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, t);
    if (sa2v_fmt_block(r->fmt)) {      /* DXT1/3/5: decode, box filter, re-encode (sa2v_dxtmip.c); real D3DX does this too. Capped to 512x512 so a big UI texture never stalls a load. */
        if (r->w * r->h > 512u * 512u) return 0;
        for (uint32_t lv = from + 1; lv < r->levels; lv++) {
            uint32_t sp, dp;
            uint8_t *src = sa2v_d3d9_level_ptr(d, t, face, lv - 1, &sp, NULL, NULL, NULL);
            uint8_t *dst = sa2v_d3d9_level_ptr(d, t, face, lv, &dp, NULL, NULL, NULL);
            if (!src || !dst) return 0;
            if (!sa2v_dxt_mip_next(r->fmt, src, sa2v_level_dim(r->w, lv - 1), sa2v_level_dim(r->h, lv - 1), dst, sa2v_level_dim(r->w, lv), sa2v_level_dim(r->h, lv))) return 0;
        }
        d->stats.d3dx_dxt_mips++;
        return 1;
    }
    if (sa2v_fmt_bpp(r->fmt) != 4) return 0;
    for (uint32_t lv = from + 1; lv < r->levels; lv++) {
        uint32_t sp, dp;
        uint8_t *src = sa2v_d3d9_level_ptr(d, t, face, lv - 1, &sp, NULL, NULL, NULL);
        uint8_t *dst = sa2v_d3d9_level_ptr(d, t, face, lv, &dp, NULL, NULL, NULL);
        if (!src || !dst) return 0;
        uint32_t sw = sa2v_level_dim(r->w, lv - 1), sh = sa2v_level_dim(r->h, lv - 1), dw = sa2v_level_dim(r->w, lv), dh = sa2v_level_dim(r->h, lv);
        for (uint32_t y = 0; y < dh; y++)
            for (uint32_t x = 0; x < dw; x++) {
                uint32_t x0 = x * 2 < sw ? x * 2 : sw - 1, x1 = x * 2 + 1 < sw ? x * 2 + 1 : sw - 1;
                uint32_t y0 = y * 2 < sh ? y * 2 : sh - 1, y1 = y * 2 + 1 < sh ? y * 2 + 1 : sh - 1;
                for (unsigned c = 0; c < 4; c++) {
                    uint32_t sum = src[(size_t)y0 * sp + 4u * x0 + c] + src[(size_t)y0 * sp + 4u * x1 + c] +
                                   src[(size_t)y1 * sp + 4u * x0 + c] + src[(size_t)y1 * sp + 4u * x1 + c];
                    dst[(size_t)y * dp + 4u * x + c] = (uint8_t)((sum + 2u) / 4u);
                }
            }
    }
    return 1;
}

/* lock_release bit 4 (sa2v_relock.h): the CPU work of a texture load (PNG decode into the level store, box-filter mips) touches only that texture's own pixel
 * memory; run it without the runtime lock (RLHOLD elf-dips1: D3DXCreateTextureFromFileInMemoryEx held it 72 times, up to 140 ms, 2.1 s in all). */
#include "../imports/sa2v_relock.h"
static int gen_mips_rel(sa2v_d3d9 *d, sa2v_com_obj *t, uint32_t face, uint32_t from) {
    void *tok = REL_BEGIN(SA2V_REL_D3DX);
    const int r = gen_mips(d, t, face, from);
    REL_END(SA2V_REL_D3DX, tok);
    return r;
}
static int decode_rel(const sa2v_image *im, uint8_t *dst, uint32_t bytes) {
    void *tok = REL_BEGIN(SA2V_REL_D3DX);
    const int r = sa2v_image_decode_to(im, dst, bytes);
    REL_END(SA2V_REL_D3DX, tok);
    return r;
}
/* ----------------------------------------------------------------------------------------- Direct3DCreate9 */
H(h_Direct3DCreate9) {
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (!d) { sa2v_trap(rt, "unimplemented import d3d9.dll!Direct3DCreate9: no D3D9 front end attached (sa2v_d3d9_attach)"); return 0; }
    sa2v_com_obj *o = sa2v_d3d9_new_object(d, SA2V_T_D3D9);
    if (!o) return 0;
    sa2v_d3dx_notify(d, SA2V_D3DX_DIRECT3D_CREATE9, 1, a, o->addr, NULL, 0, NULL, 0);
    return o->addr;
}

/* ----------------------------------------------------------------------------------------- D3DX texture imports */
static sa2v_d3d9 *need(sa2v_rt *rt, const char *entry, uint32_t device) {
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (!d) { sa2v_trap(rt, "d3dx9_42!%s: no D3D9 front end attached", entry); return NULL; }
    if (!device || device != d->device) {
        sa2v_trap(rt, "d3dx9_42!%s from %#x: device %#x is not the device this runtime created (%#x): the caller's frame has drifted", entry, rt->cur_caller, device, d->device);
        return NULL;
    }
    return d;
}
static int is_default(uint32_t v) { return v == 0 || v >= 0xFFFFFFFEu; }

H(h_D3DXCreateTexture) {         /* (device, w, h, levels, usage, fmt, pool, ppTex) */
    sa2v_d3d9 *d = need(rt, "D3DXCreateTexture", a[0]); if (!d) return 0;
    if (!a[7] || !a[1] || !a[2]) return SA2V_D3DERR_INVALIDCALL;
    uint32_t fmt = is_default(a[5]) ? 21u : a[5];
    if (!sa2v_fmt_bpp(fmt) && !sa2v_fmt_block(fmt)) { sa2v_trap(rt, "d3dx9_42!D3DXCreateTexture: format %#x has no byte layout", fmt); return 0; }
    sa2v_com_obj *t = sa2v_d3d9_make_tex(d, SA2V_T_TEXTURE, a[1], a[2], 1, is_default(a[3]) ? 0u : a[3], a[4], fmt, a[6]);
    if (!t) return SA2V_D3DERR_OUTOFVIDEOMEMORY;
    sa2v_wr32(rt, a[7], t->addr);
    d->stats.d3dx_calls++;
    sa2v_d3dx_notify(d, SA2V_D3DX_CREATE_TEXTURE, 8, a, 0, NULL, 0, NULL, t->addr);
    return 0;
}
H(h_D3DXCreateCubeTexture) {     /* (device, size, levels, usage, fmt, pool, pp) */
    sa2v_d3d9 *d = need(rt, "D3DXCreateCubeTexture", a[0]); if (!d) return 0;
    if (!a[6] || !a[1]) return SA2V_D3DERR_INVALIDCALL;
    uint32_t fmt = is_default(a[4]) ? 21u : a[4];
    sa2v_com_obj *t = sa2v_d3d9_make_tex(d, SA2V_T_CUBETEX, a[1], a[1], 1, is_default(a[2]) ? 0u : a[2], a[3], fmt, a[5]);
    if (!t) return SA2V_D3DERR_OUTOFVIDEOMEMORY;
    sa2v_wr32(rt, a[6], t->addr); d->stats.d3dx_calls++;
    sa2v_d3dx_notify(d, SA2V_D3DX_CREATE_CUBE, 7, a, 0, NULL, 0, NULL, t->addr);
    return 0;
}
H(h_D3DXCreateVolumeTexture) {   /* (device, w, h, depth, levels, usage, fmt, pool, pp) */
    sa2v_d3d9 *d = need(rt, "D3DXCreateVolumeTexture", a[0]); if (!d) return 0;
    if (!a[8] || !a[1] || !a[2] || !a[3]) return SA2V_D3DERR_INVALIDCALL;
    uint32_t fmt = is_default(a[6]) ? 21u : a[6];
    sa2v_com_obj *t = sa2v_d3d9_make_tex(d, SA2V_T_VOLTEX, a[1], a[2], a[3], is_default(a[4]) ? 0u : a[4], a[5], fmt, a[7]);
    if (!t) return SA2V_D3DERR_OUTOFVIDEOMEMORY;
    sa2v_wr32(rt, a[8], t->addr); d->stats.d3dx_calls++;
    sa2v_d3dx_notify(d, SA2V_D3DX_CREATE_VOLUME, 9, a, 0, NULL, 0, NULL, t->addr);
    return 0;
}

static void put_image_info(sa2v_rt *rt, uint32_t p, const sa2v_image *im, uint32_t rtype) {
    static const uint32_t iff[6] = {0xFFFFFFFFu, 4u, 3u, 0u, 1u, 2u};      /* container -> D3DXIMAGE_FILEFORMAT */
    uint32_t v[7] = {im->w, im->h, im->depth, im->levels, im->fmt, rtype, iff[im->container < 6 ? im->container : 0]};
    sa2v_wr(rt, p, v, 28);
}

/* Resident PNG pixels (menu_resident, 2026-11-12). Why: every return to the main menu from another frontend screen (Emblem Results, Sound
 * Test, Settings ...) re-creates the two title backgrounds SOC\alphatitle\dlc_title_menu_1/2.png through 0x41D490: 224 + 231 ms of PNG
 * decode on the menu thread (evidence/ov-20261112/r9-menu-w5, LOADWAIT 67 / 68). What: while sa2v_d3dx_png_cache is set (sa2v_mainmenu.c,
 * for that folder only) the decoded level-0 pixels are kept, keyed by the file bytes (size + FNV-1a of all of them), and the next create
 * of the same file copies them instead of decoding. Same pixels by construction; the rest of the create path is unchanged. Dropped with
 * the SOC read cache (texture bank reset, before a movie). Memory: one physically-contiguous block per image on the Vita (the pool the
 * read cache uses), at most PC_N images of at most 8 MB. */
int sa2v_d3dx_png_cache;                        /* set by the caller for the duration of one loader call */
unsigned sa2v_d3dx_pngcache_hits, sa2v_d3dx_pngcache_fills;
#define PC_N 4
static struct { uint8_t *px; uint32_t bytes, size, hash; int uid; } pc[PC_N];
#if defined(__arm__)
#  include <psp2/kernel/sysmem.h>
static uint8_t *pc_alloc(uint32_t bytes, int *uid) {
    void *base = NULL;
    const SceUID u = sceKernelAllocMemBlock("sa2v_pngcache", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, (int)((bytes + 0xFFFFFu) & ~0xFFFFFu), NULL);
    if (u < 0 || sceKernelGetMemBlockBase(u, &base) < 0) { if (u >= 0) sceKernelFreeMemBlock(u); *uid = -1; return NULL; }
    *uid = u; return base;
}
static void pc_free(uint8_t *p, int uid) { (void)p; if (uid >= 0) sceKernelFreeMemBlock(uid); }
#else
static uint8_t *pc_alloc(uint32_t bytes, int *uid) { *uid = 0; return malloc(bytes); }
static void pc_free(uint8_t *p, int uid) { (void)uid; free(p); }
#endif
static uint32_t pc_hash(const uint8_t *s, uint32_t n) { uint32_t h = 2166136261u; for (uint32_t i = 0; i < n; i++) h = (h ^ s[i]) * 16777619u; return h; }
static int pc_get(uint32_t hash, uint32_t size, uint8_t *dst, uint32_t bytes) {
    for (int i = 0; i < PC_N; i++) if (pc[i].px && pc[i].hash == hash && pc[i].size == size && pc[i].bytes == bytes) {
        memcpy(dst, pc[i].px, bytes); sa2v_d3dx_pngcache_hits++; return 1;
    }
    return 0;
}
static void pc_put(uint32_t hash, uint32_t size, const uint8_t *src, uint32_t bytes) {
    if (bytes > (8u << 20)) return;
    for (int i = 0; i < PC_N; i++) if (!pc[i].px) {
        pc[i].px = pc_alloc(bytes, &pc[i].uid);
        if (!pc[i].px) return;
        memcpy(pc[i].px, src, bytes); pc[i].bytes = bytes; pc[i].size = size; pc[i].hash = hash; sa2v_d3dx_pngcache_fills++;
        return;
    }
}
void sa2v_d3dx_pngcache_drop(void) {
    for (int i = 0; i < PC_N; i++) if (pc[i].px) { pc_free(pc[i].px, pc[i].uid); pc[i].px = NULL; pc[i].bytes = 0; }
}
/* A texture that D3DX could not fill with pixels (a PNG the game asks to rescale, an interlaced PNG, a volume): it used to be left with
 * whatever the pool held (black when fresh, garbage when reused: the garbled Riders Tails life icon, Jast 2026-11-15). Now it is
 * logged (bounded, with who asked and a content hash: the file has no name) and, for a plain 2D 32-bit texture, filled with an
 * opaque mid-grey so the failure is visible instead of black. */
unsigned sa2v_cs_texnopix;   /* run.cfg cut_sweep (sa2v_cutsweep.c): TEXNOPIX events, counted past the 48 logged lines */
static void header_only_fallback(sa2v_rt *rt, sa2v_d3d9 *d, sa2v_com_obj *t, sa2v_d3d_res *r, const sa2v_image *im, const uint8_t *s,
                                 uint32_t size, uint32_t w, uint32_t h, uint32_t fmt, unsigned kind, const char *entry, int *decoded) {
    static unsigned logged;
    sa2v_cs_texnopix++;
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < size; i += (size > 4096u ? 7u : 1u)) hash = (hash ^ s[i]) * 16777619u;
    if (logged++ < 48u && rt->trace_fn) {
        char msg[200];
        snprintf(msg, sizeof msg, "TEXNOPIX %s id %u file %ux%u container %u -> %ux%u fmt %#x kind %u caller %08x size %u hash %08x%s",
                 entry, (unsigned)(t - d->com->objs) + 1u, im->w, im->h, (unsigned)im->container, w, h, fmt, kind, rt->cur_caller, size, hash,
                 (kind == SA2V_T_TEXTURE && (fmt == 21 || fmt == 22)) ? " (grey fallback)" : "");
        rt->trace_fn(rt->trace_ctx, msg);
    }
    if (kind == SA2V_T_TEXTURE && (fmt == 21 || fmt == 22)) {
        uint32_t pitch, rows, bytes;
        uint8_t *dst = sa2v_d3d9_level_ptr(d, t, 0, 0, &pitch, &rows, &bytes, NULL);
        if (dst) {
            for (uint32_t i = 0; i + 3 < bytes; i += 4) { dst[i] = 0x80; dst[i + 1] = 0x80; dst[i + 2] = 0x80; dst[i + 3] = 0xFF; }
            if (r->levels > 1) gen_mips(d, t, 0, 0);
            *decoded = 1;
        }
    }
}

/* The shared body of the three FromFileInMemory creators. kind: SA2V_T_TEXTURE / CUBETEX / VOLTEX. */
extern int sa2v_d3dx_lazy_png; extern unsigned sa2v_d3dx_lazy_live, sa2v_d3dx_lazy_made;
static int lazy_keep(sa2v_d3d_res *r, const uint8_t *s, uint32_t size) {      /* 1 = the file bytes are kept for a later decode */
    if (r->lazy_src || size > (2u << 20)) return 0;
    uint8_t *c = malloc(size);
    if (!c) return 0;
    memcpy(c, s, size);
    r->lazy_src = c; r->lazy_size = size; sa2v_d3dx_lazy_live++; sa2v_d3dx_lazy_made++;
    return 1;
}
static uint32_t from_memory(sa2v_rt *rt, const uint32_t *a, unsigned kind, const char *entry, uint32_t entry_id, unsigned argc,
                            uint32_t src, uint32_t size, uint32_t want_w, uint32_t want_h, uint32_t want_d, uint32_t want_levels,
                            uint32_t usage, uint32_t want_fmt, uint32_t pool, uint32_t info, uint32_t out) {
    sa2v_d3d9 *d = need(rt, entry, a[0]); if (!d) return 0;
    if (!out) return SA2V_D3DERR_INVALIDCALL;
    if (!src || size < 16u) { sa2v_trap(rt, "d3dx9_42!%s from %#x: the source blob (%u bytes) is too short for an image header", entry, rt->cur_caller, size); return 0; }
    const uint8_t *s = sa2v_gp(rt, src, size);
    if (!s) return 0;
    sa2v_image im;
    const char *why = sa2v_image_parse(s, size, &im);
    if (why) { sa2v_trap(rt, "d3dx9_42!%s from %#x: %s (blob of %u bytes begins %02x%02x%02x%02x%02x%02x%02x%02x)", entry, rt->cur_caller, why, size,
                         s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]); return 0; }
    if (kind == SA2V_T_CUBETEX && !im.cubemap) { sa2v_trap(rt, "d3dx9_42!%s: the image is not a cube map (DDS caps2 lacks CUBEMAP): the faces would be invented", entry); return 0; }
    if (kind == SA2V_T_VOLTEX && !im.volume) { sa2v_trap(rt, "d3dx9_42!%s: the image is not a volume texture: the slices would be invented", entry); return 0; }
    uint32_t w = is_default(want_w) ? im.w : want_w, h = is_default(want_h) ? im.h : want_h;
    uint32_t depth = kind == SA2V_T_VOLTEX ? (is_default(want_d) ? im.depth : want_d) : 1u;
    if (kind == SA2V_T_CUBETEX) h = w;
    uint32_t fmt = is_default(want_fmt) ? im.fmt : want_fmt;
    if ((w != im.w || h != im.h || (kind == SA2V_T_VOLTEX && depth != im.depth)) && im.container != SA2V_TEXC_PNG) {
        sa2v_trap(rt, "d3dx9_42!%s from %#x: scaling %ux%u to %ux%u is not implemented", entry, rt->cur_caller, im.w, im.h, w, h); return 0;
    }
    if (fmt != im.fmt && !((fmt == 21 || fmt == 22) && (im.fmt == 21 || im.fmt == 22))) {
        sa2v_trap(rt, "d3dx9_42!%s from %#x: converting format %#x to %#x is not implemented", entry, rt->cur_caller, im.fmt, fmt); return 0;
    }
    uint32_t full = sa2v_full_chain(w, h);
    uint32_t levels = is_default(want_levels) ? (im.levels > 1 ? im.levels : full) : want_levels;
    if (levels > full) levels = full;
    sa2v_com_obj *t = sa2v_d3d9_make_tex(d, kind, w, h, depth, levels, usage, fmt, pool);
    if (!t) return SA2V_D3DERR_OUTOFVIDEOMEMORY;
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, t);
    /* A bounded, opt-in source fingerprint for the missing pickup-HUD sprite trace. The generic
     * game loader calls this same import for many unrelated assets, so record the actual blob and
     * its caller chain alongside TEXSRC's texture id. The normal runtime leaves this entirely off. */
    if (d->cfg.tex_source_diag && im.container == SA2V_TEXC_DDS && fmt == 0x31545844u && w <= 128u && h <= 128u) {
        static unsigned source_logged;
        uint32_t id = (uint32_t)(t - d->com->objs) + 1u;
        if (id >= 800u && id <= 1200u && source_logged < 64u && rt->trace_fn) {
            extern __thread uint32_t sa2v_com_guest_return;
            extern __thread uint32_t sa2v_com_guest_stack;
            uint32_t hash = 2166136261u;
            for (uint32_t i = 0; i < size; i++) hash = (hash ^ s[i]) * 16777619u;
            uint32_t outer = 0, outer2 = 0, outer3 = 0;
            const uint32_t caller = sa2v_com_guest_return ? sa2v_com_guest_return : rt->cur_caller;
            const uint32_t sp = sa2v_com_guest_stack;
            if (sp >= rt->lo && sp <= rt->hi - 112u) {
                memcpy(&outer,  rt->mem + sp + 32u, 4u);
                memcpy(&outer2, rt->mem + sp + 64u, 4u);
                memcpy(&outer3, rt->mem + sp + 96u, 4u);
            }
            char msg[176];
            snprintf(msg, sizeof msg,
                     "TEXSRC_DATA id %u src %08x bytes %u hash %08x caller %08x chain %08x/%08x/%08x",
                     id, src, size, hash, caller, outer, outer2, outer3);
            rt->trace_fn(rt->trace_ctx, msg);
            source_logged++;
        }
    }
    r->src_container = im.container;
    uint32_t faces = kind == SA2V_T_CUBETEX ? 6u : 1u;
    int decoded = 0;
    if (sa2v_d3dx_lazy_png && kind == SA2V_T_TEXTURE && im.container == SA2V_TEXC_PNG && w == im.w && h == im.h && lazy_keep(r, s, size)) {
        /* lazy PNG: the file bytes are kept, the pixels are decoded when the texture is first bound or locked (sa2v_d3dx_realise) */
    } else
    if (kind == SA2V_T_VOLTEX || (im.container == SA2V_TEXC_PNG && (w != im.w || h != im.h))) {
        d->stats.d3dx_header_only++;          /* no pixels: volume slices / a PNG that D3DX would rescale are not decoded here */
        header_only_fallback(rt, d, t, r, &im, s, size, w, h, fmt, kind, entry, &decoded);
    } else if (im.container == SA2V_TEXC_DDS) {
        uint32_t file_levels = im.levels < r->levels ? im.levels : r->levels;
        uint32_t pos = 0;
        for (uint32_t f = 0; f < faces; f++) {
            if (f > 0 && im.levels > file_levels) {           /* face-major: skip the file levels beyond ours */
                for (uint32_t lv = file_levels; lv < im.levels; lv++) pos += sa2v_fmt_pitch(im.fmt, sa2v_level_dim(im.w, lv)) * sa2v_fmt_rows(im.fmt, sa2v_level_dim(im.h, lv));
            }
            for (uint32_t lv = 0; lv < file_levels; lv++) {
                uint32_t pitch, rows, bytes;
                uint8_t *dst = sa2v_d3d9_level_ptr(d, t, f, lv, &pitch, &rows, &bytes, NULL);
                uint32_t need_b = sa2v_fmt_pitch(im.fmt, sa2v_level_dim(im.w, lv)) * sa2v_fmt_rows(im.fmt, sa2v_level_dim(im.h, lv));
                if (!dst || pos + need_b > im.data_bytes) {
                    sa2v_d3d9_release_obj(d, t);
                    return SA2V_D3DXERR_INVALIDDATA;
                }
                memcpy(dst, im.data + pos, need_b); pos += need_b;
            }
            if (im.levels > file_levels && f == 0 && faces == 1) { /* nothing else to skip */ }
            if (file_levels < r->levels) {
                if (!gen_mips_rel(d, t, f, file_levels - 1)) d->stats.d3dx_header_only++;
            }
        }
        decoded = 1;
    } else {
        uint32_t pitch, rows, bytes;
        uint8_t *dst = sa2v_d3d9_level_ptr(d, t, 0, 0, &pitch, &rows, &bytes, NULL);
        const int pc_use = sa2v_d3dx_png_cache && kind == SA2V_T_TEXTURE && im.container == SA2V_TEXC_PNG && dst;
        const uint32_t pc_h = pc_use ? pc_hash(s, size) : 0u;
        if (pc_use && pc_get(pc_h, size, dst, bytes)) {
            /* resident PNG pixels: the bytes this same file decoded to last time */
        } else {
        if (!dst || decode_rel(&im, dst, bytes) != 0) {
            if (im.container == SA2V_TEXC_PNG && dst) { memset(dst, 0, bytes); d->stats.d3dx_header_only++; header_only_fallback(rt, d, t, r, &im, s, size, w, h, fmt, kind, entry, &decoded); goto png_failed; }   /* e.g. interlaced PNG: as before (zero pixels) */
            sa2v_d3d9_release_obj(d, t); return SA2V_D3DXERR_INVALIDDATA;
        }
        if (pc_use) pc_put(pc_h, size, dst, bytes);
        }
        if (fmt == 22) for (uint32_t i = 3; i < bytes; i += 4) dst[i] = 0xFF;
        if (r->levels > 1) gen_mips_rel(d, t, 0, 0);
        decoded = 1;
    }
png_failed:
    if (decoded) {
        for (uint32_t f = 0; f < faces; f++) for (uint32_t lv = 0; lv < r->levels; lv++) sa2v_d3d9_level_uploaded(d, t, f, lv, 1);
        d->stats.d3dx_decoded++;
    } else {
        /* header-only texture: tell the backend nothing (it has no pixels to take) */
    }
    if (info) put_image_info(rt, info, &im, kind == SA2V_T_CUBETEX ? 5u : kind == SA2V_T_VOLTEX ? 4u : 3u);
    sa2v_wr32(rt, out, t->addr);
    d->stats.d3dx_calls++;
    uint32_t desc[22]; memset(desc, 0, sizeof desc);
    desc[0] = t->addr; desc[1] = im.container; desc[2] = kind == SA2V_T_CUBETEX ? 1u : kind == SA2V_T_VOLTEX ? 2u : 0u;
    desc[3] = w; desc[4] = h; desc[5] = depth; desc[6] = r->levels; desc[7] = fmt;
    desc[8] = im.w; desc[9] = im.h; desc[10] = im.depth; desc[11] = im.levels; desc[12] = im.fmt;
    desc[13] = want_levels == 0 || want_levels == D3DX_DEFAULT ? (im.levels > 1 ? 2u : 3u) : 1u;     /* levels_from: STATED 2 / API 3 / CALLER 1 */
    desc[14] = is_default(want_fmt) ? 2u : 1u; desc[15] = (is_default(want_w) && is_default(want_h)) ? 2u : 1u;
    desc[16] = im.png_bit_depth; desc[17] = im.png_colour_type; desc[18] = 0; desc[19] = im.png_trns;
    desc[20] = sa2v_chain_bytes(w, h, fmt, r->levels); desc[21] = sa2v_fmt_pitch(fmt, w) * sa2v_fmt_rows(fmt, h);
    sa2v_d3dx_notify(d, entry_id, argc, a, 0, s, size, desc, t->addr);
    sa2v_d3d9_store_done(d, t, 0);       /* the backend has every level now; freed soon (a D3DXFilterTexture may follow) */
    return 0;
}
/* Lazy PNG decode (2026-11-12, menu stutter). Why: every File Select -> main menu transition the game creates the four textures of the
 * online leaderboard panel through its SOC loader 0x41D490 (bg 1024x1024, font 512x128, text 1024x512, message 1024x1024 PNG; 2.6 Mpx
 * plus mips), about 1 s of PNG decode + mip generation on the menu thread (evidence/ov-20261112/mw11-menu-w3-1, r7-menu-w3-1). This port
 * hides every entry to that panel (sa2v_mainmenu.c / sa2v_mods.c / the offline Steam stub), so the pixels are never shown.
 * What: while sa2v_d3dx_lazy_png is set (sa2v_mainmenu.c sets it around 0x41D490 calls for "SOC\\leaderboards\\..." with menu_resident=1),
 * a 2D PNG texture is created with its real size, format and levels but its file bytes are only copied; the decode, the mips and the
 * upload run when the texture is first bound for drawing (sa2v_d3d9_fe_tex_id) or locked. The pixels then are the same as today's.
 * A texture that is never used never pays; one that is used pays once, at its first use. */
int sa2v_d3dx_lazy_png;                         /* set by the caller for the duration of one loader call */
unsigned sa2v_d3dx_lazy_live, sa2v_d3dx_lazy_made, sa2v_d3dx_lazy_realised;
int sa2v_d3dx_realise(sa2v_d3d9 *d, sa2v_com_obj *t) {
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, t);
    uint8_t *src = r->lazy_src; const uint32_t size = r->lazy_size;
    if (!src) return 0;
    r->lazy_src = NULL; r->lazy_size = 0;
    if (sa2v_d3dx_lazy_live) sa2v_d3dx_lazy_live--;
    sa2v_d3dx_lazy_realised++;
    sa2v_image im;
    if (!sa2v_image_parse(src, size, &im)) {
        uint32_t pitch, rows, bytes;
        uint8_t *dst = sa2v_d3d9_level_ptr(d, t, 0, 0, &pitch, &rows, &bytes, NULL);
        if (dst && sa2v_image_decode_to(&im, dst, bytes) == 0) {
            if (r->fmt == 22) for (uint32_t i = 3; i < bytes; i += 4) dst[i] = 0xFF;
            if (r->levels > 1) gen_mips(d, t, 0, 0);
            for (uint32_t lv = 0; lv < r->levels; lv++) sa2v_d3d9_level_uploaded(d, t, 0, lv, 1);
            d->stats.d3dx_decoded++;
        } else if (dst) {   /* a PNG it cannot decode: opaque mid-grey (visible) instead of zero; the eager path logs it (TEXNOPIX) */
            for (uint32_t i = 0; i + 3 < bytes; i += 4) { dst[i] = 0x80; dst[i + 1] = 0x80; dst[i + 2] = 0x80; dst[i + 3] = 0xFF; }
            if (r->levels > 1) gen_mips(d, t, 0, 0);
            for (uint32_t lv = 0; lv < r->levels; lv++) sa2v_d3d9_level_uploaded(d, t, 0, lv, 1);
            d->stats.d3dx_header_only++;
        }
        sa2v_d3d9_store_done(d, t, 0);
    }
    free(src);
    return 1;
}
void sa2v_d3dx_lazy_drop(sa2v_d3d_res *r) {      /* the texture is destroyed before it was ever used */
    if (!r->lazy_src) return;
    free(r->lazy_src); r->lazy_src = NULL; r->lazy_size = 0;
    if (sa2v_d3dx_lazy_live) sa2v_d3dx_lazy_live--;
}
extern uint64_t sa2v_plat_mono_us(void);
#include "../imports/sa2v_loadprof.h"
static uint32_t from_memory_timed(sa2v_rt *rt, const uint32_t *a, unsigned kind, const char *entry, uint32_t entry_id, unsigned argc,
                                  uint32_t src, uint32_t size, uint32_t want_w, uint32_t want_h, uint32_t want_d, uint32_t want_levels,
                                  uint32_t usage, uint32_t want_fmt, uint32_t pool, uint32_t info, uint32_t out) {
#if !defined(__arm__)
    if (getenv("SA2V_D3DX_FAILDIAG")) {
        const uint32_t r0 = from_memory(rt, a, kind, entry, entry_id, argc, src, size, want_w, want_h, want_d, want_levels, usage, want_fmt, pool, info, out);
        uint32_t ov = 0; const uint8_t *op = out ? sa2v_gp(rt, out, 4) : NULL; if (op) memcpy(&ov, op, 4);
        fprintf(stderr, "D3DXDIAG %s hr %08x size %u want %ux%u levels %u fmt %#x pool %u -> %08x\n", entry, r0, size, want_w, want_h, want_levels, want_fmt, pool, ov);
        return r0;
    }
#endif
    if (!sa2v_loadprof_on)
        return from_memory(rt, a, kind, entry, entry_id, argc, src, size, want_w, want_h, want_d, want_levels, usage, want_fmt, pool, info, out);
    const uint64_t t0 = sa2v_plat_mono_us();
    const uint32_t r = from_memory(rt, a, kind, entry, entry_id, argc, src, size, want_w, want_h, want_d, want_levels, usage, want_fmt, pool, info, out);
    sa2v_loadprof_d3dx_us += sa2v_plat_mono_us() - t0; sa2v_loadprof_d3dx_n++; sa2v_loadprof_d3dx_bytes += size;
    return r;
}
H(h_D3DXCreateTextureFromFileInMemoryEx) {
    return from_memory_timed(rt, a, SA2V_T_TEXTURE, "D3DXCreateTextureFromFileInMemoryEx", SA2V_D3DX_TEXTURE_FROM_MEMORY, 15,
                       a[1], a[2], a[3], a[4], 1, a[5], a[6], a[7], a[8], a[12], a[14]);
}
H(h_D3DXCreateCubeTextureFromFileInMemoryEx) {
    return from_memory(rt, a, SA2V_T_CUBETEX, "D3DXCreateCubeTextureFromFileInMemoryEx", SA2V_D3DX_CUBE_FROM_MEMORY, 14,
                       a[1], a[2], a[3], a[3], 1, a[4], a[5], a[6], a[7], a[11], a[13]);
}
H(h_D3DXCreateVolumeTextureFromFileInMemoryEx) {
    return from_memory(rt, a, SA2V_T_VOLTEX, "D3DXCreateVolumeTextureFromFileInMemoryEx", SA2V_D3DX_VOLUME_FROM_MEMORY, 16,
                       a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[13], a[15]);
}
H(h_D3DXFilterTexture) {         /* (pBaseTexture, pPalette, SrcLevel, Filter) */
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (!d) { sa2v_trap(rt, "d3dx9_42!D3DXFilterTexture: no D3D9 front end attached"); return 0; }
    sa2v_com_obj *t = sa2v_d3d9_obj(d, a[0]);
    sa2v_d3d_res *r = t ? sa2v_d3d9_resof(d, t) : NULL;
    if (!r || !r->live || (r->kind != SA2V_T_TEXTURE && r->kind != SA2V_T_CUBETEX)) return SA2V_D3DERR_INVALIDCALL;
    if (a[2] >= r->levels) return SA2V_D3DERR_INVALIDCALL;
    uint32_t faces = r->kind == SA2V_T_CUBETEX ? 6u : 1u;
    if (r->store_dropped && !r->store) {
        /* the source level's bytes went to the backend and its store was freed: mips made from a fresh (zero) store
         * would overwrite good ones. Counted (sa2v_d3d9_store_relocks); the backend keeps what it has. */
        sa2v_d3d9_store_refill(d, t, "D3DXFilterTexture", a[2], 0);
        faces = 0;
    }
    for (uint32_t f = 0; f < faces; f++) {
        if (!gen_mips(d, t, f, a[2])) { d->stats.d3dx_header_only++; continue; }
        for (uint32_t lv = a[2] + 1; lv < r->levels; lv++) sa2v_d3d9_level_uploaded(d, t, f, lv, 1);
    }
    d->stats.d3dx_calls++;
    sa2v_d3dx_notify(d, SA2V_D3DX_FILTER_TEXTURE, 4, a, 0, NULL, 0, NULL, 0);
    sa2v_d3d9_store_done(d, t, 1);
    return 0;
}

/* D3DXLoadSurfaceFromSurface(pDestSurface, pDestPalette, pDestRect, pSrcSurface, pSrcPalette, pSrcRect, Filter,
 * ColorKey): a surface-to-surface copy. The game copies the back buffer into a 960x544 X8R8G8B8 texture for its pause
 * screen and when a stage load starts (the loading screen then draws that texture behind "Now Loading": the stage title
 * card). Both surfaces must be live; the copy itself is the backend's (it owns the pixels): it gets the call through
 * on_d3dx with the surfaces' backend ids (dst_id / src_id). */
H(h_D3DXLoadSurfaceFromSurface) {
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (!d) { sa2v_trap(rt, "d3dx9_42!D3DXLoadSurfaceFromSurface: no D3D9 front end attached"); return 0; }
    if (!sa2v_d3d9_obj(d, a[0]) || !sa2v_d3d9_obj(d, a[3])) return SA2V_D3DERR_INVALIDCALL;
    d->stats.d3dx_calls++;
    /* The copy reads all earlier draws, including the final queued font batch.
     * A backend GPU fence cannot see vertices still held in the front end. */
    /* dips3: phase timing (LOADSURF line over 30 ms) and lock_release bit 8: the flush + the backend copy run without the runtime lock (RLHOLD elf-dips1: 6 holds, up to 218 ms) */
    extern void sa2v_files_log(const char *) __attribute__((weak));
    static unsigned logged; const uint64_t s0 = sa2v_plat_mono_us();
    void *rel_tok = REL_BEGIN(SA2V_REL_SURF);
    sa2v_d3d9_pm_flush(d);
    const uint64_t s1 = sa2v_plat_mono_us();
    sa2v_d3d9_upload_forget(d, a[0]);                 /* the backend writes the destination: its next UnlockRect must upload */
    if (d->be.on_d3dx) {
        sa2v_gfx_d3dx c; memset(&c, 0, sizeof c);
        c.rt = d->rt; c.entry = SA2V_D3DX_LOAD_SURFACE; c.argc = 8; c.args = a;
        c.dst_id = sa2v_d3d9_idx(d, a[0]); c.src_id = sa2v_d3d9_idx(d, a[3]);
        d->be.on_d3dx(d->be.ctx, &c);
    }
    REL_END(SA2V_REL_SURF, rel_tok);
    const uint64_t s2 = sa2v_plat_mono_us();
    if (sa2v_files_log && s2 - s0 >= 30000u && logged < 40u) {
        char m[160]; logged++;
        snprintf(m, sizeof m, "LOADSURF %.1f ms: pm_flush %.1f ms, backend copy %.1f ms (released %d)", (s2 - s0) / 1000.0, (s1 - s0) / 1000.0, (s2 - s1) / 1000.0, rel_tok != NULL);
        sa2v_files_log(m);
    }
    return 0;
}

/* ----------------------------------------------------------------------------------------- CTAB */
int sa2v_ctab_find(const uint8_t *s, uint32_t bytes, uint32_t *off, uint32_t *len) {
    if (bytes < 8) return 0;
    uint32_t ntok = bytes / 4u;
    uint32_t ver = rd32(s);
    int sm2 = (ver >> 16) >= 0xFFFEu && (ver & 0xFFFFu) >= 0x0200u;
    uint32_t i = 1;
    while (i < ntok) {
        uint32_t t = rd32(s + 4u * i);
        if (t == 0x0000FFFFu) return 0;
        if ((t & 0xFFFFu) == 0xFFFEu) {
            uint32_t cl = (t >> 16) & 0x7FFFu;
            if (i + 1u + cl > ntok) return 0;
            if (cl >= 1 && rd32(s + 4u * (i + 1)) == 0x42415443u) { *off = 4u * (i + 2); *len = 4u * (cl - 1u); return 1; }
            i += 1u + cl; continue;
        }
        if (sm2) { i += 1u + ((t >> 24) & 0xFu); continue; }
        if ((t & 0xFFFFu) == 0x0051u) { i += 5u; continue; }
        i++;
        while (i < ntok && (rd32(s + 4u * i) & 0x80000000u) && rd32(s + 4u * i) != 0x0000FFFFu) i++;
    }
    return 0;
}
const char *sa2v_ctab_check(const uint8_t *c, uint32_t len, uint32_t *nconst) {
    if (len < 28) return "CTAB shorter than its header";
    if (rd32(c) != 28u) return "CTAB header size is not 28";
    uint32_t n = rd32(c + 12), info = rd32(c + 16);
    if (n > 4096u) return "CTAB constant count is out of range";
    if (n && (info > len || (uint64_t)n * 20u > len - info)) return "CTAB constant table runs past the comment";
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = c + info + 20u * i;
        uint32_t no = rd32(e), to = rd32(e + 12);
        if (no >= len) return "CTAB constant name offset is outside the comment";
        uint32_t k = no; while (k < len && c[k]) k++;
        if (k >= len) return "CTAB constant name is not terminated";
        if (to > len || len - to < 16u) return "CTAB type info runs past the comment";
    }
    *nconst = n;
    return NULL;
}
void sa2v_ctab_get(const uint8_t *c, uint32_t i, sa2v_ctab_const *o) {
    const uint8_t *e = c + rd32(c + 16) + 20u * i;
    const uint8_t *t = c + rd32(e + 12);
    o->name_off = rd32(e); o->reg_set = rd16(e + 4); o->reg_index = rd16(e + 6); o->reg_count = rd16(e + 8);
    o->cls = rd16(t); o->type = rd16(t + 2); o->rows = rd16(t + 4); o->cols = rd16(t + 6); o->elements = rd16(t + 8); o->members = rd16(t + 10);
    o->default_off = rd32(e + 16);
}

H(h_D3DXGetShaderConstantTable) {          /* (pFunction, ppConstantTable) */
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (!d) { sa2v_trap(rt, "d3dx9_42!D3DXGetShaderConstantTable: no D3D9 front end attached"); return 0; }
    if (!a[0] || !a[1]) return SA2V_D3DERR_INVALIDCALL;
    uint32_t ntok = sa2v_shader_tokens(rt, a[0]);
    if (!ntok) { if (!rt->trapped) sa2v_trap(rt, "d3dx9_42!D3DXGetShaderConstantTable: shader has no end token"); return 0; }
    const uint8_t *sh = sa2v_gp(rt, a[0], 4u * ntok);
    if (!sh) return 0;
    sa2v_wr32(rt, a[1], 0);
    uint32_t ver = rd32(sh), off, len, nc;
    if ((ver >> 16) != 0xFFFEu && (ver >> 16) != 0xFFFFu) return SA2V_D3DXERR_INVALIDDATA;
    if (!sa2v_ctab_find(sh, 4u * ntok, &off, &len)) return SA2V_D3DXERR_INVALIDDATA;
    if (sa2v_ctab_check(sh + off, len, &nc)) return SA2V_D3DXERR_INVALIDDATA;
    sa2v_com_obj *o = sa2v_d3d9_new_object(d, SA2V_T_CTABLE);
    if (!o) return SA2V_D3DERR_OUTOFVIDEOMEMORY;
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, o);
    r->aux = len; r->w = (ver >> 16) == 0xFFFFu ? 1u : 0u; r->d = nc; r->fmt = ver;
    if (!sa2v_d3d9_store(d, r, len)) { sa2v_d3d9_release_obj(d, o); return SA2V_D3DERR_OUTOFVIDEOMEMORY; }
    memcpy(rt->mem + r->store, sh + off, len);
    sa2v_wr32(rt, a[1], o->addr);
    d->stats.d3dx_calls++;
    sa2v_d3dx_notify(d, SA2V_D3DX_GET_CONSTANT_TABLE, 2, a, 0, sh, 4u * ntok, NULL, o->addr);
    return 0;
}

/* ID3DXConstantTable methods. A handle is either a token 0x80000000 | table_object_index << 12 | (constant_index + 1), or the
 * guest address of a constant's name (D3DX accepts both). */
#define TOKEN(o, i) (0x80000000u | (((o) & 0xFFFu) << 12) | (((i) + 1u) & 0xFFFu))
static int resolve(sa2v_rt *rt, sa2v_d3d9 *d, sa2v_com_obj *o, uint32_t h, uint32_t *idx) {
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, o);
    const uint8_t *c = rt->mem + r->store;
    if (h & 0x80000000u) {
        uint32_t oi = (uint32_t)(o - d->com->objs);
        if (((h >> 12) & 0xFFFu) != (oi & 0xFFFu) || (h & 0xFFFu) == 0 || (h & 0xFFFu) > r->d) return 0;
        *idx = (h & 0xFFFu) - 1u; return 1;
    }
    char name[64]; sa2v_rdstr(rt, h, name, sizeof name);
    for (uint32_t i = 0; i < r->d; i++) {
        sa2v_ctab_const k; sa2v_ctab_get(c, i, &k);
        if (!strcmp((const char *)c + k.name_off, name)) { *idx = i; return 1; }
    }
    return 0;
}
static uint32_t t_GetConstantByName(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    sa2v_d3d9 *d = sa2v_d3d9_of(rt);
    if (a[0]) { sa2v_trap(rt, "ID3DXConstantTable::GetConstantByName: nested constants (parent handle %#x) are not supported", a[0]); return 0; }
    if (!a[1]) return 0;
    char name[64]; sa2v_rdstr(rt, a[1], name, sizeof name);
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, o);
    const uint8_t *c = rt->mem + r->store;
    for (uint32_t i = 0; i < r->d; i++) {
        sa2v_ctab_const k; sa2v_ctab_get(c, i, &k);
        if (!strcmp((const char *)c + k.name_off, name)) return TOKEN((uint32_t)(o - d->com->objs), i);
    }
    return 0;
}
static uint32_t t_GetConstantDesc(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* (hConstant, pDesc, pCount) */
    sa2v_d3d9 *d = sa2v_d3d9_of(rt); uint32_t i;
    if (!resolve(rt, d, o, a[0], &i)) return SA2V_D3DERR_INVALIDCALL;
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, o);
    const uint8_t *c = rt->mem + r->store;
    sa2v_ctab_const k; sa2v_ctab_get(c, i, &k);
    if (a[1]) {
        uint32_t v[12];
        uint32_t regs_bytes = k.reg_count * 16u;
        v[0] = r->store + k.name_off; v[1] = k.reg_set; v[2] = k.reg_index; v[3] = k.reg_count; v[4] = k.cls; v[5] = k.type;
        v[6] = k.rows; v[7] = k.cols; v[8] = k.elements; v[9] = k.members; v[10] = regs_bytes; v[11] = k.default_off ? r->store + k.default_off : 0;
        sa2v_wr(rt, a[1], v, 48);
    }
    if (a[2]) sa2v_wr32(rt, a[2], 1);
    return 0;
}
static uint32_t t_set(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a, int mode) {   /* (device, h, value); mode 0 float 1 vector 2 matrix 3 int 4 bool */
    sa2v_d3d9 *d = sa2v_d3d9_of(rt); uint32_t i;
    if (a[0] != d->device) { sa2v_trap(rt, "ID3DXConstantTable::Set*: device %#x is not the runtime's device", a[0]); return 0; }
    if (!resolve(rt, d, o, a[1], &i)) return SA2V_D3DERR_INVALIDCALL;
    sa2v_d3d_res *r = sa2v_d3d9_resof(d, o);
    sa2v_ctab_const k; sa2v_ctab_get(rt->mem + r->store, i, &k);
    if (k.reg_set != 2) { sa2v_trap(rt, "ID3DXConstantTable::Set*: constant register set %u (only FLOAT4 is implemented)", k.reg_set); return 0; }
    float v[64]; memset(v, 0, sizeof v);
    uint32_t nreg = 1;
    if (mode == 0) { memcpy(&v[0], &a[2], 4); }
    else if (mode == 1) { const uint8_t *p = sa2v_gp(rt, a[2], 16); if (!p) return 0; memcpy(v, p, 16); }
    else if (mode == 3) { v[0] = (float)(int32_t)a[2]; }
    else if (mode == 4) { v[0] = a[2] ? 1.0f : 0.0f; }
    else {
        const uint8_t *p = sa2v_gp(rt, a[2], 64); if (!p) return 0;
        float m[16]; memcpy(m, p, 64);
        uint32_t rows = k.rows ? k.rows : 4, cols = k.cols ? k.cols : 4;
        if (k.cls == 3) { nreg = cols; for (uint32_t c = 0; c < cols; c++) for (uint32_t rr = 0; rr < rows; rr++) v[4 * c + rr] = m[4 * rr + c]; }   /* column major: register c = column c */
        else { nreg = rows; for (uint32_t rr = 0; rr < rows; rr++) for (uint32_t c = 0; c < cols; c++) v[4 * rr + c] = m[4 * rr + c]; }
    }
    sa2v_d3d9_set_const_f(d, (int)r->w, k.reg_index, v, nreg);
    return 0;
}
static uint32_t t_SetFloat(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return t_set(rt, o, a, 0); }
static uint32_t t_SetVector(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return t_set(rt, o, a, 1); }
static uint32_t t_SetMatrix(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return t_set(rt, o, a, 2); }
static uint32_t t_SetInt(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return t_set(rt, o, a, 3); }
static uint32_t t_SetBool(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { return t_set(rt, o, a, 4); }
static uint32_t t_QueryInterface(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    static const uint8_t unk[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};
    static const uint8_t buf[16] = {0x08, 0xFB, 0xA5, 0x8B, 0x95, 0x51, 0xE2, 0x40, 0xAC, 0x58, 0x0D, 0x98, 0x9C, 0x3A, 0x01, 0x02};
    static const uint8_t tab[16] = {0x90, 0x31, 0xCA, 0x9D, 0xB9, 0x38, 0xC3, 0x4F, 0x92, 0xE3, 0x39, 0xC6, 0xDD, 0xFB, 0x35, 0x8B};
    if (!a[1]) return SA2V_E_POINTER;
    sa2v_wr32(rt, a[1], 0);
    const uint8_t *p = sa2v_gp(rt, a[0], 16); if (!p) return SA2V_E_POINTER;
    if (memcmp(p, unk, 16) && memcmp(p, buf, 16) && memcmp(p, tab, 16)) return SA2V_E_NOINTERFACE;
    sa2v_wr32(rt, a[1], o->addr); o->refs++; return 0;
}
static uint32_t t_AddRef(sa2v_rt *rt UNU, sa2v_com_obj *o, const uint32_t *a UNU) { return ++o->refs; }
static uint32_t t_Release(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a UNU) { sa2v_d3d9_release_obj(sa2v_d3d9_of(rt), o); return o->live ? o->refs : 0; }

const sa2v_com_method sa2v_rows_ctable[] = {
    {0, 2, 0, "QueryInterface", t_QueryInterface}, {1, 0, 0, "AddRef", t_AddRef}, {2, 0, 0, "Release", t_Release},
    {3, 0, 0, "GetBufferPointer", NULL}, {4, 0, 0, "GetBufferSize", NULL}, {5, 1, 0, "GetDesc", NULL},
    {6, 3, 0, "GetConstantDesc", t_GetConstantDesc}, {7, 1, 0, "GetSamplerIndex", NULL}, {8, 2, 0, "GetConstant", NULL},
    {9, 2, 0, "GetConstantByName", t_GetConstantByName}, {10, 2, 0, "GetConstantElement", NULL}, {11, 1, 0, "SetDefaults", NULL},
    {12, 4, 0, "SetValue", NULL}, {13, 3, 0, "SetBool", t_SetBool}, {14, 4, 0, "SetBoolArray", NULL}, {15, 3, 0, "SetInt", t_SetInt},
    {16, 4, 0, "SetIntArray", NULL}, {17, 3, 0, "SetFloat", t_SetFloat}, {18, 4, 0, "SetFloatArray", NULL},
    {19, 3, 0, "SetVector", t_SetVector}, {20, 4, 0, "SetVectorArray", NULL}, {21, 3, 0, "SetMatrix", t_SetMatrix},
    {22, 4, 0, "SetMatrixArray", NULL}, {23, 4, 0, "SetMatrixPointerArray", NULL}, {24, 3, 0, "SetMatrixTranspose", NULL},
    {25, 4, 0, "SetMatrixTransposeArray", NULL}, {26, 4, 0, "SetMatrixTransposePointerArray", NULL}, {0, 0, 0, NULL, NULL}
};

void sa2v_d3dx_notify(sa2v_d3d9 *d, uint32_t entry, uint32_t argc, const uint32_t *args, uint32_t eax,
                      const uint8_t *file, uint32_t file_bytes, const uint32_t *desc, uint32_t tex_obj) {
    if (!d->be.on_d3dx) return;
    sa2v_gfx_d3dx c; memset(&c, 0, sizeof c);
    c.rt = d->rt; c.entry = entry; c.argc = argc; c.args = args; c.eax = eax; c.file = file; c.file_bytes = file_bytes;
    c.desc = desc; c.desc_dwords = desc ? 22u : 0u; c.tex_obj = tex_obj;
    d->be.on_d3dx(d->be.ctx, &c);
}

const sa2v_binding sa2v_bind_d3d9[] = {
    {"d3d9.dll", "Direct3DCreate9", h_Direct3DCreate9, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateTexture", h_D3DXCreateTexture, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateTextureFromFileInMemoryEx", h_D3DXCreateTextureFromFileInMemoryEx, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXGetShaderConstantTable", h_D3DXGetShaderConstantTable, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateCubeTexture", h_D3DXCreateCubeTexture, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateVolumeTexture", h_D3DXCreateVolumeTexture, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateCubeTextureFromFileInMemoryEx", h_D3DXCreateCubeTextureFromFileInMemoryEx, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXCreateVolumeTextureFromFileInMemoryEx", h_D3DXCreateVolumeTextureFromFileInMemoryEx, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXFilterTexture", h_D3DXFilterTexture, SA2V_B_HOOK},
    {"d3dx9_42.dll", "D3DXLoadSurfaceFromSurface", h_D3DXLoadSurfaceFromSurface, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};
