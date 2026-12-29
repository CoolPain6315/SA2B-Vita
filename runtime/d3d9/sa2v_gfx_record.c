/* Backends for the D3D9 front end: the null backend and the stream recorder.
 *
 * The recorder writes OpenSA2's `sa2-d3d9-stream/v1` (research/OpenSA2/host/sa2_stream.h; GPL-3.0, (C) 2026 kittycache): one
 * SA2S_CALL per COM call after it was answered, SA2S_D3DX per import, SA2S_FRAME after each device Present, SA2S_END at the end,
 * with the blobs each method's rule names (sa2v_rec_rules.inc is generated from that header's rule lines). The result is
 * readable by tools/census/stream_draws.py. Differences from OpenSA2's writer, on purpose: the front end here honours
 * LockRect's pRect (pBits points at the rectangle), so a sub-rectangle LOCKED blob holds the rows from the level origin to the
 * rectangle's bottom; FRAME's `polls` is always 0; no NOTE records are written.
 */
#include "sa2v_d3d9.h"
#include "sa2v_d3d9_int.h"
#include <stdio.h>
#include <string.h>

/* ----------------------------------------------------------------------------------------- null backend */
sa2v_gfx_null_stats sa2v_gfx_null_counts;
static void n_dc(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; sa2v_gfx_null_counts.device_create++; }
static void n_dr(void *c, const sa2v_gfx_device_desc *d) { (void)c; (void)d; sa2v_gfx_null_counts.device_reset++; }
static void n_begin(void *c) { (void)c; sa2v_gfx_null_counts.begin++; }
static void n_end(void *c) { (void)c; sa2v_gfx_null_counts.end++; }
static void n_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { (void)c; (void)s; (void)k; sa2v_gfx_null_counts.clear++; }
static void n_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *g) { (void)c; (void)s; (void)g; sa2v_gfx_null_counts.draw++; }
static void n_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *g, const void *v, uint32_t vb, const void *i, uint32_t ib) {
    (void)c; (void)s; (void)g; (void)v; (void)vb; (void)i; (void)ib; sa2v_gfx_null_counts.draw_up++;
}
static void n_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; sa2v_gfx_null_counts.present++; }
static void n_create(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; sa2v_gfx_null_counts.create++; }
static void n_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; (void)r; (void)u; sa2v_gfx_null_counts.update++; }
static void n_destroy(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; sa2v_gfx_null_counts.destroy++; }
const sa2v_gfx_backend sa2v_gfx_null_backend = {
    "null", NULL, n_dc, n_dr, NULL, n_begin, n_end, n_clear, n_draw, n_draw_up, n_present, n_create, n_update, n_destroy, NULL, NULL
};

/* ----------------------------------------------------------------------------------------- rules */
#include "sa2v_rec_rules.inc"

enum { O_END, O_IN, O_OUT, O_IN_VEC, O_OUT_VEC, O_OUT_SIZED, O_SHADER, O_DECL, O_UP, O_IUP, O_PRE_PP, O_PRE_RECT, O_PRE_RGN, O_FRAME,
       O_DEVICE, O_FILE, O_FILE_DESC, O_OBJECT_EAX, O_IGNORED, O_UNLOCK };
typedef struct { uint8_t op, a, b, c; uint32_t n; } rec_op;
#define MAXOPS 8
typedef struct { rec_op op[MAXOPS]; } rec_act;
static rec_act g_act[192];
static unsigned g_nact;
static uint8_t g_slot_act[SA2V_T_COUNT][SA2V_COM_SLOTS];     /* index + 1 */
static uint8_t g_entry_act[16];
static int g_parsed;

static const struct { const char *name; uint8_t op; const char *operands; } k_ops[] = {
    {"in", O_IN, "an"}, {"out", O_OUT, "an"}, {"in_vec", O_IN_VEC, "abn"}, {"out_vec", O_OUT_VEC, "abn"}, {"out_sized", O_OUT_SIZED, "abn"},
    {"shader", O_SHADER, "a"}, {"decl", O_DECL, "a"}, {"up", O_UP, ""}, {"iup", O_IUP, ""}, {"pre_pp", O_PRE_PP, "a"},
    {"pre_rect", O_PRE_RECT, "a"}, {"pre_rgn", O_PRE_RGN, "a"}, {"frame", O_FRAME, ""}, {"device", O_DEVICE, ""}, {"file", O_FILE, "ab"},
    {"file_desc", O_FILE_DESC, "a"}, {"object_eax", O_OBJECT_EAX, ""},
    {"new_tex", O_IGNORED, "abcd"}, {"new_vol", O_IGNORED, "abcd"}, {"new_cube", O_IGNORED, "abd"}, {"new_surf", O_IGNORED, "abcd"},
    {"new_buf", O_IGNORED, "ab"}, {"level", O_IGNORED, "a"}, {"lock_surf", O_IGNORED, ""}, {"lock_tex", O_IGNORED, ""}, {"lock_buf", O_IGNORED, ""},
    {"unlock_surf", O_UNLOCK, ""}, {"unlock_tex", O_UNLOCK, ""}, {"unlock_buf", O_UNLOCK, ""},
};
#define NK_OPS (sizeof k_ops / sizeof k_ops[0])
static unsigned parse_act(const char *text) {
    if (g_nact >= sizeof g_act / sizeof g_act[0]) return 0;
    rec_act *a = &g_act[g_nact]; memset(a, 0, sizeof *a);
    unsigned n = 0; const char *p = text;
    if (!strcmp(text, "-")) return ++g_nact;
    while (*p && n < MAXOPS - 1) {
        while (*p == ' ' || *p == ';') p++;
        if (!*p) break;
        char name[24]; unsigned k = 0;
        while (*p && *p != ' ' && *p != ';' && k < 23) name[k++] = *p++;
        name[k] = 0;
        unsigned oi; for (oi = 0; oi < NK_OPS; oi++) if (!strcmp(k_ops[oi].name, name)) break;
        if (oi == NK_OPS) break;
        rec_op *o = &a->op[n++]; o->op = k_ops[oi].op;
        for (const char *q = k_ops[oi].operands; *q; q++) {
            while (*p == ' ') p++;
            unsigned v = 0; while (*p >= '0' && *p <= '9') v = v * 10 + (unsigned)(*p++ - '0');
            if (*q == 'a') o->a = (uint8_t)v; else if (*q == 'b') o->b = (uint8_t)v; else if (*q == 'c') o->c = (uint8_t)v; else if (*q == 'n') o->n = v;
        }
    }
    return ++g_nact;
}
static void parse_all(void) {
    if (g_parsed) return;
    g_parsed = 1;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++) {
        const sa2v_com_method *m = sa2v_d3d9_rows(k);
        for (; m && m->name; m++) {
            char key[96], star[64];
            snprintf(key, sizeof key, "%s::%s", sa2v_d3d9_kind_name(k), m->name);
            snprintf(star, sizeof star, "*::%s", m->name);
            const char *ops = NULL;
            for (unsigned i = 0; i < sizeof k_rules / sizeof k_rules[0]; i++) if (!strcmp(k_rules[i].method, key)) ops = k_rules[i].ops;
            if (!ops) for (unsigned i = 0; i < sizeof k_rules / sizeof k_rules[0]; i++) if (!strcmp(k_rules[i].method, star)) ops = k_rules[i].ops;
            if (ops) g_slot_act[k][m->slot] = (uint8_t)parse_act(ops);
        }
    }
    for (unsigned i = 0; i < sizeof k_entries / sizeof k_entries[0]; i++) g_entry_act[k_entries[i].id] = (uint8_t)parse_act(k_entries[i].ops);
}
static const char *rule_text(unsigned kind, unsigned slot) {
    const sa2v_com_method *m = sa2v_d3d9_rows(kind);
    for (; m && m->name; m++) if (m->slot == slot) {
        char key[96], star[64];
        snprintf(key, sizeof key, "%s::%s", sa2v_d3d9_kind_name(kind), m->name);
        snprintf(star, sizeof star, "*::%s", m->name);
        for (unsigned i = 0; i < sizeof k_rules / sizeof k_rules[0]; i++) if (!strcmp(k_rules[i].method, key)) return k_rules[i].ops;
        for (unsigned i = 0; i < sizeof k_rules / sizeof k_rules[0]; i++) if (!strcmp(k_rules[i].method, star)) return k_rules[i].ops;
    }
    return NULL;
}

