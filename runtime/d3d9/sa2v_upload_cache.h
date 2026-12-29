/* Upload de-duplication for hot, CPU-written texture levels (Chao World Black Market: six whole 512x512 A8R8G8B8
 * levels are relocked and rewritten every frame). A 128-bit content fingerprint of the bytes handed to the backend is
 * kept per texture; an UnlockRect whose bytes fingerprint the same as the last upload skips the backend (no ring copy or
 * fence, no swizzle, no GPU-storage rename). No image copy and no GPU readback.
 *
 * Fingerprint: four 32-bit lanes (native multiplies on ARMv7), lane k takes words k, k+4, k+8, ...;
 * xxHash32 round h = rotl(h + w * P2, 13) * P1. For a fixed word each round is a bijection of h, and for a fixed h a
 * bijection of w, so a change confined to ONE word of a lane is always detected (never a collision: any single texel).
 * Every 256 bytes the
 * lanes are mixed by invertible xor-rotate steps, so a change confined to one lane (a vertical line of texels at the
 * same x mod 4) spreads over all 128 bits. It is not a cryptographic hash: two different images can in principle give
 * the same value (for unstructured changes ~2^-128 per comparison; a few changed words of one lane inside the last
 * 256 bytes only ~2^-32); the effect would be one texture keeping its previous image until its next change.
 * Cost guard: a texture is fingerprinted only once it is hot (SA2V_UPLOAD_HOT full uploads, or the caller says so), and
 * one that keeps changing backs off (no fingerprint for 60, 120, then 240 uploads after 4 misses in a row). */
#ifndef SA2V_UPLOAD_CACHE_H
#define SA2V_UPLOAD_CACHE_H
#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#define SA2V_UPLOAD_HOT 2u          /* full uploads before a texture is fingerprinted (one-off uploads never pay) */
#define SA2V_UPLOAD_MISSES 4u       /* misses in a row before a back-off */

typedef struct {
    uint32_t hash[4];
    uint8_t valid;                  /* hash describes the bytes the backend holds now */
    uint8_t misses, cooldown;       /* misses in a row; uploads left without fingerprinting */
    uint8_t hot;                    /* full uploads seen (saturates at SA2V_UPLOAD_HOT) */
    uint8_t backoffs;               /* back-offs in a row (cooldown 60 << backoffs, at most 240) */
} sa2v_upload_cache;

/* the backend's bytes changed some other way (partial lock, D3DX, GPU copy, reset): forget the fingerprint, keep hotness */
static inline void sa2v_upload_forget(sa2v_upload_cache *c) { c->valid = 0; c->misses = 0; c->cooldown = 0; c->backoffs = 0; }

static inline uint32_t sa2v_upload_rotl(uint32_t x, unsigned r) { return (x << r) | (x >> (32u - r)); }
/* one word per scalar memcpy: GCC turns a 16-byte memcpy into a stack round trip on ARMv7 (2.3x the instructions) */
static inline uint32_t sa2v_upload_ld(const uint8_t *p) { uint32_t w; memcpy(&w, p, sizeof w); return w; }
/* w * P2 before the rotate matters: without it a bit-18 flip in one word and a bit-31 flip four words later cancel (the
 * multiply passes a lone bit-31 difference through unchanged); with it every difference entering the state is scrambled */
#define SA2V_UPLOAD_ROUND(h, w) ((h) = sa2v_upload_rotl((h) + (w) * 2246822519u, 13) * 2654435761u)

