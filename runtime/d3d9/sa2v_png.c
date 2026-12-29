/* sa2v_png.c: small non-interlaced PNG decoder for the D3D9 front end (D3DXCreateTextureFromFileInMemoryEx on PNG).
 * Output: w*h*4 bytes in B,G,R,A order (little-endian A8R8G8B8), alpha 0xFF when the file has none.
 * Supports bit depth 8 (and 16, top byte kept), colour types 0,2,3,4,6, tRNS for types 0/2/3 left to the caller's has_alpha logic
 * (tRNS for 3 is applied; for 0/2 colour-key is applied). No zlib dependency: own inflate. Memory: ~40 KB on the stack/static,
 * no malloc (the Vita C heap is 8 MB). Streams the IDAT chunks, one scanline at a time.
 * Returns 0 or a negative reason: -1 bad/unsupported header, -2 inflate error, -3 filter error, -4 truncated, -5 too big. */
#include <stdint.h>
#include <string.h>

typedef struct { const uint8_t *s; uint32_t n; uint32_t pos;            /* chunk walk */
                 const uint8_t *c; uint32_t cl;                         /* current IDAT payload */
                 uint32_t bitbuf; int bitcnt; int err; int eof; } pbits;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int next_byte(pbits *b) {
    while (b->cl == 0) {
        if (b->pos + 12 > b->n) { b->eof = 1; return 0; }
        uint32_t len = be32(b->s + b->pos);
        const uint8_t *t = b->s + b->pos + 4;
        if (len > b->n - b->pos - 12) { b->eof = 1; return 0; }
        if (!memcmp(t, "IDAT", 4)) { b->c = b->s + b->pos + 8; b->cl = len; }
        else if (!memcmp(t, "IEND", 4)) { b->eof = 1; return 0; }
        b->pos += 12 + len;
    }
    b->cl--; return *b->c++;
}
static uint32_t getbits(pbits *b, int n) {
    while (b->bitcnt < n) { int c = next_byte(b); if (b->eof) { b->err = 1; return 0; } b->bitbuf |= (uint32_t)c << b->bitcnt; b->bitcnt += 8; }
    uint32_t v = b->bitbuf & ((1u << n) - 1u); b->bitbuf >>= n; b->bitcnt -= n; return v;
}

/* A 9-bit prefix table covers the common short DEFLATE codes. Long codes and short tails at the end of a stream use
 * the original bit-at-a-time decoder. The table is built beside the canonical symbol list for each codebook. */
typedef struct { uint16_t count[16]; uint16_t sym[288]; uint16_t fast_sym[512]; uint8_t fast_len[512]; } huff;
static void huff_build(huff *h, const uint8_t *len, int n) {
    uint16_t offs[16], next[16]; memset(h->count, 0, sizeof h->count);
    memset(h->fast_len, 0, sizeof h->fast_len);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0; offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
    uint16_t code = 0;
    for (int bits = 1; bits <= 15; bits++) { code = (uint16_t)((code + h->count[bits - 1]) << 1); next[bits] = code; }
    for (int sym = 0; sym < n; sym++) {
        const int bits = len[sym];
        if (bits <= 0 || bits > 9) continue;
        uint16_t canonical = next[bits]++, reversed = 0;
        for (int j = 0; j < bits; j++) reversed = (uint16_t)((reversed << 1) | ((canonical >> j) & 1u));
        for (unsigned key = reversed; key < 512; key += 1u << bits) {
            h->fast_sym[key] = (uint16_t)sym;
            h->fast_len[key] = (uint8_t)bits;
        }
    }
}
static int huff_decode(pbits *b, const huff *h) {
    while (b->bitcnt < 9 && !b->eof) {
        int c = next_byte(b);
        if (b->eof) break;
        b->bitbuf |= (uint32_t)c << b->bitcnt; b->bitcnt += 8;
    }
    if (b->bitcnt >= 9) {
        const unsigned key = b->bitbuf & 511u;
        const unsigned bits = h->fast_len[key];
        if (bits) { const int sym = h->fast_sym[key]; b->bitbuf >>= bits; b->bitcnt -= (int)bits; return sym; }
    }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l <= 15; l++) {
        code |= (int)getbits(b, 1); if (b->err) return -1;
        int c = h->count[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c; first += c; first <<= 1; code <<= 1;
    }
    return -1;
}

/* scanline sink + 32 KB window */
typedef struct {
    uint8_t win[32768]; uint32_t wpos;
    uint8_t *cur, *prev; uint32_t stride, fill, y, h, bpp, w; int ct, bd; int bad;
    uint8_t *dst; const uint8_t *pal; uint32_t npal; const uint8_t *trns; uint32_t ntrns; int has_trns_key; uint16_t key[3];
    uint8_t *rowbuf0, *rowbuf1;
} psink;