/* ----------------------------------------------------------------------------------------- sink and writer */
int sa2v_rec_mem_sink(void *ctx, const void *p, uint32_t n) {
    sa2v_rec_mem *m = (sa2v_rec_mem *)ctx;
    if (m->len + n > m->cap) return -1;
    memcpy(m->buf + m->len, p, n); m->len += n; return 0;
}
int sa2v_rec_file_sink(void *ctx, const void *p, uint32_t n) { return fwrite(p, 1, n, (FILE *)ctx) == n ? 0 : -1; }
void sa2v_rec_init(sa2v_rec *r, int (*sink)(void *, const void *, uint32_t), void *ctx) {
    memset(r, 0, sizeof *r); r->sink = sink; r->sink_ctx = ctx;
}
static void put(sa2v_rec *r, const void *p, uint32_t n) {
    if (r->failed || !n) return;
    if (r->sink(r->sink_ctx, p, n)) r->failed = 1; else r->bytes += n;
}
static void put32(sa2v_rec *r, uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; put(r, b, 4); }
static void pad4(sa2v_rec *r, uint32_t n) { static const uint8_t z[4] = {0, 0, 0, 0}; if (n & 3u) put(r, z, 4u - (n & 3u)); }
static uint32_t up4(uint32_t n) { return (n + 3u) & ~3u; }
uint32_t sa2v_rec_next_seq;   /* the next record's seq (hunt-sh / mech-drawjob host census: joins a log to the stream by it) */
static void head(sa2v_rec *r, uint32_t kind, uint32_t total) { put32(r, kind); put32(r, total); sa2v_rec_next_seq = r->seq + 1u; put32(r, r->seq++); }

typedef struct { uint16_t role, arg; const uint8_t *p; uint32_t len; } blob;
#define MAXBLOBS 12
#define NOARG 0xFFFFu
typedef struct { blob b[MAXBLOBS]; unsigned n; uint32_t dev[3]; } blobs;
static const uint8_t *peek(const sa2v_rt *rt, uint32_t a, uint32_t n) {
    if (!a || a < rt->lo || (uint64_t)a + n > rt->hi) return NULL;
    return rt->mem + a;
}
static void add(blobs *B, unsigned role, unsigned arg, const uint8_t *p, uint32_t len) {
    if (B->n < MAXBLOBS && p) { B->b[B->n].role = (uint16_t)role; B->b[B->n].arg = (uint16_t)arg; B->b[B->n].p = p; B->b[B->n].len = len; B->n++; }
}
static uint32_t pverts(uint32_t t, uint32_t n) {
    switch (t) { case 1: return n; case 2: return 2 * n; case 3: return n + 1; case 4: return 3 * n; case 5: case 6: return n + 2; default: return 0; }
}
enum { R_IN = 1, R_OUT, R_LOCKED, R_FILE, R_DESC, R_LOCK };
static void run_rules(sa2v_rt *rt, const rec_act *act, const uint32_t *a, unsigned argc, uint32_t eax, blobs *B,
                      const sa2v_gfx_call *c, const sa2v_gfx_d3dx *x) {
    for (unsigned i = 0; i < MAXOPS && act->op[i].op; i++) {
        const rec_op *o = &act->op[i];
        uint32_t A = o->a < argc ? a[o->a] : 0;
        switch (o->op) {
        case O_IN: add(B, R_IN, o->a, peek(rt, A, o->n), o->n); break;
        case O_PRE_PP: add(B, R_IN, o->a, peek(rt, A, 56), 56); break;
        case O_PRE_RECT: add(B, R_IN, o->a, peek(rt, A, 16), 16); break;
        case O_OUT: add(B, R_OUT, o->a, peek(rt, A, o->n), o->n); break;
        case O_IN_VEC: case O_OUT_VEC: {
            uint32_t k = o->b < argc ? a[o->b] : 0, len = k * o->n;
            if (k && len <= 0x1000000u) add(B, o->op == O_IN_VEC ? R_IN : R_OUT, o->a, peek(rt, A, len), len);
            break; }
        case O_OUT_SIZED: {
            const uint8_t *q = o->b < argc ? peek(rt, a[o->b], 4) : NULL;
            if (q && eax == 0) {
                uint32_t k = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24, len = k * o->n;
                if (k && len <= 0x1000000u) add(B, R_OUT, o->a, peek(rt, A, len), len);
            }
            break; }
        case O_SHADER: if (A) { uint32_t n = sa2v_shader_tokens(rt, A); if (n) add(B, R_IN, o->a, peek(rt, A, 4 * n), 4 * n); } break;
        case O_DECL:
            for (uint32_t k = 0; k < 65 && A; k++) {
                const uint8_t *q = peek(rt, A + 8 * k, 8);
                if (!q) break;
                if (q[0] == 0xFF && q[1] == 0) { add(B, R_IN, o->a, peek(rt, A, 8 * (k + 1)), 8 * (k + 1)); break; }
            }
            break;
        case O_UP: if (argc >= 4) { uint32_t len = pverts(a[0], a[1]) * a[3]; add(B, R_IN, 2, peek(rt, a[2], len), len); } break;
        case O_IUP: if (argc >= 8) {
            uint32_t ib = pverts(a[0], a[3]) * (a[5] == 101 ? 2u : 4u), vb = (a[1] + a[2]) * a[7];
            add(B, R_IN, 4, peek(rt, a[4], ib), ib); add(B, R_IN, 6, peek(rt, a[6], vb), vb);
        } break;
        case O_PRE_RGN: {
            const uint8_t *q = peek(rt, A, 32);
            if (q) { uint32_t cnt = (uint32_t)q[8] | (uint32_t)q[9] << 8 | (uint32_t)q[10] << 16; if (cnt <= 16) add(B, R_IN, o->a, peek(rt, A, 32 + 16 * cnt), 32 + 16 * cnt); }
            break; }
        case O_DEVICE: if (c) { B->dev[0] = c->dev_obj; B->dev[1] = c->dev_rt; B->dev[2] = c->dev_ds; add(B, R_DESC, NOARG, (const uint8_t *)B->dev, 12); } break;
        case O_FILE: if (x && x->file) add(B, R_FILE, o->a, x->file, x->file_bytes); break;
        case O_FILE_DESC: if (x && x->desc) add(B, R_DESC, NOARG, (const uint8_t *)x->desc, 88); break;
        case O_UNLOCK: if (c && c->lock_info) { add(B, R_LOCK, NOARG, (const uint8_t *)c->lock_info, 68); add(B, R_LOCKED, NOARG, c->locked, c->locked_bytes); } break;
        default: break;
        }
    }
}
static uint32_t blobs_size(const blobs *B) { uint32_t n = 0; for (unsigned i = 0; i < B->n; i++) n += 8 + up4(B->b[i].len); return n; }
static void put_blobs(sa2v_rec *r, const blobs *B) {
    put32(r, B->n);
    for (unsigned i = 0; i < B->n; i++) {
        put32(r, (uint32_t)B->b[i].role | (uint32_t)B->b[i].arg << 16); put32(r, B->b[i].len);
        put(r, B->b[i].p, B->b[i].len); pad4(r, B->b[i].len);
    }
}