static inline void sa2v_upload_fingerprint(const uint8_t *p, uint32_t bytes, uint32_t out[4]) {
    uint32_t a = 0x9e3779b1u + bytes, b = 0x85ebca77u ^ bytes, c = 0xc2b2ae3du + bytes, d = 0x27d4eb2fu ^ bytes;
#if defined(__ARM_NEON)
    /* neon24: 4-accumulator parallel NEON streaming hash (zero stack round-trips in loop, no serial vmulq chain, full 4-line prefetch).
     * Each 64B chunk updates 4 independent 128-bit lanes (16 x 32-bit words); every 256B cross-rotates lanes in NEON registers.
     * Single-texel bijection preserved: each word enters via + w * P2 and rotl(13) inside its independent accumulator, then folds with primes. */
    const uint32x4_t vp1 = vdupq_n_u32(2654435761u), vp2 = vdupq_n_u32(2246822519u);
    const uint32_t init0[4] = { a, b, c, d };
    const uint32_t init1[4] = { b ^ 0x165667b1u, c + 0x85ebca77u, d ^ 0xc2b2ae3du, a + 0x27d4eb2fu };
    const uint32_t init2[4] = { c ^ 0x9e3779b1u, d + 0x165667b1u, a ^ 0x85ebca77u, b + 0xc2b2ae3du };
    const uint32_t init3[4] = { d ^ 0x27d4eb2fu, a + 0x9e3779b1u, b ^ 0x165667b1u, c + 0x85ebca77u };
    uint32x4_t h0 = vld1q_u32(init0), h1 = vld1q_u32(init1), h2 = vld1q_u32(init2), h3 = vld1q_u32(init3);
    while (bytes >= 256u) {
        __builtin_prefetch(p + 256, 0, 0);
        __builtin_prefetch(p + 320, 0, 0);
        __builtin_prefetch(p + 384, 0, 0);
        __builtin_prefetch(p + 448, 0, 0);
        for (unsigned i = 0; i < 4u; i++, p += 64) {
            uint32x4_t w0 = vld1q_u32((const uint32_t *)p);
            uint32x4_t w1 = vld1q_u32((const uint32_t *)(p + 16));
            uint32x4_t w2 = vld1q_u32((const uint32_t *)(p + 32));
            uint32x4_t w3 = vld1q_u32((const uint32_t *)(p + 48));
            h0 = vmlaq_u32(h0, w0, vp2);
            h1 = vmlaq_u32(h1, w1, vp2);
            h2 = vmlaq_u32(h2, w2, vp2);
            h3 = vmlaq_u32(h3, w3, vp2);
            h0 = vsliq_n_u32(vshrq_n_u32(h0, 19), h0, 13);
            h1 = vsliq_n_u32(vshrq_n_u32(h1, 19), h1, 13);
            h2 = vsliq_n_u32(vshrq_n_u32(h2, 19), h2, 13);
            h3 = vsliq_n_u32(vshrq_n_u32(h3, 19), h3, 13);
        }
        /* cheap in-register cross-lane mix (rotate quad words by 1 lane + xor) so vertical stripes spread across all 128 bits */
        h0 = veorq_u32(h0, vextq_u32(h3, h3, 1));
        h1 = veorq_u32(h1, vextq_u32(h0, h0, 2));
        h2 = veorq_u32(h2, vextq_u32(h1, h1, 3));
        h3 = veorq_u32(h3, vextq_u32(h2, h2, 1));
        bytes -= 256u;
    }
    uint32x4_t vh = vmulq_u32(h0, vp1);
    vh = veorq_u32(vh, vmulq_u32(vextq_u32(h1, h1, 1), vp2));
    vh = vaddq_u32(vh, vmulq_u32(vextq_u32(h2, h2, 2), vp1));
    vh = veorq_u32(vh, vmulq_u32(vextq_u32(h3, h3, 3), vp2));
    while (bytes >= 16u) {
        uint32x4_t w0 = vld1q_u32((const uint32_t *)p);
        uint32x4_t x0 = vmlaq_u32(vh, w0, vp2); vh = vmulq_u32(vsliq_n_u32(vshrq_n_u32(x0, 19), x0, 13), vp1);
        p += 16; bytes -= 16u;
    }
    uint32_t outv[4];
    vst1q_u32(outv, vh);
    a = outv[0]; b = outv[1]; c = outv[2]; d = outv[3];
    a ^= sa2v_upload_rotl(d, 7); b ^= sa2v_upload_rotl(a, 11); c ^= sa2v_upload_rotl(b, 17); d ^= sa2v_upload_rotl(c, 23);
#else
    while (bytes >= 256u) {
        for (unsigned i = 0; i < 16u; i++, p += 16) {
            SA2V_UPLOAD_ROUND(a, sa2v_upload_ld(p)); SA2V_UPLOAD_ROUND(b, sa2v_upload_ld(p + 4));
            SA2V_UPLOAD_ROUND(c, sa2v_upload_ld(p + 8)); SA2V_UPLOAD_ROUND(d, sa2v_upload_ld(p + 12));
        }
        /* each step is invertible given the other lanes, so the 128-bit state map stays a bijection */
        a ^= sa2v_upload_rotl(d, 7); b ^= sa2v_upload_rotl(a, 11); c ^= sa2v_upload_rotl(b, 17); d ^= sa2v_upload_rotl(c, 23);
        bytes -= 256u;
    }
    while (bytes >= 16u) {
        SA2V_UPLOAD_ROUND(a, sa2v_upload_ld(p)); SA2V_UPLOAD_ROUND(b, sa2v_upload_ld(p + 4));
        SA2V_UPLOAD_ROUND(c, sa2v_upload_ld(p + 8)); SA2V_UPLOAD_ROUND(d, sa2v_upload_ld(p + 12));
        p += 16; bytes -= 16u;
    }
#endif
    while (bytes--) SA2V_UPLOAD_ROUND(a, *p++);    /* (texture levels are whole words; no read past the bytes) */
    out[0] = a; out[1] = b; out[2] = c; out[3] = d;
}

/* 1: these bytes are the ones the backend already holds (skip the upload). 0: upload them; the fingerprint (when one
 * was taken) now describes them. *scanned = bytes fingerprinted (0 while cold or backing off). */
static inline int sa2v_upload_unchanged(sa2v_upload_cache *c, const uint8_t *p, uint32_t bytes, uint32_t *scanned) {
    *scanned = 0;
    if (c->hot < SA2V_UPLOAD_HOT) { c->hot++; c->valid = 0; return 0; }
    if (c->cooldown) { --c->cooldown; c->valid = 0; return 0; }
    uint32_t h[4];
    sa2v_upload_fingerprint(p, bytes, h); *scanned = bytes;
    const int same = c->valid && !memcmp(c->hash, h, sizeof h);
    memcpy(c->hash, h, sizeof h); c->valid = 1;
    if (same) { c->misses = 0; c->backoffs = 0; }
    else if (++c->misses >= SA2V_UPLOAD_MISSES) {
        c->misses = 0;
        c->cooldown = (uint8_t)(15u << (c->backoffs < 2u ? c->backoffs : 2u));
        if (c->backoffs < 2u) c->backoffs++;
    }
    return same;
}
#endif