static void emit_row(psink *k) {
    uint8_t *line = k->cur + 1; int f = k->cur[0]; uint32_t bpp = k->bpp, stride = k->stride;
    const uint8_t *pr = k->prev + 1;
    switch (f) {
    case 0: break;
    case 1: for (uint32_t i = bpp; i < stride; i++) line[i] = (uint8_t)(line[i] + line[i - bpp]); break;
    case 2: for (uint32_t i = 0; i < stride; i++) line[i] = (uint8_t)(line[i] + pr[i]); break;
    case 3: for (uint32_t i = 0; i < stride; i++) line[i] = (uint8_t)(line[i] + (((i >= bpp ? line[i - bpp] : 0) + pr[i]) >> 1)); break;
    case 4: for (uint32_t i = 0; i < stride; i++) {
                int a = i >= bpp ? line[i - bpp] : 0, b = pr[i], c = i >= bpp ? pr[i - bpp] : 0;
                int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
                line[i] = (uint8_t)(line[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c)); } break;
    default: k->bad = 1; return;
    }
    uint8_t *o = k->dst + (size_t)k->y * k->w * 4u;
    uint32_t s = k->bd == 16 ? 2 : 1;
    for (uint32_t x = 0; x < k->w; x++, o += 4) {
        const uint8_t *p = line + x * bpp;
        uint8_t sub;                                         /* bit depth < 8: the pixel's value is unpacked into one byte (palette index, or grey scaled to 0..255) */
        if (k->bd < 8) {
            const uint32_t bit = x * (uint32_t)k->bd, mask = (1u << k->bd) - 1u;
            const uint32_t v = (line[bit >> 3] >> (8u - (uint32_t)k->bd - (bit & 7u))) & mask;
            sub = (uint8_t)(k->ct == 0 ? v * 255u / mask : v); p = &sub;
            if (k->ct == 0) { o[0] = o[1] = o[2] = sub; o[3] = (k->has_trns_key && v == (uint32_t)(k->key[0] & mask)) ? 0 : 0xFF; continue; }
        }
        switch (k->ct) {
        case 6: o[0] = p[2 * s]; o[1] = p[s]; o[2] = p[0]; o[3] = p[3 * s]; break;
        case 2: o[0] = p[2 * s]; o[1] = p[s]; o[2] = p[0]; o[3] = 0xFF;
                if (k->has_trns_key && p[0] == (k->key[0] & 255) && p[s] == (k->key[1] & 255) && p[2 * s] == (k->key[2] & 255)) o[3] = 0; break;
        case 0: o[0] = o[1] = o[2] = p[0]; o[3] = (k->has_trns_key && p[0] == (k->key[0] & 255)) ? 0 : 0xFF; break;
        case 4: o[0] = o[1] = o[2] = p[0]; o[3] = p[s]; break;
        default: { uint32_t i = p[0]; if (i >= k->npal) i = 0;
                   o[0] = k->pal[3 * i + 2]; o[1] = k->pal[3 * i + 1]; o[2] = k->pal[3 * i]; o[3] = i < k->ntrns ? k->trns[i] : 0xFF; }
        }
    }
    uint8_t *t = k->cur; k->cur = k->prev; k->prev = t;
    k->y++;
}
static inline __attribute__((always_inline)) void out_byte(psink *k, uint8_t v) {
    k->win[k->wpos++ & 32767u] = v;
    if (k->y >= k->h) return;
    k->cur[k->fill++] = v;
    if (k->fill == k->stride + 1) { emit_row(k); k->fill = 0; }
}

static const uint16_t lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

static int inflate_codes(pbits *b, psink *k, const huff *lc, const huff *dc) {
    for (;;) {
        int sym = huff_decode(b, lc); if (sym < 0 || b->err) return -1;
        if (sym < 256) { out_byte(k, (uint8_t)sym); }
        else if (sym == 256) return 0;
        else {
            sym -= 257; if (sym >= 29) return -1;
            uint32_t len = lbase[sym] + getbits(b, lext[sym]);
            int ds = huff_decode(b, dc); if (ds < 0 || ds >= 30 || b->err) return -1;
            uint32_t dist = dbase[ds] + getbits(b, dext[ds]);
            if (b->err || dist > k->wpos) return -1;
            while (len--) out_byte(k, k->win[(k->wpos - dist) & 32767u]);
        }
    }
}

