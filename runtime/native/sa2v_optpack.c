/* sa2v_optpack.c: loader + blit/text helpers for the options-screen art pack; see sa2v_optpack.h. Plain C99. */
#include "sa2v_optpack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_osmem.h"

#define HDR 16u
#define ENT 32u
#define CELL 24
#define COLS 21
#define NGLYPH 95

typedef struct { char name[17]; int w, h; unsigned fmt, off, size; } entry;
/* Draw caches (speed, Jast 2026-10-31 "nothing is instant"): a scaled piece's colour + alpha per destination pixel does not
 * depend on where it is drawn or on what is under it, so it is computed once (bilinear) and afterwards only blended. The
 * blend is the same put() as before: the output is bit-identical to drawing without the cache (test_optscreen checks it). */
#define SPR_MAX 48
#define SPR_MAX_PX (1u << 19)   /* bigger pieces (the full-screen background) are drawn directly; the credits plate fits */
typedef struct {
    const entry *e; int rx, ry, rw, rh, corner, dw, dh, gain; uint32_t tint;   /* corner -1 = plain blit_rect */
    uint32_t *px;                                                              /* dw*dh, 0xAABBGGRR straight, a 0 = skip */
    int filled;
    sa2v_runs runs;                                                            /* the non-empty runs of each row, built after the fill */
} spr;
#define GLY_SIZES 12
typedef struct { int px_h, n; unsigned char *cov[NGLYPH]; int dw[NGLYPH]; } gly;   /* coverage before the colour alpha */
struct sa2v_optpack {
    unsigned char *buf; size_t size; unsigned n;
    entry e[SA2V_OPTPACK_MAX_ENTRIES];
    const entry *font, *fontm;
    spr spr[SPR_MAX]; int nspr;
    gly gly[GLY_SIZES]; int ngly;
    int nocache;
};

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static unsigned rd32(const unsigned char *p) { return rd16(p) | rd16(p + 2) << 16; }

static const entry *find(const sa2v_optpack *p, const char *name) {
    if (!p || !name) return NULL;
    for (unsigned i = 0; i < p->n; i++) if (!strcmp(p->e[i].name, name)) return &p->e[i];
    return NULL;
}

/* takes ownership of buf (malloc'ed, `size` bytes); frees it on failure */
static sa2v_optpack *adopt(unsigned char *buf, size_t size, const char **why) {
    const char *w = "ok";
    sa2v_optpack *p = NULL;
    if (size < HDR) { w = "too small"; goto bad; }
    if (rd32(buf) != SA2V_OPTPACK_MAGIC) { w = "bad magic"; goto bad; }
    if (rd32(buf + 4) != SA2V_OPTPACK_VERSION) { w = "bad version"; goto bad; }
    const unsigned n = rd32(buf + 8);
    if (!n || n > SA2V_OPTPACK_MAX_ENTRIES) { w = "bad entry count"; goto bad; }
    if (rd32(buf + 12) != size) { w = "size mismatch (truncated?)"; goto bad; }
    if (size < HDR + (size_t)n * ENT) { w = "table outside file"; goto bad; }
    p = os_calloc(1, sizeof *p);
    if (!p) { w = "out of memory"; goto bad; }
    p->buf = buf; p->size = size; p->n = n;
    for (unsigned i = 0; i < n; i++) {
        const unsigned char *t = buf + HDR + (size_t)i * ENT;
        entry *e = &p->e[i];
        memcpy(e->name, t, 16); e->name[16] = 0; e->name[15] = 0;
        e->w = (int)rd16(t + 16); e->h = (int)rd16(t + 18);
        e->fmt = rd32(t + 20); e->off = rd32(t + 24); e->size = rd32(t + 28);
        if (e->off < HDR + (size_t)n * ENT || (size_t)e->off + e->size > size) { w = "blob outside file"; goto bad; }
        if (e->fmt == 0 && e->size != (unsigned)e->w * (unsigned)e->h * 4u) { w = "RGBA size mismatch"; goto bad; }
        if (e->fmt == 1 && e->size != (unsigned)e->w * (unsigned)e->h) { w = "A8 size mismatch"; goto bad; }
        if (e->fmt > 2) { w = "unknown format"; goto bad; }
        if (e->fmt != 2 && (!e->w || !e->h)) { w = "empty image"; goto bad; }
    }
    {   const entry *f = find(p, "font"), *m = find(p, "fontm");
        if (f && m && f->fmt == 1 && f->w >= COLS * CELL && f->h >= ((NGLYPH + COLS - 1) / COLS) * CELL && m->fmt == 2 && m->size >= NGLYPH * 3) {
            p->font = f; p->fontm = m;
            for (int g = 0; g < NGLYPH; g++) {   /* metrics must stay inside the 24 px cell */
                const unsigned char *q = buf + m->off + g * 3;
                if (q[0] > CELL || q[1] > CELL || q[0] > q[1]) { p->font = p->fontm = NULL; break; }
            }
        }
    }
    if (why) *why = w;
    return p;
bad:
    if (why) *why = w;
    os_free(p);
    os_free(buf);
    return NULL;
}

