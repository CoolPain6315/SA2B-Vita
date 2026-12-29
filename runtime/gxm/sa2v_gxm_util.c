#include "sa2v_gxm_util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

/* ----------------------------------------------------------------------------------------------- SHA-256 */
static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(uint32_t h[8], const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
void sa2v_gxm_sha12(const void *data, uint32_t n, char out[13]) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const uint8_t *p = data;
    uint32_t i = 0;
    for (; i + 64 <= n; i += 64) sha_block(h, p + i);
    uint8_t tail[128]; uint32_t r = n - i;
    memset(tail, 0, sizeof tail);
    if (r) memcpy(tail, p + i, r);
    tail[r] = 0x80;
    uint32_t tl = r < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)n * 8u;
    for (int k = 0; k < 8; k++) tail[tl - 1 - k] = (uint8_t)(bits >> (8 * k));
    sha_block(h, tail);
    if (tl == 128) sha_block(h, tail + 64);
    static const char hx[] = "0123456789abcdef";
    for (int k = 0; k < 6; k++) { uint8_t b = (uint8_t)(h[k / 4] >> (24 - 8 * (k % 4))); out[2 * k] = hx[b >> 4]; out[2 * k + 1] = hx[b & 15]; }
    out[12] = 0;
}

/* ----------------------------------------------------------------------------------------------- swizzle */
uint32_t sa2v_gxm_morton(uint32_t x, uint32_t y, uint32_t bw, uint32_t bh) {
    uint32_t bwl = 0, bhl = 0;
    while ((1u << bwl) < bw) bwl++;
    while ((1u << bhl) < bh) bhl++;
    uint32_t lb = bwl < bhl ? bwl : bhl, r = 0;
    for (uint32_t i = 0; i < lb; i++) { r |= ((y >> i) & 1u) << (2 * i); r |= ((x >> i) & 1u) << (2 * i + 1); }
    if (bwl > lb) r |= (x >> lb) << (2 * lb); else if (bhl > lb) r |= (y >> lb) << (2 * lb);
    return r;
}
void sa2v_gxm_morton_axes(uint32_t *xa, uint32_t x0, uint32_t nx,
                          uint32_t *ya, uint32_t y0, uint32_t ny,
                          uint32_t bw, uint32_t bh) {
    uint32_t bwl = 0, bhl = 0;
    while ((1u << bwl) < bw && bwl < 31u) bwl++;
    while ((1u << bhl) < bh && bhl < 31u) bhl++;
    const uint32_t lb = bwl < bhl ? bwl : bhl;
    for (uint32_t j = 0; j < nx; j++) {
        const uint32_t x = x0 + j;
        uint32_t r = 0;
        for (uint32_t i = 0; i < lb; i++) r |= ((x >> i) & 1u) << (2u * i + 1u);
        if (bwl > lb) r |= (x >> lb) << (2u * lb);
        xa[j] = r;
    }
    for (uint32_t j = 0; j < ny; j++) {
        const uint32_t y = y0 + j;
        uint32_t r = 0;
        for (uint32_t i = 0; i < lb; i++) r |= ((y >> i) & 1u) << (2u * i);
        if (bhl > lb) r |= (y >> lb) << (2u * lb);
        ya[j] = r;
    }
}
static uint32_t ld32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }   /* any alignment */
static uint32_t compact_even(uint32_t v) {          /* bits 0,2,4,... -> 0,1,2,... */
    v &= 0x55555555u; v = (v | (v >> 1)) & 0x33333333u; v = (v | (v >> 2)) & 0x0F0F0F0Fu;
    v = (v | (v >> 4)) & 0x00FF00FFu; return (v | (v >> 8)) & 0x0000FFFFu;
}
/* Whole level, same size, power-of-two sides >= 4: 4x4 texel tiles are 16 consecutive texels (64 bytes) of the Morton
 * order (y0 x0 y1 x1 in the low four bits), and the tiles themselves follow the Morton order of the tile grid. So the
 * destination is written strictly in sequence (write-combined GPU memory likes that) and every address is computed once
 * per tile. The per-texel path below cost ~100 ms per 512x512 texture on the Vita (two software divisions and two
 * Morton loops per texel; Black Market shop, 2026-10-27); this one is a few ms (PERFORMANCE.md). */