/* ---- header */
typedef struct { sa2v_rec *r; int count; uint32_t n; } hw;
static void hs(hw *h, const char *s) { uint32_t l = (uint32_t)strlen(s); if (h->count) h->n += l; else put(h->r, s, l); }
static void hf(hw *h, const char *fmt, uint32_t a, uint32_t b, uint32_t c) { char t[160]; snprintf(t, sizeof t, fmt, a, b, c); hs(h, t); }
static void header_json(hw *h, const sa2v_d3d9 *d) {
    hs(h, "{\"schema\": \"sa2-d3d9-stream/v1\", \"writer\": \"runtime/d3d9/sa2v_gfx_record.c\", \"meta\": null, ");
    hf(h, "\"object_base\": %u, \"object_stride\": 16, \"object_blocks\": [[%u, 0, %u]], \"interfaces\": [", d->com->obj_base, d->com->obj_base, SA2V_COM_MAX_OBJ);
    for (unsigned k = 0; k < SA2V_T_COUNT; k++) { if (k) hs(h, ", "); hs(h, "\""); hs(h, sa2v_d3d9_kind_name(k)); hs(h, "\""); }
    hs(h, "], \"methods\": [");
    int first = 1;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++)
        for (const sa2v_com_method *m = sa2v_d3d9_rows(k); m && m->name; m++) {
            hf(h, first ? "[%u, %u, \"" : ", [%u, %u, \"", k, m->slot, 0); hs(h, m->name); hf(h, "\", %u]", m->argc, 0, 0); first = 0;
        }
    hs(h, "], \"rules\": [");
    first = 1;
    for (unsigned k = 0; k < SA2V_T_COUNT; k++)
        for (const sa2v_com_method *m = sa2v_d3d9_rows(k); m && m->name; m++) {
            const char *t = rule_text(k, m->slot);
            if (!t) continue;
            hf(h, first ? "[%u, %u, \"" : ", [%u, %u, \"", k, m->slot, 0); hs(h, t); hs(h, "\"]"); first = 0;
        }
    hs(h, "], \"entries\": [");
    for (unsigned i = 0; i < sizeof k_entries / sizeof k_entries[0]; i++) {
        hf(h, i ? ", [%u, \"" : "[%u, \"", k_entries[i].id, 0, 0); hs(h, k_entries[i].name);
        hf(h, "\", %u, \"", k_entries[i].argc, 0, 0); hs(h, k_entries[i].ops); hs(h, "\"]");
    }
    hs(h, "], \"note_classes\": []}");
}
static void write_header(sa2v_rec *r) {
    const sa2v_d3d9 *d = r->d3d;
    parse_all();
    hw h = {r, 1, 0};
    header_json(&h, d);
    uint32_t hb = 16u + up4(h.n);
    put(r, "SA2D3D9S", 8); put32(r, 1u); put32(r, hb);
    h.count = 0; header_json(&h, d);
    for (uint32_t i = h.n; i < hb - 16u; i++) put(r, " ", 1);
    r->header_written = 1;
}

/* ---- backend hooks */
static void rec_on_call(void *ctx, const sa2v_gfx_call *c) {
    sa2v_rec *r = (sa2v_rec *)ctx;
    if (r->failed) return;
    if (!r->header_written) write_header(r);
    blobs B; B.n = 0;
    unsigned ai = c->kind < SA2V_T_COUNT && c->slot < SA2V_COM_SLOTS ? g_slot_act[c->kind][c->slot] : 0;
    const rec_act *act = ai ? &g_act[ai - 1] : NULL;
    if (act) run_rules(c->rt, act, c->args, c->argc, c->eax, &B, c, NULL);
    uint32_t total = 12 + 4 + 4 + 4 + 4 + 4u * c->argc + 4 + 4 + blobs_size(&B);
    head(r, 1, total);
    put32(r, c->kind | c->slot << 16); put32(r, c->this_addr); put32(r, c->thread); put32(r, c->argc);
    for (uint32_t i = 0; i < c->argc; i++) put32(r, c->args[i]);
    put32(r, c->eax);
    put_blobs(r, &B);
    r->calls++;
    int frame = 0;
    if (act) for (unsigned i = 0; i < MAXOPS && act->op[i].op; i++) if (act->op[i].op == O_FRAME) frame = 1;
    if (frame && c->is_present) {
        head(r, 3, 12 + 16);
        put32(r, (uint32_t)c->virtual_us); put32(r, (uint32_t)(c->virtual_us >> 32)); put32(r, c->frames); put32(r, 0);
        r->frames++;
    }
}
static void rec_on_d3dx(void *ctx, const sa2v_gfx_d3dx *x) {
    sa2v_rec *r = (sa2v_rec *)ctx;
    if (r->failed) return;
    if (!r->header_written) write_header(r);
    blobs B; B.n = 0;
    unsigned ai = x->entry < 16 ? g_entry_act[x->entry] : 0;
    if (ai) run_rules(x->rt, &g_act[ai - 1], x->args, x->argc, x->eax, &B, NULL, x);
    /* the entry's own answer: Direct3DCreate9 returns the object, the texture loaders 0 (the object is in the out pointer) */
    head(r, 2, 12 + 4 + 4 + 4u * x->argc + 4 + 4 + blobs_size(&B));
    put32(r, x->entry); put32(r, x->argc);
    for (uint32_t i = 0; i < x->argc; i++) put32(r, x->args[i]);
    put32(r, x->eax);
    put_blobs(r, &B);
    r->d3dx++;
}
void sa2v_rec_end(sa2v_rec *r) {
    if (r->failed || r->ended) return;
    if (!r->header_written) write_header(r);
    head(r, 5, 12);
    r->ended = 1;
}
sa2v_gfx_backend sa2v_rec_backend(sa2v_rec *r, sa2v_d3d9 *d) {
    r->d3d = d;
    sa2v_gfx_backend b = sa2v_gfx_null_backend;       /* semantic hooks count into the null counters; the recorder only observes calls */
    b.name = "record"; b.ctx = r;
    b.on_call = rec_on_call; b.on_d3dx = rec_on_d3dx;
    b.device_create = NULL; b.device_reset = NULL; b.begin_scene = NULL; b.end_scene = NULL; b.clear = NULL; b.draw = NULL; b.draw_up = NULL;
    b.present = NULL; b.resource_create = NULL; b.resource_update = NULL; b.resource_destroy = NULL;
    b.draw_packet = NULL;            /* the stream format has no packet record: under the recorder packets stay on the COM path */
    return b;
}

/* ============================================================================================ resolved-state hash
 * (sa2v_gfx_tap.h "resolved-state hash"; Phase 2 Stage 2a verification, H-C). Diagnostic code: nothing here runs unless a
 * hash backend is installed (host SA2V_GFX_HASH, the verify mode of sa2v_fe_verify_draw, runtime/tests/test_packet.c). */