sa2v_optpack *sa2v_optpack_from_memory(const void *data, size_t size, const char **why) {
    if (!data || size > SA2V_OPTPACK_MAX_BYTES) { if (why) *why = "bad input"; return NULL; }
    unsigned char *b = os_malloc(size ? size : 1);
    if (!b) { if (why) *why = "out of memory"; return NULL; }
    if (size) memcpy(b, data, size);
    return adopt(b, size, why);
}

sa2v_optpack *sa2v_optpack_load(const char *path, const char **why) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) { if (why) *why = "cannot open"; return NULL; }
    long n = -1;
    if (fseek(f, 0, SEEK_END) == 0) n = ftell(f);
    if (n < 0 || (unsigned long)n > SA2V_OPTPACK_MAX_BYTES || fseek(f, 0, SEEK_SET) != 0) { fclose(f); if (why) *why = "bad file size"; return NULL; }
    unsigned char *b = os_malloc((size_t)n ? (size_t)n : 1);
    if (!b) { fclose(f); if (why) *why = "out of memory"; return NULL; }
    const size_t got = fread(b, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n) { os_free(b); if (why) *why = "short read"; return NULL; }
    return adopt(b, (size_t)n, why);
}

static void cache_drop(sa2v_optpack *p) {
    for (int i = 0; i < p->nspr; i++) { os_free(p->spr[i].px); sa2v_optpack_runs_free(&p->spr[i].runs); }
    for (int i = 0; i < p->ngly; i++) for (int g = 0; g < NGLYPH; g++) os_free(p->gly[i].cov[g]);
    p->nspr = p->ngly = 0;
    memset(p->spr, 0, sizeof p->spr); memset(p->gly, 0, sizeof p->gly);
}
void sa2v_optpack_free(sa2v_optpack *p) { if (p) { cache_drop(p); os_free(p->buf); os_free(p); } }
void sa2v_optpack_cache(sa2v_optpack *p, int on) { if (p) { cache_drop(p); p->nocache = !on; } }
size_t sa2v_optpack_size(const sa2v_optpack *p) { return p ? p->size : 0; }
int sa2v_optpack_has_font(const sa2v_optpack *p) { return p && p->font != NULL; }

int sa2v_optpack_image(const sa2v_optpack *p, const char *name, sa2v_optimg *out) {
    const entry *e = find(p, name);
    if (!e || e->fmt != 0) return 0;
    if (out) { out->w = e->w; out->h = e->h; out->px = p->buf + e->off; }
    return 1;
}

/* ------------------------------------------------------------------------------------------------ blending */
/* optional clip rectangle for every primitive below (sa2v_optscreen.c incremental redraw): only pixels inside it are touched.
 * Default = no clip. The visible part of a destination box is the same pixels the unclipped call would have produced there. */
static int g_clip_x0 = 0, g_clip_y0 = 0, g_clip_x1 = 0x3FFFFFFF, g_clip_y1 = 0x3FFFFFFF;
void sa2v_optpack_set_clip(int x0, int y0, int x1, int y1) { g_clip_x0 = x0; g_clip_y0 = y0; g_clip_x1 = x1; g_clip_y1 = y1; }
void sa2v_optpack_clear_clip(void) { sa2v_optpack_set_clip(0, 0, 0x3FFFFFFF, 0x3FFFFFFF); }
void sa2v_optpack_get_clip(const sa2v_canvas *c, int out[4]) {
    out[0] = g_clip_x0 > 0 ? g_clip_x0 : 0; out[1] = g_clip_y0 > 0 ? g_clip_y0 : 0;
    out[2] = g_clip_x1 < c->w ? g_clip_x1 : c->w; out[3] = g_clip_y1 < c->h ? g_clip_y1 : c->h;
}
/* d*(255-a) + v*a, /255 (floor), per channel: red+blue in one 32-bit multiply (two 16-bit lanes), green on its own. floor(x/255) ==
 * (x + 1 + (x >> 8)) >> 8 for 0 <= x <= 65407 (checked for every x); every sum here is <= 65025. Same values as the plain division. */