static void swizzle_argb_tiles(uint32_t *dst, uint32_t pw, uint32_t ph, const uint8_t *src, uint32_t pitch, uint32_t amask) {
    const uint32_t twl = (uint32_t)__builtin_ctz(pw) - 2u, thl = (uint32_t)__builtin_ctz(ph) - 2u,   /* powers of two */
                   lb = twl < thl ? twl : thl;
    const uint32_t n = (pw >> 2) * (ph >> 2), lowmask = (1u << (2u * lb)) - 1u;
#if defined(__ARM_NEON)
    const uint32x4_t vam = vdupq_n_u32(amask);
    for (uint32_t t = 0; t < n; t++, dst += 16) {
        const uint32_t lo = t & lowmask, hi = t >> (2u * lb);
        uint32_t tx = compact_even(lo >> 1), ty = compact_even(lo);
        if (twl > lb) tx |= hi << lb; else ty |= hi << lb;
        const uint8_t *s = src + (size_t)ty * 4u * pitch + (size_t)tx * 16u;
        const uint8_t *a = s, *b = s + pitch, *c = s + 2u * pitch, *e = s + 3u * pitch;
        if (t + 2u < n) {
            const uint32_t nt = t + 2u, nlo = nt & lowmask, nhi = nt >> (2u * lb);
            uint32_t ntx = compact_even(nlo >> 1), nty = compact_even(nlo);
            if (twl > lb) ntx |= nhi << lb; else nty |= nhi << lb;
            const uint8_t *ns = src + (size_t)nty * 4u * pitch + (size_t)ntx * 16u;
            __builtin_prefetch(ns, 0, 0);
            __builtin_prefetch(ns + pitch, 0, 0);
            __builtin_prefetch(ns + 2u * pitch, 0, 0);
            __builtin_prefetch(ns + 3u * pitch, 0, 0);
        }
        uint32x4_t ra = vld1q_u32((const uint32_t *)a);
        uint32x4_t rb = vld1q_u32((const uint32_t *)b);
        uint32x4_t rc = vld1q_u32((const uint32_t *)c);
        uint32x4_t re = vld1q_u32((const uint32_t *)e);
        if (amask) { ra = vorrq_u32(ra, vam); rb = vorrq_u32(rb, vam); rc = vorrq_u32(rc, vam); re = vorrq_u32(re, vam); }
        const uint32x4x2_t ab = vzipq_u32(ra, rb);
        const uint32x4x2_t ce = vzipq_u32(rc, re);
        vst1q_u32(dst,      ab.val[0]);
        vst1q_u32(dst + 4,  ce.val[0]);
        vst1q_u32(dst + 8,  ab.val[1]);
        vst1q_u32(dst + 12, ce.val[1]);
    }
#else
    for (uint32_t t = 0; t < n; t++, dst += 16) {
        const uint32_t lo = t & lowmask, hi = t >> (2u * lb);
        uint32_t tx = compact_even(lo >> 1), ty = compact_even(lo);
        if (twl > lb) tx |= hi << lb; else ty |= hi << lb;
        const uint8_t *s = src + (size_t)ty * 4u * pitch + (size_t)tx * 16u;
        const uint8_t *a = s, *b = s + pitch, *c = s + 2u * pitch, *e = s + 3u * pitch;
        dst[0] = ld32(a) | amask; dst[1] = ld32(b) | amask; dst[2] = ld32(a + 4) | amask; dst[3] = ld32(b + 4) | amask;
        dst[4] = ld32(c) | amask; dst[5] = ld32(e) | amask; dst[6] = ld32(c + 4) | amask; dst[7] = ld32(e + 4) | amask;
        dst[8] = ld32(a + 8) | amask; dst[9] = ld32(b + 8) | amask; dst[10] = ld32(a + 12) | amask; dst[11] = ld32(b + 12) | amask;
        dst[12] = ld32(c + 8) | amask; dst[13] = ld32(e + 8) | amask; dst[14] = ld32(c + 12) | amask; dst[15] = ld32(e + 12) | amask;
    }
#endif
}
void sa2v_gxm_swizzle_argb(uint8_t *dst, uint32_t pw, uint32_t ph, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t pitch, int force_alpha) {
    if (sw == pw && sh == ph && pw >= 4u && ph >= 4u && !(pw & (pw - 1u)) && !(ph & (ph - 1u)) && !((uintptr_t)dst & 3u)) {
        swizzle_argb_tiles((uint32_t *)(void *)dst, pw, ph, src, pitch, force_alpha ? 0xFF000000u : 0u);   /* little-endian B,G,R,A */
        return;
    }
    for (uint32_t y = 0; y < ph; y++)
        for (uint32_t x = 0; x < pw; x++) {
            const uint8_t *s = src + (size_t)(y % sh) * pitch + (size_t)(x % sw) * 4;
            uint8_t *d = dst + 4u * sa2v_gxm_morton(x, y, pw, ph);
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = force_alpha ? 255 : s[3];
        }
}
void sa2v_gxm_swizzle_blocks(uint8_t *dst, uint32_t bw, uint32_t bh, uint32_t bs, const uint8_t *src, uint32_t pitch) {
    for (uint32_t by = 0; by < bh; by++)
        for (uint32_t bx = 0; bx < bw; bx++)
            memcpy(dst + (size_t)bs * sa2v_gxm_morton(bx, by, bw, bh), src + (size_t)by * pitch + (size_t)bx * bs, bs);
}

