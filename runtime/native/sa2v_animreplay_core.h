/* sa2v_animreplay_core.h: the machinery anim replay class A (sa2v_animreplay.c) and class B (sa2v_animreplay_b.c) share (branch ce60-animrpb, 2026-12-05;
 * docs/ANIMREPLAY_DESIGN_20261205.md s.8-10). Header-only, every definition static: the program key (D1's walker inputs + polygon-list material hash +
 * texlist hash + vertex format words), the D1G guest words (sa2v_nce.c D1G: 104 render-cache words, the light block STRICT), the register compare without the
 * x87 condition bits, the material-slot words that carry guest stack bytes ("garbage": never compared), and the guest regions a walk may write.
 * Copied unchanged from sa2v_animreplay.c (class A, bcc74b7c); class A keeps its own copies until its owner switches to this header. */
#ifndef SA2V_ANIMREPLAY_CORE_H
#define SA2V_ANIMREPLAY_CORE_H
#include <stdint.h>
#include <string.h>
#include "sa2v_nce.h"

typedef uint8_t arc_u8;
static inline uint32_t arc_rd32(const arc_u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t arc_rd16(const arc_u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void arc_wr32(arc_u8 *p, uint32_t v) { memcpy(p, &v, 4); }
static inline int arc_in_guest(uint32_t a) { return a >= 0x00400000u && a < 0x0C000000u; }
static inline uint32_t arc_hmix(uint32_t h, uint32_t w) { h = (h + w) * 0x9E3779B1u; return h ^ (h >> 13); }

/* ---- D1G: the guest render-cache words a walk reads / writes (= sa2v_nce.c D1G) ---- */
enum { ARC_GB_ABS, ARC_GB_RS, ARC_GB_DEV };
static const struct { uint32_t base, off, nw; } ARC_G[] = { { ARC_GB_DEV, 0x60u, 4u }, { ARC_GB_DEV, 0xF0u, 4u }, { ARC_GB_DEV, 0x140u, 4u }, { ARC_GB_DEV, 0x310u, 8u },
                                                            { ARC_GB_RS, 0x258u, 48u }, { ARC_GB_RS, 0x620u, 8u }, { ARC_GB_RS, 0x3E0u, 16u }, { ARC_GB_ABS, 0x01934768u, 8u },
                                                            { ARC_GB_ABS, 0x025EFE50u, 1u }, { ARC_GB_ABS, 0x01A55838u, 3u } };
#define ARC_GW 104u
#define ARC_GSTRICT0 20u      /* rs+258h .. rs+2F4h: the light block (never pass-through) */
#define ARC_GSTRICTN 39u
static inline int arc_gstrict(unsigned w) { return w - ARC_GSTRICT0 < ARC_GSTRICTN; }
/* the 104 addresses for (rs, device); 0 = not in guest memory */
static inline int arc_ga_fill(uint32_t *ga, uint32_t rs, uint32_t dev) {
    if (!arc_in_guest(rs) || !arc_in_guest(dev)) return 0;
    unsigned n = 0;
    for (unsigned i = 0; i < sizeof ARC_G / sizeof ARC_G[0]; i++) {
        const uint32_t b = (ARC_G[i].base == ARC_GB_RS ? rs : ARC_G[i].base == ARC_GB_DEV ? dev : 0u) + ARC_G[i].off;
        for (unsigned k = 0; k < ARC_G[i].nw; k++) ga[n++] = b + 4u * k;
    }
    return 1;
}

/* ---- the key ---- */
typedef struct { uint32_t model, texl, flags, acc[4], b6dc, w360, w2e0, f004, ffd4, wc[3], rs, dev, ph, th, fmt0, fmt1, nst; } arc_key;
/* the polygon list without the strip payload (sa2v_nce.c plist_mat_hash); 0 = does not parse or has cache chunks (types 4 / 5) */
static inline uint32_t arc_plist_mat_hash(const arc_u8 *g, uint32_t plist) {
    uint32_t h = 0x811C9DC5u, p = plist;
    for (unsigned n = 0; n < 256; n++) {
        if (!arc_in_guest(p)) return 0;
        const uint32_t hdr = arc_rd16(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) return arc_hmix(h, 0xFFu) | 1u;
        if (t < 8u) { if (t == 4u || t == 5u) return 0; h = arc_hmix(h, hdr); p += 2u; }
        else if (t < 0x10u) { h = arc_hmix(h, arc_rd32(g + p)); p += 4u; }
        else { const int16_t sz = (int16_t)arc_rd16(g + p + 2u); if (sz < 0) return 0; h = arc_hmix(h, arc_rd32(g + p));
               if (t < 0x40u) { for (uint32_t q = 0; q < 2u * (uint32_t)sz; q += 2u) h = arc_hmix(h, arc_rd16(g + p + 4u + q)); } else h = arc_hmix(h, arc_rd16(g + p + 4u));
               p += 4u + 2u * (uint32_t)sz; }
    }
    return 0;
}
/* strip chunks (type >= 40h) of a polygon list (no 4 / 5 chunks); -1 = does not parse */
static inline int arc_plist_nstrip(const arc_u8 *g, uint32_t plist) {
    uint32_t p = plist; int ns = 0;
    for (unsigned n = 0; n < 256; n++) {
        if (!arc_in_guest(p)) return -1;
        const uint32_t hdr = arc_rd16(g + p), t = hdr & 0xFFu;
        if (hdr == 0xFFu) return ns;
        if (t < 8u) { if (t == 4u || t == 5u) return -1; p += 2u; }
        else if (t < 0x10u) p += 4u;
        else { const int16_t sz = (int16_t)arc_rd16(g + p + 2u); if (sz < 0) return -1; if (t >= 0x40u) ns++; p += 4u + 2u * (uint32_t)sz; }
    }
    return -1;
}
/* the texlist: every NJS_TEXNAME and the first 30h bytes of the texture-memory record it names. Memoised per (texlist, pass) by the caller's memo. 0 = not hashable */
typedef struct { uint32_t tl, pass, h; } arc_texl_memo;
static inline uint32_t arc_texl_hash(arc_texl_memo *m, const arc_u8 *g, uint32_t tl, uint32_t pass) {
    if (tl == m->tl && pass == m->pass && m->tl) return m->h;
    uint32_t h = 0x7E57u;
    if (!arc_in_guest(tl)) return 0;
    const uint32_t arr = arc_rd32(g + tl), n = arc_rd32(g + tl + 4u);
    if (n > 512u || (n && !arc_in_guest(arr))) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const arc_u8 *e = g + arr + 12u * i; h = arc_hmix(arc_hmix(arc_hmix(h, arc_rd32(e)), arc_rd32(e + 4)), arc_rd32(e + 8));
        const uint32_t ta = arc_rd32(e + 8);
        if (arc_in_guest(ta)) for (uint32_t q = 0; q < 0x30u; q += 4u) h = arc_hmix(h, arc_rd32(g + ta + q));
    }
    m->tl = tl; m->pass = pass; m->h = h | 1u;
    return m->h;
}
/* the key of a 0x42D500 call at its walker site; 0 = not keyable */
static inline int arc_key_fill(arc_key *k, arc_texl_memo *tm, const arc_u8 *g, uint32_t model, uint32_t rs, uint32_t dev, uint32_t nst) {
    memset(k, 0, sizeof *k);
    const uint32_t pass = arc_rd32(g + 0x0174B03Cu), tl = arc_rd32(g + arc_rd32(g + 0x02670544u) + 0x20u);
    k->model = model; k->texl = tl; k->flags = arc_rd32(g + 0x025F02D8u); memcpy(k->acc, g + 0x025EFFD0u, 16); k->b6dc = arc_rd32(g + 0x019346DCu); k->w360 = arc_rd32(g + 0x0174B360u);
    k->w2e0 = arc_rd32(g + 0x026702E0u); k->f004 = arc_rd32(g + 0x008AF004u); k->ffd4 = arc_rd32(g + 0x0165DFD4u); memcpy(k->wc, g + 0x01A55838u, 12); k->rs = rs; k->dev = dev;
    k->ph = arc_plist_mat_hash(g, arc_rd32(g + model + 4u)); k->th = arc_texl_hash(tm, g, tl, pass); k->nst = nst;
    k->fmt0 = arc_rd32(g + 0x0174F80Cu); k->fmt1 = arc_rd32(g + 0x0174F810u);
    return k->ph && k->th && arc_in_guest(k->fmt0) && arc_in_guest(k->fmt1);
}

/* ---- registers a walk leaves: ECX, EDX, the x87 status word (2 bytes) and flag bytes (20), packed in 30 bytes. The x87 condition bits (SW 0x4700, flag
 * bytes c0 1 / c1 3 / c2 5 / c3 7) follow the last rounding of the walk's data and are left as the recorded walk had them (D1's skip) ---- */
static inline int arc_reg_eq(const arc_u8 *a, const arc_u8 *b) {
    if (arc_rd32(a) != arc_rd32(b) || arc_rd32(a + 4) != arc_rd32(b + 4)) return 0;
    if (((a[8] ^ b[8]) | ((a[9] ^ b[9]) & (arc_u8)~0x47u)) != 0) return 0;
    for (unsigned q = 0; q < 20u; q++) if (q != 1u && q != 3u && q != 5u && q != 7u && a[10u + q] != b[10u + q]) return 0;
    return 1;
}

/* ---- material-slot words that carry guest stack bytes the game uploads (sa2v_nce.c d1m_static): their values are not compared ---- */
static inline void arc_garb_fill(sa2v_d1_slots *gb) {
    memset(gb, 0, sizeof *gb);
    gb->pad = 0xFFFFFFFFu; memset(&gb->vb[155u - D1_VB][1], 0xFF, 12); memset(&gb->pf[0][1], 0xFF, 12);
    for (unsigned t = 0; t < D1_ST; t++) gb->ss[t][0] = 0xFFFFFFFFu;
}

/* ---- guest regions the walker, its leaves and the strip hook may write (0: the device object, 1: the rs object). 0x1AF1900 runs to 0x1AF1A50 (2026-12-05,
 * class C): the matrix at 0x1AF1A10 that the walker uploads with 0x424480 (types 41h / 42h, unflagged) is a walk input, compared by the region guard ---- */
static const struct { uint32_t a, n; } ARC_VR[] = { { 0x0174BB00u, 0x800u }, { 0x02C41D00u, 0x1400u }, { 0x02B01AC0u, 0xC0u }, { 0x00869240u, 0x50u }, { 0x019346E0u, 0x300u },
                                                    { 0x01933EF0u, 0x30u }, { 0x01A55780u, 0xE0u }, { 0x025EFE00u, 0x500u }, { 0x0174F600u, 0x200u }, { 0x01AF1900u, 0x150u },
                                                    { 0u, 0x400u }, { 1u, 0x800u } };
#define ARC_VR_N (sizeof ARC_VR / sizeof ARC_VR[0])
static inline uint32_t arc_vr_base(const arc_u8 *g, unsigned i) { return ARC_VR[i].a == 0u ? arc_rd32(g + 0x01A557C0u) : ARC_VR[i].a == 1u ? arc_rd32(g + 0x01A557BCu) : ARC_VR[i].a; }
static inline uint32_t arc_vr_total(void) { uint32_t t = 0; for (unsigned i = 0; i < ARC_VR_N; i++) t += ARC_VR[i].n; return t; }
#endif
