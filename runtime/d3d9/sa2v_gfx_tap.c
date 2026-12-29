/* Backend-call trace (sa2v_gfx_tap.h). Host tool code: plain C99 + stdio; raw structs are written in the host's own layout
 * (writer and reader are the same build), pointers are replaced by the bytes they point to. */
#include "sa2v_gfx_tap.h"
#include <stdlib.h>
#include <string.h>

#define MAGIC "SA2VBT01"
#define NW ((uint32_t)(sizeof(sa2v_gfx_state) / 4u))

typedef struct {
    sa2v_gfx_backend inner;
    FILE *f;
    uint64_t max, written;
    int stopped;
    uint32_t prev[NW];
    uint8_t *buf; size_t cap, len;
} tap;

static void put(tap *t, const void *p, size_t n) {
    if (t->len + n > t->cap) {
        size_t c = t->cap ? t->cap : 65536; while (c < t->len + n) c *= 2;
        uint8_t *b = (uint8_t *)realloc(t->buf, c); if (!b) { t->stopped = 1; return; }
        t->buf = b; t->cap = c;
    }
    memcpy(t->buf + t->len, p, n); t->len += n;
}
static void put32(tap *t, uint32_t v) { put(t, &v, 4); }
static void begin(tap *t, uint32_t kind) { t->len = 0; put32(t, kind); put32(t, 0); }
static void state(tap *t, const sa2v_gfx_state *st) {
    const uint32_t *w = (const uint32_t *)(const void *)st;
    const size_t at = t->len; uint32_t runs = 0;
    put32(t, 0);
    for (uint32_t i = 0; i < NW;) {
        if (w[i] == t->prev[i]) { i++; continue; }
        uint32_t j = i; while (j < NW && w[j] != t->prev[j]) j++;
        put32(t, i); put32(t, j - i); put(t, w + i, 4u * (j - i));
        memcpy(t->prev + i, w + i, 4u * (j - i)); runs++; i = j;
    }
    memcpy(t->buf + at, &runs, 4);
}
static void blob(tap *t, const void *p, uint32_t n) { put32(t, p != NULL); put32(t, p ? n : 0); if (p && n) put(t, p, n); }
static void end(tap *t) {
    if (t->stopped || !t->f) return;
    uint32_t n = (uint32_t)(t->len - 8); memcpy(t->buf + 4, &n, 4);
    if (t->written + t->len > t->max) { t->stopped = 1; return; }
    if (fwrite(t->buf, 1, t->len, t->f) != t->len) t->stopped = 1;
    t->written += t->len;
}
#define TP(c) ((tap *)(c))
static void x_dev(void *c, const sa2v_gfx_device_desc *d, uint32_t k) { tap *t = TP(c); begin(t, k); put(t, d, sizeof *d); end(t); }
static void x_dev_create(void *c, const sa2v_gfx_device_desc *d) { x_dev(c, d, SA2V_TAP_DEV_CREATE); TP(c)->inner.device_create(TP(c)->inner.ctx, d); }
static void x_dev_reset(void *c, const sa2v_gfx_device_desc *d) { x_dev(c, d, SA2V_TAP_DEV_RESET); TP(c)->inner.device_reset(TP(c)->inner.ctx, d); }
static void x_dev_destroy(void *c) { tap *t = TP(c); begin(t, SA2V_TAP_DEV_DESTROY); end(t); t->inner.device_destroy(t->inner.ctx); }
static void x_begin(void *c) { tap *t = TP(c); begin(t, SA2V_TAP_BEGIN); end(t); t->inner.begin_scene(t->inner.ctx); }
static void x_end(void *c) { tap *t = TP(c); begin(t, SA2V_TAP_END); end(t); t->inner.end_scene(t->inner.ctx); }
static void x_clear(void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k) {
    tap *t = TP(c); begin(t, SA2V_TAP_CLEAR); state(t, st);
    sa2v_gfx_clear cc = *k; cc.rects = NULL; put(t, &cc, sizeof cc); blob(t, k->rects, 16u * k->nrects); end(t);
    t->inner.clear(t->inner.ctx, st, k);
}
static void x_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    tap *t = TP(c); begin(t, SA2V_TAP_DRAW); state(t, st); put(t, d, sizeof *d); end(t); t->inner.draw(t->inner.ctx, st, d);
}
static void x_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    tap *t = TP(c); begin(t, SA2V_TAP_DRAW_UP); state(t, st); put(t, d, sizeof *d); blob(t, v, vb); blob(t, ix, ib);
    put32(t, vb); put32(t, ib); end(t);
    t->inner.draw_up(t->inner.ctx, st, d, v, vb, ix, ib);
}
#if SA2V_GFX_HAVE_DRAW_PACKET
static void x_draw_packet(void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *delta, uint32_t n) {
    tap *t = TP(c); begin(t, SA2V_TAP_DRAW_PACKET); state(t, st); put(t, r, sizeof *r); blob(t, delta, n); end(t);
    if (t->inner.draw_packet) t->inner.draw_packet(t->inner.ctx, st, r, delta, n);
}
#endif
static void x_present(void *c, const sa2v_gfx_state *st) { tap *t = TP(c); begin(t, SA2V_TAP_PRESENT); state(t, st); end(t); t->inner.present(t->inner.ctx, st); }
static void x_res(tap *t, uint32_t k, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    begin(t, k);
    sa2v_gfx_resource rr = *r; rr.code = NULL; put(t, &rr, sizeof rr); blob(t, r->code, r->code_bytes);
    if (u) { sa2v_gfx_update uu = *u; uu.data = NULL; put(t, &uu, sizeof uu); blob(t, u->data, u->bytes); }
    end(t);
}
static void x_res_create(void *c, const sa2v_gfx_resource *r) { x_res(TP(c), SA2V_TAP_RES_CREATE, r, NULL); TP(c)->inner.resource_create(TP(c)->inner.ctx, r); }
static void x_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { x_res(TP(c), SA2V_TAP_RES_UPDATE, r, u); TP(c)->inner.resource_update(TP(c)->inner.ctx, r, u); }
static void x_res_destroy(void *c, const sa2v_gfx_resource *r) { x_res(TP(c), SA2V_TAP_RES_DESTROY, r, NULL); TP(c)->inner.resource_destroy(TP(c)->inner.ctx, r); }
static void x_on_call(void *c, const sa2v_gfx_call *k) { TP(c)->inner.on_call(TP(c)->inner.ctx, k); }
static void x_on_d3dx(void *c, const sa2v_gfx_d3dx *k) { TP(c)->inner.on_d3dx(TP(c)->inner.ctx, k); }