/* ----------------------------------------------------------------------------------------------- register map */
int sa2v_gxm_map_parse(sa2v_gxm_map *m, const char *text) {
    memset(m, 0, sizeof *m);
    const char *p = text;
    while (*p) {
        char line[160]; size_t n = 0;
        while (*p && *p != '\n') { if (n < sizeof line - 1) line[n++] = *p; p++; }
        line[n] = 0; if (*p == '\n') p++;
        int a, b, c; float f[4]; char nm[24];
        if (line[0] == 'C' && sscanf(line, "C %d", &a) == 1) { if (a < 0 || a > 256) { snprintf(m->err, sizeof m->err, "bad C %d", a); return -1; } m->nconst = a; }
        else if (line[0] == 'R' && sscanf(line, "R %d %d %d", &a, &b, &c) == 3) {
            if (m->nrange >= SA2V_GXM_MAXR || a < 0 || b < 0 || a + b > 256 || c < 0) { snprintf(m->err, sizeof m->err, "bad R line"); return -1; }
            m->rng[m->nrange][0] = a; m->rng[m->nrange][1] = b; m->rng[m->nrange][2] = c; m->nrange++;
        } else if (line[0] == 'S' && sscanf(line, "S %d", &a) == 1) {
            if (m->nsamp >= SA2V_GXM_MAXSMP || a < 0 || a > 15) { snprintf(m->err, sizeof m->err, "bad S %d", a); return -1; }
            m->samp_reg[m->nsamp++] = a;
        } else if (line[0] == 'I' && sscanf(line, "I %d %d %23s", &a, &b, nm) == 3) {
            if (m->nin >= SA2V_GXM_MAXIN) { snprintf(m->err, sizeof m->err, "too many inputs"); return -1; }
            m->in[m->nin].usage = a; m->in[m->nin].index = b; memcpy(m->in[m->nin].name, nm, sizeof nm); m->nin++;
        } else if (line[0] == 'D' && sscanf(line, "D %d %f %f %f %f", &a, &f[0], &f[1], &f[2], &f[3]) == 5) {
            if (a < 0 || m->ndef >= 16) { snprintf(m->err, sizeof m->err, "bad D line"); return -1; }
            m->def[m->ndef].idx = a; memcpy(m->def[m->ndef].v, f, 16); m->ndef++;
        } else if (line[0] == 'L' && sscanf(line, "L %d", &a) == 1) { m->linked = a == 1;
        } else if ((line[0] == 'Q' || line[0] == 'P') && sscanf(line, "%*c %d %d", &a, &b) == 2) {
            uint32_t bit = sa2v_gxm_sem_bit(a, b);
            if (line[0] == 'Q') m->out_mask |= bit; else m->in_mask |= bit;
        } else if (line[0] == 'J' && sscanf(line, "J %d %d %d", &a, &b, &c) == 3) {
            if (m->nj >= SA2V_GXM_MAXJ || a < 0 || a > 15 || b < 0 || b > 15 || c < 0 || c > 3) { snprintf(m->err, sizeof m->err, "bad J line"); return -1; }
            m->j_usage[m->nj] = (uint8_t)a; m->j_index[m->nj] = (uint8_t)b; m->j_lane[m->nj] = (uint8_t)c; m->nj++;
        } else if (line[0] == 'O') {
            int d, e;
            if (sscanf(line, "O %d %d %d %d %d", &a, &b, &c, &d, &e) != 5 || m->no >= SA2V_GXM_MAXO || a < 0 || a > 15 || b < 0 || b > 15 ||
                c < 0 || c > 3 || d < 0 || d > 255 || e < 0 || e > 3) { snprintf(m->err, sizeof m->err, "bad O line"); return -1; }
            m->oc[m->no].usage = (uint8_t)a; m->oc[m->no].index = (uint8_t)b; m->oc[m->no].lane = (uint8_t)c;
            m->oc[m->no].reg = (uint8_t)d; m->oc[m->no].rlane = (uint8_t)e; m->no++;
        } else if (line[0] == 'K' && sscanf(line, "K %d %d", &a, &b) == 2) {
            if (m->nsel >= SA2V_GXM_MAXSEL || a < 0 || a > 255 || b < 0 || b > 3) { snprintf(m->err, sizeof m->err, "bad K line"); return -1; }
            m->sel_reg[m->nsel] = (uint8_t)a; m->sel_lane[m->nsel] = (uint8_t)b; m->nsel++;
        }
    }
    for (int i = 0; i < m->nrange; i++)
        if (m->rng[i][2] + m->rng[i][1] > m->nconst) { snprintf(m->err, sizeof m->err, "range %d exceeds C", i); return -1; }
    for (int i = 0; i < m->ndef; i++)
        if (m->def[i].idx >= m->nconst) { snprintf(m->err, sizeof m->err, "default %d exceeds C", i); return -1; }
    return 0;
}

uint32_t sa2v_gxm_sem_bit(int usage, int index) {
    if (usage == 5 && index >= 0 && index < 8) return 1u << index;
    if (usage == 10 && index >= 0 && index < 2) return 1u << (8 + index);
    if (usage == 11) return 1u << 10;
    return 0;
}

int sa2v_gxm_ivar_key(const sa2v_gxm_map *ps, const float (*psf)[4], const sa2v_gxm_map *vs, const float (*vsf)[4], uint32_t *key) {
    if (!ps->nj) return -1;
    int n = 0, resolved = 0;
    for (int i = 0; i < ps->nsel; i++) memcpy(&key[n++], &psf[ps->sel_reg[i]][ps->sel_lane[i]], 4);
    for (int j = 0; j < ps->nj; j++) {
        uint32_t v = SA2V_GXM_DYN;
        for (int o = 0; o < vs->no; o++)
            if (vs->oc[o].usage == ps->j_usage[j] && vs->oc[o].index == ps->j_index[j] && vs->oc[o].lane == ps->j_lane[j]) {
                memcpy(&v, &vsf[vs->oc[o].reg][vs->oc[o].rlane], 4);
                if (v == SA2V_GXM_DYN) v = 0x7FC00000u;   /* a game NaN with the marker's bits: still a constant, never the marker */
                resolved = 1; break;
            }
        key[n++] = v;
    }
    return resolved ? n : -1;
}

int sa2v_gxm_prune_mask(const sa2v_gxm_map *vs, const sa2v_gxm_map *ps, uint32_t *keep) {
    if (!vs->linked || !ps->linked) return 0;
    uint32_t k = vs->out_mask & ps->in_mask;
    if (k == vs->out_mask) return 0;
    *keep = k;
    return 1;
}

static char *fold_tok(char **pp) {               /* next blank-separated token of a line (no strtok: not thread-safe) */
    char *p = *pp;
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (!*p) { *pp = p; return NULL; }
    char *t = p;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
    if (*p) *p++ = 0;
    *pp = p;
    return t;
}
int sa2v_gxm_fold_parse(sa2v_gxm_fold *f, const char *text) {
    memset(f, 0, sizeof *f);
    int have_l = 0;
    for (const char *p = text; p && *p;) {
        const char *eol = strchr(p, '\n'); const size_t n = eol ? (size_t)(eol - p) : strlen(p);
        char line[1024];
        if (n < sizeof line) {
            memcpy(line, p, n); line[n] = 0;
            char *q = line, *t = fold_tok(&q);
            if (t && t[0] != '#') {
                if (!have_l) {
                    if (strcmp(t, "L")) return -1;
                    while ((t = fold_tok(&q))) {
                        int r = -1; char c = 0;
                        if (sscanf(t, "c%d.%c", &r, &c) != 2 || r < 0 || r > 255 || !c || !strchr("xyzw", c) || f->nl >= SA2V_GXM_FOLD_LANES) return -1;
                        f->reg[f->nl] = (uint8_t)r; f->lane[f->nl] = (uint8_t)(strchr("xyzw", c) - "xyzw"); f->nl++;
                    }
                    if (!f->nl) return -1;
                    have_l = 1;
                } else if (f->nrow < SA2V_GXM_FOLD_ROWS && strlen(t) < sizeof f->row[0].name) {
                    int k = 0, ok = 1;
                    snprintf(f->row[f->nrow].name, sizeof f->row[0].name, "%s", t);
                    f->row[f->nrow].any = 0;
                    for (; ok && (t = fold_tok(&q)); k++) {
                        if (k >= f->nl) { ok = 0; break; }
                        if (!strcmp(t, "*")) { f->row[f->nrow].key[k] = 0; f->row[f->nrow].any |= 1u << k; continue; }
                        char *e; unsigned long v = strtoul(t, &e, 16);
                        if (*e || e == t) ok = 0; else f->row[f->nrow].key[k] = (uint32_t)v;
                    }
                    if (ok && k == f->nl) f->nrow++;   /* a row of another lane layout is skipped */
                }
            }
        }
        p = eol ? eol + 1 : NULL;
    }
    return have_l ? f->nrow : -1;
}