static inline uint32_t blend_px(uint32_t o, uint32_t v, unsigned a) {
    const unsigned ia = 255 - a;
    uint32_t rb = (o & 0x00FF00FFu) * ia + (v & 0x00FF00FFu) * a;
    uint32_t g = ((o >> 8) & 0xFFu) * ia + ((v >> 8) & 0xFFu) * a;
    rb = ((rb + 0x00010001u + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
    g = (g + 1 + (g >> 8)) >> 8;
    return 0xFF000000u | rb | g << 8;
}
/* visible columns i0..i1 / rows j0..j1 (exclusive) of a dw x dh box at x,y */
static void vis(const sa2v_canvas *c, long long x, long long y, long long dw, long long dh, long long *i0, long long *i1, long long *j0, long long *j1) {
    int r[4]; sa2v_optpack_get_clip(c, r);
    *i0 = r[0] - x > 0 ? r[0] - x : 0; *i1 = r[2] - x < dw ? r[2] - x : dw;
    *j0 = r[1] - y > 0 ? r[1] - y : 0; *j1 = r[3] - y < dh ? r[3] - y : dh;
}
/* blend colour (r,g,b) with coverage a (0..255) onto canvas pixel (A8B8G8R8 = 0xAABBGGRR) */
static void put(sa2v_canvas *c, int x, int y, unsigned r, unsigned g, unsigned b, unsigned a) {
    if ((unsigned)x >= (unsigned)c->w || (unsigned)y >= (unsigned)c->h || !a) return;
    if (x < g_clip_x0 || x >= g_clip_x1 || y < g_clip_y0 || y >= g_clip_y1) return;
    uint32_t *d = &c->px[(size_t)y * (size_t)c->stride + (size_t)x];
    if (a >= 255) { *d = 0xFF000000u | b << 16 | g << 8 | r; return; }
    const unsigned ia = 255 - a, o = *d;
    const unsigned R = ((o & 0xFF) * ia + r * a) / 255, G = (((o >> 8) & 0xFF) * ia + g * a) / 255, B = (((o >> 16) & 0xFF) * ia + b * a) / 255;
    *d = 0xFF000000u | B << 16 | G << 8 | R;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* bilinear sample of all four channels of RGBA8 src at 16.16 fixed-point position, texels clamped to [x0..x1] x [y0..y1] */
static void bil4(const unsigned char *s, int sw, int fx, int fy, int cx0, int cy0, int cx1, int cy1, unsigned out[4]) {
    const int x0 = fx >> 16, y0 = fy >> 16, ax = (fx >> 8) & 255, ay = (fy >> 8) & 255;
    const int xa = clampi(x0, cx0, cx1), xb = clampi(x0 + 1, cx0, cx1), ya = clampi(y0, cy0, cy1), yb = clampi(y0 + 1, cy0, cy1);
    const unsigned char *p00 = s + 4 * ((size_t)ya * sw + xa), *p10 = s + 4 * ((size_t)ya * sw + xb);
    const unsigned char *p01 = s + 4 * ((size_t)yb * sw + xa), *p11 = s + 4 * ((size_t)yb * sw + xb);
    for (int ch = 0; ch < 4; ch++) {
        const unsigned top = p00[ch] * (256 - ax) + p10[ch] * ax, bot = p01[ch] * (256 - ax) + p11[ch] * ax;
        out[ch] = (top * (256 - ay) + bot * ay) >> 16;
    }
}

/* one destination pixel (i, j) of the source rect (rx,ry,rw,rh) scaled to dw x dh: 0xAABBGGRR straight alpha, 0 = nothing.
 * texels are clamped to the rect when `inrect` (no bleed from neighbouring art: nine-slice pieces), else to the whole entry.
 * gain256: colour gain (256 = 1.0). */
typedef struct { const sa2v_optimg *im; int rx, ry, cx0, cy0, cx1, cy1, gain; unsigned tr, tg, tb, ta; long long sx, sy; } piece;
static piece piece_set(const sa2v_optimg *im, int rx, int ry, int rw, int rh, int inrect, int dw, int dh, uint32_t tint, int gain256) {
    piece q;
    q.im = im; q.rx = rx; q.ry = ry; q.gain = gain256;
    q.cx0 = inrect ? rx : 0; q.cy0 = inrect ? ry : 0; q.cx1 = inrect ? rx + rw - 1 : im->w - 1; q.cy1 = inrect ? ry + rh - 1 : im->h - 1;
    q.tr = tint & 0xFF; q.tg = (tint >> 8) & 0xFF; q.tb = (tint >> 16) & 0xFF; q.ta = tint >> 24;
    q.sx = ((long long)rw << 16) / dw; q.sy = ((long long)rh << 16) / dh;
    return q;
}
static inline uint32_t piece_px(const piece *q, long long i, long long j) {
    const int fy = (int)(q->sy * j + q->sy / 2 - 32768) + (q->ry << 16), fx = (int)(q->sx * i + q->sx / 2 - 32768) + (q->rx << 16);
    unsigned v[4];
    bil4(q->im->px, q->im->w, fx, fy, q->cx0, q->cy0, q->cx1, q->cy1, v);
    const unsigned a = v[3] * q->ta / 255;
    if (!a) return 0;
    unsigned r = v[0] * q->tr / 255, g = v[1] * q->tg / 255, b = v[2] * q->tb / 255;
    if (q->gain != 256) { r = r * (unsigned)q->gain >> 8; g = g * (unsigned)q->gain >> 8; b = b * (unsigned)q->gain >> 8; if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; }
    return a << 24 | b << 16 | g << 8 | r;
}
static inline void put_px(sa2v_canvas *c, int x, int y, uint32_t v) {
    if (v) put(c, x, y, v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, v >> 24);
}

/* the one blitter (uncached): source rect already clamped to the entry */
static void blit_core(sa2v_canvas *c, const sa2v_optimg *im, int rx, int ry, int rw, int rh, int inrect, int x, int y, int dw, int dh,
                      uint32_t tint, int gain256) {
    if (!c || !c->px || dw <= 0 || dh <= 0 || rw <= 0 || rh <= 0) return;
    const piece q = piece_set(im, rx, ry, rw, rh, inrect, dw, dh, tint, gain256);
    /* visible part of the destination: only these columns/rows are computed */
    long long i0, i1, j0, j1;
    vis(c, x, y, dw, dh, &i0, &i1, &j0, &j1);
    for (long long j = j0; j < j1; j++) for (long long i = i0; i < i1; i++) put_px(c, (int)(x + i), (int)(y + j), piece_px(&q, i, j));
}
/* the same piece rendered into a cache buffer (dw x dh at ox,oy of a buffer `stride` wide) */
static void piece_fill(uint32_t *out, int stride, int ox, int oy, const sa2v_optimg *im, int rx, int ry, int rw, int rh, int inrect,
                       int dw, int dh, uint32_t tint, int gain256) {
    if (dw <= 0 || dh <= 0 || rw <= 0 || rh <= 0) return;
    const piece q = piece_set(im, rx, ry, rw, rh, inrect, dw, dh, tint, gain256);
    for (int j = 0; j < dh; j++) for (int i = 0; i < dw; i++) out[(size_t)(oy + j) * stride + ox + i] = piece_px(&q, i, j);
}
/* ---- row runs: for each row the stretches of non-zero pixels (0 = nothing to draw), each marked fully opaque (alpha 255) or not.
 * Drawing a sprite or text layer walks the runs instead of testing every pixel (cursor frames and text layers are mostly empty). */
void sa2v_optpack_runs_free(sa2v_runs *r) { os_free(r->row); os_free(r->run); memset(r, 0, sizeof *r); }
int sa2v_optpack_runs_build(sa2v_runs *r, const uint32_t *px, int w, int h) {
    memset(r, 0, sizeof *r);
    if (w <= 0 || h <= 0) return 0;
    for (int pass = 0; pass < 2; pass++) {
        size_t n = 0;
        for (int j = 0; j < h; j++) {
            if (pass) r->row[j] = (uint32_t)n;
            const uint32_t *s = px + (size_t)j * (size_t)w;
            for (int i = 0; i < w;) {
                if (!s[i]) { i++; continue; }
                const int op = (s[i] >> 24) >= 255;
                int e = i + 1;
                while (e < w && s[e] && ((s[e] >> 24) >= 255) == op) e++;
                if (pass) { r->run[2 * n] = (uint32_t)i; r->run[2 * n + 1] = (uint32_t)(e - i) | (op ? 0x80000000u : 0); }
                n++; i = e;
            }
        }
        if (!pass) {
            if (n > (size_t)w * (size_t)h / 8 + 16) return 0;   /* too ragged to be worth it: the plain loop is used */
            r->row = os_malloc(((size_t)h + 1) * sizeof(uint32_t)); r->run = os_malloc((n ? n : 1) * 2 * sizeof(uint32_t));
            if (!r->row || !r->run) { sa2v_optpack_runs_free(r); return 0; }
            r->nruns = n;
        } else r->row[h] = (uint32_t)n;
    }
    return 1;
}
/* blend a cached piece (dw x dh, top-left x,y), clipped */
static void spr_draw(sa2v_canvas *c, const spr *k, int x, int y) {
    long long li0, li1, lj0, lj1;
    vis(c, x, y, k->dw, k->dh, &li0, &li1, &lj0, &lj1);
    const int i0 = (int)li0, i1 = (int)li1, j0 = (int)lj0, j1 = (int)lj1;
    if (k->runs.row) {
        for (int j = j0; j < j1; j++) {
            const uint32_t *s = k->px + (size_t)j * k->dw;
            uint32_t *row = &c->px[(size_t)(y + j) * (size_t)c->stride];
            for (uint32_t q = k->runs.row[j]; q < k->runs.row[j + 1]; q++) {
                int a0 = (int)k->runs.run[2 * q], a1 = a0 + (int)(k->runs.run[2 * q + 1] & 0x7FFFFFFFu);
                if (a0 < i0) a0 = i0;
                if (a1 > i1) a1 = i1;
                if (k->runs.run[2 * q + 1] & 0x80000000u) { for (int i = a0; i < a1; i++) row[x + i] = s[i] | 0xFF000000u; }
                else for (int i = a0; i < a1; i++) row[x + i] = blend_px(row[x + i], s[i], s[i] >> 24);
            }
        }
        return;
    }
    for (int j = j0; j < j1; j++) {
        const uint32_t *s = k->px + (size_t)j * k->dw;
        uint32_t *row = &c->px[(size_t)(y + j) * (size_t)c->stride];
        for (int i = i0; i < i1; i++) {
            const uint32_t v = s[i];
            if (!v) continue;
            uint32_t *d = &row[x + i];
            const unsigned a = v >> 24;
            if (a >= 255) { *d = v | 0xFF000000u; continue; }
            *d = blend_px(*d, v, a);
        }
    }
}
/* the cache entry for this piece (made on first use), or NULL: caching off, too big, out of memory */
static spr *spr_get(const sa2v_optpack *cp, const entry *e, int rx, int ry, int rw, int rh, int corner, int dw, int dh, uint32_t tint, int gain) {
    sa2v_optpack *p = (sa2v_optpack *)cp;   /* the caches are not part of the pack's visible state */
    if (p->nocache || (size_t)dw * (size_t)dh > SPR_MAX_PX) return NULL;
    for (int i = 0; i < p->nspr; i++) {
        spr *k = &p->spr[i];
        if (k->e == e && k->rx == rx && k->ry == ry && k->rw == rw && k->rh == rh && k->corner == corner && k->dw == dw && k->dh == dh &&
            k->tint == tint && k->gain == gain) return k;
    }
    if (p->nspr == SPR_MAX) { for (int i = 0; i < p->nspr; i++) { os_free(p->spr[i].px); sa2v_optpack_runs_free(&p->spr[i].runs); } p->nspr = 0; }   /* full: start again */
    uint32_t *px = os_calloc((size_t)dw * (size_t)dh, sizeof *px);
    if (!px) return NULL;
    spr *k = &p->spr[p->nspr++];
    k->e = e; k->rx = rx; k->ry = ry; k->rw = rw; k->rh = rh; k->corner = corner; k->dw = dw; k->dh = dh; k->tint = tint; k->gain = gain; k->px = px; k->filled = 0; memset(&k->runs, 0, sizeof k->runs);
    return k;
}

int sa2v_optpack_blit_rect(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int rx, int ry, int rw, int rh,
                           int x, int y, int dw, int dh, uint32_t tint) {
    sa2v_optimg im;
    if (!c || !sa2v_optpack_image(p, name, &im)) return -1;
    if (rx < 0) rx = 0;
    if (ry < 0) ry = 0;
    if (rx >= im.w || ry >= im.h || rw <= 0 || rh <= 0 || dw <= 0 || dh <= 0) return 0;
    if (rx + rw > im.w) rw = im.w - rx;
    if (ry + rh > im.h) rh = im.h - ry;
    /* the sampler clamps to the entry, so a rect edge can bleed one source pixel: fine for this art */
    if (dw <= (1 << 20) && dh <= (1 << 20) && x <= (1 << 20) && y <= (1 << 20) && x >= -(1 << 20) && y >= -(1 << 20)) {
        spr *k = spr_get(p, find(p, name), rx, ry, rw, rh, -1, dw, dh, tint, 256);
        if (k) {
            if (!k->filled) { piece_fill(k->px, dw, 0, 0, &im, rx, ry, rw, rh, 0, dw, dh, tint, 256); k->filled = 1; sa2v_optpack_runs_build(&k->runs, k->px, k->dw, k->dh); }
            spr_draw(c, k, x, y);
            return 0;
        }
    }
    blit_core(c, &im, rx, ry, rw, rh, 0, x, y, dw, dh, tint, 256);
    return 0;
}

int sa2v_optpack_nine_gain(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int rx, int ry, int rw, int rh, int corner,
                           int x, int y, int dw, int dh, uint32_t tint, int gain256) {
    sa2v_optimg im;
    if (!c || !sa2v_optpack_image(p, name, &im)) return -1;
    if (rx < 0) { rw += rx; rx = 0; }
    if (ry < 0) { rh += ry; ry = 0; }
    if (rx >= im.w || ry >= im.h || rw <= 0 || rh <= 0 || dw <= 0 || dh <= 0) return 0;
    if (rx + rw > im.w) rw = im.w - rx;
    if (ry + rh > im.h) rh = im.h - ry;
    if (dw > (1 << 20) || dh > (1 << 20) || x > (1 << 20) || y > (1 << 20) || x < -(1 << 20) || y < -(1 << 20)) return 0;   /* absurd: keeps the int arithmetic safe */
    if (gain256 < 0) gain256 = 0;
    if (corner < 0) corner = 0;
    /* source corner: at most half the rect; destination corner: at most half the destination (a corner larger than the
     * destination shrinks both ways instead of overlapping) */
    const int scx = corner < rw / 2 ? corner : rw / 2, scy = corner < rh / 2 ? corner : rh / 2;
    const int dcx = scx < dw / 2 ? scx : dw / 2, dcy = scy < dh / 2 ? scy : dh / 2;
    const int sxm = rw - 2 * scx, sym = rh - 2 * scy, dxm = dw - 2 * dcx, dym = dh - 2 * dcy;
    const int sxs[3] = { rx, rx + scx, rx + rw - scx }, sws[3] = { scx, sxm, scx };
    const int sys_[3] = { ry, ry + scy, ry + rh - scy }, shs[3] = { scy, sym, scy };
    const int dxs[3] = { x, x + dcx, x + dw - dcx }, dws[3] = { dcx, dxm, dcx };
    const int dys[3] = { y, y + dcy, y + dh - dcy }, dhs[3] = { dcy, dym, dcy };
    spr *k = spr_get(p, find(p, name), rx, ry, rw, rh, corner, dw, dh, tint, gain256);
    if (k && !k->filled) {   /* the nine pieces partition the destination: each pixel is computed exactly as below */
        for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
            if (sws[i] <= 0 || shs[j] <= 0 || dws[i] <= 0 || dhs[j] <= 0) continue;
            piece_fill(k->px, dw, dxs[i] - x, dys[j] - y, &im, sxs[i], sys_[j], sws[i], shs[j], 1, dws[i], dhs[j], tint, gain256);
        }
        k->filled = 1; sa2v_optpack_runs_build(&k->runs, k->px, k->dw, k->dh);
    }
    if (k) { spr_draw(c, k, x, y); return 0; }
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        if (sws[i] <= 0 || shs[j] <= 0 || dws[i] <= 0 || dhs[j] <= 0) continue;
        blit_core(c, &im, sxs[i], sys_[j], sws[i], shs[j], 1, dxs[i], dys[j], dws[i], dhs[j], tint, gain256);
    }
    return 0;
}

int sa2v_optpack_nine(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int rx, int ry, int rw, int rh, int corner,
                      int x, int y, int dw, int dh, uint32_t tint) {
    return sa2v_optpack_nine_gain(c, p, name, rx, ry, rw, rh, corner, x, y, dw, dh, tint, 256);
}

int sa2v_optpack_blit(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int x, int y, int dw, int dh, uint32_t tint) {
    sa2v_optimg im;
    if (!sa2v_optpack_image(p, name, &im)) return -1;
    return sa2v_optpack_blit_rect(c, p, name, 0, 0, im.w, im.h, x, y, dw, dh, tint);
}

int sa2v_optpack_blit_rot(sa2v_canvas *c, const sa2v_optpack *p, const char *name, int quarter, int x, int y, int dw, int dh, uint32_t tint) {
    sa2v_optimg im;
    if (!c || !c->px || !sa2v_optpack_image(p, name, &im)) return -1;
    if (dw <= 0 || dh <= 0) return 0;
    quarter &= 3;
    const unsigned tr = tint & 0xFF, tg = (tint >> 8) & 0xFF, tb = (tint >> 16) & 0xFF, ta = tint >> 24;
    long long i0, i1, j0, j1;
    vis(c, x, y, dw, dh, &i0, &i1, &j0, &j1);
    for (long long j = j0; j < j1; j++) for (long long i = i0; i < i1; i++) {
        /* destination position in 0..1 (as 16.16), mapped back through the rotation to the source */
        const long long u = ((2 * i + 1) << 16) / (2 * dw), v = ((2 * j + 1) << 16) / (2 * dh);
        long long su, sv;
        switch (quarter) {
            case 0: su = u; sv = v; break;
            case 1: su = v; sv = 65536 - u; break;          /* 90 degrees clockwise */
            case 2: su = 65536 - u; sv = 65536 - v; break;
            default: su = 65536 - v; sv = u; break;         /* 90 degrees counter-clockwise */
        }
        const int fx = (int)((su * im.w)) - 32768, fy = (int)((sv * im.h)) - 32768;
        unsigned o[4];
        bil4(im.px, im.w, fx, fy, 0, 0, im.w - 1, im.h - 1, o);
        const unsigned a = o[3] * ta / 255;
        if (!a) continue;
        put(c, (int)(x + i), (int)(y + j), o[0] * tr / 255, o[1] * tg / 255, o[2] * tb / 255, a);
    }
    return 0;
}

int sa2v_optpack_bounds(const sa2v_optpack *p, const char *name, int *x0, int *y0, int *x1, int *y1) {
    sa2v_optimg im;
    if (!sa2v_optpack_image(p, name, &im)) return 0;
    int a = im.w, b = im.h, cx = 0, d = 0;
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++)
        if (im.px[4 * (y * im.w + x) + 3] > 8) { if (x < a) a = x; if (y < b) b = y; if (x + 1 > cx) cx = x + 1; if (y + 1 > d) d = y + 1; }
    if (cx <= a) return 0;
    if (x0) *x0 = a;
    if (y0) *y0 = b;
    if (x1) *x1 = cx;
    if (y1) *y1 = d;
    return 1;
}