/* null inner entries stay null in the tap too, except the ones the replay needs to see: the tap always records, and only
 * forwards when the inner has the entry (so the front end's behaviour with the tap equals without) */
#define FWD(fn, name) do { b.fn = name; } while (0)
static void n_dev(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; }
static void n_void(void *c) { (void)c; }
static void n_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { (void)c; (void)s; (void)k; }
static void n_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d) { (void)c; (void)s; (void)d; }
static void n_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *i, uint32_t ib) { (void)c; (void)s; (void)d; (void)v; (void)vb; (void)i; (void)ib; }
static void n_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; }
static void n_res(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; }
static void n_upd(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; (void)r; (void)u; }

sa2v_gfx_backend sa2v_gfx_tap_backend(const sa2v_gfx_backend *inner, FILE *f, uint64_t max_bytes) {
    tap *t = (tap *)calloc(1, sizeof *t);
    if (!t) return *inner;
    t->inner = *inner; t->f = f; t->max = max_bytes ? max_bytes : ~0ull;
    if (!t->inner.device_create) t->inner.device_create = n_dev;
    if (!t->inner.device_reset) t->inner.device_reset = n_dev;
    if (!t->inner.device_destroy) t->inner.device_destroy = n_void;
    if (!t->inner.begin_scene) t->inner.begin_scene = n_void;
    if (!t->inner.end_scene) t->inner.end_scene = n_void;
    if (!t->inner.clear) t->inner.clear = n_clear;
    if (!t->inner.draw) t->inner.draw = n_draw;
    if (!t->inner.draw_up) t->inner.draw_up = n_draw_up;
    if (!t->inner.present) t->inner.present = n_present;
    if (!t->inner.resource_create) t->inner.resource_create = n_res;
    if (!t->inner.resource_update) t->inner.resource_update = n_upd;
    if (!t->inner.resource_destroy) t->inner.resource_destroy = n_res;
    if (f) { fwrite(MAGIC, 1, 8, f); uint32_t h[4] = { (uint32_t)sizeof(sa2v_gfx_state), (uint32_t)sizeof(sa2v_gfx_draw),
             (uint32_t)sizeof(sa2v_gfx_resource), (uint32_t)sizeof(sa2v_gfx_update) }; fwrite(h, 4, 4, f); }
    sa2v_gfx_backend b = *inner;
    b.name = "tap"; b.ctx = t;
    FWD(device_create, x_dev_create); FWD(device_reset, x_dev_reset); FWD(device_destroy, x_dev_destroy);
    FWD(begin_scene, x_begin); FWD(end_scene, x_end); FWD(clear, x_clear); FWD(draw, x_draw); FWD(draw_up, x_draw_up);
    FWD(present, x_present); FWD(resource_create, x_res_create); FWD(resource_update, x_res_update); FWD(resource_destroy, x_res_destroy);
#if SA2V_GFX_HAVE_DRAW_PACKET
    /* b = *inner copied the inner's draw_packet with the TAP's ctx: replace it (recorded, then forwarded with the inner ctx),
     * or clear it when the inner has none (the caller then draws through the COM path) */
    b.draw_packet = inner->draw_packet ? x_draw_packet : NULL;
#endif
    b.on_call = inner->on_call ? x_on_call : NULL; b.on_d3dx = inner->on_d3dx ? x_on_d3dx : NULL;
    b.resource_update_borrowed = NULL; b.upload_wait = NULL;   /* (the inner's would get this tap's ctx) */
    b.draw_up_fill = NULL;                                     /* (the same: the front end then waits and calls draw_up) */
    b.v2_batch_x = NULL;                                       /* (the same: the inner's would get this tap's ctx) */
    return b;
}