void sa2v_gxm_fold_key(const sa2v_gxm_fold *f, const float (*regs)[4], uint32_t *key) {
    for (int i = 0; i < f->nl; i++) memcpy(&key[i], &regs[f->reg[i]][f->lane[i]], 4);
}

int sa2v_gxm_fold_match(const sa2v_gxm_fold *f, const uint32_t *key) {
    for (int r = 0; r < f->nrow; r++) {
        int i = 0;
        for (; i < f->nl; i++) if (!(f->row[r].any >> i & 1u) && f->row[r].key[i] != key[i]) break;
        if (i == f->nl) return r;
    }
    return -1;
}

/* pt1204 (Jast: "Intro: no overlayed effects"): a screen-space program (position w a constant, e.g. the 2D VS 67664a33293a of the event effect
 * quad: o.w = 1, o.z = (1 + z) / z) never meets the near-plane problem (that needs w -> 0), but its clip distance can sit on 0: the intro's additive
 * effect quad has z = -1 -> o.z = (+-)0 or a hair below with the GPU's reciprocal, so the CLP0 test removed the whole effect layer in event scenes
 * (near_clip=2 is on exactly while GameMode 7/8). 1 = the last write of o<pos>.w uses only constants / literals and o<pos> is never written whole. */
static int nc_ident_ok(const char *id, size_t n) {   /* constants c<N> and type names are fine; registers, inputs and uniforms are not */
    if (n >= 2 && id[0] == 'c' && id[1] >= '0' && id[1] <= '9') return 1;
    return (n == 6 && !strncmp(id, "float4", 6)) || (n == 6 && !strncmp(id, "float3", 6)) || (n == 6 && !strncmp(id, "float2", 6)) || (n == 5 && !strncmp(id, "float", 5));
}
int sa2v_gxm_vs_const_w(const char *src, int pos) {
    if (!src || pos < 0) return 0;
    char whole[16], part[16]; int lw = snprintf(whole, sizeof whole, "  o%d = ", pos), lp = snprintf(part, sizeof part, "  o%d.", pos);
    int cw = 0;
    for (const char *l = src; *l; ) {
        const char *e = strchr(l, '\n'); if (!e) e = l + strlen(l);
        if (!strncmp(l, whole, (size_t)lw)) return 0;                 /* written whole: not a constant w */
        if (!strncmp(l, part, (size_t)lp)) {
            const char *m = l + lp, *eq = strstr(m, " = ");
            if (eq && eq < e) {
                int has_w = 0; for (const char *q = m; q < eq; q++) if (*q == 'w') has_w = 1;
                if (has_w) {
                    int ok = 1;
                    for (const char *q = eq + 3; q < e && ok; ) {
                        if ((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || *q == '_') {
                            const char *b = q; while (q < e && ((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')) q++;
                            if (b > eq + 3 && b[-1] == '.') continue;          /* a swizzle */
                            if (b > eq + 3 && b[-1] >= '0' && b[-1] <= '9') continue;   /* exponent / suffix of a literal (1.0e-3, 1.0f) */
                            if (!nc_ident_ok(b, (size_t)(q - b))) ok = 0;
                        } else q++;
                    }
                    cw = ok;
                }
            }
        }
        l = *e ? e + 1 : e;
    }
    return cw;
}

char *sa2v_gxm_near_clip_vs(const char *src) {
    static const char SEP[] = ",\n          ", MAIN[] = "void main(", OPEN[] = ") {\n";
    if (!src || strstr(src, "CLP0")) return NULL;
    const char *m = strstr(src, MAIN); if (!m) return NULL;
    const char *ps = m + sizeof MAIN - 1, *pe = strstr(ps, OPEN); if (!pe) return NULL;
    /* parameters: SEP-separated; find the single POSITION output and the end of the last "float4 out out_oN : SEM" parameter */
    int pos = -1, npos = 0; const char *after_last_out = NULL;
    for (const char *p = ps; p < pe; ) {
        const char *q = strstr(p, SEP); if (!q || q > pe) q = pe;
        int n = -1, k = 0; char sem[24];
        if (sscanf(p, "float4 out out_o%d : %23[A-Z0-9]%n", &n, sem, &k) == 2 && p + k == q) {
            after_last_out = q;
            if (!strcmp(sem, "POSITION")) { pos = n; npos++; }
        }
        p = q == pe ? pe : q + sizeof SEP - 1;
    }
    if (npos != 1 || !after_last_out) return NULL;
    /* body: the last "  out_oN = oN;\n" line, and the position copy must exist */
    const char *body = pe + sizeof OPEN - 1, *last_copy_end = NULL; int have_pos_copy = 0;
    for (const char *l = body; *l; ) {
        const char *e = strchr(l, '\n'); if (!e) break;
        int a = -1, b = -1, k = 0;
        if (sscanf(l, "  out_o%d = o%d;%n", &a, &b, &k) == 2 && l + k == e && a == b) { last_copy_end = e + 1; if (a == pos) have_pos_copy = 1; }
        l = e + 1;
    }
    if (!have_pos_copy || !last_copy_end) return NULL;
    if (sa2v_gxm_vs_const_w(body, pos)) return NULL;                   /* screen-space (2D) program: no near-plane clip (pt1204 intro effects) */
    char par[64], asg[48];
    int lp = snprintf(par, sizeof par, "%sfloat out out_clp0[1] : CLP0", SEP), la = snprintf(asg, sizeof asg, "  out_clp0[0] = o%d.z;\n", pos);
    size_t n = strlen(src); char *o = malloc(n + (size_t)lp + (size_t)la + 1); if (!o) return NULL;
    size_t a1 = (size_t)(after_last_out - src), a2 = (size_t)(last_copy_end - src); char *w = o;
    memcpy(w, src, a1); w += a1; memcpy(w, par, (size_t)lp); w += lp;
    memcpy(w, src + a1, a2 - a1); w += a2 - a1; memcpy(w, asg, (size_t)la); w += la;
    memcpy(w, src + a2, n - a2 + 1);
    return o;
}

/* ps_cheap: see sa2v_gxm_util.h */
static size_t pc_count(const char *s, const char *t) { size_t n = 0, l = strlen(t); for (const char *p = s; (p = strstr(p, t)); p += l) n++; return n; }
/* the text of lane `lane` (0..3) of `const float4 c<cn> = float4(a, b, c, d);` into lit; 0 ok */
static int pc_const_lane(const char *src, int cn, int lane, char *lit, size_t litn) {
    char pat[48]; snprintf(pat, sizeof pat, "const float4 c%d = float4(", cn);
    const char *p = strstr(src, pat);
    if (!p || pc_count(src, pat) != 1) return -1;
    p += strlen(pat);
    for (int i = 0; i < 4; i++) {
        const char *e = p; int depth = 0;
        while (*e && *e != '\n' && !(depth == 0 && (*e == ',' || (*e == ')' && i == 3)))) { if (*e == '(') depth++; else if (*e == ')') depth--; e++; }
        if (*e != (i == 3 ? ')' : ',')) return -1;
        if (i == lane) { size_t l = (size_t)(e - p); if (l + 1 > litn) return -1; memcpy(lit, p, l); lit[l] = 0; return 0; }
        p = e + 1; while (*p == ' ') p++;
    }
    return -1;
}
static int pc_lane(char c) { return c == 'x' ? 0 : c == 'y' ? 1 : c == 'z' ? 2 : c == 'w' ? 3 : -1; }
/* "1.0", "(-0.25)" -> float32; 0 ok (finite, and the text is exactly that float32) */
static int pc_lit_f32(const char *lit, float *out) {
    char b[48]; size_t l = strlen(lit);
    if (l >= sizeof b) return -1;
    if (l >= 2 && lit[0] == '(' && lit[l - 1] == ')') { memcpy(b, lit + 1, l - 2); b[l - 2] = 0; } else memcpy(b, lit, l + 1);
    char *e; double d = strtod(b, &e);
    if (e == b || *e || d != d || d > 3.0e38 || d < -3.0e38) return -1;
    *out = (float)d;
    return 0;
}
static char *pc_c70(const char *src, const sa2v_gxm_map *m, char *why, size_t whyn) {
#define PC_NO(...) do { if (why && whyn) snprintf(why, whyn, __VA_ARGS__); return NULL; } while (0)
    int k = -1, nr = 0;
    for (int i = 0; i < m->nrange; i++) if (70 >= m->rng[i][0] && 70 < m->rng[i][0] + m->rng[i][1]) { nr++; k = m->rng[i][2] + 70 - m->rng[i][0]; }
    if (nr != 1 || k < 0 || k >= m->nconst) PC_NO("c70 is not read through one map range");
    for (int i = 0; i < m->ndef; i++) if (m->def[i].idx == k) PC_NO("c70 slot %d is a def constant", k);
    const char *body = strstr(src, ") : COLOR {\n");
    if (!body || !strstr(src, "uniform float4 uC[")) PC_NO("not a generated pixel program");
    char tok[16]; snprintf(tok, sizeof tok, "uC[%d]", k);
    if (pc_count(body, tok) != 1) PC_NO("%s read %d times", tok, (int)pc_count(body, tok));
    /* the colour multiply: the only read of uC[k], a whole line */
    const char *u = strstr(body, tok), *fl = u; while (fl > src && fl[-1] != '\n') fl--;
    char T[24]; int kk = -1, nf = 0;
    if (sscanf(fl, "  oC0.xyz = (%23[a-z0-9_].xyz * uC[%d].xyz);%n", T, &kk, &nf) != 2 || kk != k || !nf || fl[nf] != '\n') PC_NO("%s is not the final colour multiply", tok);
    /* the gamma block: exactly 3 log2(abs( and 3 exp2( after the last of them; the exponent multiply between them */
    if (pc_count(body, "log2(abs(") != 3) PC_NO("not 3 log2");
    const char *L = body, *q; for (q = body; (q = strstr(q, "log2(abs(")); q++) L = q;
    if (pc_count(L, "exp2(") != 3) PC_NO("not 3 exp2 after the last log2");
    const char *E = strstr(L, "exp2(");
    if (fl < E) PC_NO("colour multiply before the gamma block");
    const char *gl = NULL, *ge = NULL; char R[24], S[24], ql = 'x'; int cn = -1, ngl = 0;
    for (const char *l = strchr(L, '\n'); l && l + 1 < E; l = strchr(l + 1, '\n')) {
        const char *s = l + 1; char r[24], sv[24], a, b, c; int n = -1, ne = 0;
        if (sscanf(s, "  %23[a-z0-9_].xyz = (%23[a-z0-9_].xyz * c%d.%c%c%c);%n", r, sv, &n, &a, &b, &c, &ne) == 6 && ne && s[ne] == '\n' && a == b && b == c && pc_lane(a) >= 0) {
            char lit[48];
            if (pc_const_lane(src, n, pc_lane(a), lit, sizeof lit) == 0 && !strcmp(lit, "0.9090909361839294")) {
                ngl++; gl = s; ge = s + ne; cn = n; memcpy(R, r, sizeof R); memcpy(S, sv, sizeof S); R[sizeof R - 1] = S[sizeof S - 1] = 0;
                ql = a;
            }
        }
    }
    if (ngl != 1) PC_NO("exponent multiply by 1/1.1 not found once (%d)", ngl);
    char gnew[128], fnew[64];
    int lg = snprintf(gnew, sizeof gnew, "  %s.xyz = (%s.xyz * (c%d.%c%c%c * uC[%d].xyz));", R, S, cn, ql, ql, ql, k);
    int lf = snprintf(fnew, sizeof fnew, "  oC0.xyz = %s.xyz;", T);
    if (lg <= 0 || lg >= (int)sizeof gnew || lf <= 0 || lf >= (int)sizeof fnew) PC_NO("names too long");
    const size_t n = strlen(src);
    char *o = malloc(n + (size_t)lg + (size_t)lf + 1), *w = o;
    if (!o) PC_NO("out of memory");
    const char *fe = fl + nf;   /* gl < ge < fl < fe */
    memcpy(w, src, (size_t)(gl - src)); w += gl - src;
    memcpy(w, gnew, (size_t)lg); w += lg;
    memcpy(w, ge, (size_t)(fl - ge)); w += fl - ge;
    memcpy(w, fnew, (size_t)lf); w += lf;
    memcpy(w, fe, n - (size_t)(fe - src) + 1);
    return o;
#undef PC_NO
}
static char *pc_sel(const char *src, int *nsel) {
    static const char LP[] = "lerp(c";
    const size_t n = strlen(src);
    char *o = malloc(2 * n + 64), *w = o;
    if (!o) return NULL;
    *nsel = 0;
    const char *p = src;
    for (const char *q; (q = strstr(p, LP)); ) {
        int ca = -1, cb = -1, ne = 0; char la, lb, X[32];
        float fa, fb; char lit[48];
        int ok = sscanf(q, "lerp(c%d.%c, c%d.%c, (float)(%31[a-z0-9_.] >= 0.0))%n", &ca, &la, &cb, &lb, X, &ne) == 5 && ne > 0 &&
                 pc_lane(la) >= 0 && pc_lane(lb) >= 0 &&
                 pc_const_lane(src, ca, pc_lane(la), lit, sizeof lit) == 0 && pc_lit_f32(lit, &fa) == 0 &&
                 pc_const_lane(src, cb, pc_lane(lb), lit, sizeof lit) == 0 && pc_lit_f32(lit, &fb) == 0;
        if (ok) {   /* weight 1 must give b in every lowering: b - a exact, a + (b - a) == b (a * (1 - 1) + b * 1 == b always) */
            volatile float d = fb - fa, s = fa + d;
            ok = (double)d == (double)fb - (double)fa && s == fb;
        }
        size_t pre = (size_t)(q - p);
        memcpy(w, p, pre); w += pre;
        if (ok) { w += sprintf(w, "((%s >= 0.0) ? c%d.%c : c%d.%c)", X, cb, lb, ca, la); p = q + ne; (*nsel)++; }
        else { memcpy(w, q, sizeof LP - 1); w += sizeof LP - 1; p = q + sizeof LP - 1; }
    }
    strcpy(w, p);
    return o;
}
char *sa2v_gxm_cheap_ps(const char *src, const sa2v_gxm_map *m, int flags, int *done, char *why, size_t whyn) {
    *done = 0;
    if (why && whyn) why[0] = 0;
    if (!src || !m || !strstr(src, ") : COLOR {\n")) { if (why && whyn) snprintf(why, whyn, "not a generated pixel program"); return NULL; }
    char *t = NULL;
    if (flags & SA2V_PSCHEAP_C70) { t = pc_c70(src, m, why, whyn); if (t) *done |= SA2V_PSCHEAP_C70; }
    if (flags & SA2V_PSCHEAP_SEL) {
        int ns = 0; char *u = pc_sel(t ? t : src, &ns);
        if (u && ns) { free(t); t = u; *done |= SA2V_PSCHEAP_SEL; } else free(u);
    }
    return t;
}

/* rv2i: see sa2v_gxm_util.h */
static int inst_range_of(const sa2v_gxm_map *m, int slot) {
    for (int i = 0; i < m->nrange; i++) if (slot >= m->rng[i][2] && slot < m->rng[i][2] + m->rng[i][1]) return i;
    return -1;
}
#define IFAIL(...) do { if (why && whyn) snprintf(why, whyn, __VA_ARGS__); free(o); return NULL; } while (0)
char *sa2v_gxm_inst_vs(const char *src, const sa2v_gxm_map *m, const int *regs, int nregs, int max_in, int *out_regs, int *nout, char *why, size_t whyn) {
    static const char MAIN[] = "void main(", SEP[] = ",\n          ";
    char *o = NULL;
    *nout = 0;
    if (!src || !m) IFAIL("no source / map");
    const char *mn = strstr(src, MAIN); if (!mn) IFAIL("no void main(");
    if (strstr(src, "i_c")) IFAIL("already instanced");
    int slot_reg[256]; for (int i = 0; i < 256; i++) slot_reg[i] = -1;
    int n = 0;
    for (int k = 0; k < nregs; k++) {
        const int r = regs[k]; int slot = -1;
        for (int i = 0; i < m->nrange; i++) if (r >= m->rng[i][0] && r < m->rng[i][0] + m->rng[i][1]) slot = m->rng[i][2] + (r - m->rng[i][0]);
        if (slot < 0) continue;                                   /* not read by this program */
        if (slot >= 256 || slot >= m->nconst) IFAIL("c%d slot %d out of range", r, slot);
        for (int d = 0; d < m->ndef; d++) if (m->def[d].idx == slot) IFAIL("c%d slot %d is a def constant", r, slot);
        slot_reg[slot] = r; out_regs[n++] = r;
    }
    if (!n) IFAIL("no instanced register is read");
    if (m->nin + n > max_in) IFAIL("%d inputs + %d instanced > %d", m->nin, n, max_in);
    /* aL bounds over every loop of the program (conservative: the union) */
    int have_al = 0, al_min = 0, al_max = 0;
    for (const char *p = strstr(src, "int aL = "); p; p = strstr(p + 1, "int aL = ")) {
        int I = 0, S = 0, K = -1, K2 = -1, kk = 0, N = 0;
        if (sscanf(p, "int aL = %d + lp%d * %d;%n", &I, &K, &S, &kk) != 3 || kk <= 0) IFAIL("aL line not understood");
        char pat[48]; snprintf(pat, sizeof pat, "for (int lp%d = 0; lp%d < ", K, K);
        const char *f = NULL; for (const char *q = strstr(src, pat); q && q < p; q = strstr(q + 1, pat)) f = q;
        if (!f || sscanf(f + strlen(pat), "%d; lp%d++)", &N, &K2) != 2 || K2 != K || N <= 0 || N > 256) IFAIL("loop of aL (lp%d) not understood", K);
        const int a = I, b = I + (N - 1) * S, lo = a < b ? a : b, hi = a < b ? b : a;
        if (!have_al) { al_min = lo; al_max = hi; have_al = 1; } else { if (lo < al_min) al_min = lo; if (hi > al_max) al_max = hi; }
    }
    /* every uC[...] read: literal (replaced when instanced) or relative (checked) */
    size_t L = strlen(src), cap = L + (size_t)n * 64u + 512u;
    o = malloc(cap); if (!o) IFAIL("out of memory");
    const size_t a1 = (size_t)(mn - src) + sizeof MAIN - 1;
    char *w = o; memcpy(w, src, a1); w += a1;
    for (int k = 0; k < n; k++) w += sprintf(w, "float4 i_c%d%s", out_regs[k], SEP);
    const char *p = src + a1;
    for (;;) {
        const char *u = strstr(p, "uC[");
        if (!u) { size_t r = strlen(p); memcpy(w, p, r + 1); break; }
        const char *e = strchr(u + 3, ']'); if (!e) IFAIL("unterminated uC[");
        const size_t len = (size_t)(e - (u + 3));
        int lit = len > 0 && len < 6; for (size_t i = 0; i < len && lit; i++) if (u[3 + i] < '0' || u[3 + i] > '9') lit = 0;
        if (u > src && (isalnum((unsigned char)u[-1]) || u[-1] == '_')) { memcpy(w, p, (size_t)(e + 1 - p)); w += e + 1 - p; p = e + 1; continue; }   /* (another identifier ending in uC) */
        if (lit) {
            const int k = atoi(u + 3);
            if (k < 256 && slot_reg[k] >= 0) { memcpy(w, p, (size_t)(u - p)); w += u - p; w += sprintf(w, "i_c%d", slot_reg[k]); p = e + 1; continue; }
        } else if (len) {
            /* relative: "<expr> + N" (or a bare expression = N 0) */
            char ex[96]; if (len >= sizeof ex) IFAIL("relative index too long");
            memcpy(ex, u + 3, len); ex[len] = 0;
            const char *plus = strrchr(ex, '+'); int N = 0;
            if (plus) { char *endp; N = (int)strtol(plus + 1, &endp, 10); while (*endp == ' ') endp++; if (*endp) IFAIL("relative index '%s' not understood", ex); }
            if (strstr(ex, "-")) IFAIL("relative index '%s' with a minus", ex);
            const int ri = inst_range_of(m, N); if (ri < 0) IFAIL("relative base %d outside every range", N);
            const int r0 = m->rng[ri][2], r1 = r0 + m->rng[ri][1];
            for (int s = r0; s < r1; s++) if (slot_reg[s] >= 0) IFAIL("relative read '%s' shares range %d..%d with instanced c%d", ex, r0, r1 - 1, slot_reg[s]);
            const int is_al = !strncmp(ex, "aL", 2) && (ex[2] == ' ' || ex[2] == 0);
            if (is_al) { if (!have_al) IFAIL("aL read without an aL loop"); if (N + al_min < r0 || N + al_max >= r1) IFAIL("aL window %d..%d leaves range %d..%d", N + al_min, N + al_max, r0, r1 - 1); }
            else IFAIL("relative read '%s' has no static bound (a0): refused", ex);
        } else IFAIL("empty uC[]");
        memcpy(w, p, (size_t)(e + 1 - p)); w += e + 1 - p; p = e + 1;
        if ((size_t)(w - o) + 256u > cap) IFAIL("output overflow");
    }
    *nout = n;
    return o;
}
#undef IFAIL

/* ----------------------------------------------------------------------------------------------- vertex layouts */
int sa2v_gxm_decl_type_bytes(int t) {
    switch (t) { case 0: return 4; case 1: return 8; case 2: return 12; case 3: return 16; case 4: case 5: case 6: case 8: case 9: return 4; case 7: case 10: return 8; }
    return 0;
}
static int layout_fail(sa2v_gxm_layout *l, const char *why) { l->n = -1; snprintf(l->why, sizeof l->why, "%s", why); return -1; }
int sa2v_gxm_layout_from_decl(sa2v_gxm_layout *l, const uint8_t *b, uint32_t bytes) {
    memset(l, 0, sizeof *l);
    if (!b || bytes < 8) return layout_fail(l, "empty declaration");
    for (uint32_t k = 0; (k + 1) * 8 <= bytes; k++) {
        const uint8_t *e = b + k * 8;
        uint16_t stream = (uint16_t)(e[0] | (e[1] << 8)), off = (uint16_t)(e[2] | (e[3] << 8));
        if (stream == 0xFF) return 0;                              /* D3DDECL_END */
        if (l->n >= 16) return layout_fail(l, "more than 16 elements");
        if (stream != 0) return layout_fail(l, "element in a stream other than 0");
        if (e[5] != 0) return layout_fail(l, "tessellator method");
        if (!sa2v_gxm_decl_type_bytes(e[4])) return layout_fail(l, "unsupported element type");
        l->el[l->n].off = off; l->el[l->n].type = e[4]; l->el[l->n].usage = e[6]; l->el[l->n].index = e[7];
        if (off + sa2v_gxm_decl_type_bytes(e[4]) > l->end) l->end = off + sa2v_gxm_decl_type_bytes(e[4]);
        l->n++;
    }
    return layout_fail(l, "declaration has no end element");
}
int sa2v_gxm_layout_from_fvf(sa2v_gxm_layout *l, uint32_t fvf) {
    memset(l, 0, sizeof *l);
    int off = 0, n = 0;
    uint32_t pos = fvf & 0xE;
    if (fvf & 0xF000) return layout_fail(l, "FVF: vertex blending / lastbeta");
    if (pos == 0x2) { l->el[n].off = off; l->el[n].type = 2; l->el[n].usage = 0; l->el[n].index = 0; n++; off += 12; }
    else return layout_fail(l, "FVF: only D3DFVF_XYZ positions");
    if (fvf & 0x10) { l->el[n].off = off; l->el[n].type = 2; l->el[n].usage = 3; l->el[n].index = 0; n++; off += 12; }
    if (fvf & 0x20) return layout_fail(l, "FVF: point size");
    if (fvf & 0x40) { l->el[n].off = off; l->el[n].type = 4; l->el[n].usage = 10; l->el[n].index = 0; n++; off += 4; }
    if (fvf & 0x80) { l->el[n].off = off; l->el[n].type = 4; l->el[n].usage = 10; l->el[n].index = 1; n++; off += 4; }
    uint32_t tc = (fvf >> 8) & 0xF;
    if (tc > 8) return layout_fail(l, "FVF: texcoord count");
    if (fvf >> 16) return layout_fail(l, "FVF: texcoord size bits");    /* only the default 2D coordinates */
    for (uint32_t t = 0; t < tc; t++) { l->el[n].off = off; l->el[n].type = 1; l->el[n].usage = 5; l->el[n].index = (int)t; n++; off += 8; }
    l->n = n; l->end = off;
    return 0;
}

uint32_t sa2v_gxm_index_count(uint32_t prim, uint32_t c) {
    switch (prim) { case 1: return c; case 2: return 2 * c; case 3: return c + 1; case 4: return 3 * c; case 5: case 6: return c + 2; }
    return 0;
}

uint32_t sa2v_gxm_seq_chunk(uint32_t prim, uint32_t total, uint32_t max, uint32_t k, uint32_t *first) {
    /* whole primitives per chunk: points any, line list a multiple of 2, triangle list a multiple of 3, triangle strip EVEN
     * (every chunk then starts at an even source vertex, so the strip's alternating winding is unchanged) and advancing by
     * len - 2 so the next chunk re-reads the last two vertices: the triangle between chunks is drawn exactly once */
    uint32_t len, step;
    switch (prim) {
    case 1: len = step = max; break;
    case 2: len = step = max & ~1u; break;
    case 4: len = step = max - max % 3u; break;
    case 5: len = max & ~1u; if (len < 4u) return 0; step = len - 2u; break;
    default: return 0;                                   /* fans and line strips are not split */
    }
    if (!len || !first || !total) return 0;
    uint64_t f = (uint64_t)k * step;
    if (f >= total) return 0;
    uint32_t left = total - (uint32_t)f, n = left < len ? left : len;
    if (prim == 5 && k > 0 && n < 3u) return 0;          /* the previous chunk already reached the end (only its last two vertices are left) */
    *first = (uint32_t)f;
    return n;
}

uint32_t sa2v_gxm_expand_line_strip(void *dst, uint32_t dst_bytes, const void *src,
                                    uint32_t source_count, uint32_t index_size) {
    if (!dst || source_count < 2 || (index_size != 2 && index_size != 4) ||
        source_count - 1u > UINT32_MAX / 2u) return 0;
    const uint32_t count = (source_count - 1u) * 2u;
    if (count > dst_bytes / index_size || (!src && index_size == 2 && source_count > 65536u)) return 0;
    uint8_t *out = (uint8_t *)dst;
    const uint8_t *in = (const uint8_t *)src;
    for (uint32_t i = 0; i + 1u < source_count; i++) {
        uint32_t a = i, b = i + 1u;
        if (in) {
            if (index_size == 2) { uint16_t x, y; memcpy(&x, in + (size_t)i * 2u, 2); memcpy(&y, in + (size_t)(i + 1u) * 2u, 2); a = x; b = y; }
            else { memcpy(&a, in + (size_t)i * 4u, 4); memcpy(&b, in + (size_t)(i + 1u) * 4u, 4); }
        }
        if (index_size == 2) { const uint16_t x = (uint16_t)a, y = (uint16_t)b; memcpy(out + (size_t)(i * 2u) * 2u, &x, 2); memcpy(out + (size_t)(i * 2u + 1u) * 2u, &y, 2); }
        else { memcpy(out + (size_t)(i * 2u) * 4u, &a, 4); memcpy(out + (size_t)(i * 2u + 1u) * 4u, &b, 4); }
    }
    return count;
}