/* ------------------------------------------------------------------------------------------------ text */
static const unsigned char *metr(const sa2v_optpack *p, int g) { return p->buf + p->fontm->off + g * 3; }

int sa2v_optpack_text_w(const sa2v_optpack *p, const char *t, int px_h) {
    if (!sa2v_optpack_has_font(p) || !t || px_h <= 0) return 0;
    long long w = 0;   /* 1/CELL pixel units: sum of advances * px_h */
    for (; *t; t++) { const int ch = (unsigned char)*t; if (ch >= 32 && ch < 127) w += (long long)metr(p, ch - 32)[2] * px_h; }
    return (int)((w + CELL / 2) / CELL);
}

/* the coverage of glyph g at line height px_h (dw x px_h bytes, before the colour's alpha), cached per size; NULL = no cache */
static const unsigned char *glyph_cov(const sa2v_optpack *cp, int g, int px_h, int dw) {
    sa2v_optpack *p = (sa2v_optpack *)cp;
    if (p->nocache || px_h > 256 || dw > 256) return NULL;
    gly *t = NULL;
    for (int i = 0; i < p->ngly; i++) if (p->gly[i].px_h == px_h) { t = &p->gly[i]; break; }
    if (!t) {
        if (p->ngly == GLY_SIZES) return NULL;
        t = &p->gly[p->ngly++]; t->px_h = px_h;
    }
    if (t->cov[g]) return t->dw[g] == dw ? t->cov[g] : NULL;
    unsigned char *o = os_malloc((size_t)dw * (size_t)px_h);
    if (!o) return NULL;
    const unsigned char *a8 = p->buf + p->font->off, *m = metr(p, g);
    const int fw = p->font->w, l = m[0], r = m[1], gx = (g % COLS) * CELL, gy = (g / COLS) * CELL;
    const long long sx = ((long long)(r - l) << 16) / dw, sy = ((long long)CELL << 16) / px_h;
    for (int j = 0; j < px_h; j++) {
        const int fy = (int)(sy * j + sy / 2 - 32768), y0 = fy >> 16, ay = (fy >> 8) & 255;
        const int ya = clampi(y0, 0, CELL - 1), yb = clampi(y0 + 1, 0, CELL - 1);
        for (int i = 0; i < dw; i++) {
            const int fx = (int)(sx * i + sx / 2 - 32768), x0 = fx >> 16, ax = (fx >> 8) & 255;
            const int xa = clampi(x0, 0, r - l - 1), xb = clampi(x0 + 1, 0, r - l - 1);
            const unsigned char *rowa = a8 + (size_t)(gy + ya) * fw + gx + l, *rowb = a8 + (size_t)(gy + yb) * fw + gx + l;
            const unsigned top = rowa[xa] * (256 - ax) + rowa[xb] * ax, bot = rowb[xa] * (256 - ax) + rowb[xb] * ax;
            o[(size_t)j * dw + i] = (unsigned char)((top * (256 - ay) + bot * ay) >> 16);
        }
    }
    t->cov[g] = o; t->dw[g] = dw;
    return o;
}