#include "sa2v_gfx_tap.h"
#include "sa2v_pkt_apply.h"          /* H-B's delta rules (P-B2): sa2v_pkt_delta_check */
#include <stdlib.h>
#include <stddef.h>

const char *const sa2v_hash_field_names[SA2V_HF_N] = {
    "DRAW", "VS", "PS", "DECL", "STREAMS", "INDICES", "TEX", "SAMP", "RS", "VSF", "PSF", "INTBOOL", "TARGET", "UPDATA", "PIPEKEY", "CONSIST"
};
static uint32_t hmix(uint32_t h, uint32_t w) {       /* murmur3 word step */
    w *= 0xcc9e2d51u; w = (w << 15) | (w >> 17); w *= 0x1b873593u;
    h ^= w; h = (h << 13) | (h >> 19); return h * 5u + 0xe6546b64u;
}
static uint32_t hwords(uint32_t h, const void *p, uint32_t nbytes) {
    const uint8_t *b = (const uint8_t *)p; uint32_t i = 0;
    for (; i + 4u <= nbytes; i += 4u) { uint32_t w; memcpy(&w, b + i, 4); h = hmix(h, w); }
    if (i < nbytes) { uint32_t w = 0; memcpy(&w, b + i, nbytes - i); h = hmix(h, w); }
    return hmix(h, nbytes);
}
static uint32_t hfin(uint32_t h) { h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; return h ^ (h >> 16); }
static uint32_t h_gen(sa2v_gfx_hash *h, int pkt, uint32_t id) {
    uint32_t own = id && id <= SA2V_COM_MAX_OBJ + 1u ? h->gen[id] : 0u;
    return h->gen_of ? h->gen_of(h->gen_ctx, pkt, id, own) : own;
}
static uint32_t h_id(sa2v_gfx_hash *h, uint32_t x, int pkt, uint32_t id) { return hmix(hmix(x, id), h_gen(h, pkt, id)); }

/* the fields every draw kind shares, from the state (vs/ps/decl/stream0/tex overridden by a packet record) */
typedef struct { uint32_t vs, ps, decl; sa2v_gfx_stream s0; uint32_t tex[SA2V_GFX_SAMPLERS]; } h_ids;
static void h_state(sa2v_gfx_hash *h, const sa2v_gfx_state *st, const h_ids *ids, int pkt, sa2v_hash_rec *o) {
    o->f[SA2V_HF_VS] = hfin(h_id(h, 1, pkt, ids->vs));
    o->f[SA2V_HF_PS] = hfin(h_id(h, 2, pkt, ids->ps));
    o->f[SA2V_HF_DECL] = hfin(hmix(h_id(h, 3, pkt, ids->decl), st->fvf));
    uint32_t x = 4;
    for (unsigned i = 0; i < SA2V_GFX_STREAMS; i++) {
        const sa2v_gfx_stream *s = i ? &st->stream[i] : &ids->s0;
        x = h_id(h, x, pkt, s->vb); x = hmix(hmix(hmix(x, s->offset), s->stride), s->freq);
    }
    o->f[SA2V_HF_STREAMS] = hfin(x);
    o->f[SA2V_HF_INDICES] = hfin(h_id(h, 5, pkt, st->indices));
    x = 6; for (unsigned i = 0; i < SA2V_GFX_SAMPLERS; i++) x = h_id(h, x, pkt, ids->tex[i]);
    o->f[SA2V_HF_TEX] = hfin(x);
    o->f[SA2V_HF_SAMP] = hfin(hwords(7, st->ss, sizeof st->ss));
    o->f[SA2V_HF_RS] = hfin(hwords(8, st->rs, sizeof st->rs));
    o->f[SA2V_HF_VSF] = hfin(hwords(9, h->vsf, sizeof h->vsf));
    o->f[SA2V_HF_PSF] = hfin(hwords(10, h->psf, sizeof h->psf));
    x = hwords(11, st->vsi, sizeof st->vsi); x = hwords(x, st->psi, sizeof st->psi);
    x = hwords(x, st->vsb, sizeof st->vsb); x = hwords(x, st->psb, sizeof st->psb);
    o->f[SA2V_HF_INTBOOL] = hfin(x);
    x = 12; for (unsigned i = 0; i < SA2V_GFX_RTS; i++) x = h_id(h, x, pkt, st->rt[i]);
    x = h_id(h, x, pkt, st->ds); x = hwords(x, &st->vp, sizeof st->vp); x = hwords(x, &st->scissor, sizeof st->scissor);
    o->f[SA2V_HF_TARGET] = hfin(x);
}
static uint32_t h_draw(const sa2v_gfx_draw *d) {
    uint32_t x = 13;
    x = hmix(x, d->prim); x = hmix(x, d->prim_count); x = hmix(x, d->vertices); x = hmix(x, d->start_vertex); x = hmix(x, d->base_vertex);
    x = hmix(x, d->min_vertex); x = hmix(x, d->start_index); x = hmix(x, d->stride); x = hmix(x, d->index_format);
    x = hmix(x, d->indexed); x = hmix(x, d->up);
    return hfin(x);
}
static void h_emit(sa2v_gfx_hash *h, sa2v_hash_rec *o, uint32_t kind) {
    o->tag = SA2V_HASH_TAG_DRAW; o->frame = h->frame; o->index = h->index++; o->kind = kind;
    uint32_t x = h->frame_digest;
    for (unsigned i = 0; i < SA2V_HF_N; i++) x = hmix(x, o->f[i]);
    h->frame_digest = x;
    h->draws++; h->last = *o;
    if (h->sink && !h->failed && h->frame >= h->from_frame && h->frame <= h->to_frame && h->sink(h->sink_ctx, o, sizeof *o)) h->failed = 1;
}
static void h_ids_of(const sa2v_gfx_state *st, h_ids *ids) {
    ids->vs = st->vs; ids->ps = st->ps; ids->decl = st->decl; ids->s0 = st->stream[0];
    memcpy(ids->tex, st->tex, sizeof ids->tex);
}
static void h_com_consts(sa2v_gfx_hash *h, const sa2v_gfx_state *st) {   /* COM draw: the backend syncs the front end's registers */
    memcpy(h->vsf, st->vsf, sizeof h->vsf); memcpy(h->psf, st->psf, sizeof h->psf);
}
#define HC(c) ((sa2v_gfx_hash *)(c))
static void hx_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    sa2v_gfx_hash *h = HC(c); sa2v_hash_rec o; memset(&o, 0, sizeof o); h_ids ids;
    h_com_consts(h, st); h_ids_of(st, &ids); h_state(h, st, &ids, 0, &o);
    o.f[SA2V_HF_DRAW] = h_draw(d);
    o.f[SA2V_HF_PIPEKEY] = h->pipe_key_of ? h->pipe_key_of(h->pipe_key_ctx, st) : 0u;
    h_emit(h, &o, SA2V_HK_DRAW);
    if (!h->capture_only && h->inner.draw) h->inner.draw(h->inner.ctx, st, d);
}
static void hx_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    sa2v_gfx_hash *h = HC(c); sa2v_hash_rec o; memset(&o, 0, sizeof o); h_ids ids;
    h_com_consts(h, st); h_ids_of(st, &ids); h_state(h, st, &ids, 0, &o);
    o.f[SA2V_HF_DRAW] = h_draw(d);
    uint32_t x = 14; if (v) x = hwords(x, v, vb); x = hmix(x, vb); if (ix) x = hwords(x, ix, ib); x = hmix(x, ib);
    o.f[SA2V_HF_UPDATA] = hfin(x);
    o.f[SA2V_HF_PIPEKEY] = h->pipe_key_of ? h->pipe_key_of(h->pipe_key_ctx, st) : 0u;
    h_emit(h, &o, SA2V_HK_DRAW_UP);
    if (!h->capture_only && h->inner.draw_up) h->inner.draw_up(h->inner.ctx, st, d, v, vb, ix, ib);
}
static uint32_t h_prim_verts(uint32_t t, uint32_t n) {
    switch (t) { case 1: return n; case 2: return 2 * n; case 3: return n + 1; case 4: return 3 * n; case 5: case 6: return n + 2; default: return 0; }
}
/* the backend's constant registers at a packet draw (H-B be_draw_packet): registers dirty in st are synced from st (the
 * changed-register masks are st->vsf_dirty / psf_dirty OR the delta runs), then the delta runs are applied. A register the
 * packet changed in st without a dirty bit (rule R5) and without a delta run stays stale here: CONSIST VSF / PSF. */
