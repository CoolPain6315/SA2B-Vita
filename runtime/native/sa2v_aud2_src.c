/* sa2v_aud2_src.c: audio-thread-owned source reader for CRI effect voices (Helper 5; interface and the chain it
 * replaces: sa2v_aud2_src.h; data flow and evidence: work/audio-redesign/h5/STREAMS.md, RESULT.md).
 * Exactness: every x87 step of the guest (0x853A30 frames, 0x854120 coefficients, 0x8540D0 history) is reproduced in its
 * order with PC24 rounding (r24 as sa2v_native_misc.c) under the render's rounding mode (SA2: CW 0x0C3F = PC24, chop),
 * which sa2v_aud2_src_read selects for its duration. Libm calls (cos) run at round-to-nearest as the translated code's
 * math shims do (tools/x87sem/runtime/df80_math.c). Verified bit-identical against the translated CRI decoder on a
 * recorded City Escape window: work/audio-redesign/h5/tools/src_diff.c. */
#include "sa2v_aud2_src.h"
#include <fenv.h>
#include <math.h>
#include <string.h>
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

typedef uint8_t u8;
double __sa2v_round24_wide(double v);            /* the runtime's wide-exponent PC24 rounding (sa2v_x87_rt.c) */
static inline double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    const uint32_t e = (uint32_t)(b >> 52) & 2047u;
    return e - 898u < 251u ? (double)(float)v : __sa2v_round24_wide(v);
}
#define RX(v) (s->p24 ? r24(v) : (v))

/* constants of the guest image (read-only .rdata), copied once */
static struct { float T[16]; double kc, ks, K, two, w2pi, one, k4096, hdiv; int ok; } C_;
int sa2v_aud2_src_fast = 1;                      /* the float fast path (default on; 0 = always the exact code) */
static inline double gd(const u8 *g, uint32_t a) { double d; memcpy(&d, g + a, 8); return d; }
int sa2v_aud2_src_init(const void *memory) {
    const u8 *g = (const u8 *)memory;
    memcpy(C_.T, g + 0x0089A7D0u, sizeof C_.T);  /* 0x853A30: nibble -> float */
    C_.kc = gd(g, 0x00906280u);                   /* coefficient scale (S+8 / S+0Ah -> float) */
    C_.ks = gd(g, 0x00904E90u);                   /* scale scale */
    C_.K = gd(g, 0x0089A810u);                    /* anti-denormal added to the history */
    C_.two = gd(g, 0x00904F78u);                  /* 0x854120: sqrt argument */
    C_.w2pi = gd(g, 0x00878788u);                 /* cutoff factor */
    C_.one = gd(g, 0x00904DC0u);
    C_.k4096 = gd(g, 0x00905AE0u);
    C_.hdiv = gd(g, 0x00904F58u);                 /* 0x8540D0: header history word -> float divisor */
    C_.ok = 1;
    return 0;
}