#ifndef __vita__
static FILE *g_env_f; static int g_env_pipe;
#endif
sa2v_gfx_backend (*sa2v_gfx_tap_hash_env)(const sa2v_gfx_backend *inner);
sa2v_gfx_backend sa2v_gfx_tap_from_env(const sa2v_gfx_backend *inner0) {
#ifdef __vita__
    return *inner0;
#else
    /* SA2V_GFX_HASH (sa2v_gfx_record.c) wraps the real backend first; the tap records what reaches the hash */
    sa2v_gfx_backend hashed = sa2v_gfx_tap_hash_env ? sa2v_gfx_tap_hash_env(inner0) : *inner0;
    const sa2v_gfx_backend *inner = &hashed;
    const char *p = getenv("SA2V_GFX_TAP");
    if (!p || !*p || g_env_f) return *inner;
    size_t L = strlen(p);
    if (L > 3 && !strcmp(p + L - 3, ".gz")) {
        char cmd[1100]; snprintf(cmd, sizeof cmd, "gzip -1 > '%s'", p);
        g_env_f = popen(cmd, "w"); g_env_pipe = 1;
    } else g_env_f = fopen(p, "wb");
    if (!g_env_f) { fprintf(stderr, "SA2V_GFX_TAP: cannot open %s\n", p); return *inner; }
    const char *m = getenv("SA2V_GFX_TAP_MAX_MB");
    uint64_t max = (uint64_t)(m ? strtoul(m, NULL, 10) : 200ul) << 20;
    fprintf(stderr, "SA2V_GFX_TAP: recording backend calls to %s (max %llu MB)\n", p, (unsigned long long)(max >> 20));
    atexit(sa2v_gfx_tap_close);
    static sa2v_gfx_backend s_hashed; s_hashed = hashed;          /* the tap copies the table: keep it alive anyway */
    return sa2v_gfx_tap_backend(&s_hashed, g_env_f, max);
#endif
}
void sa2v_gfx_tap_close(void) {
#ifndef __vita__
    if (!g_env_f) return;
    if (g_env_pipe) pclose(g_env_f); else fclose(g_env_f);
    g_env_f = NULL;
#endif
}

/* ----------------------------------------------------------------------------------------- replay */
typedef struct { const uint8_t *p, *e; int bad; } rd;
static const void *take(rd *r, size_t n) { if ((size_t)(r->e - r->p) < n) { r->bad = 1; return NULL; } const void *q = r->p; r->p += n; return q; }
static uint32_t get32(rd *r) { const void *q = take(r, 4); uint32_t v = 0; if (q) memcpy(&v, q, 4); return v; }
static const void *getblob(rd *r, uint32_t *n) { uint32_t has = get32(r); *n = get32(r); const void *q = *n ? take(r, *n) : (const void *)r->p; return has ? q : NULL; }
static void apply_state(rd *r, uint32_t *w) {
    uint32_t runs = get32(r);
    for (uint32_t k = 0; k < runs && !r->bad; k++) {
        uint32_t at = get32(r), n = get32(r);
        if (at > NW || n > NW - at) { r->bad = 1; return; }
        const void *q = take(r, 4u * n); if (q) memcpy(w + at, q, 4u * n);
    }
}