static int h_apply_delta(sa2v_gfx_hash *h, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const uint8_t *p, uint32_t n) {
    for (uint32_t g = 0; g < SA2V_GFX_VS_F; g++)
        if ((st->dirty & SA2V_DIRTY_VSF) && (st->vsf_dirty[g >> 5] >> (g & 31u) & 1u)) memcpy(h->vsf[g], st->vsf[g], 16);
    for (uint32_t g = 0; g < SA2V_GFX_PS_F; g++)
        if ((st->dirty & SA2V_DIRTY_PSF) && (st->psf_dirty[g >> 5] >> (g & 31u) & 1u)) memcpy(h->psf[g], st->psf[g], 16);
    if (sa2v_pkt_delta_check(r, p, n)) return -1;           /* P-B2: bounds, exact length, no register twice */
    uint32_t at = 0;
    for (unsigned k = 0; k < (unsigned)r->ndelta_vs + r->ndelta_ps; k++) {
        uint16_t reg, cnt; memcpy(&reg, p + at, 2); memcpy(&cnt, p + at + 2, 2); at += 4u;
        memcpy(k >= r->ndelta_vs ? h->psf[reg] : h->vsf[reg], p + at, 16u * cnt); at += 16u * cnt;
    }
    return 0;
}
void sa2v_gfx_hash_draw_packet(void *c, const sa2v_gfx_state *st, const sa2v_pkt_record *r, const void *delta, uint32_t delta_bytes) {
    sa2v_gfx_hash *h = HC(c); sa2v_hash_rec o; memset(&o, 0, sizeof o); h_ids ids;
    uint32_t cs = 0;
    if (h_apply_delta(h, st, r, (const uint8_t *)delta, delta_bytes)) cs |= SA2V_HC_DELTA;
    if (memcmp(h->vsf, st->vsf, sizeof h->vsf)) cs |= SA2V_HC_VSF;
    if (memcmp(h->psf[0], st->psf[0], 16u * 224u)) cs |= SA2V_HC_PSF;
    h_ids_of(st, &ids);
    ids.vs = r->vs_id; ids.ps = r->ps_id; ids.decl = r->decl_id;
    ids.s0.vb = r->vb_id; ids.s0.offset = r->vb_offset; ids.s0.stride = r->vb_stride;
    if (r->vs_id != st->vs) cs |= SA2V_HC_VS;
    if (r->ps_id != st->ps) cs |= SA2V_HC_PS;
    if (r->decl_id != st->decl) cs |= SA2V_HC_DECL;
    if (r->vb_id != st->stream[0].vb || r->vb_offset != st->stream[0].offset || r->vb_stride != st->stream[0].stride) cs |= SA2V_HC_STREAM0;
    if (r->ntex > SA2V_PKT_TEX) cs |= SA2V_HC_NTEX;
    for (unsigned i = 0; i < r->ntex && i < SA2V_PKT_TEX; i++) {
        const sa2v_pkt_tex *t = &r->tex[i];
        if (t->stage >= SA2V_GFX_SAMPLERS) { cs |= SA2V_HC_TEX; continue; }
        ids.tex[t->stage] = t->tex_id;
        if (st->tex[t->stage] != t->tex_id) cs |= SA2V_HC_TEX;
    }
    if (h->pipe_key_of && h->pipe_key_of(h->pipe_key_ctx, st) != r->pipe_key) cs |= SA2V_HC_PIPEKEY;
    h_state(h, st, &ids, 1, &o);
    sa2v_gfx_draw d; memset(&d, 0, sizeof d);               /* what sa2v_d3d9_fe_draw hands a backend for the same draw */
    d.prim = r->prim; d.start_vertex = r->start; d.prim_count = r->count; d.vertices = h_prim_verts(r->prim, r->count);
    o.f[SA2V_HF_DRAW] = h_draw(&d);
    o.f[SA2V_HF_PIPEKEY] = h->pipe_key_of ? r->pipe_key : 0u;
    o.f[SA2V_HF_CONSIST] = cs;
    if (cs) h->consist_bad++;
    h->packets++; h->frame_packets++;
    h_emit(h, &o, SA2V_HK_PACKET);
#if SA2V_GFX_HAVE_DRAW_PACKET
    if (!h->capture_only && h->inner.draw_packet) h->inner.draw_packet(h->inner.ctx, st, r, delta, delta_bytes);
#endif
}
static void hx_present(void *c, const sa2v_gfx_state *st) {
    sa2v_gfx_hash *h = HC(c);
    sa2v_hash_rec o; memset(&o, 0, sizeof o);
    o.tag = SA2V_HASH_TAG_FRAME; o.frame = h->frame; o.index = h->index; o.f[0] = h->index; o.f[1] = hfin(h->frame_digest); o.f[2] = h->frame_packets;
    if (h->sink && !h->failed && h->sink(h->sink_ctx, &o, sizeof o)) h->failed = 1;
    h->frame++; h->index = 0; h->frame_digest = 0; h->frame_packets = 0;
    if (!h->capture_only && h->inner.present) h->inner.present(h->inner.ctx, st);
}
static void hx_clear(void *c, const sa2v_gfx_state *st, const sa2v_gfx_clear *k) { sa2v_gfx_hash *h = HC(c); if (!h->capture_only && h->inner.clear) h->inner.clear(h->inner.ctx, st, k); }
static void hx_begin(void *c) { sa2v_gfx_hash *h = HC(c); if (!h->capture_only && h->inner.begin_scene) h->inner.begin_scene(h->inner.ctx); }
static void hx_end(void *c) { sa2v_gfx_hash *h = HC(c); if (!h->capture_only && h->inner.end_scene) h->inner.end_scene(h->inner.ctx); }
static void h_bump(sa2v_gfx_hash *h, uint32_t id) { h->res_events++; if (id && id <= SA2V_COM_MAX_OBJ + 1u) h->gen[id] = ++h->ev; }
static void hx_res_create(void *c, const sa2v_gfx_resource *r) { sa2v_gfx_hash *h = HC(c); h_bump(h, r->id); if (h->inner.resource_create) h->inner.resource_create(h->inner.ctx, r); }
static void hx_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    sa2v_gfx_hash *h = HC(c); h_bump(h, r->id); if (r->parent_id) h_bump(h, r->parent_id);   /* a level surface's bytes are its texture's */
    if (h->inner.resource_update) h->inner.resource_update(h->inner.ctx, r, u);
}
static uint32_t hx_res_borrowed(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    sa2v_gfx_hash *h = HC(c); h_bump(h, r->id); if (r->parent_id) h_bump(h, r->parent_id);
    return h->inner.resource_update_borrowed(h->inner.ctx, r, u);
}
static void hx_upload_wait(void *c, uint32_t t) { sa2v_gfx_hash *h = HC(c); h->inner.upload_wait(h->inner.ctx, t); }
static void hx_res_destroy(void *c, const sa2v_gfx_resource *r) { sa2v_gfx_hash *h = HC(c); h_bump(h, r->id); if (h->inner.resource_destroy) h->inner.resource_destroy(h->inner.ctx, r); }
static void hx_dev_create(void *c, const sa2v_gfx_device_desc *d) { sa2v_gfx_hash *h = HC(c); if (h->inner.device_create) h->inner.device_create(h->inner.ctx, d); }
static void hx_dev_reset(void *c, const sa2v_gfx_device_desc *d) { sa2v_gfx_hash *h = HC(c); h->res_events++; if (h->inner.device_reset) h->inner.device_reset(h->inner.ctx, d); }
static void hx_dev_destroy(void *c) { sa2v_gfx_hash *h = HC(c); if (h->inner.device_destroy) h->inner.device_destroy(h->inner.ctx); }
static void hx_on_call(void *c, const sa2v_gfx_call *k) { sa2v_gfx_hash *h = HC(c); if (h->inner.on_call) h->inner.on_call(h->inner.ctx, k); }
static void hx_on_d3dx(void *c, const sa2v_gfx_d3dx *k) { sa2v_gfx_hash *h = HC(c); if (h->inner.on_d3dx) h->inner.on_d3dx(h->inner.ctx, k); }