int sa2v_optpack_text(sa2v_canvas *c, const sa2v_optpack *p, int x, int y, const char *t, int px_h, uint32_t col) {
    if (!c || !sa2v_optpack_has_font(p) || !t || px_h <= 0) return x;
    const unsigned char *a8 = p->buf + p->font->off;
    const int fw = p->font->w;
    const unsigned cr = col & 0xFF, cg = (col >> 8) & 0xFF, cb = (col >> 16) & 0xFF, ca = col >> 24;
    long long pen = (long long)x * CELL;   /* pen in 1/CELL px */
    for (; *t; t++) {
        const int ch = (unsigned char)*t;
        if (ch < 32 || ch >= 127) continue;
        const int g = ch - 32;
        const unsigned char *m = metr(p, g);
        const int l = m[0], r = m[1];
        if (r > l) {
            const int gx = (g % COLS) * CELL, gy = (g / COLS) * CELL;
            const int ox = (int)(pen / CELL);       /* glyph box starts at the pen: ink-left is trimmed */
            const int dw = ((r - l) * px_h + CELL / 2) / CELL > 0 ? ((r - l) * px_h + CELL / 2) / CELL : 1;
            const unsigned char *cov = glyph_cov(p, g, px_h, dw);
            if (cov) {   /* cached: the same coverage values, blended exactly as put() does, clipped once per glyph */
                long long li0, li1, lj0, lj1;
                vis(c, ox, y, dw, px_h, &li0, &li1, &lj0, &lj1);
                const int i0 = (int)li0, i1 = (int)li1, j0 = (int)lj0, j1 = (int)lj1;
                const uint32_t solid = 0xFF000000u | cb << 16 | cg << 8 | cr;
                for (int j = j0; j < j1; j++) {
                    const unsigned char *cr8 = cov + (size_t)j * dw;
                    uint32_t *row = &c->px[(size_t)(y + j) * (size_t)c->stride];
                    for (int i = i0; i < i1; i++) {
                        if (!cr8[i]) continue;
                        const unsigned a = ca == 255 ? cr8[i] : cr8[i] * ca / 255;
                        if (!a) continue;
                        uint32_t *d = &row[ox + i];
                        if (a >= 255) { *d = solid; continue; }
                        *d = blend_px(*d, solid, a);
                    }
                }
                pen += (long long)m[2] * px_h;
                continue;
            }
            const long long sx = ((long long)(r - l) << 16) / dw, sy = ((long long)CELL << 16) / px_h;
            for (int j = 0; j < px_h; j++) {
                if ((unsigned)(y + j) >= (unsigned)c->h) continue;
                const int fy = (int)(sy * j + sy / 2 - 32768), y0 = fy >> 16, ay = (fy >> 8) & 255;
                const int ya = clampi(y0, 0, CELL - 1), yb = clampi(y0 + 1, 0, CELL - 1);
                for (int i = 0; i < dw; i++) {
                    if ((unsigned)(ox + i) >= (unsigned)c->w) continue;
                    const int fx = (int)(sx * i + sx / 2 - 32768), x0 = fx >> 16, ax = (fx >> 8) & 255;
                    const int xa = clampi(x0, 0, r - l - 1), xb = clampi(x0 + 1, 0, r - l - 1);
                    const unsigned char *rowa = a8 + (size_t)(gy + ya) * fw + gx + l, *rowb = a8 + (size_t)(gy + yb) * fw + gx + l;
                    const unsigned top = rowa[xa] * (256 - ax) + rowa[xb] * ax, bot = rowb[xa] * (256 - ax) + rowb[xb] * ax;
                    const unsigned cov = ((top * (256 - ay) + bot * ay) >> 16) * ca / 255;
                    put(c, ox + i, y + j, cr, cg, cb, cov);
                }
            }
        }
        pen += (long long)m[2] * px_h;
    }
    return (int)((pen + CELL / 2) / CELL);
}