static int inflate_all(pbits *b, psink *k) {
    static huff fl, fd; static int fixed_ready;
    int last;
    (void)getbits(b, 16);                                   /* zlib header (CMF, FLG); checked loosely by the caller */
    if (b->err) return -4;
    do {
        last = (int)getbits(b, 1); int type = (int)getbits(b, 2); if (b->err) return -4;
        if (type == 0) {
            b->bitbuf = 0; b->bitcnt = 0;
            int l0 = next_byte(b), l1 = next_byte(b); next_byte(b); next_byte(b);
            if (b->eof) return -4;
            uint32_t len = (uint32_t)l0 | (uint32_t)l1 << 8;
            while (len--) { int c = next_byte(b); if (b->eof) return -4; out_byte(k, (uint8_t)c); }
        } else if (type == 1) {
            if (!fixed_ready) {
                uint8_t l[288]; int i = 0;
                for (; i < 144; i++) l[i] = 8; for (; i < 256; i++) l[i] = 9; for (; i < 280; i++) l[i] = 7; for (; i < 288; i++) l[i] = 8;
                huff_build(&fl, l, 288);
                for (i = 0; i < 30; i++) l[i] = 5;
                huff_build(&fd, l, 30); fixed_ready = 1;
            }
            if (inflate_codes(b, k, &fl, &fd)) return b->err ? -4 : -2;
        } else if (type == 2) {
            static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            huff lc, dc, cc; uint8_t lens[320];
            int nlen = (int)getbits(b, 5) + 257, ndist = (int)getbits(b, 5) + 1, ncode = (int)getbits(b, 4) + 4;
            if (b->err || nlen > 286 || ndist > 30) return -2;
            memset(lens, 0, 19);
            for (int i = 0; i < ncode; i++) lens[order[i]] = (uint8_t)getbits(b, 3);
            huff_build(&cc, lens, 19);
            int idx = 0; uint8_t all[320];
            while (idx < nlen + ndist) {
                int sym = huff_decode(b, &cc); if (sym < 0 || b->err) return -2;
                if (sym < 16) all[idx++] = (uint8_t)sym;
                else {
                    int rep, val = 0;
                    if (sym == 16) { if (!idx) return -2; val = all[idx - 1]; rep = 3 + (int)getbits(b, 2); }
                    else if (sym == 17) rep = 3 + (int)getbits(b, 3);
                    else rep = 11 + (int)getbits(b, 7);
                    if (idx + rep > nlen + ndist) return -2;
                    while (rep--) all[idx++] = (uint8_t)val;
                }
            }
            huff_build(&lc, all, nlen); huff_build(&dc, all + nlen, ndist);
            if (inflate_codes(b, k, &lc, &dc)) return b->err ? -4 : -2;
        } else return -2;
    } while (!last);
    return 0;
}

int sa2v_png_decode(const uint8_t *s, uint32_t n, uint8_t *dst, uint32_t cap) {
    static psink k; static pbits b;                         /* static: ~34 KB; the decoder is not re-entrant (one guest thread at a time) */
    static uint8_t rows[2][16384 * 8 + 1];
    if (n < 33 || memcmp(s, "\x89PNG\r\n\x1a\n", 8) || memcmp(s + 12, "IHDR", 4)) return -1;
    uint32_t w = be32(s + 16), h = be32(s + 20); int bd = s[24], ct = s[25];
    if (s[28] != 0) return -1;                              /* interlaced */
    if (s[26] != 0 || s[27] != 0) return -1;
    if (!w || !h || w > 16384 || h > 16384 || !(bd == 8 || bd == 16 || ((bd == 1 || bd == 2 || bd == 4) && (ct == 0 || ct == 3)))) return -1;   /* 1/2/4-bit: grey or palette only */
    uint32_t chn = ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : ct == 6 ? 4 : 0;
    if (!chn) return -1;
    if ((uint64_t)w * h * 4u > cap) return -5;
    memset(&k, 0, sizeof k); memset(&b, 0, sizeof b);
    k.bd = bd; k.ct = ct; k.w = w; k.h = h; k.bpp = bd < 8 ? 1u : chn * (uint32_t)(bd / 8); k.stride = bd < 8 ? (w * (uint32_t)bd + 7u) / 8u : w * k.bpp; k.dst = dst;
    if (k.stride + 1 > sizeof rows[0]) return -5;
    memset(rows, 0, sizeof rows); k.cur = rows[0]; k.prev = rows[1];
    b.s = s; b.n = n; b.pos = 8;
    for (uint32_t off = 8, g = 0; g < 128 && off + 12 <= n; g++) {          /* PLTE / tRNS before IDAT */
        uint32_t len = be32(s + off);
        if (len > n - off - 12) break;
        const uint8_t *t = s + off + 4, *d = s + off + 8;
        if (!memcmp(t, "PLTE", 4)) { k.pal = d; k.npal = len / 3; }
        else if (!memcmp(t, "tRNS", 4)) {
            if (ct == 3) { k.trns = d; k.ntrns = len; }
            else if (ct == 0 && len >= 2) { k.has_trns_key = 1; k.key[0] = (uint16_t)(d[0] << 8 | d[1]); }
            else if (ct == 2 && len >= 6) { k.has_trns_key = 1; for (int i = 0; i < 3; i++) k.key[i] = (uint16_t)(d[2 * i] << 8 | d[2 * i + 1]); }
        } else if (!memcmp(t, "IDAT", 4)) break;
        off += 12 + len;
    }
    if (ct == 3 && !k.pal) return -1;
    int r = inflate_all(&b, &k);
    if (r) return r;
    if (k.bad) return -3;
    return k.y == h ? 0 : -4;
}