void sa2v_gfx_hash_init(sa2v_gfx_hash *h, const sa2v_gfx_backend *inner, int (*sink)(void *, const void *, uint32_t), void *sink_ctx) {
    memset(h, 0, sizeof *h);
    if (inner) h->inner = *inner;
    h->sink = sink; h->sink_ctx = sink_ctx; h->to_frame = 0xFFFFFFFFu;
}
sa2v_gfx_backend sa2v_gfx_hash_backend(sa2v_gfx_hash *h) {
    sa2v_gfx_backend b; memset(&b, 0, sizeof b);
    b.name = "hash"; b.ctx = h;
    b.device_create = hx_dev_create; b.device_reset = hx_dev_reset; b.device_destroy = hx_dev_destroy;
    b.begin_scene = hx_begin; b.end_scene = hx_end; b.clear = hx_clear; b.draw = hx_draw; b.draw_up = hx_draw_up; b.present = hx_present;
    b.resource_create = hx_res_create; b.resource_update = hx_res_update; b.resource_destroy = hx_res_destroy;
    b.on_call = h->inner.on_call ? hx_on_call : NULL; b.on_d3dx = h->inner.on_d3dx ? hx_on_d3dx : NULL;
    if (h->inner.resource_update_borrowed && h->inner.upload_wait) { b.resource_update_borrowed = hx_res_borrowed; b.upload_wait = hx_upload_wait; }
#if SA2V_GFX_HAVE_DRAW_PACKET
    b.draw_packet = h->inner.draw_packet || h->capture_only || !h->inner.draw ? sa2v_gfx_hash_draw_packet : NULL;
#endif
    return b;
}
uint32_t sa2v_gfx_hash_cmp(const sa2v_hash_rec *a, const sa2v_hash_rec *b) {
    uint32_t m = 0;
    for (unsigned i = 0; i < SA2V_HF_N; i++) if (a->f[i] != b->f[i]) m |= 1u << i;
    return m;
}
const char *sa2v_gfx_hash_fields(uint32_t mask, char *buf, unsigned n) {
    unsigned at = 0; if (n) buf[0] = 0;
    for (unsigned i = 0; i < SA2V_HF_N && n; i++) if (mask & (1u << i)) {
        int w = snprintf(buf + at, n - at, "%s%s", at ? "," : "", sa2v_hash_field_names[i]);
        if (w < 0 || (unsigned)w >= n - at) break;
        at += (unsigned)w;
    }
    return buf;
}

#ifndef __vita__
static FILE *g_hash_f; static int g_hash_pipe; static sa2v_gfx_hash *g_hash_env;
static int hash_file_sink(void *ctx, const void *p, uint32_t n) { return fwrite(p, 1, n, (FILE *)ctx) == n ? 0 : -1; }
#endif
sa2v_gfx_backend sa2v_gfx_hash_from_env(const sa2v_gfx_backend *inner) {
#ifdef __vita__
    return *inner;
#else
    const char *p = getenv("SA2V_GFX_HASH");
    if (!p || !*p || g_hash_f) return *inner;
    size_t L = strlen(p);
    if (L > 3 && !strcmp(p + L - 3, ".gz")) { char cmd[1100]; snprintf(cmd, sizeof cmd, "gzip -1 > '%s'", p); g_hash_f = popen(cmd, "w"); g_hash_pipe = 1; }
    else g_hash_f = fopen(p, "wb");
    if (!g_hash_f) { fprintf(stderr, "SA2V_GFX_HASH: cannot open %s\n", p); return *inner; }
    g_hash_env = (sa2v_gfx_hash *)calloc(1, sizeof *g_hash_env);
    if (!g_hash_env) return *inner;
    sa2v_gfx_hash_init(g_hash_env, inner, hash_file_sink, g_hash_f);
    const char *f = getenv("SA2V_GFX_HASH_FROM"), *t = getenv("SA2V_GFX_HASH_TO");
    if (f) g_hash_env->from_frame = (uint32_t)strtoul(f, NULL, 10);
    if (t) g_hash_env->to_frame = (uint32_t)strtoul(t, NULL, 10);
    fprintf(stderr, "SA2V_GFX_HASH: resolved-state draw hashes to %s (per-draw records for frames %u..%u)\n", p,
            g_hash_env->from_frame, g_hash_env->to_frame);
    atexit(sa2v_gfx_hash_close);
    return sa2v_gfx_hash_backend(g_hash_env);
#endif
}
/* host: sa2v_gfx_tap_from_env (sa2v_gfx_tap.c, host-only) calls this through sa2v_gfx_tap_hash_env, so builds that link the
 * tap without this file (test_gfx_thread) need nothing from here */
#ifndef __vita__
__attribute__((constructor)) static void hash_env_hook(void) { sa2v_gfx_tap_hash_env = sa2v_gfx_hash_from_env; }
#endif
void sa2v_gfx_hash_close(void) {
#ifndef __vita__
    if (!g_hash_f) return;
    fflush(g_hash_f);
    if (g_hash_env) fprintf(stderr, "SA2V_GFX_HASH: %u draws (%u packet, %u with CONSIST bits), %u frames%s\n", g_hash_env->draws,
                            g_hash_env->packets, g_hash_env->consist_bad, g_hash_env->frame, g_hash_env->failed ? ", WRITE FAILED" : "");
    if (g_hash_pipe) pclose(g_hash_f); else fclose(g_hash_f);
    g_hash_f = NULL;
#endif
}