static inline uint32_t be16(const u8 *p) { return (uint32_t)p[0] << 8 | p[1]; }
static inline uint32_t be32(const u8 *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static inline int32_t hoff(const u8 *p) { return (int32_t)(int16_t)be16(p + 2); }   /* the header's copyright offset */

static int mode_of(uint8_t rc) { return rc == 1 ? FE_DOWNWARD : rc == 2 ? FE_UPWARD : rc == 3 ? FE_TOWARDZERO : FE_TONEAREST; }
static double cos_near(double x) {
    const int m = fegetround();
    if (m != FE_TONEAREST) fesetround(FE_TONEAREST);
    const double r = cos(x);
    if (m != FE_TONEAREST) fesetround(m);
    return r;
}
/* _ftol (0x8287C0): truncation to a 64-bit integer, the low word kept */
static inline int16_t ftol16(double v) { return (int16_t)(uint16_t)(uint64_t)(int64_t)v; }

/* 0x854120 (S, cutoff, rate), the x87 sequence (fstp dword = a float store, every arithmetic step rounded) */
static void coefs(sa2v_aud2_src *s, uint32_t cutoff_u, uint32_t rate_u) {
    const float s2 = (float)RX(sqrt(C_.two));
    const double q8 = (double)s2;
    double t = RX((double)cutoff_u * C_.w2pi);
    t = RX(t / (double)rate_u);
    const float cf = (float)cos_near(t);
    const float a = (float)RX(q8 - (double)cf);
    const float b = (float)RX((double)s2 - C_.one);
    const double ad = a, bd = b;
    const double amb = RX(ad - bd), apb = RX(ad + bd);
    const float sq = (float)RX(sqrt(RX(apb * amb)));
    const float c = (float)RX(RX(ad - (double)sq) / bd);
    const double cd = c;
    s->k1 = ftol16(RX(RX(cd + cd) * C_.k4096));
    s->k2 = ftol16(RX(RX(-cd * cd) * C_.k4096));
}

/* one ADX header at d (len bytes left in the segment chunk) as 0x848DA0 handles it: 0x854810 (with 0x854250 /
 * 0x854320 / 0x854780) then the core init. Returns the header size consumed, 0 = the guest would not parse it (it
 * then stalls: no more samples), -1 = a header the reader does not reproduce. Runs under the reader's rounding. */
static int32_t header(sa2v_aud2_src *s, const u8 *d, uint32_t len) {
    if (len < 0x14 || be16(d) != 0x8000u || hoff(d) < 0x10) return 0;
    const uint32_t hsize = (be16(d + 2) + 4u) & 0xFFFFu;                 /* 0x854250: word + 4 */
    if (len < hsize) return 0;
    const uint8_t enc = d[4], blk = d[5], bits = d[6], nch = d[7];
    if (enc != 3 || blk != 18 || bits != 4 || nch == 0 || nch > SA2V_AUD2_SRC_MAXCH) return -1;
    if (s->nch0 && nch != s->nch0) return -1;
    if (hoff(d) < 0x0E) return -1;
    const uint8_t ver = d[0x12], flags = d[0x13];
    if (flags != 0) return -1;                                             /* encrypted: the key comes from elsewhere */
    int16_t h0[2] = {0, 0}, h1[2] = {0, 0};                                /* 0x854320 */
    if (ver >= 4) {
        if (hoff(d) < 0x1C) return -1;                                     /* the guest leaves stale words: not modelled */
        h0[0] = (int16_t)be16(d + 0x18); h1[0] = (int16_t)be16(d + 0x1A);
        h0[1] = (int16_t)be16(d + 0x1C); h1[1] = (int16_t)be16(d + 0x1E);
    }
    s->ver = ver; s->flags = flags; s->nch = nch; s->nch0 = nch;
    s->rate = be32(d + 8); s->total = be32(d + 0x0C); s->done = 0;
    s->cutoff = (uint16_t)be16(d + 0x10);                                  /* 0x854780 */
    s->key = s->mult = s->add = 0;                                         /* 0x8540A0: the core state cleared */
    coefs(s, (uint32_t)(int32_t)(int16_t)s->cutoff, s->rate);             /* movsx of the word, fild as unsigned */
    for (uint32_t ch = 0; ch < nch; ch++) {                                /* 0x8540D0 */
        s->p1[ch] = (float)RX((double)h0[ch] / C_.hdiv);
        s->p2[ch] = (float)RX((double)h1[ch] / C_.hdiv);
    }
    s->c1 = (float)RX((double)s->k1 * C_.kc);                              /* 0x853A30's per-call coefficients */
    s->c2 = (float)RX((double)s->k2 * C_.kc);
    return (int32_t)hsize;
}
static void seg_enter(sa2v_aud2_src *s, uint32_t i) {
    s->seg = i; s->pos = s->seg_off[i]; s->seg_end = s->seg_off[i] + s->seg_len[i]; s->in_adx = 0;
}
int sa2v_aud2_src_open(sa2v_aud2_src *s, const uint8_t *base, const uint32_t *seg_off, const uint32_t *seg_len,
                       uint32_t nseg, int loop, uint32_t loop_seg, uint16_t cw) {
    memset(s, 0, sizeof *s);
    s->ended = 1;
    if (!C_.ok || !base || nseg == 0 || nseg > SA2V_AUD2_SRC_MAXSEG) return -1;
    for (uint32_t i = 0; i < nseg; i++) { s->seg_off[i] = seg_off[i]; s->seg_len[i] = seg_len[i]; }
    s->base = base; s->nseg = nseg; s->loop = loop != 0; s->loop_seg = loop_seg;
    s->cw = cw; s->p24 = (cw & 0x300u) == 0; s->rc = (uint8_t)(cw >> 10 & 3u);
    sa2v_aud2_src t = *s;                                                  /* the first header, checked on a copy */
    const int m = fegetround(), want = mode_of(s->rc);
    if (m != want) fesetround(want);
    const int32_t h = header(&t, base + seg_off[0], seg_len[0]);
    if (m != want) fesetround(m);
    if (h < 0) return -1;
    s->nch = t.nch;
    seg_enter(s, 0);
    s->kf_ok = (double)(float)C_.K == C_.K;         /* the fast path adds K as a float */
    s->ended = 0;
    return 0;
}
int sa2v_aud2_src_open_guest(sa2v_aud2_src *s, const void *memory, uint32_t M, uint16_t cw) {
    const u8 *g = (const u8 *)memory;
    uint32_t data, st, n, off[SA2V_AUD2_SRC_MAXSEG], len[SA2V_AUD2_SRC_MAXSEG]; uint16_t ls;
    memcpy(&st, g + (uint32_t)(M + 0x34), 4);
    if (st != 2) { memset(s, 0, sizeof *s); s->ended = 1; return 1; }
    memcpy(&data, g + (uint32_t)(M + 0xB4), 4); memcpy(&n, g + (uint32_t)(M + 8), 4);
    memcpy(&ls, g + (uint32_t)(M + 0x26), 2);
    if (!data || n == 0 || n > SA2V_AUD2_SRC_MAXSEG) { memset(s, 0, sizeof *s); s->ended = 1; return -1; }
    for (uint32_t i = 0; i < n; i++) { memcpy(&off[i], g + (uint32_t)(M + 0x0C + 8 * i), 4); memcpy(&len[i], g + (uint32_t)(M + 0x10 + 8 * i), 4); }
    return sa2v_aud2_src_open(s, g + data, off, len, n, g[(uint32_t)(M + 0x24)] != 0, ls, cw);
}

/* one 18*nch-byte frame as 0x853A30 decodes it; returns 0, or -1 at an end-of-stream header (bit 15).
 * Fast path (PC24 only): the 32-sample recurrence in single-precision float. Each guest step is one +, - or * of two
 * float values rounded to 24 bits; the float op rounds once in the current mode and equals r24 of the double result
 * (double rounding is innocuous at 2p+2 <= 53 for round-to-nearest and always for the directed modes) except outside
 * float's normal range, where the x87 keeps its wide exponent: such results underflow or overflow inexactly and raise
 * the UFC / OFC flag (host: MXCSR UE / OE). The flags are cleared before a channel's frame and read after it; a raised
 * flag re-runs that channel exactly from the unchanged inputs (the voicefast helper's method, VERIFIED there for
 * 0x853A30; needs FZ = 0 as on every thread that runs lifted code). */
static void frame_exact(sa2v_aud2_src *s, uint32_t ch, const u8 *in, float sc) {
    float p1 = s->p1[ch], p2 = s->p2[ch];
    const double c1 = s->c1, c2 = s->c2, scd = sc;
    float *o = s->frame[ch];
    for (int k = 0; k < 32; k++) {
        const uint8_t b = in[2 + (k >> 1)];
        const uint32_t nib = (k & 1) ? (b & 0xFu) : (uint32_t)(b >> 4);
        const double sum = RX(RX((double)p1 * c1) + RX((double)p2 * c2));
        const float y = (float)RX(sum + RX((double)C_.T[nib] * scd));
        o[k] = y; p2 = p1; p1 = y;
    }
    s->p1[ch] = (float)RX((double)o[31] + C_.K);
    s->p2[ch] = (float)RX((double)o[30] + C_.K);
}
static int frame_fast(sa2v_aud2_src *s, uint32_t ch, const u8 *in, float sc) {
    feclearexcept(FE_UNDERFLOW | FE_OVERFLOW);
    float p1 = s->p1[ch], p2 = s->p2[ch];
    const float c1 = s->c1, c2 = s->c2, Kf = (float)C_.K;
    float *o = s->frame[ch];
    for (int k = 0; k < 32; k++) {
        const uint8_t b = in[2 + (k >> 1)];
        const uint32_t nib = (k & 1) ? (b & 0xFu) : (uint32_t)(b >> 4);
        const float y = (p1 * c1 + p2 * c2) + C_.T[nib] * sc;
        o[k] = y; p2 = p1; p1 = y;
    }
    const float n1 = o[31] + Kf, n2 = o[30] + Kf;
    if (fetestexcept(FE_UNDERFLOW | FE_OVERFLOW)) return -1;
    s->p1[ch] = n1; s->p2[ch] = n2;
    return 0;
}
static int frame(sa2v_aud2_src *s) {
    const u8 *in = s->base + s->pos;
    for (uint32_t ch = 0; ch < s->nch; ch++) if (be16(in + 18u * ch) & 0x8000u) return -1;
    for (uint32_t ch = 0; ch < s->nch; ch++, in += 18) {
        const uint32_t hdr = be16(in), key = s->key;
        const int32_t sc_i = (int16_t)(uint16_t)(((key ^ hdr) & 0x1FFFu) + 1u);
        const float sc = (float)RX((double)sc_i * C_.ks);
        s->key = (uint16_t)(((uint16_t)(s->mult * (uint16_t)key) + s->add) & 0x7FFFu);
        if (!(s->p24 && s->kf_ok && sa2v_aud2_src_fast && frame_fast(s, ch, in, sc) == 0)) { s->slow++; frame_exact(s, ch, in, sc); }
    }
    s->pos += 18u * s->nch;
    return 0;
}

/* the decoder's loop (0x848DA0) for one more frame: header / footer / next segment as the guest does them. Returns 1 =
 * a frame is in s->frame, 0 = the end (s->ended set). */
static int next_frame(sa2v_aud2_src *s) {
    for (;;) {
        const uint32_t left = s->seg_end - s->pos;
        if (left == 0) {                                   /* the chunk is used up: the controller's next segment */
            if (s->loop && s->seg == s->loop_seg) seg_enter(s, s->seg);
            else if (s->seg + 1 < s->nseg) seg_enter(s, s->seg + 1);
            else { s->ended = 1; return 0; }
            if (s->seg_end == s->pos) { s->ended = 1; return 0; }   /* an empty segment: the guest stalls */
            continue;
        }
        const u8 *p = s->base + s->pos;
        if (!s->in_adx) {
            const int32_t h = header(s, p, left);
            if (h <= 0) { s->ended = 1; return 0; }       /* (h < 0 after the first segment: not modelled -> end) */
            s->pos += (uint32_t)h; s->in_adx = 1;
            continue;
        }
        if (left >= 0x10 && be16(p) == 0x8001u) {          /* 0x8547D0: the footer, then a new header */
            const uint32_t f = (uint32_t)(int32_t)(int16_t)(be16(p + 2) + 4u);
            if (f > left) { s->ended = 1; return 0; }      /* (the guest would unget past the chunk: not modelled) */
            s->pos += f; s->in_adx = 0;
            continue;
        }
        const uint32_t fb = 18u * s->nch;
        if (s->done >= s->total || left < fb) { s->ended = 1; return 0; }   /* no wanted samples / partial frame: stall */
        if (frame(s) != 0) { s->ended = 1; return 0; }    /* a bit-15 header that is not a footer: stall */
        const uint32_t w = s->total - s->done;            /* the decoder keeps min(32, [30h] - [44h]) */
        s->flen = w < 32u ? w : 32u; s->fpos = 0;
        s->done += s->flen;
        return 1;
    }
}
uint32_t sa2v_aud2_src_read(sa2v_aud2_src *s, float *const out[], uint32_t n) {
    uint32_t got = 0;
    int m = -1, want = 0;
    while (got < n) {
        if (s->fpos < s->flen) {
            uint32_t k = s->flen - s->fpos;
            if (k > n - got) k = n - got;
            for (uint32_t ch = 0; ch < s->nch; ch++) memcpy(out[ch] + got, s->frame[ch] + s->fpos, 4u * k);
            s->fpos += k; got += k;
            continue;
        }
        if (s->ended) break;
        if (m < 0) { m = fegetround(); want = mode_of(s->rc); if (m != want) fesetround(want); }
        if (!next_frame(s)) break;
    }
    if (m >= 0 && m != want) fesetround(m);
    return got;
}

uint32_t sa2v_aud2_src_fill(sa2v_aud2_src *s, float *const out[], uint8_t *fl, uint32_t n) {
    const uint32_t got = sa2v_aud2_src_read(s, out, n);
    for (uint32_t ch = 0; ch < s->nch; ch++) {           /* 0x849DF0: an empty ring leaves the buffer as it was */
        if (got && got < n) memset(out[ch] + got, 0, 4u * (n - got));
        fl[ch] = got != 0;
    }
    return got;
}