int sa2v_gfx_tap_replay(FILE *f, const sa2v_gfx_backend *be, uint64_t max_calls, sa2v_tap_replay_stats *rs) {
    sa2v_tap_replay_stats z; if (!rs) rs = &z;
    memset(rs, 0, sizeof *rs);
    char m[8]; uint32_t h[4];
    if (fread(m, 1, 8, f) != 8 || memcmp(m, MAGIC, 8) || fread(h, 4, 4, f) != 4 || h[0] != sizeof(sa2v_gfx_state) ||
        h[1] != sizeof(sa2v_gfx_draw) || h[2] != sizeof(sa2v_gfx_resource) || h[3] != sizeof(sa2v_gfx_update)) { rs->bad = 1; return -1; }
    sa2v_gfx_state *st = (sa2v_gfx_state *)calloc(1, sizeof *st);
    uint8_t *buf = NULL; size_t cap = 0;
    int ret = 0;
    for (;;) {
        if (max_calls && rs->calls >= max_calls) break;
        uint32_t hd[2];
        if (fread(hd, 4, 2, f) != 2) break;
        if (hd[1] > cap) { cap = hd[1] + 65536u; uint8_t *nb = (uint8_t *)realloc(buf, cap); if (!nb) { ret = -1; break; } buf = nb; }
        if (fread(buf, 1, hd[1], f) != hd[1]) { rs->truncated = 1; break; }
        rd r = { buf, buf + hd[1], 0 };
        const uint32_t k = hd[0];
        void *c = be->ctx;
        switch (k) {
        case SA2V_TAP_DEV_CREATE: case SA2V_TAP_DEV_RESET: {
            sa2v_gfx_device_desc d; const void *q = take(&r, sizeof d); if (!q) break; memcpy(&d, q, sizeof d);
            if (k == SA2V_TAP_DEV_CREATE) { if (be->device_create) be->device_create(c, &d); }
            else if (be->device_reset) be->device_reset(c, &d);
            break;
        }
        case SA2V_TAP_DEV_DESTROY: if (be->device_destroy) be->device_destroy(c); break;
        case SA2V_TAP_BEGIN: if (be->begin_scene) be->begin_scene(c); break;
        case SA2V_TAP_END: if (be->end_scene) be->end_scene(c); break;
        case SA2V_TAP_CLEAR: {
            apply_state(&r, (uint32_t *)(void *)st);
            sa2v_gfx_clear cc; const void *q = take(&r, sizeof cc); if (!q) break; memcpy(&cc, q, sizeof cc);
            uint32_t n; static sa2v_gfx_rect rects[64]; const void *rp = getblob(&r, &n);
            if (n > sizeof rects) { r.bad = 1; break; }
            if (rp && n) memcpy(rects, rp, n);
            cc.rects = rp ? rects : NULL;
            if (!r.bad && be->clear) be->clear(c, st, &cc);
            break;
        }
        case SA2V_TAP_DRAW: {
            apply_state(&r, (uint32_t *)(void *)st);
            sa2v_gfx_draw d; const void *q = take(&r, sizeof d); if (!q) break; memcpy(&d, q, sizeof d);
            if (!r.bad && be->draw) be->draw(c, st, &d);
            break;
        }
        case SA2V_TAP_DRAW_UP: {
            apply_state(&r, (uint32_t *)(void *)st);
            sa2v_gfx_draw d; const void *q = take(&r, sizeof d); if (!q) break; memcpy(&d, q, sizeof d);
            uint32_t vn, in; const void *v = getblob(&r, &vn), *ix = getblob(&r, &in);
            uint32_t vb = get32(&r), ib = get32(&r);
            if (!r.bad && be->draw_up) be->draw_up(c, st, &d, v, vb, ix, ib);
            break;
        }
#if SA2V_GFX_HAVE_DRAW_PACKET
        case SA2V_TAP_DRAW_PACKET: {
            apply_state(&r, (uint32_t *)(void *)st);
            sa2v_pkt_record pr; const void *q = take(&r, sizeof pr); if (!q) break; memcpy(&pr, q, sizeof pr);
            uint32_t dn; const void *dp = getblob(&r, &dn);
            if (!r.bad && be->draw_packet) be->draw_packet(c, st, &pr, dp, dn);
            break;
        }
#endif
        case SA2V_TAP_PRESENT: apply_state(&r, (uint32_t *)(void *)st); if (!r.bad && be->present) be->present(c, st); rs->frames++; break;
        case SA2V_TAP_RES_CREATE: case SA2V_TAP_RES_UPDATE: case SA2V_TAP_RES_DESTROY: {
            sa2v_gfx_resource res; const void *q = take(&r, sizeof res); if (!q) break; memcpy(&res, q, sizeof res);
            uint32_t cn; res.code = (const uint8_t *)getblob(&r, &cn);
            if (k == SA2V_TAP_RES_UPDATE) {
                sa2v_gfx_update u; q = take(&r, sizeof u); if (!q) break; memcpy(&u, q, sizeof u);
                uint32_t dn; u.data = (const uint8_t *)getblob(&r, &dn);
                if (!r.bad && be->resource_update) be->resource_update(c, &res, &u);
            } else if (!r.bad) {
                if (k == SA2V_TAP_RES_CREATE) { if (be->resource_create) be->resource_create(c, &res); }
                else if (be->resource_destroy) be->resource_destroy(c, &res);
            }
            break;
        }
        default: r.bad = 1; break;
        }
        if (r.bad) { rs->bad = 1; ret = -1; break; }
        rs->calls++; rs->bytes += 8u + hd[1];
        if (k < SA2V_TAP_KINDS) rs->by_kind[k]++;
    }
    free(buf); free(st);
    return ret;
}