/* ============================================================================================ front-end coherence */
void sa2v_fe_snap_take(const sa2v_d3d9 *d, sa2v_fe_snap *s, const sa2v_fe_region *x, unsigned nx) {
    s->st = d->st; s->stats = d->stats; s->res_gen = d->res_gen; s->nzq = d->nzq;
    s->nobjs = d->com->nobjs > SA2V_COM_MAX_OBJ ? SA2V_COM_MAX_OBJ : d->com->nobjs;
    memcpy(s->zq, d->zq, sizeof(uint16_t) * (d->nzq < SA2V_COM_MAX_OBJ ? d->nzq : SA2V_COM_MAX_OBJ));
    for (uint32_t i = 0; i < s->nobjs; i++) {
        s->zombie[i] = d->res[i].zombie; s->live[i] = (uint8_t)(d->res[i].live | (d->com->objs[i].live << 1)); s->refs[i] = d->com->objs[i].refs;
    }
    s->nextra = nx > SA2V_FE_EXTRA ? SA2V_FE_EXTRA : nx;
    for (unsigned k = 0; k < s->nextra; k++) memcpy(s->extra[k], x[k].p, x[k].n < SA2V_FE_EXTRA_BYTES ? x[k].n : SA2V_FE_EXTRA_BYTES);
}
int sa2v_fe_snap_restore(sa2v_d3d9 *d, const sa2v_fe_snap *s, const sa2v_fe_region *x, unsigned nx) {
    if (d->com->nobjs != s->nobjs) return -1;
    for (uint32_t i = 0; i < s->nobjs; i++)
        if (s->live[i] != (uint8_t)(d->res[i].live | (d->com->objs[i].live << 1))) return -1;
    d->st = s->st; d->stats = s->stats; d->res_gen = s->res_gen; d->nzq = s->nzq;
    sa2v_d3d9_fe_fast_forget(d);   /* res_gen went back: fe_fast's bitmap may describe objects made after the snapshot */
    memcpy(d->zq, s->zq, sizeof(uint16_t) * (s->nzq < SA2V_COM_MAX_OBJ ? s->nzq : SA2V_COM_MAX_OBJ));
    for (uint32_t i = 0; i < s->nobjs; i++) { d->res[i].zombie = s->zombie[i]; d->com->objs[i].refs = s->refs[i]; }
    for (unsigned k = 0; k < nx && k < s->nextra; k++) memcpy(x[k].p, s->extra[k], x[k].n < SA2V_FE_EXTRA_BYTES ? x[k].n : SA2V_FE_EXTRA_BYTES);
    return 0;
}

/* field table of sa2v_gfx_state: name, offset, bytes per element, elements per row (for [i][j] names), rows, class */
typedef struct { const char *name; uint32_t off, esz, cols, rows; uint8_t cls; } fe_field;
#define FF(n, f, esz, cols, rows, cls) { n, (uint32_t)offsetof(sa2v_gfx_state, f), esz, cols, rows, cls }
static const fe_field k_fe_fields[] = {
    FF("st.rs", rs, 4, 1, SA2V_GFX_RS, 1), FF("st.rs_dirty", rs_dirty, 4, 1, SA2V_GFX_RS / 32u, 2),
    FF("st.ss", ss, 4, SA2V_GFX_SS_TYPES, SA2V_GFX_SAMPLERS, 1), FF("st.ss_dirty", ss_dirty, 2, 1, SA2V_GFX_SAMPLERS, 2),
    FF("st.tex", tex, 4, 1, SA2V_GFX_SAMPLERS, 1), FF("st.tex_dirty", tex_dirty, 2, 1, 1, 2),
    FF("st.stream", stream, 4, 4, SA2V_GFX_STREAMS, 1), FF("st.stream_dirty", stream_dirty, 2, 1, 1, 2),
    FF("st.indices", indices, 4, 1, 1, 1), FF("st.decl", decl, 4, 1, 1, 1), FF("st.vs", vs, 4, 1, 1, 1), FF("st.ps", ps, 4, 1, 1, 1),
    FF("st.fvf", fvf, 4, 1, 1, 1), FF("st.rt", rt, 4, 1, SA2V_GFX_RTS, 1), FF("st.ds", ds, 4, 1, 1, 1),
    FF("st.vp", vp, 4, 1, 6, 1), FF("st.scissor", scissor, 4, 1, 4, 1),
    FF("st.vsf", vsf, 4, 4, SA2V_GFX_VS_F, 5), FF("st.vsf_dirty", vsf_dirty, 4, 1, SA2V_GFX_VS_F / 32u, 2),
    FF("st.psf", psf, 4, 4, SA2V_GFX_PS_F, 5), FF("st.psf_dirty", psf_dirty, 4, 1, SA2V_GFX_PS_F / 32u, 2),
    FF("st.vsi", vsi, 4, 4, SA2V_GFX_INT_REGS, 5), FF("st.psi", psi, 4, 4, SA2V_GFX_INT_REGS, 5),
    FF("st.vsb", vsb, 4, 1, SA2V_GFX_BOOL_REGS, 5), FF("st.psb", psb, 4, 1, SA2V_GFX_BOOL_REGS, 5),
    FF("st.vsi_dirty", vsi_dirty, 2, 1, 1, 2), FF("st.psi_dirty", psi_dirty, 2, 1, 1, 2), FF("st.vsb_dirty", vsb_dirty, 2, 1, 1, 2),
    FF("st.psb_dirty", psb_dirty, 2, 1, 1, 2), FF("st.dirty", dirty, 4, 1, 1, 2),
};
static const char *const k_stat_names[] = {
    "sets", "sets_redundant", "draws", "draws_up", "clears", "presents", "scenes", "locks", "unlocks"
};
static uint32_t fe_rd(const uint8_t *p, uint32_t esz) { uint32_t v = 0; memcpy(&v, p, esz); return v; }
int sa2v_fe_snap_cmp(const sa2v_fe_snap *a, const sa2v_fe_snap *b, const sa2v_fe_region *x, unsigned nx, char *why, unsigned whyn) {
    const uint8_t *pa = (const uint8_t *)&a->st, *pb = (const uint8_t *)&b->st;
    /* report order: C1 bindings / states, C5 constants, C2 dirty masks, C3 refcounts, C4 stats, extras (class 6) */
    static const uint8_t order[] = {1, 5, 2};
    for (unsigned oi = 0; oi < sizeof order; oi++)
        for (unsigned f = 0; f < sizeof k_fe_fields / sizeof k_fe_fields[0]; f++) {
            const fe_field *F = &k_fe_fields[f];
            if (F->cls != order[oi]) continue;
            for (uint32_t r = 0; r < F->rows; r++) for (uint32_t c = 0; c < F->cols; c++) {
                const uint32_t o = F->off + F->esz * (r * F->cols + c);
                const uint32_t va = fe_rd(pa + o, F->esz), vb = fe_rd(pb + o, F->esz);
                if (va == vb) continue;
                if (F->cols > 1) snprintf(why, whyn, "C%u %s[%u][%u]: com %#x pkt %#x", F->cls, F->name, r, c, va, vb);
                else if (F->rows > 1) snprintf(why, whyn, "C%u %s[%u]: com %#x pkt %#x", F->cls, F->name, r, va, vb);
                else snprintf(why, whyn, "C%u %s: com %#x pkt %#x", F->cls, F->name, va, vb);
                return F->cls;
            }
        }
    if (memcmp(&a->st, &b->st, sizeof a->st)) { snprintf(why, whyn, "C1 st: padding / unnamed bytes differ"); return 1; }
    if (a->nobjs != b->nobjs) { snprintf(why, whyn, "C3 objects: com %u pkt %u", a->nobjs, b->nobjs); return 3; }
    for (uint32_t i = 0; i < a->nobjs; i++) {
        if (a->live[i] != b->live[i]) { snprintf(why, whyn, "C3 obj %u live: com %u pkt %u", i, a->live[i], b->live[i]); return 3; }
        if (a->refs[i] != b->refs[i]) { snprintf(why, whyn, "C3 obj %u (id %u) refs: com %u pkt %u", i, i + 1u, a->refs[i], b->refs[i]); return 3; }
        if (a->zombie[i] != b->zombie[i]) { snprintf(why, whyn, "C3 obj %u zombie: com %u pkt %u", i, a->zombie[i], b->zombie[i]); return 3; }
    }
    if (a->nzq != b->nzq) { snprintf(why, whyn, "C3 deferred-release queue length: com %u pkt %u", a->nzq, b->nzq); return 3; }
    for (uint32_t i = 0; i < a->nzq && i < SA2V_COM_MAX_OBJ; i++)
        if (a->zq[i] != b->zq[i]) { snprintf(why, whyn, "C3 deferred-release queue[%u]: com %u pkt %u", i, a->zq[i], b->zq[i]); return 3; }
    if (a->res_gen != b->res_gen) { snprintf(why, whyn, "C3 res_gen: com %u pkt %u", a->res_gen, b->res_gen); return 3; }
    const uint32_t *sa = (const uint32_t *)(const void *)&a->stats, *sb = (const uint32_t *)(const void *)&b->stats;
    for (unsigned i = 0; i < sizeof k_stat_names / sizeof k_stat_names[0]; i++)
        if (sa[i] != sb[i]) { snprintf(why, whyn, "C4 stats.%s: com %u pkt %u", k_stat_names[i], sa[i], sb[i]); return 4; }
    if (memcmp(&a->stats, &b->stats, sizeof a->stats)) {
        const uint8_t *qa = (const uint8_t *)&a->stats, *qb = (const uint8_t *)&b->stats; uint32_t i = 0;
        while (qa[i] == qb[i]) i++;
        snprintf(why, whyn, "C4 stats byte %u (sa2v_d3d9_stats): com %#x pkt %#x", i, qa[i], qb[i]); return 4;
    }
    for (unsigned k = 0; k < a->nextra && k < nx; k++) {
        const uint32_t n = x[k].n < SA2V_FE_EXTRA_BYTES ? x[k].n : SA2V_FE_EXTRA_BYTES;
        for (uint32_t i = 0; i < n; i++) if (a->extra[k][i] != b->extra[k][i]) {
            snprintf(why, whyn, "extra %s byte %u: com %#x pkt %#x", x[k].name ? x[k].name : "?", i, a->extra[k][i], b->extra[k][i]); return 6;
        }
    }
    if (whyn) why[0] = 0;
    return 0;
}

static sa2v_fe_snap *g_vs[3]; static sa2v_gfx_hash *g_vh[2];
/* the backend's constant registers before this draw: synced up to the previous draw, so equal to the front end's except the
 * registers dirty now, whose backend value is the OLD one: poisoned here, so a packet delta that misses one shows as CONSIST */
static void model_before_draw(sa2v_gfx_hash *h, const sa2v_gfx_state *st) {
    memcpy(h->vsf, st->vsf, sizeof h->vsf); memcpy(h->psf, st->psf, sizeof h->psf);
    const uint32_t poison = 0x7FBADBADu;
    for (uint32_t r = 0; r < SA2V_GFX_VS_F; r++)
        if ((st->dirty & SA2V_DIRTY_VSF) && (st->vsf_dirty[r >> 5] >> (r & 31u) & 1u)) for (int l = 0; l < 4; l++) memcpy(&h->vsf[r][l], &poison, 4);
    for (uint32_t r = 0; r < SA2V_GFX_PS_F; r++)
        if ((st->dirty & SA2V_DIRTY_PSF) && (st->psf_dirty[r >> 5] >> (r & 31u) & 1u)) for (int l = 0; l < 4; l++) memcpy(&h->psf[r][l], &poison, 4);
}
int sa2v_fe_verify_draw(sa2v_d3d9 *d, void (*com_draw)(void *), void (*pkt_draw)(void *), void *ctx, int order,
                        const sa2v_fe_region *x, unsigned nx, sa2v_fe_verify_out *out) {
    memset(out, 0, sizeof *out);
    for (int i = 0; i < 3; i++) if (!g_vs[i] && !(g_vs[i] = (sa2v_fe_snap *)calloc(1, sizeof *g_vs[i]))) { out->result = -1; snprintf(out->why, sizeof out->why, "out of memory"); return -1; }
    for (int i = 0; i < 2; i++) if (!g_vh[i] && !(g_vh[i] = (sa2v_gfx_hash *)calloc(1, sizeof *g_vh[i]))) { out->result = -1; snprintf(out->why, sizeof out->why, "out of memory"); return -1; }
    sa2v_fe_snap *s0 = g_vs[0], *sa = g_vs[1], *sb = g_vs[2];
    void (*run_a)(void *) = order ? com_draw : pkt_draw, (*run_b)(void *) = order ? pkt_draw : com_draw;
    const sa2v_gfx_backend real = d->be;
    sa2v_fe_snap_take(d, s0, x, nx);
    /* run A, captured: the hash keeps the real backend's on_call / resource entries only */
    sa2v_gfx_hash *ha = g_vh[0], *hb = g_vh[1];
    sa2v_gfx_hash_init(ha, &real, NULL, NULL); ha->capture_only = 1; ha->inner.on_call = NULL; ha->inner.on_d3dx = NULL;
    model_before_draw(ha, &d->st);
    d->be = sa2v_gfx_hash_backend(ha);
    run_a(ctx);
    d->be = real;
    sa2v_fe_snap_take(d, sa, x, nx);
    if (ha->res_events || sa2v_fe_snap_restore(d, s0, x, nx)) {
        out->result = -1;
        snprintf(out->why, sizeof out->why, "not verifiable: run %s created / destroyed resources (%u events)", order ? "COM" : "packet", ha->res_events);
        return -1;                          /* the front end is left as run A left it: the caller must not run B */
    }
    /* run B, live, through a forwarding hash wrapper */
    sa2v_gfx_hash_init(hb, &real, NULL, NULL);
    model_before_draw(hb, &d->st);
    memcpy(hb->gen, ha->gen, sizeof hb->gen);
    d->be = sa2v_gfx_hash_backend(hb);
    run_b(ctx);
    d->be = real;
    sa2v_fe_snap_take(d, sb, x, nx);
    const sa2v_fe_snap *scom = order ? sa : sb, *spkt = order ? sb : sa;
    const sa2v_gfx_hash *hcom = order ? ha : hb, *hpkt = order ? hb : ha;
    out->com = hcom->last; out->pkt = hpkt->last; out->com_draws = hcom->draws; out->pkt_draws = hpkt->draws;
    int c = sa2v_fe_snap_cmp(scom, spkt, x, nx, out->why, sizeof out->why);
    if (c) { out->result = c; return c; }
    if (out->com_draws != out->pkt_draws) {
        snprintf(out->why, sizeof out->why, "draw count: com %u pkt %u", out->com_draws, out->pkt_draws); out->result = 7; return 7;
    }
    if (hpkt->consist_bad) {
        snprintf(out->why, sizeof out->why, "packet draw CONSIST bits %#x", hpkt->last.f[SA2V_HF_CONSIST]); out->result = 8; return 8;
    }
    out->hash_diff = out->com_draws ? sa2v_gfx_hash_cmp(&out->com, &out->pkt) : 0u;
    if (out->hash_diff) {
        char f[96]; snprintf(out->why, sizeof out->why, "resolved state differs: %s", sa2v_gfx_hash_fields(out->hash_diff, f, sizeof f));
        out->result = 7; return 7;
    }
    return 0;
}
