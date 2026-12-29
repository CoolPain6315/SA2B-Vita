/* sa2v_ln2.inc: LAND NATIVE 2 converter + host comparison (helper land-native2, 2026-10-29; HOST RESEARCH ONLY: included by
 * sa2v_chunkdraw.c under CDW_RESEARCH, never in a game build; design docs/LAND_NATIVE2_DESIGN.md).
 *
 * env SA2V_LN2=1 (needs chunkdraw bit 1 = the native GC-model draw, which calls ln2_set per mesh set):
 *   CONVERTER: at the first land pass of a LandTable ([task+4Ch] of 0x492970), every visible COL entry's GC model is read
 *   from guest memory ONCE and turned into native draw records: per mesh set the vertex stream decoded from the GX display
 *   list + the model's vertex arrays (same layout as the PC port's converted vertex buffers: see ln2_decode), the
 *   primitive split (triangle list part, triangle strip part), the texture reference (texlist pointer + index, never a D3D
 *   object) and the blend / alpha parameters of its state list.
 *   COMPARISON: every land-pass draw the stock path hands the backend is matched against the record of the mesh set that
 *   issued it (ln2_set): count, order (mesh set sequence = converter entry order filtered by the walk's visibility),
 *   primitive, vertex count, vertex bytes (FNV over the bytes the draw reads, from a host copy of every VB's uploads),
 *   texture (resolved through the texlist the record names) and blend state. One LN2 line per 300 frames + a final line.
 * env SA2V_LN2_DUMP=n: also print the first n entries / mesh sets / draws (format research). */
#define LN2_MAXSET 8192u
#define LN2_MAXVB 16384u
static inline uint64_t ln2_fnv(uint64_t h, const uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull; return h; }
typedef struct {
    uint32_t ms, entry, model, pass;        /* mesh-set address, COL entry index, model address, 0 opaque / 1 translucent */
    uint32_t nlist, nstrip;                 /* converter: vertices of the triangle-list part / the strip part */
    uint64_t hlist, hstrip;                 /* converter: FNV of the decoded vertex bytes of each part */
    uint32_t texlist, texidx, tex_ok;       /* converter: texture reference (state 8), tex_ok = a state 8 entry was seen */
    uint32_t blend;                         /* converter: state 4 value (raw) */
    uint32_t stride, ok;                    /* converter: decoded stride; ok = decoded without an unknown opcode / format */
    uint64_t hlist2, hs[2][3];              /* converter candidates: list hash with colour swap; strip hashes [colour rule][join rule] */
    uint32_t ns[3], nstrips_raw, nlist2;            /* strip-part vertex count per join rule; GX strips in the list */
    uint32_t seen, drawn;                   /* comparison: times the stock path ran the set / draws matched */
} ln2_set_rec;
static ln2_set_rec *ln2_sets; static uint32_t ln2_nsets, ln2_lt, ln2_on, ln2_dump, ln2_dumped_d, ln2_frame;
static u8 *ln2_g;                                        /* guest memory (set at the land pass) */
static int32_t ln2_cur = -1;                             /* the set whose draws are in flight (ln2_set) */
static uint32_t ln2_cur_part;                            /* draws seen of the current set (0: list part, 1: strip part) */
static struct { uint8_t *b; uint32_t n; } ln2_vb[LN2_MAXVB];   /* host copy of every VB's bytes (by FE id) */
static sa2v_gfx_backend ln2_in_be;
static struct { uint64_t draws, matched, nomatch_set, prim_bad, count_bad, bytes_bad, tex_bad, sets_unk, sets_seen,
                         order_bad, extra_draws, frames, conv_sets, conv_bad, conv_bad_draw; } ln2_st;
static uint64_t ln2_tkey_cur; static uint32_t ln2_redump; static uint32_t ln2_texlist, ln2_texoff = 0xFFFFFFFFu, ln2_tex_off[16];
/* batching census: material key per land draw (everything a merged batch must share: textures + samplers, render states,
 * shaders, declaration, stride; A = without constants, B = + pixel-shader constants). Per frame: draws, runs of equal
 * consecutive keys (order-preserving merge), distinct keys (merge with reordering). */
static uint64_t ln2_bk_prev[2], ln2_bk_runs[2], ln2_bk_distinct[2], ln2_bk_draws, ln2_bk_frames;
#define LN2_BKN 4096u
static uint64_t ln2_bk_set[2][LN2_BKN]; static uint32_t ln2_bk_fr_draws;
static void ln2_bk_note(int k, uint64_t key) {
    if (key != ln2_bk_prev[k]) ln2_bk_runs[k]++;
    ln2_bk_prev[k] = key;
    uint32_t i = (uint32_t)(key >> 20) & (LN2_BKN - 1u);
    for (unsigned t = 0; t < LN2_BKN; t++, i = (i + 1u) & (LN2_BKN - 1u)) {
        if (ln2_bk_set[k][i] == key) return;
        if (!ln2_bk_set[k][i]) { ln2_bk_set[k][i] = key; ln2_bk_distinct[k]++; return; }
    }
}
/* split census (coordinator 2026-10-29): opaque = z on, z-write on, no blend, no depth bias (alpha test allowed): free to
 * sort by material; everything else keeps its order after the opaque draws. Per frame: distinct opaque keys + runs of the
 * keep-order draws. SA2V_LN2_SIDE=path: one line per land draw (stream frame, draw ordinal in frame, class, key B, prim,
 * start, vertices) for tools/ln2/reorder_render.py. */
static uint64_t ln2_sp_odist[2], ln2_sp_kruns[2], ln2_sp_kprev[2], ln2_sp_o, ln2_sp_k;
static uint64_t ln2_sp_set[2][LN2_BKN];
static FILE *ln2_side; static uint32_t ln2_ord;    /* backend draws in this frame (draw + draw_up), the stream's ordinal */
extern unsigned g_frames_presented(void);
static void ln2_sp_note(int k, int opq, uint64_t key) {
    if (opq) {
        uint32_t i = (uint32_t)(key >> 20) & (LN2_BKN - 1u);
        for (unsigned t = 0; t < LN2_BKN; t++, i = (i + 1u) & (LN2_BKN - 1u)) {
            if (ln2_sp_set[k][i] == key) return;
            if (!ln2_sp_set[k][i]) { ln2_sp_set[k][i] = key; ln2_sp_odist[k]++; return; }
        }
    } else { if (key != ln2_sp_kprev[k]) ln2_sp_kruns[k]++; ln2_sp_kprev[k] = key; }
}
static void ln2_bk_draw(const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    uint64_t a = 0xCBF29CE484222325ull;
    for (int i = 0; i < 4; i++) { a = ln2_fnv(a, (const uint8_t *)&st->tex[i], 4); a = ln2_fnv(a, (const uint8_t *)st->ss[i], sizeof st->ss[i]); }
    a = ln2_fnv(a, (const uint8_t *)st->rs, sizeof st->rs);
    a = ln2_fnv(a, (const uint8_t *)&st->vs, 4); a = ln2_fnv(a, (const uint8_t *)&st->ps, 4); a = ln2_fnv(a, (const uint8_t *)&st->decl, 4);
    a = ln2_fnv(a, (const uint8_t *)&st->stream[0].stride, 4);
    const uint64_t b = ln2_fnv(a, (const uint8_t *)st->psf, sizeof st->psf);
    ln2_bk_note(0, a | 1u); ln2_bk_note(1, b | 1u); ln2_bk_draws++; ln2_bk_fr_draws++; ln2_tkey_cur = b | 1u;
    const int opq = st->rs[7] && st->rs[14] && !st->rs[27] && !st->rs[195] && !st->rs[175];
    if (opq) ln2_sp_o++; else ln2_sp_k++;
    ln2_sp_note(0, opq, a | 1u); ln2_sp_note(1, opq, b | 1u);
    if (ln2_side) fprintf(ln2_side, "%u %u %c %016llx %u %u %u\n", g_frames_presented(), ln2_ord, opq ? 'O' : 'K', (unsigned long long)(b | 1u), d->prim, d->start_vertex, d->vertices);
}
static void ln2_bk_frame(void) {
    if (ln2_bk_fr_draws) ln2_bk_frames++;
    ln2_bk_fr_draws = 0; ln2_bk_prev[0] = ln2_bk_prev[1] = 0;
    memset(ln2_bk_set, 0, sizeof ln2_bk_set); memset(ln2_sp_set, 0, sizeof ln2_sp_set); ln2_sp_kprev[0] = ln2_sp_kprev[1] = 0; ln2_ord = 0;
}
static int32_t ln2_find(uint32_t ms) {                   /* converter record of a mesh set (linear probe hash) */
    if (!ln2_sets) return -1;
    uint32_t i = ((ms >> 4) * 2654435761u) & (LN2_MAXSET - 1u);
    for (unsigned t = 0; t < LN2_MAXSET; t++, i = (i + 1u) & (LN2_MAXSET - 1u)) {
        if (ln2_sets[i].ms == ms) return (int32_t)i;
        if (!ln2_sets[i].ms) return -1;
    }
    return -1;
}
static ln2_set_rec *ln2_put(uint32_t ms) {
    uint32_t i = ((ms >> 4) * 2654435761u) & (LN2_MAXSET - 1u);
    for (unsigned t = 0; t < LN2_MAXSET; t++, i = (i + 1u) & (LN2_MAXSET - 1u)) {
        if (ln2_sets[i].ms == ms) return &ln2_sets[i];
        if (!ln2_sets[i].ms) { if (ln2_nsets >= LN2_MAXSET * 3u / 4u) return NULL; ln2_nsets++; ln2_sets[i].ms = ms; return &ln2_sets[i]; }
    }
    return NULL;
}
static void ln2_hex(const char *tag, const u8 *p, unsigned n) {
    fprintf(stderr, "LN2 DUMP %s:", tag); for (unsigned i = 0; i < n; i++) fprintf(stderr, "%s%02x", (i & 3) ? "" : " ", p[i]); fprintf(stderr, "\n");
}
#include "sa2v_ln2_conv.inc"                             /* ln2_convert_set: the GX display list decoder (format: see there) */
/* the converter pass over a LandTable (once per table address) */
static void ln2_convert(u8 *g, uint32_t lt) {
    if (!ln2_sets) ln2_sets = (ln2_set_rec *)calloc(LN2_MAXSET, sizeof *ln2_sets);
    const int32_t n = (int16_t)rd16(g + lt);
    const uint32_t list = rd32(g + lt + 0x10u);
    if (ln2_dump) { ln2_hex("landtable", g + lt, 0x20); }
    uint32_t vis = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint32_t e = list + 0x20u * (uint32_t)i, fl = rd32(g + e + 0x1Cu), obj = rd32(g + e + 0x10u);
        if (ln2_dump && (uint32_t)i < ln2_dump) { char t[32]; snprintf(t, sizeof t, "entry %d", i); ln2_hex(t, g + e, 0x20); if (obj) ln2_hex(" object", g + obj, 0x34); }
        if (!((int32_t)fl < 0) || !obj) continue;
        const uint32_t model = rd32(g + obj + 4u);
        if (!model) continue;
        vis++;
        if (ln2_dump && (uint32_t)i < ln2_dump) ln2_hex(" model", g + model, 0x28);
        for (uint32_t pass = 0; pass < 2; pass++) {
            const uint32_t cnt = rd16(g + model + 0x10u + 2u * pass), ms0 = rd32(g + model + 8u + 4u * pass);
            for (uint32_t k = 0; k < cnt; k++) {
                const uint32_t ms = ms0 + 0x10u * k;
                ln2_set_rec *r = ln2_put(ms);
                if (!r) continue;
                r->entry = (uint32_t)i; r->model = model; r->pass = pass;
                ln2_convert_set(g, r, model, ms, ln2_dump && (uint32_t)i < ln2_dump && k < 2);
                ln2_st.conv_sets++; if (!r->ok) ln2_st.conv_bad++;
            }
        }
    }
    fprintf(stderr, "LN2 CONVERT landtable %08x: %d entries, %u visible models, %u mesh sets (%llu converted, %llu not decodable)\n",
            lt, n, vis, ln2_nsets, (unsigned long long)ln2_st.conv_sets, (unsigned long long)ln2_st.conv_bad);
}
static void ln2_emit_land(void);   /* M1b (below) */
static void ln2_emit_set(uint32_t ms);
static int ln2_emit; static uint32_t ln2_e_ms0, ln2_e_nms;   /* M1b (defined below) */
/* M2: SA2V_LN2_EMIT=3 runs the production emitter (sa2v_ln3.inc, verify form) instead of the M1b one */
static int l3_model_ok(u8 *g); static void l3_model_begin(u8 *s, u8 *g, uint32_t model, int live);
static void l3_pass(u8 *g, uint32_t model, int pass); static int l3_set_ok(uint32_t ms); static void l3_list(uint32_t ms);
static sa2v_gfx_state *l3_pred(void);
static uint64_t ln2_e3_stockset;
/* the land pass wrapper calls this before the walk */
static const u8 *ln2_s;
static void ln2_land_begin(u8 *s, u8 *g) {
    if (!ln2_on) return;
    ln2_g = g; ln2_s = s;
    const uint32_t esp = rd32(s + N_ESP), task = rd32(g + esp + 4u), lt = task ? rd32(g + task + 0x4Cu) : 0u;
    { static uint32_t nb; if (ln2_dump && nb++ < 3) fprintf(stderr, "LN2 DUMP land pass esp %08x task %08x lt %08x\n", esp, task, lt); }
    if (lt && lt != ln2_lt) { ln2_lt = lt; ln2_texlist = rd32(g + lt + 0x1Cu); ln2_convert(g, lt); }
    ln2_cur = -1;
    ln2_emit_land();
}
static void ln2_land_end(void) { ln2_cur = -1; }
/* cdw_42bed0 calls this at the start of every mesh set (research build only) */
static void ln2_set(uint32_t ms, uint32_t pass) {
    if (!ln2_on || sa2v_cdw_land <= 0) return;
    ln2_st.sets_seen++;
    ln2_cur = ln2_find(ms); ln2_cur_part = 0;
    if (ln2_cur < 0) { ln2_st.sets_unk++; return; }
    ln2_sets[ln2_cur].seen++;
    if (ln2_emit && ln2_g) { const uint32_t mdl = ln2_sets[ln2_cur].model;
        ln2_e_ms0 = rd32(ln2_g + mdl + 8u + 4u * pass); ln2_e_nms = rd16(ln2_g + mdl + 0x10u + 2u * pass); }
    ln2_emit_set(ms);
}
static void ln2_res_create(void *c, const sa2v_gfx_resource *r) {
    (void)c;
    if (r->kind == SA2V_RES_VB && r->id < LN2_MAXVB) { free(ln2_vb[r->id].b); ln2_vb[r->id].b = (uint8_t *)calloc(1, r->width ? r->width : 1); ln2_vb[r->id].n = r->width; }
    if (ln2_in_be.resource_create) ln2_in_be.resource_create(ln2_in_be.ctx, r);
}
static FILE *ln2_trace; static uint64_t ln2_tr_h;
static void ln2_res_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) {
    (void)c;
    if (ln2_trace && u->data) { for (uint32_t i = 0; i < u->bytes; i++) ln2_tr_h = (ln2_tr_h ^ ((const uint8_t *)u->data)[i]) * 0x100000001B3ull; }
    if (r->kind == SA2V_RES_VB && r->id < LN2_MAXVB && ln2_vb[r->id].b && u->x + u->bytes <= ln2_vb[r->id].n) memcpy(ln2_vb[r->id].b + u->x, u->data, u->bytes);
    if (ln2_in_be.resource_update) ln2_in_be.resource_update(ln2_in_be.ctx, r, u);
}
static void ln2_res_destroy(void *c, const sa2v_gfx_resource *r) {
    (void)c;
    if (r->kind == SA2V_RES_VB && r->id < LN2_MAXVB) { free(ln2_vb[r->id].b); ln2_vb[r->id].b = NULL; ln2_vb[r->id].n = 0; }
    if (ln2_in_be.resource_destroy) ln2_in_be.resource_destroy(ln2_in_be.ctx, r);
}
static uint32_t ln2_tex_of(u8 *g, uint32_t texlist, uint32_t idx);    /* ln2_sa2v_ln2_conv.inc */

/* ---- depth-tie checker (SA2V_LN2_TIES=1, coordinator 2026-10-29): reordering opaque land draws can only change a pixel
 * where two of them tie in depth at the front. Every opaque land triangle is rasterised in C with the land VS's position
 * math (VERIFIED from build/shader-cache-linked/5507882cdba5.vs.o0008.cg + .map: r1 = c0..c3 . (x,y,z,1); clip = c8..c11 .
 * r1), D3D viewport mapping, pixel centres at +0.5, the draw's cull mode, triangles with any w <= 0 skipped (counted).
 * Per pixel: the front depth, its draw, and whether a DIFFERENT land draw reached the same front depth exactly (tie) or
 * within 1e-7 / 1e-6 (near ties: the GPU's interpolation is not modelled, so near ties are potential ties). Alpha test
 * and earlier non-land draws are ignored (upper bound). One line per frame to SA2V_LN2_TIES_OUT. */
static int ln2_ties; static FILE *ln2_ties_out;
static float *ln2_tz; static int32_t *ln2_town; static uint8_t *ln2_tflag; static uint32_t ln2_tw, ln2_th, ln2_tdraw;
static uint64_t ln2_t_tris, ln2_t_skip, ln2_t_frames, ln2_t_frames_tie, ln2_t_px[5], ln2_t_frames_rel;
static uint64_t *ln2_tkey; static uint32_t ln2_tkey_n; static uint8_t *ln2_tinv; static uint64_t ln2_t_inv;
static void ln2_tie_tri(const float s[3][3], int32_t id) {
    float minx = s[0][0], maxx = s[0][0], miny = s[0][1], maxy = s[0][1];
    for (int i = 1; i < 3; i++) { if (s[i][0] < minx) minx = s[i][0]; if (s[i][0] > maxx) maxx = s[i][0]; if (s[i][1] < miny) miny = s[i][1]; if (s[i][1] > maxy) maxy = s[i][1]; }
    int x0 = (int)__builtin_floorf(minx), x1 = (int)__builtin_ceilf(maxx), y0 = (int)__builtin_floorf(miny), y1 = (int)__builtin_ceilf(maxy);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > (int)ln2_tw - 1) x1 = (int)ln2_tw - 1; if (y1 > (int)ln2_th - 1) y1 = (int)ln2_th - 1;
    const double area = (double)(s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (double)(s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
    if (area == 0.0) return;
    int tl[3];
    {   /* orient the edges so the triangle is on their inside; top edge: horizontal with the interior below; left edge: going up (screen y down) */
        const int o[3][2] = {{1, 2}, {2, 0}, {0, 1}};
        for (int e = 0; e < 3; e++) {
            float ax = s[o[e][0]][0], ay = s[o[e][0]][1], bx = s[o[e][1]][0], by = s[o[e][1]][1];
            if (area < 0) { float tx = ax, ty = ay; ax = bx; ay = by; bx = tx; by = ty; }
            const float dx = bx - ax, dy = by - ay;
            tl[e] = (dy == 0 && dx < 0) || (dy < 0);   /* with area > 0 orientation (clockwise in y-down) */
        }
    }
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        const double px = x + 0.5, py = y + 0.5;
        double w0 = ((double)s[2][0] - s[1][0]) * (py - s[1][1]) - ((double)s[2][1] - s[1][1]) * (px - s[1][0]);
        double w1 = ((double)s[0][0] - s[2][0]) * (py - s[2][1]) - ((double)s[0][1] - s[2][1]) * (px - s[2][0]);
        double w2 = ((double)s[1][0] - s[0][0]) * (py - s[0][1]) - ((double)s[1][1] - s[0][1]) * (px - s[0][0]);
        if (area < 0) { w0 = -w0; w1 = -w1; w2 = -w2; }
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        if ((w0 == 0 && !tl[0]) || (w1 == 0 && !tl[1]) || (w2 == 0 && !tl[2])) continue;   /* top-left fill rule: a shared edge belongs to one triangle */
        const double A = area < 0 ? -area : area;
        const float z = (float)((w0 * s[0][2] + w1 * s[1][2] + w2 * s[2][2]) / A);
        if (z < 0.0f || z > 1.0f) continue;
        const uint32_t i = (uint32_t)y * ln2_tw + (uint32_t)x;
        const float zc = ln2_tz[i];
        if (z < zc) {
            const float d = zc - z;
            ln2_tz[i] = z; uint8_t f = 0;
            if (ln2_town[i] >= 0 && ln2_town[i] != id) { if (d <= 1e-6f) f |= 4; if (d <= 1e-7f) f |= 2; }
            ln2_town[i] = id; ln2_tflag[i] = f;     /* a strictly closer fragment: earlier ties no longer visible, near tie kept */
        } else if (ln2_town[i] >= 0 && ln2_town[i] != id) {
            const float d = z - zc;
            if (d == 0.0f) { ln2_tflag[i] |= 1 | 2 | 4; const uint64_t ko = ln2_tkey[ln2_town[i]];
                if (ko != ln2_tkey_cur) { ln2_tflag[i] |= 8; if (ln2_tkey_cur < ko) { ln2_tflag[i] |= 16; ln2_tinv[ln2_town[i]] = 1; ln2_tinv[id] = 1; } } } else if (d <= 1e-7f) ln2_tflag[i] |= 2 | 4; else if (d <= 1e-6f) ln2_tflag[i] |= 4;
        }
    }
}
static void ln2_tie_draw(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const uint8_t *vbytes, uint32_t stride) {
    const uint32_t W = st->vp.w, H = st->vp.h;
    if (!W || !H || W > 4096 || H > 4096) return;
    if (W != ln2_tw || H != ln2_th || !ln2_tz) {
        free(ln2_tz); free(ln2_town); free(ln2_tflag); ln2_tw = W; ln2_th = H;
        ln2_tz = (float *)malloc(4u * W * H); ln2_town = (int32_t *)malloc(4u * W * H); ln2_tflag = (uint8_t *)malloc(W * H);
        for (uint32_t i = 0; i < W * H; i++) { ln2_tz[i] = 1.0f; ln2_town[i] = -1; ln2_tflag[i] = 0; }
    }
    const int32_t id = (int32_t)ln2_tdraw++;
    if ((uint32_t)id >= ln2_tkey_n) { ln2_tkey_n = ln2_tkey_n ? 2 * ln2_tkey_n : 4096; ln2_tkey = (uint64_t *)realloc(ln2_tkey, 8u * ln2_tkey_n); ln2_tinv = (uint8_t *)realloc(ln2_tinv, ln2_tkey_n); }
    ln2_tinv[id] = 0;
    ln2_tkey[id] = ln2_tkey_cur;
    const uint32_t cull = st->rs[22];          /* D3DCULL: 1 none, 2 cw, 3 ccw */
    const uint32_t n = d->vertices;
    float (*sv)[3] = (float (*)[3])malloc(sizeof(float[3]) * (n ? n : 1)); uint8_t *ok = (uint8_t *)malloc(n ? n : 1);
    for (uint32_t v = 0; v < n; v++) {
        float p[3]; memcpy(p, vbytes + (uint64_t)v * stride, 12);
        float r[4], c[4];
        for (int k = 0; k < 4; k++) r[k] = p[0] * st->vsf[k][0] + p[1] * st->vsf[k][1] + p[2] * st->vsf[k][2] + 1.0f * st->vsf[k][3];
        for (int k = 0; k < 4; k++) c[k] = r[0] * st->vsf[8 + k][0] + r[1] * st->vsf[8 + k][1] + r[2] * st->vsf[8 + k][2] + r[3] * st->vsf[8 + k][3];
        ok[v] = c[3] > 0.0f;
        if (ok[v]) {
            const float iw = 1.0f / c[3];
            sv[v][0] = st->vp.x + (c[0] * iw + 1.0f) * 0.5f * W - st->vp.x * 0.0f;
            sv[v][1] = (1.0f - c[1] * iw) * 0.5f * H;
            sv[v][2] = st->vp.minz + c[2] * iw * (st->vp.maxz - st->vp.minz);
        }
    }
    const uint32_t ntri = d->prim == 4u ? n / 3u : d->prim == 5u ? (n >= 3u ? n - 2u : 0u) : 0u;
    for (uint32_t t = 0; t < ntri; t++) {
        uint32_t a, b, c;
        if (d->prim == 4u) { a = 3 * t; b = a + 1; c = a + 2; } else if (t & 1u) { a = t + 1; b = t; c = t + 2; } else { a = t; b = t + 1; c = t + 2; }
        ln2_t_tris++;
        if (!ok[a] || !ok[b] || !ok[c]) { ln2_t_skip++; continue; }
        const float s[3][3] = {{sv[a][0], sv[a][1], sv[a][2]}, {sv[b][0], sv[b][1], sv[b][2]}, {sv[c][0], sv[c][1], sv[c][2]}};
        const double ar = (double)(s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (double)(s[2][0] - s[0][0]) * (s[1][1] - s[0][1]);
        /* screen y points down: ar > 0 = clockwise on screen */
        if (cull == 2u && ar > 0) continue;
        if (cull == 3u && ar < 0) continue;
        ln2_tie_tri(s, id);
    }
    free(sv); free(ok);
}
static void ln2_tie_frame(void) {
    if (!ln2_ties || !ln2_tz) return;
    if (ln2_tdraw) {
        uint64_t px[5] = {0, 0, 0, 0, 0};
        for (uint32_t i = 0; i < ln2_tw * ln2_th; i++) { const uint8_t f = ln2_tflag[i]; for (int k = 0; k < 5; k++) if (f & (1u << k)) px[k]++; }
        ln2_t_frames++; if (px[0]) ln2_t_frames_tie++; if (px[3]) ln2_t_frames_rel++;
        for (int k = 0; k < 5; k++) ln2_t_px[k] += px[k];
        uint32_t inv = 0; for (uint32_t k = 0; k < ln2_tdraw; k++) inv += ln2_tinv[k];
        ln2_t_inv += inv;
        if (ln2_ties_out) fprintf(ln2_ties_out, "%u %u %llu %llu %llu %llu %llu %u\n", g_frames_presented(), ln2_tdraw, (unsigned long long)px[0], (unsigned long long)px[1], (unsigned long long)px[2], (unsigned long long)px[3], (unsigned long long)px[4], inv);
    }
    for (uint32_t i = 0; i < ln2_tw * ln2_th; i++) { ln2_tz[i] = 1.0f; ln2_town[i] = -1; ln2_tflag[i] = 0; }
    ln2_tdraw = 0;
}

/* ---- M1a field census (SA2V_LN2_FIELDS=1): for every land draw and every state field, is the value
 *   S: equal to the first value ever seen for this (mesh set, part)       -> static, built at stage load;
 *   F: equal to this frame's first land draw's value                     -> per-frame global (camera, fog, lights);
 *   M: equal to the previous draw's value when the previous draw is the same model instance (consecutive sets of a model);
 * fields: rs[256] (one field each), tex 0-3, ss 0-3 (16 each), vs, ps, decl, stride, VS c0..255 and PS c0..255 (vec4). */
#define LN2_NF (256 + 4 + 64 + 4 + 256 + 256)
static int ln2_fields;
static sa2v_gfx_state *ln2_f_first;    /* per (set slot, part): first state seen */
static uint8_t *ln2_f_have;
static sa2v_gfx_state ln2_f_frame0, ln2_f_prev; static int ln2_f_frame_have, ln2_f_prev_have; static uint32_t ln2_f_prev_model;
static uint64_t ln2_f_n, ln2_f_notS[LN2_NF], ln2_f_notF[LN2_NF], ln2_f_notM[LN2_NF], ln2_f_nM, ln2_f_notSF[LN2_NF];
static int ln2_f_eq(const sa2v_gfx_state *a, const sa2v_gfx_state *b, int f) {
    if (f < 256) return a->rs[f] == b->rs[f];
    f -= 256; if (f < 4) return a->tex[f] == b->tex[f];
    f -= 4; if (f < 64) return a->ss[f / 16][f % 16] == b->ss[f / 16][f % 16];
    f -= 64; if (f < 4) { switch (f) { case 0: return a->vs == b->vs; case 1: return a->ps == b->ps; case 2: return a->decl == b->decl; default: return a->stream[0].stride == b->stream[0].stride; } }
    f -= 4; if (f < 256) return !memcmp(a->vsf[f], b->vsf[f], 16);
    f -= 256; return !memcmp(a->psf[f], b->psf[f], 16);
}
static void ln2_fields_draw(const sa2v_gfx_state *st, int32_t slot, uint32_t part, uint32_t model) {
    if (!ln2_f_first) { ln2_f_first = (sa2v_gfx_state *)calloc(LN2_MAXSET * 2u, sizeof *ln2_f_first); ln2_f_have = (uint8_t *)calloc(LN2_MAXSET * 2u, 1); }
    if (slot < 0 || part > 1) return;
    const uint32_t k = (uint32_t)slot * 2u + part;
    if (!ln2_f_have[k]) { ln2_f_first[k] = *st; ln2_f_have[k] = 1; }
    if (!ln2_f_frame_have) { ln2_f_frame0 = *st; ln2_f_frame_have = 1; }
    const int same_model = ln2_f_prev_have && ln2_f_prev_model == model;
    ln2_f_n++; if (same_model) ln2_f_nM++;
    for (int f = 0; f < LN2_NF; f++) {
        const int s = ln2_f_eq(st, &ln2_f_first[k], f), fr = ln2_f_eq(st, &ln2_f_frame0, f);
        if (!s) ln2_f_notS[f]++;
        if (!fr) ln2_f_notF[f]++;
        if (!s && !fr) ln2_f_notSF[f]++;
        if (same_model && !ln2_f_eq(st, &ln2_f_prev, f)) ln2_f_notM[f]++;
    }
    ln2_f_prev = *st; ln2_f_prev_have = 1; ln2_f_prev_model = model;
}
static void ln2_fields_frame(void) { ln2_f_frame_have = 0; ln2_f_prev_have = 0; }
static void ln2_fname(int f, char *nm, size_t n) {
    if (f < 256) snprintf(nm, n, "rs%d", f); else if (f < 260) snprintf(nm, n, "tex%d", f - 256);
    else if (f < 324) snprintf(nm, n, "ss%d.%d", (f - 260) / 16, (f - 260) % 16);
    else if (f < 328) snprintf(nm, n, "%s", (const char *[]){"vs", "ps", "decl", "stride"}[f - 324]);
    else if (f < 584) snprintf(nm, n, "VSc%d", f - 328); else snprintf(nm, n, "PSc%d", f - 584);
}
static void ln2_fields_report(void) {
    if (!ln2_fields || !ln2_f_n || !getenv("SA2V_LN2_FIELDS_OUT")) return;
    FILE *o = fopen(getenv("SA2V_LN2_FIELDS_OUT"), "w"); if (!o) return;
    fprintf(o, "LN2 FIELDS %llu land draws (%llu following a set of the same model). Fields that are not static per mesh set (notS), not frame-global (notF), neither (notSF), changing inside a model (notM), in %% of draws:\n",
            (unsigned long long)ln2_f_n, (unsigned long long)ln2_f_nM);
    for (int f = 0; f < LN2_NF; f++) {
        if (!ln2_f_notS[f]) continue;
        char nm[32];
        if (f < 256) snprintf(nm, sizeof nm, "rs%d", f); else if (f < 260) snprintf(nm, sizeof nm, "tex%d", f - 256);
        else if (f < 324) snprintf(nm, sizeof nm, "ss%d.%d", (f - 260) / 16, (f - 260) % 16);
        else if (f < 328) snprintf(nm, sizeof nm, "%s", (const char *[]){"vs", "ps", "decl", "stride"}[f - 324]);
        else if (f < 584) snprintf(nm, sizeof nm, "VSc%d", f - 328); else snprintf(nm, sizeof nm, "PSc%d", f - 584);
        fprintf(o, "LN2 FIELD %-8s notS %6.2f notF %6.2f notSF %6.2f notM %6.2f\n", nm, 100.0 * ln2_f_notS[f] / ln2_f_n, 100.0 * ln2_f_notF[f] / ln2_f_n,
                100.0 * ln2_f_notSF[f] / ln2_f_n, ln2_f_nM ? 100.0 * ln2_f_notM[f] / ln2_f_nM : 0.0);
    }
    fclose(o);
}
/* ---- M1b emitter + comparator (SA2V_LN2_EMIT=1, land-native2 2026-10-29; design docs/LAND_NATIVE_V3.md "M1b").
 * For every stock land draw the emitter predicts each state field (LN2_NF: rs, tex, ss, vs/ps/decl/stride, VS/PS
 * constants) from ONE source chosen per field, and the comparator counts the fields where the prediction differs from the
 * state the stock path handed the backend:
 *   S  the per-(mesh set, part) record (v3: resolved once per set; here: the first stock resolution of that set, a
 *      stand-in until the load-time resolver exists, so S proves "static", not the resolver);
 *   F  the front-end state at land entry (frame-global: fog, camera constants, ...);
 *   I  the front-end state at 0x42BED0 entry (per model instance: what 0x42B5A0's matrix work uploaded, kept in v3);
 *   L  the state at the instance's first draw (per instance light lanes from the state-2 handler, kept per model in v3);
 *   T  tex0 resolved live from the set's state-8 word through the guest texture chain (no stock state used).
 * Lines: LN2 EMIT per field with differences (count, % of land draws, first example). */
enum { LN2_SRC_S, LN2_SRC_F, LN2_SRC_I, LN2_SRC_L, LN2_SRC_T, LN2_SRC_P };
/*   P  the emitter's own state: the front-end state at 0x42BED0 entry, then per mesh set the GC state list replayed
 *      natively from the set's params (the 0x42BDB0 cache / force words simulated from their values at model entry) with
 *      the effect of each modelled handler written as constants: state 10 (0x42BD50 -> 0x41FC30 -> 0x424480: the
 *      transposed guest matrix 0x1AF1160 + 40h * (src / 3) or 0x1AF1A10 to VS and PS c160 + 4 * slot, and c140 for slot 0),
 *      state 2 (0x42B7E0: c155 = (float)((v >> 4) & 15) with the guest frame's lanes 0x42BDF5, v, diff; force words). */
#define LN2_SRCS "SFILTP"

static int ln2_emit;
static sa2v_gfx_state ln2_e_F, ln2_e_I, ln2_e_L; static int ln2_e_Lhave, ln2_e_Ihave, ln2_e_Fhave;
static sa2v_gfx_state *ln2_e_rec; static uint8_t *ln2_e_rhave;
static uint8_t ln2_e_src[LN2_NF];
static uint64_t ln2_e_badflag[LN2_NF], ln2_e_nflag;
static uint64_t ln2_e_n, ln2_e_bad[LN2_NF], ln2_e_drawbad, ln2_e_noinst, ln2_e_inst;
static struct { uint32_t frame, ms, part, inst_draw; uint32_t sv[4], pv[4]; } ln2_e_ex[LN2_NF];
static uint32_t ln2_e_inst_draw;
static uint32_t ln2_e_fp[8][11], ln2_e_fpn[8]; static int ln2_e_nfp;
static uint8_t ln2_e_rsb[0x800]; static uint32_t ln2_e_rs;   /* shadow of the render-state struct [0x1A557BC] (taken at model entry) */
static uint32_t ln2_e_ms0, ln2_e_nms;                            /* the model's current pass: first mesh set, count */
static inline uint32_t ln2_rs32(uint32_t o) { uint32_t v; memcpy(&v, ln2_e_rsb + o, 4); return v; }
static inline void ln2_rsw(uint32_t o, uint32_t v) { memcpy(ln2_e_rsb + o, &v, 4); }
static uint8_t ln2_e_lb[12];   /* shadow of the light-slot bytes [0x1934750..5B] (0x42B7E0 writes 50/51/52/59/5A/5B) */
#define LB(a) ln2_e_lb[(a) - 0x01934750u]
static sa2v_gfx_state ln2_e_P; static uint32_t ln2_e_cache[16], ln2_e_force[16], ln2_e_flag; static uint64_t ln2_e_unmod[16], ln2_e_flagset;
static void ln2_emit_init(void) {
    static const int F_vs[] = {20, 153, 167, 171, 175, 179, 183}, F_ps[] = {1, 2, 3, 4, 5, 167, 171, 175, 179, 183};
    memset(ln2_e_src, LN2_SRC_S, sizeof ln2_e_src);
    ln2_e_src[24] = ln2_e_src[25] = ln2_e_src[154] = LN2_SRC_F;
    for (unsigned i = 0; i < sizeof F_vs / sizeof *F_vs; i++) ln2_e_src[328 + F_vs[i]] = LN2_SRC_F;
    for (unsigned i = 0; i < sizeof F_ps / sizeof *F_ps; i++) ln2_e_src[584 + F_ps[i]] = LN2_SRC_F;
    for (int k = 0; k < 4; k++) { ln2_e_src[328 + k] = ln2_e_src[328 + 12 + k] = ln2_e_src[584 + 100 + k] = LN2_SRC_I; }
    for (int k = 164; k < 184; k++) if ((k & 3) != 3) ln2_e_src[328 + k] = ln2_e_src[584 + k] = LN2_SRC_L;
    ln2_e_src[256] = LN2_SRC_P;
    for (int k = 0; k < 2; k++) { ln2_e_src[256 + k] = LN2_SRC_P; for (int y = 1; y < 8; y++) ln2_e_src[260 + 16 * k + y] = LN2_SRC_P; }
    for (int y = 1; y < 8; y++) ln2_e_src[260 + 48 + y] = LN2_SRC_I;
    ln2_e_src[259] = ln2_e_src[324] = ln2_e_src[325] = LN2_SRC_I;
    /* M1c: every field from P (the native emitter on top of the 0x42BED0-entry state); SA2V_LN2_EMIT_RSP=0 = the M1b split */
    if (!getenv("SA2V_LN2_EMIT_RSP") || atoi(getenv("SA2V_LN2_EMIT_RSP"))) for (int f = 0; f < LN2_NF; f++) ln2_e_src[f] = LN2_SRC_P;
    for (int k = 0; k < 256; k++) ln2_e_src[328 + k] = ln2_e_src[584 + k] = LN2_SRC_P;   /* every constant: P (I + modelled handlers) */
    if (getenv("SA2V_LN2_EMIT_SRC")) {   /* overrides "field=src,...", src one of S F I L T (research) */
        char b[512]; snprintf(b, sizeof b, "%s", getenv("SA2V_LN2_EMIT_SRC"));
        for (char *tok = strtok(b, ","); tok; tok = strtok(NULL, ",")) {
            char *eq = strchr(tok, '='); if (!eq) continue; *eq = 0;
            for (int f = 0; f < LN2_NF; f++) { char nm[32]; ln2_fname(f, nm, sizeof nm);
                if (!strcmp(nm, tok)) ln2_e_src[f] = (uint8_t)(strchr(LN2_SRCS, eq[1]) ? strchr(LN2_SRCS, eq[1]) - LN2_SRCS : 0); }
        }
    }
}
static void ln2_emit_land(void) {
    if (!ln2_emit) return;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp); if (!d) return;
    ln2_e_F = d->st; ln2_e_Fhave = 1; ln2_e_Ihave = 0;
}
static void ln2_model(uint32_t model) {
    if (!ln2_emit || sa2v_cdw_land <= 0) return;
    (void)model;
    sa2v_d3d9 *d = sa2v_d3d9_of(g_rtp); if (!d) return;
    ln2_e_I = d->st; ln2_e_Ihave = 1; ln2_e_Lhave = 0; ln2_e_inst++; ln2_e_inst_draw = 0;
    if (ln2_emit == 3) { (void)l3_model_ok(ln2_g); l3_model_begin((u8 *)ln2_s, ln2_g, model, 0); ln2_e_flag = rd32(ln2_g + 0x025F02D8u); return; }
    ln2_e_P = d->st;
    for (int st = 0; st < 11; st++) { ln2_e_cache[st] = rd32(ln2_g + 0x019346E8u + 4u * st); ln2_e_force[st] = rd32(ln2_g + 0x01934714u + 4u * st); }
    ln2_e_flag = rd32(ln2_g + 0x025F02D8u);
    ln2_e_rs = rd32(ln2_g + 0x01A557BCu); memcpy(ln2_e_rsb, ln2_g + ln2_e_rs, sizeof ln2_e_rsb);
    memcpy(ln2_e_lb, ln2_g + 0x01934750u, sizeof ln2_e_lb);
    if (ln2_e_flag & 0x80000u) {
        ln2_e_flagset++;
        uint32_t fp[9]; for (int i = 0; i < 9; i++) fp[i] = rd32(ln2_g + 0x01A5580Cu + 4u * i);
        fp[8] = rd32(ln2_g + 0x01934750u); uint32_t fp2 = rd32(ln2_g + 0x01934754u), fp3 = rd32(ln2_g + 0x01934758u);
        int k = 0; for (; k < ln2_e_nfp; k++) if (!memcmp(ln2_e_fp[k], fp, sizeof fp) && ln2_e_fp[k][9] == fp2 && ln2_e_fp[k][10] == fp3) break;
        if (k == ln2_e_nfp && k < 8) { memcpy(ln2_e_fp[k], fp, sizeof fp); ln2_e_fp[k][9] = fp2; ln2_e_fp[k][10] = fp3; ln2_e_nfp++; }
        if (k < 8) ln2_e_fpn[k]++;
    }
}
static inline uint32_t ln2_x87q(uint32_t b) { return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b; }
/* 0x424480 (cdw_424480): transposed matrix -> rs + 3E8h + 40h * slot, VS and PS c[4 * slot + A0h..], slot 0: VS c8Ch */
static void ln2_e_424480(uint32_t arg, uint32_t slot, uint32_t m) {
    const u8 *g = ln2_g;
    uint32_t T[4][4];
    for (uint32_t k = 0; k < 4; k++) for (uint32_t j = 0; j < 4; j++) T[k][j] = ln2_x87q(rd32(g + m + 16u * j + 4u * k));
    if (0x3E8u + (slot << 6) + 64u <= sizeof ln2_e_rsb) memcpy(ln2_e_rsb + 0x3E8u + (slot << 6), T, 64);
    const uint32_t reg = 4u * slot + 0xA0u;
    if (reg + 4u <= 256u) for (uint32_t k = 0; k < 4; k++) { memcpy(ln2_e_P.vsf[reg + k], T[k], 16); memcpy(ln2_e_P.psf[reg + k], T[k], 16); }
    if (slot == 0) { const float f = (float)((double)(int32_t)arg + 0.5); uint32_t c[4]; memcpy(&c[0], &f, 4); c[1] = T[0][0]; c[2] = T[0][1]; c[3] = T[0][2]; memcpy(ln2_e_P.vsf[0x8C], c, 16); }
}
/* a one-register VS constant from the shadow rs (0x866E80 kind 0, 1 float: the other lanes are the neighbours) */
static inline void ln2_e_vs1(uint32_t reg, uint32_t rsoff) { if (reg < 256u && rsoff + 16u <= sizeof ln2_e_rsb) memcpy(ln2_e_P.vsf[reg], ln2_e_rsb + rsoff, 16); }
/* 0x4241E0 (cdw_4241e0) for one light slot, F = 0x41F620's frame values */
static void ln2_e_4241e0(uint32_t s, const uint32_t F[11]) {
    /* F index: [0] F+0, [1] F+4, [2..5] F+8..F+14h, [7] F+1Ch, [8] F+20h, [10] F+28h */
    ln2_rsw(0x258u + 4u * s, ln2_x87q(F[8])); ln2_rsw(0x288u + 4u * s, ln2_x87q(F[1]));
    ln2_e_vs1(s + 0x28u, 0x258u + 4u * s); ln2_e_vs1(s + 0x34u, 0x288u + 4u * s);
    float x, y; const uint32_t xb = rd32(ln2_g + 0x0165DFD4u); memcpy(&x, &xb, 4); memcpy(&y, &F[1], 4);
    if (!(x < y)) return;
    ln2_rsw(0x268u + 4u * s, ln2_x87q(F[0])); ln2_rsw(0x278u + 4u * s, ln2_x87q(F[7])); ln2_rsw(0x298u + 4u * s, ln2_x87q(F[10]));
    for (uint32_t k = 0; k < 4; k++) ln2_rsw(0x2A8u + 16u * s + 4u * k, ln2_x87q(F[2 + k]));
    ln2_e_vs1(s + 0x2Cu, 0x268u + 4u * s); ln2_e_vs1(s + 0x30u, 0x278u + 4u * s); ln2_e_vs1(s + 0x38u, 0x298u + 4u * s);
    for (uint32_t k = 0; k < 4; k++) ln2_e_vs1(4u * s + 0x46u + k, 0x2A8u + 16u * s + 4u * k);
}
/* 0x41F620 (cdw_41f620): eax = slot (4 / 5: slots 0+2 / 1+3), edx = [0x174B360], args a1..a5 */
static void ln2_e_41f620(uint32_t eax, uint32_t edx, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5) {
    const uint32_t Z = ln2_x87q(rd32(ln2_g + 0x008AF004u)), ONE = 0x3F800000u;
    const uint8_t cl = (uint8_t)a4;
    uint32_t F[11] = {0};
    F[1] = a1 == 1u ? ONE : Z; F[0] = a2 == 0u ? ONE : Z; F[8] = a3 == 0u ? ONE : Z; F[7] = a5 == 0u ? Z : ONE;
    F[10] = edx == 0u ? Z : edx == 1u ? ln2_x87q(rd32(ln2_g + 0x0165DFD4u)) : ONE;
    F[2] = (cl & 1u) ? ONE : Z; F[3] = (cl & 2u) ? ONE : Z; F[4] = (cl & 4u) ? ONE : Z; F[5] = (cl & 8u) ? ONE : Z;
    if (eax == 4u || eax == 5u) { ln2_e_4241e0(eax - 4u, F); ln2_e_4241e0(eax - 2u, F); }
    else ln2_e_4241e0(eax, F);
}
/* 0x42B780 (eax = v, ebx = light slot): 0x41F620 for slot and slot + 2 */
static void ln2_e_42b780(uint32_t v, uint32_t slot) {
    const uint32_t e11 = (v >> 11) & 1u, e12 = (v >> 12) & 1u, n8 = (~(v >> 8)) & 1u;
    ln2_e_41f620(slot, rd32(ln2_g + 0x0174B360u), n8, e12, e11, rd32(ln2_g + 0x026702E0u), 2);
    ln2_e_41f620(slot + 2u, rd32(ln2_g + 0x0174B360u), 0, e12, e11, rd32(ln2_g + 0x026702E0u), 2);
}
/* state 10 effect (0x42BD50 -> 0x41FC30 -> 0x424480; with flag 80000h the slot index is offset by byte [0x1934754]) */
static void ln2_e_st10(uint32_t v) {
    const u8 *g = ln2_g;
    const uint32_t six = ((v >> 16) & 0x0Fu) + ((ln2_e_flag & 0x80000u) ? LB(0x01934754u) : 0u);
    const uint32_t slot = rd32(g + 0x0174B3A0u + 4u * six), src = rd32(g + 0x0174B438u + 4u * (v & 0x0Fu)), kind = (v >> 4) & 0xFFu;
    uint32_t arg;
    if (kind == 4) arg = 2; else if (kind == 1) arg = 1; else if (kind == 0) arg = 0; else return;
    const uint32_t m = (kind == 4 && src == 0x3Cu) ? 0x01AF1A10u : 0x01AF1160u + ((uint32_t)(((uint64_t)src * 0xAAAAAAABu) >> 33) << 6);
    ln2_e_424480(arg, slot, m);
}
/* the wrapper's 0x867540 (texture + 7 sampler states, SetSamplerState types {6,5,7,1,2,3,4}) into P; tex = the wrapper's
 * texture object (its +0Ch is the D3D texture; 0 = unbind). Sampler values: t1 for i < 3, t2 for 3..5, raw for 6. */
static void ln2_e_settex(uint32_t stage, uint32_t tex, const uint32_t sv[7]) {
    const u8 *g = ln2_g;
    if (stage >= SA2V_GFX_SAMPLERS) return;
    if (!tex) { ln2_e_P.tex[stage] = 0; return; }
    const uint32_t p = rd32(g + tex + 0x0Cu);
    const int64_t id = p ? sa2v_d3d9_fe_tex_id(sa2v_d3d9_of(g_rtp), p) : 0;
    ln2_e_P.tex[stage] = id < 0 ? 0xFFFFFFFFu : (uint32_t)id;
    static const uint32_t type[7] = {6, 5, 7, 1, 2, 3, 4};
    const uint32_t t1 = rd32(g + 0x0174C1CCu), t2 = rd32(g + 0x0174C1C0u);
    for (int i = 0; i < 7; i++) ln2_e_P.ss[stage][type[i]] = i < 3 ? rd32(g + t1 + 8u * sv[i] + 4u) : i < 6 ? rd32(g + t2 + 8u * sv[i] + 4u) : sv[i];
}
static uint32_t ln2_e_map(uint32_t tab, unsigned n, uint32_t k) { for (unsigned i = 0; i < n; i++) if (rd32(ln2_g + tab + 8u * i) == k) return rd32(ln2_g + tab + 4u + 8u * i); return 0; }
/* state 8 effect (cdw_texture -> cdw_41fa60 -> 0x867540, then the second texture 0x4243F0) */
static void ln2_e_st8(uint32_t v) {
    const u8 *g = ln2_g;
    const uint32_t a = (v >> 13) & 3u, k2m = (v >> 16) & 3u, k1m = (v >> 18) & 3u, idx = v & 0x1FFFu;
    const uint32_t ent = rd32(g + rd32(g + rd32(g + 0x02670544u) + 0x20u)) + 12u * idx, tex = rd32(g + ent + 8u);
    const uint32_t tx = rd32(g + tex + 0x0Cu), f = rd32(g + tx + 0x1Cu), w = rd32(g + tx + 0x20u);
    const uint32_t ti = (f & 0x8000u) ? rd32(g + tex + 8u) : 0xFFFFFFFFu;
    const uint8_t ov = rd8(g + 0x01A557A4u);
    const uint32_t k1 = (ov & 1) ? rd32(g + 0x01A557A8u) : k1m, k2 = (ov & 2) ? rd32(g + 0x01A557ACu) : k2m;
    const uint32_t k3 = (ov & 4) ? rd32(g + 0x01A557B0u) : 1u, k4 = (ov & 8) ? rd32(g + 0x01A557B4u) : 1u;
    const uint32_t arg = rd32(g + 0x0174B310u + 4u * a);
    uint32_t sv[7];
    if ((int32_t)arg > 1) { ln2_rsw(0x62Cu, 3); ln2_rsw(0x638u, 0); ln2_rsw(0x630u, 3); }
    else { ln2_rsw(0x62Cu, ln2_e_map(0x0174BC40u, 3, k1)); ln2_rsw(0x630u, ln2_e_map(0x0174BC40u, 3, k2)); }
    ln2_rsw(0x620u, ln2_e_map(0x0174BC58u, 6, k3)); ln2_rsw(0x624u, ln2_e_map(0x0174BC58u, 6, k4)); ln2_rsw(0x63Cu, w);
    for (int i = 0; i < 7; i++) sv[i] = ln2_rs32(0x620u + 4u * (uint32_t)i);
    ln2_e_settex(arg, w, sv);
    if (ti != 0xFFFFFFFFu) {
        const uint32_t tl = rd32(g + 0x01A55790u), t2 = tl ? rd32(g + tl + 4u * ti) : 0u;
        if (t2) { const uint32_t s2[7] = {2, 2, 2, 2, 2, 2, 0}; ln2_e_settex(1, t2, s2); }
    }
}
/* state 9 (cdw_cb9, flag clear): PS c[(v >> 12) & 15] = {float, the guest frame's neighbouring dwords}, then VS
 * c[4 * reg + A0h..] = rs + 3E8h + 40h * k (4 registers) unless k = FFh */
static void ln2_e_st9(uint32_t v, uint32_t diff, uint32_t ms, uint32_t off) {
    const u8 *g = ln2_g;
    const uint32_t reg = ((v >> 12) & 0x0Fu) + off, k = rd32(g + 0x0174B3A0u + 4u * ((v >> 8) & 0x0Fu));
    const int ff = rd32(g + 0x0174B3C4u + 4u * ((v >> 4) & 0x0Fu)) == 0xFFu;
    uint32_t c[4]; c[0] = rd32(g + (ff ? 0x0104DD30u : 0x008AF004u));
    /* slot ESP0+4 (v's): lanes diff, the saved EDI (= sets left in the pass), the saved ESI (= the mesh set); slot ESP0-4: 0x42BDF5, v, diff */
    if (ff) { c[1] = diff; c[2] = ln2_e_nms - (ms - ln2_e_ms0) / 16u; c[3] = ms; } else { c[1] = 0x0042BDF5u; c[2] = v; c[3] = diff; }
    if (reg < 256u) memcpy(ln2_e_P.psf[reg], c, 16);
    if (k != 0xFFu) {
        ln2_rsw(0x5E8u + 4u * reg, k);
        const uint32_t o = 0x3E8u + (k << 6);
        if (o + 64u <= sizeof ln2_e_rsb && 4u * reg + 0xA0u + 4u <= 256u) for (uint32_t r = 0; r < 4; r++) memcpy(ln2_e_P.vsf[4u * reg + 0xA0u + r], ln2_e_rsb + o + 16u * r, 16);
    }
}
/* state 5 (cdw_ambient, the plain branch: byte [0x25F02D8] without 10h / 20h): the colour bytes [0x1934740..43] =
 * v >> 24, v >> 16, v >> 8, v; 0x41AE60 unpacks that dword (byte i / [0x905028] as double, PC24 rounding as the guest
 * control word) to four floats = rs + 308h and VS c42h (one register) */
static void ln2_e_st5(uint32_t v) {
    const u8 *g = ln2_g;
    uint16_t cw; memcpy(&cw, ln2_s + N_CW, 2); const int p24 = (cw & 0x300u) == 0;
    double k; memcpy(&k, g + 0x00905028u, 8);
    const uint8_t al = rd8(g + 0x025F02D8u);
    uint32_t c = (v >> 24) | (((v >> 16) & 0xFFu) << 8) | (((v >> 8) & 0xFFu) << 16) | ((v & 0xFFu) << 24);   /* the bytes [0x1934740..43] */
    if (al & 0x30u) {
        float in[4];
        if (al & 0x10u) for (int i = 0; i < 4; i++) in[i] = cdwa_ldf(g + 0x025EFFD0u + 4u * i);   /* 0x42DA00 on 0x25EFFD0 */
        else {   /* 0x42DB70: F = S[3], S[0], S[1], S[2] / k; + the floats at 0x25EFFD0; then 0x42DA00 */
            const uint8_t S[4] = {(uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16), (uint8_t)(c >> 24)};
            const uint8_t ord[4] = {S[3], S[0], S[1], S[2]};
            for (int i = 0; i < 4; i++) {
                const float q = (float)CDWA_R((double)(int32_t)ord[i] / k);
                const double sum = (double)cdwa_ldf(g + 0x025EFFD0u + 4u * i) + (double)q;
                in[i] = (float)(p24 ? cdwa_r24(sum) : sum);
            }
        }
        const float zero = cdwa_ldf(g + 0x008AF004u);
        static const uint32_t pos[4] = {3, 0, 1, 2};
        uint8_t D[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; i++) {
            uint32_t b; float x;
            if (1.0f < in[i]) b = 0x3F800000u; else if (0.0f > in[i]) b = cdwa_quiet(cdwa_fbits(zero)); else b = cdwa_quiet(cdwa_fbits(in[i]));
            memcpy(&x, &b, 4);
            D[pos[i]] = (uint8_t)(cdwa_fist_trunc(CDWA_R((double)x * k)) & 0xFFu);
        }
        c = (uint32_t)D[0] | ((uint32_t)D[1] << 8) | ((uint32_t)D[2] << 16) | ((uint32_t)D[3] << 24);
    }
    uint32_t f[4];
    for (int i = 0; i < 4; i++) { const double q = (double)((c >> (8 * i)) & 0xFFu) / k; const float x = (float)(p24 ? cdwa_r24(q) : q); memcpy(&f[i], &x, 4); }
    memcpy(ln2_e_rsb + 0x308u, f, 16);
    memcpy(ln2_e_P.vsf[0x42], f, 16);
}
/* state 2 (0x42B7E0; cdw_lighting for flag 80000h clear, the disassembly 0x42B7E0..0x42BA5E for the flag-set branch) */
static void ln2_e_st2(uint32_t v, uint32_t diff, int fl) {
    const u8 *g = ln2_g;
    if (diff & 0x1903u) {
        const uint32_t cnt = v & 3u;
        if (fl) {
            const uint32_t b3 = LB(0x01934753u), b6 = LB(0x01934756u);
            LB(0x01934750u) = (uint8_t)cnt; LB(0x01934759u) = (uint8_t)(b3 + b6 + cnt);
            if ((b3 && rd32(g + 0x01A55818u)) || (cnt && rd32(g + 0x01A5580Cu)) || (b6 && rd32(g + 0x01A55824u))) ln2_e_unmod[2]++;
            for (uint32_t i = 0; i < cnt; i++) ln2_e_42b780(v, i + b3);
        } else for (uint32_t i = 0; i < cnt; i++) ln2_e_42b780(v, i);
    }
    if (diff & 0xF0u) {
        const uint32_t bl = (v >> 4) & 0x0Fu;
        uint32_t n = bl;
        if (fl) { n = (LB(0x01934754u) + LB(0x01934757u) + bl) & 0xFFu; LB(0x0193475Au) = (uint8_t)n; LB(0x01934751u) = (uint8_t)bl; }
        const float f = (float)(int32_t)n; uint32_t c[4]; memcpy(&c[0], &f, 4); c[1] = 0x0042BDF5u; c[2] = v; c[3] = diff;
        memcpy(ln2_e_P.vsf[155], c, 16);
        if (fl) {
            /* frame after the upload (disassembly 0x42B8F6..0x42B97F): [esp+14h] = byte [0x1934754], [esp+10h] = byte [0x1934757] */
            const uint32_t b4 = LB(0x01934754u), b7 = LB(0x01934757u);
            if (b4 && rd32(g + 0x01A5581Cu)) ln2_e_unmod[2]++;
            const uint32_t fn = rd32(g + 0x01A55828u);
            if (b7 && fn) {
                if (fn != 0x00495D80u) ln2_e_unmod[2]++;
                else {   /* 0x495D80(arg = b4 + bl): for i < word [0x1A5A3F0]: 0x424480(0, slot arg + i, matrix 0x1AF1160 + 40h * (word [0x17144F4 + 2i] / 3)) */
                    const int32_t nm = (int16_t)rd16(g + 0x01A5A3F0u);
                    uint32_t slot = (b4 + bl) & 0xFFu;
                    for (int32_t i = 0; i < nm; i++, slot = (slot + 1u) & 0xFFu) {
                        const uint32_t src = (uint32_t)(int32_t)(int16_t)rd16(g + 0x017144F4u + 2u * (uint32_t)i);
                        ln2_e_424480(0, slot, 0x01AF1160u + ((uint32_t)(((uint64_t)src * 0xAAAAAAABu) >> 33) << 6));
                    }
                }
            }
        }
        ln2_e_force[10] = 0xFFFFFFFFu;
    }
    if (fl) {
        if ((diff & 0xF0000u)) { const uint32_t al = (v >> 16) & 0x0Fu; LB(0x01934752u) = (uint8_t)al; LB(0x0193475Bu) = (uint8_t)(LB(0x01934755u) + LB(0x01934758u) + al); ln2_e_force[9] = 0xFFFFFFFFu; }
        if (diff & 0xF00F3u) {
            const uint32_t b5 = LB(0x01934755u), b8 = LB(0x01934758u);
            const uint32_t fn = rd32(g + 0x01A5582Cu);
            if (b5 && rd32(g + 0x01A55820u)) ln2_e_unmod[13]++;
            if (b8 && fn) {
                if (fn != 0x00495E00u) ln2_e_unmod[13]++;
                else {   /* 0x495E00(arg = b5 + ((v >> 16) & 15)): for i < word [0x1A5A3F0]: PS c[arg + i] = {1.0, 0x42BA3E, i, 0x193471C}
                          * (the frame: the saved ECX slot, return address, the counter in the argument slot, 0x42B7E0's saved EDI =
                          * 0x42BDB0's force-word address of state 2); then unless k = (b4 + b1 + i) & FFh is FFh: rs[5E8h + 4 * (arg + i)] = k,
                          * VS c[4 * (arg + i) + A0h..] = rs + 3E8h + 40h * k */
                    const int32_t nm = (int16_t)rd16(g + 0x01A5A3F0u);
                    uint32_t r = (b5 + ((v >> 16) & 0x0Fu)) & 0xFFu, k = (LB(0x01934754u) + LB(0x01934751u)) & 0xFFu;
                    for (int32_t i = 0; i < nm; i++, r++, k++) {
                        const uint32_t c[4] = {0x3F800000u, 0x0042BA3Eu, (uint32_t)i, 0x0193471Cu};
                        if (r < 256u) memcpy(ln2_e_P.psf[r], c, 16);
                        if (k != 0xFFu) {
                            if (0x5E8u + 4u * r + 4u <= sizeof ln2_e_rsb) ln2_rsw(0x5E8u + 4u * r, k);
                            const uint32_t o = 0x3E8u + (k << 6), reg = 4u * r + 0xA0u;
                            if (o + 64u <= sizeof ln2_e_rsb && reg + 4u <= 256u) for (uint32_t q = 0; q < 4; q++) memcpy(ln2_e_P.vsf[reg + q], ln2_e_rsb + o + 16u * q, 16);
                        }
                    }
                }
            }
        }
    } else if (diff & 0xF0000u) ln2_e_force[9] = 0xFFFFFFFFu;
}
/* the device wrapper's 0x869070 (cdw_869070): wrapper state 7..9 -> SetRenderState([[0x174C1E4] + 8 * state + 4],
 * state 7: value != 0, else [[0x174C1D0] + 8 * value + 4]); the wrapper cache only skips calls that would not change it */
static void ln2_e_869070(uint32_t state, uint32_t value) {
    const u8 *g = ln2_g;
    const uint32_t rs = rd32(g + rd32(g + 0x0174C1E4u) + 8u * state + 4u);
    const uint32_t val = state == 7u ? (value != 0u) : rd32(g + rd32(g + 0x0174C1D0u) + 8u * value + 4u);
    if (rs < SA2V_GFX_RS) ln2_e_P.rs[rs] = val;
}
/* state 4 (cdw_blend -> 0x420480): wrapper states 7 = (x == 1), 8 / 9 = the value paired with esi / edi in 0x174BBF0 */
static void ln2_e_st4(uint32_t v) {
    const uint32_t x = (v >> 14) & 3u, esi = (v >> 11) & 7u, edi = (v >> 8) & 7u;
    ln2_e_869070(7, x == 1u);
    ln2_e_869070(8, ln2_e_map(0x0174BBF0u, 10, esi));
    ln2_e_869070(9, ln2_e_map(0x0174BBF0u, 10, edi));
}
/* the GC state list of one mesh set, replayed on the simulated cache (0x42BDB0) */
static void ln2_emit_set(uint32_t ms) {
    if (!ln2_emit || !ln2_e_Ihave || sa2v_cdw_land <= 0) return;
    if (ln2_emit == 3) {
        if (ln2_cur >= 0) { const uint32_t mdl = ln2_sets[ln2_cur].model; for (int p = 0; p < 2; p++) {
            const uint32_t m0 = rd32(ln2_g + mdl + 8u + 4u * (uint32_t)p), nn = rd16(ln2_g + mdl + 0x10u + 2u * (uint32_t)p);
            if (ms >= m0 && ms < m0 + 16u * nn) l3_pass(ln2_g, mdl, p); } }
        if (l3_set_ok(ms)) l3_list(ms); else ln2_e3_stockset++;
        return;
    }
    const u8 *g = ln2_g;
    uint32_t ents = rd32(g + ms), cnt = rd32(g + ms + 4u);
    for (; (int32_t)cnt > 0; cnt--, ents += 8u) {
        const uint32_t st = rd8(g + ents), v = rd32(g + ents + 4u);
        if (st >= 16) continue;
        const uint32_t diff = (ln2_e_cache[st] ^ v) | ln2_e_force[st];
        ln2_e_cache[st] = v; ln2_e_force[st] = 0;
        if (!diff) continue;
        const int fl = (ln2_e_flag & 0x80000u) != 0;
        if (st == 8) { ln2_e_st8(v); continue; }     /* cdw_texture: no flag test */
        if (st == 10) { if (fl && rd32(g + 0x01A55810u)) ln2_e_unmod[st]++; else ln2_e_st10(v); }
        else if (st == 9) { if (fl && rd32(g + 0x01A55814u)) ln2_e_unmod[st]++; else ln2_e_st9(v, diff, ms, fl ? LB(0x01934755u) : 0u); }
        else if (st == 5) ln2_e_st5(v);
        else if (st == 4) ln2_e_st4(v);
        else if (st == 2) ln2_e_st2(v, diff, fl);
        else ln2_e_unmod[st]++;
    }
}
/* tex0 from the set's state-8 word: [[[0x2670544]+20h]] + 12 * (v & 1FFFh) + 8 -> tex, [tex+0Ch] -> tx, [tx+20h] -> w,
 * [w+0Ch] = the D3D texture (the chain chunkdraw's look-ahead walks, cdw_la_step); its FE id is the backend's tex id */
static int ln2_emit_tex0(uint32_t ms, uint32_t *out) {
    const u8 *g = ln2_g;
    const uint32_t ents = rd32(g + ms), n = rd32(g + ms + 4u);
    for (uint32_t k = 0; k < n; k++) {
        if (rd8(g + ents + 8u * k) != 8) continue;
        const uint32_t v = rd32(g + ents + 8u * k + 4u), root = rd32(g + 0x02670544u);
        if (!root) return 0;
        const uint32_t e = rd32(g + rd32(g + root + 0x20u)) + 12u * (v & 0x1FFFu), tex = rd32(g + e + 8u);
        if (!tex) return 0;
        const uint32_t tx = rd32(g + tex + 0x0Cu); if (!tx) return 0;
        const uint32_t w = rd32(g + tx + 0x20u); if (!w) return 0;
        const int64_t id = sa2v_d3d9_fe_tex_id(sa2v_d3d9_of(g_rtp), rd32(g + w + 0x0Cu));
        if (id < 0) return 0;
        *out = (uint32_t)id; return 1;
    }
    return 0;
}
static void ln2_emit_draw(const sa2v_gfx_state *st, int32_t slot, uint32_t part) {
    if (!ln2_e_rec) { ln2_e_rec = (sa2v_gfx_state *)calloc(LN2_MAXSET * 2u, sizeof *ln2_e_rec); ln2_e_rhave = (uint8_t *)calloc(LN2_MAXSET * 2u, 1); }
    if (slot < 0 || part > 1 || !ln2_e_Fhave) return;
    if (!ln2_e_Ihave) { ln2_e_noinst++; return; }
    const uint32_t k = (uint32_t)slot * 2u + part;
    if (!ln2_e_rhave[k]) { ln2_e_rec[k] = *st; ln2_e_rhave[k] = 1; }
    if (!ln2_e_Lhave) { ln2_e_L = *st; ln2_e_Lhave = 1; }
    uint32_t t0 = 0; const int t0ok = ln2_emit_tex0(ln2_sets[slot].ms, &t0);
    ln2_e_n++; if (ln2_e_flag & 0x80000u) ln2_e_nflag++;
    int bad = 0;
    for (int f = 0; f < LN2_NF; f++) {
        const sa2v_gfx_state *src;
        switch (ln2_e_src[f]) {
        case LN2_SRC_F: src = &ln2_e_F; break;
        case LN2_SRC_I: src = &ln2_e_I; break;
        case LN2_SRC_L: src = &ln2_e_L; break;
        case LN2_SRC_P: src = ln2_emit == 3 ? l3_pred() : &ln2_e_P; break;
        case LN2_SRC_T: src = NULL; break;
        default: src = &ln2_e_rec[k]; break;
        }
        int eq; uint32_t pv[4] = {0, 0, 0, 0}, sv[4] = {0, 0, 0, 0};
        if (!src) { eq = t0ok && st->tex[f - 256] == t0; pv[0] = t0ok ? t0 : 0xFFFFFFFFu; }
        else eq = ln2_f_eq(st, src, f);
        if (eq) continue;
        bad = 1;
        if (ln2_e_flag & 0x80000u) ln2_e_badflag[f]++;
        if (!ln2_e_bad[f]++) {
            if (f >= 328) { memcpy(sv, f < 584 ? st->vsf[f - 328] : st->psf[f - 584], 16); if (src) memcpy(pv, f < 584 ? src->vsf[f - 328] : src->psf[f - 584], 16); }
            else if (f < 256) { sv[0] = st->rs[f]; if (src) pv[0] = src->rs[f]; }
            else if (f < 260) { sv[0] = st->tex[f - 256]; if (src) pv[0] = src->tex[f - 256]; }
            else if (f < 324) { sv[0] = st->ss[(f - 260) / 16][(f - 260) % 16]; if (src) pv[0] = src->ss[(f - 260) / 16][(f - 260) % 16]; }
            else { const uint32_t a[4] = {st->vs, st->ps, st->decl, st->stream[0].stride}; sv[0] = a[f - 324];
                   if (src) { const uint32_t b[4] = {src->vs, src->ps, src->decl, src->stream[0].stride}; pv[0] = b[f - 324]; } }
            ln2_e_ex[f].frame = ln2_frame; ln2_e_ex[f].ms = ln2_sets[slot].ms; ln2_e_ex[f].part = part; ln2_e_ex[f].inst_draw = ln2_e_inst_draw;
            memcpy(ln2_e_ex[f].sv, sv, 16); memcpy(ln2_e_ex[f].pv, pv, 16);
        }
    }
    if (bad) ln2_e_drawbad++;
    ln2_e_inst_draw++;
}
static void ln2_emit_report(const char *why) {
    if (!ln2_emit) return;
    fprintf(stderr, "LN2 EMIT %s frame %u: land draws compared %llu (instances %llu, draws before any instance %llu), draws with any differing field %llu\n",
            why, ln2_frame, (unsigned long long)ln2_e_n, (unsigned long long)ln2_e_inst, (unsigned long long)ln2_e_noinst, (unsigned long long)ln2_e_drawbad);
    fprintf(stderr, "LN2 EMIT %s handlers not modelled (diff != 0) by state:", why);
    for (int st = 0; st < 14; st++) fprintf(stderr, " %d:%llu", st, (unsigned long long)ln2_e_unmod[st]);
    fprintf(stderr, " (12: flag-set 0x1A55828 call with a stale count slot, 13: flag-set 0xF00F3 function pointers)");
    fprintf(stderr, " | instances with flag 80000h %llu | M2 (EMIT=3) sets with an unhandled state type %llu\n", (unsigned long long)ln2_e_flagset, (unsigned long long)ln2_e3_stockset);
    for (int k = 0; k < ln2_e_nfp; k++) { fprintf(stderr, "LN2 EMIT %s flag-80000h set %d (%u instances): [1A5580C..1A55828]", why, k, ln2_e_fpn[k]);
        for (int i = 0; i < 8; i++) fprintf(stderr, " %08x", ln2_e_fp[k][i]); fprintf(stderr, " | [1934750] %08x [1934754] %08x [1934758] %08x\n", ln2_e_fp[k][8], ln2_e_fp[k][9], ln2_e_fp[k][10]); }
    for (int f = 0; f < LN2_NF; f++) {
        if (!ln2_e_bad[f]) continue;
        char nm[32]; ln2_fname(f, nm, sizeof nm);
        fprintf(stderr, "LN2 EMIT %s field %-8s src %c differs %llu (%.3f %%; in flag-80000h instances %llu of %llu draws), first: frame %u set %08x part %u draw %u of its instance, stock %08x %08x %08x %08x predicted %08x %08x %08x %08x\n",
                why, nm, LN2_SRCS[ln2_e_src[f]], (unsigned long long)ln2_e_bad[f], ln2_e_n ? 100.0 * ln2_e_bad[f] / ln2_e_n : 0.0, (unsigned long long)ln2_e_badflag[f], (unsigned long long)ln2_e_nflag,
                ln2_e_ex[f].frame, ln2_e_ex[f].ms, ln2_e_ex[f].part, ln2_e_ex[f].inst_draw,
                ln2_e_ex[f].sv[0], ln2_e_ex[f].sv[1], ln2_e_ex[f].sv[2], ln2_e_ex[f].sv[3], ln2_e_ex[f].pv[0], ln2_e_ex[f].pv[1], ln2_e_ex[f].pv[2], ln2_e_ex[f].pv[3]);
    }
}
/* SA2V_LN2_TRACE=path (M2 proof): per presented frame one line "frame draws hash" over EVERY backend draw (land or not):
 * render states, textures, samplers, shaders, declaration, stream 0, viewport, VS/PS constants and the draw parameters;
 * two runs (land_nat3=0 / 1) are compared line by line */
static uint32_t ln2_tr_n;
static void ln2_trace_draw(const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    uint64_t h = ln2_tr_h;
    h = ln2_fnv(h, (const uint8_t *)st->rs, sizeof st->rs); h = ln2_fnv(h, (const uint8_t *)st->tex, sizeof st->tex);
    h = ln2_fnv(h, (const uint8_t *)st->ss, sizeof st->ss); h = ln2_fnv(h, (const uint8_t *)&st->vs, 4); h = ln2_fnv(h, (const uint8_t *)&st->ps, 4);
    h = ln2_fnv(h, (const uint8_t *)&st->decl, 4); h = ln2_fnv(h, (const uint8_t *)&st->stream[0], sizeof st->stream[0]);
    h = ln2_fnv(h, (const uint8_t *)&st->vp, sizeof st->vp); h = ln2_fnv(h, (const uint8_t *)st->vsf, sizeof st->vsf);
    h = ln2_fnv(h, (const uint8_t *)st->psf, sizeof st->psf);
    h = ln2_fnv(h, (const uint8_t *)&d->prim, 4); h = ln2_fnv(h, (const uint8_t *)&d->start_vertex, 4); h = ln2_fnv(h, (const uint8_t *)&d->vertices, 4);
    ln2_tr_h = h; ln2_tr_n++;
}
static void ln2_draw(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d) {
    (void)c;
    if (ln2_trace) ln2_trace_draw(st, d);
    if (sa2v_cdw_land > 0 && ln2_g) {
        ln2_st.draws++; ln2_bk_draw(st, d);
        const uint32_t vb = st->stream[0].vb, off = st->stream[0].offset, stride = st->stream[0].stride;
        uint64_t h = 0xCBF29CE484222325ull; int have = 0;
        if (vb < LN2_MAXVB && ln2_vb[vb].b) {
            const uint64_t a = (uint64_t)off + (uint64_t)d->start_vertex * stride, n = (uint64_t)d->vertices * stride;
            if (a + n <= ln2_vb[vb].n) { h = ln2_fnv(h, ln2_vb[vb].b + a, (size_t)n); have = 1; }
        }
        if (ln2_ties && have && st->rs[7] && st->rs[14] && !st->rs[27] && !st->rs[195] && !st->rs[175] && (d->prim == 4u || d->prim == 5u))
            { ln2_tie_draw(st, d, ln2_vb[vb].b + off + (uint64_t)d->start_vertex * stride, stride);
              if (ln2_ties == 2) ln2_tie_draw(st, d, ln2_vb[vb].b + off + (uint64_t)d->start_vertex * stride, stride); }   /* self-test: every draw twice = ties everywhere */
        if (ln2_fields) ln2_fields_draw(st, ln2_cur, ln2_cur_part, ln2_cur >= 0 ? ln2_sets[ln2_cur].model : 0u);
        if (ln2_emit) ln2_emit_draw(st, ln2_cur, ln2_cur_part);
        if (ln2_dump && ln2_dumped_d < ln2_dump) {
            ln2_dumped_d++;
            fprintf(stderr, "LN2 DUMP draw set %d part %u prim %u count %u verts %u start %u vb %u off %u stride %u decl %u tex0 %u rs(blend %u %u %u at %u) hash %016llx\n",
                    ln2_cur, ln2_cur_part, d->prim, d->prim_count, d->vertices, d->start_vertex, vb, off, stride, st->decl, st->tex[0],
                    st->rs[27], st->rs[19], st->rs[20], st->rs[15], (unsigned long long)h);
            if (have) ln2_hex(" vb", ln2_vb[vb].b + off + (uint64_t)d->start_vertex * stride, stride * 3u < 96u ? stride * 3u : 96u);
        }
        if (ln2_cur < 0) ln2_st.nomatch_set++;
        else {
            ln2_set_rec *r = &ln2_sets[ln2_cur];
            const uint32_t part = ln2_cur_part++;
            int bad = 0;
            if (!r->ok) { ln2_st.conv_bad_draw++; bad = 1; }
            else if (d->prim == 4u) {               /* the triangle-list part: must come first */
                if (part != 0 || (!r->nlist && !r->nlist2)) { ln2_st.order_bad++; bad = 1; }
                if (d->vertices != r->nlist && d->vertices != r->nlist2) { ln2_st.count_bad++; bad = 1; }
                const int c0 = have && h == r->hlist, c1 = have && h == r->hlist2;
                if (c0) ln2_col_ok[0]++; if (c1) ln2_col_ok[1]++;
                if (!c0 && !c1) { ln2_st.bytes_bad++; bad = 1;
                    if (ln2_dump && ln2_st.bytes_bad <= 2 && have) { fprintf(stderr, "LN2 DUMP list mismatch set %08x verts %u conv %u\n", r->ms, d->vertices, r->nlist); ln2_hex(" stock", ln2_vb[vb].b + off, d->vertices * stride > 144u ? 144u : d->vertices * stride); ln2_redump = r->ms; ln2_set_rec tmp = *r; ln2_convert_set(ln2_g, &tmp, r->model, r->ms, 1); } }
            } else if (d->prim == 5u) {             /* the strip part: after the list part (if any) */
                if (part != (r->nlist ? 1u : 0u) || !r->nstrips_raw) { ln2_st.order_bad++; bad = 1; }
                int any = 0, cnt = 0;
                for (int jr = 0; jr < 3; jr++) {
                    if (d->vertices == r->ns[jr]) cnt = 1;
                    for (int cs = 0; cs < 2; cs++) if (have && h == r->hs[cs][jr]) { ln2_join_ok[jr]++; ln2_col_ok[cs]++; any = 1; }
                }
                if (!cnt) { ln2_st.count_bad++; bad = 1; }
                if (!any) { ln2_st.bytes_bad++; bad = 1; }
                if (!any && ln2_dump && ln2_st.bytes_bad <= 3) {
                    fprintf(stderr, "LN2 DUMP strip mismatch set %08x verts %u (cand %u/%u/%u, %u strips)\n", r->ms, d->vertices, r->ns[0], r->ns[1], r->ns[2], r->nstrips_raw);
                    if (have) ln2_hex(" stock", ln2_vb[vb].b + off, d->vertices * stride > 192u ? 192u : d->vertices * stride);
                }
            } else { ln2_st.prim_bad++; bad = 1; }
            /* texture: which word of the texlist entry's texaddr record is the bound D3D texture (research probe) */
            if (r->tex_ok && ln2_texlist) {
                const uint32_t names = rd32(ln2_g + ln2_texlist), cnt = rd32(ln2_g + ln2_texlist + 4u);
                if (r->texidx < cnt) {
                    const uint32_t ta = rd32(ln2_g + names + 0xCu * r->texidx + 8u);
                    sa2v_d3d9 *dd = sa2v_d3d9_of(g_rtp);
                    int hit = 0;
                    for (uint32_t o = 0; ta && o < 0x40u; o += 4u) {
                        const uint32_t w = rd32(ln2_g + ta + o);
                        if (w && sa2v_d3d9_fe_tex_id(dd, w) == (int64_t)st->tex[0]) { ln2_tex_off[o / 4u]++; if (o == ln2_texoff) hit = 1; }
                    }
                    if (!hit) { ln2_st.tex_bad++; bad = 1; }
                } else { ln2_st.tex_bad++; bad = 1; }
            }
            if (!bad) { ln2_st.matched++; r->drawn++; }
        }
    }
    ln2_ord++;
    if (ln2_in_be.draw) ln2_in_be.draw(ln2_in_be.ctx, st, d);
}
static void ln2_draw_up(void *c, const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t vb, const void *ix, uint32_t ib) {
    (void)c; ln2_ord++;
    if (ln2_trace) { ln2_trace_draw(st, d); if (v && vb) ln2_tr_h = ln2_fnv(ln2_tr_h, (const uint8_t *)v, vb); if (ix && ib) ln2_tr_h = ln2_fnv(ln2_tr_h, (const uint8_t *)ix, ib); }
    if (ln2_in_be.draw_up) ln2_in_be.draw_up(ln2_in_be.ctx, st, d, v, vb, ix, ib);
}
static void ln2_report(const char *why) {
    if (ln2_ties) fprintf(stderr, "LN2 %s ties: frames %llu, frames with exact ties %llu (between different materials %llu) | front tie pixels total exact %llu, <=1e-7 %llu, <=1e-6 %llu, exact+different material %llu, exact+order reversed by the sort %llu, draws involved per frame %.1f | triangles %llu (w<=0 skipped %llu)\n", why,
            (unsigned long long)ln2_t_frames, (unsigned long long)ln2_t_frames_tie, (unsigned long long)ln2_t_frames_rel, (unsigned long long)ln2_t_px[0], (unsigned long long)ln2_t_px[1], (unsigned long long)ln2_t_px[2], (unsigned long long)ln2_t_px[3], (unsigned long long)ln2_t_px[4], ln2_t_frames ? (double)ln2_t_inv / ln2_t_frames : 0.0,
            (unsigned long long)ln2_t_tris, (unsigned long long)ln2_t_skip);
    if (ln2_bk_frames) fprintf(stderr, "LN2 %s split: per land frame opaque %.1f keep-order %.1f | batches = distinct opaque + keep-order runs: A %.1f + %.1f = %.1f, B %.1f + %.1f = %.1f\n", why,
            (double)ln2_sp_o / ln2_bk_frames, (double)ln2_sp_k / ln2_bk_frames,
            (double)ln2_sp_odist[0] / ln2_bk_frames, (double)ln2_sp_kruns[0] / ln2_bk_frames, (double)(ln2_sp_odist[0] + ln2_sp_kruns[0]) / ln2_bk_frames,
            (double)ln2_sp_odist[1] / ln2_bk_frames, (double)ln2_sp_kruns[1] / ln2_bk_frames, (double)(ln2_sp_odist[1] + ln2_sp_kruns[1]) / ln2_bk_frames);
    fprintf(stderr, "LN2 %s rules: list as-is %u all-list %u | strip join A %u B %u plain %u | conv-bad draws %llu order %llu | texaddr word hits:", why,
            ln2_col_ok[0], ln2_col_ok[1], ln2_join_ok[0], ln2_join_ok[1], ln2_join_ok[2], (unsigned long long)ln2_st.conv_bad_draw, (unsigned long long)ln2_st.order_bad);
    for (int i = 0; i < 16; i++) fprintf(stderr, " +%02x:%u", i * 4, ln2_tex_off[i]);
    fprintf(stderr, "\n");
    if (ln2_bk_frames) fprintf(stderr, "LN2 %s batching: per land frame %.1f draws | material runs (keep order) A %.1f B %.1f | distinct materials A %.1f B %.1f\n", why,
            (double)ln2_bk_draws / ln2_bk_frames, (double)ln2_bk_runs[0] / ln2_bk_frames, (double)ln2_bk_runs[1] / ln2_bk_frames,
            (double)ln2_bk_distinct[0] / ln2_bk_frames, (double)ln2_bk_distinct[1] / ln2_bk_frames);
    fprintf(stderr, "LN2 %s frame %u: land draws %llu matched %llu | set unknown %llu (sets seen %llu, not in converter %llu) extra %llu prim %llu count %llu bytes %llu tex %llu\n",
            why, ln2_frame, (unsigned long long)ln2_st.draws, (unsigned long long)ln2_st.matched, (unsigned long long)ln2_st.nomatch_set,
            (unsigned long long)ln2_st.sets_seen, (unsigned long long)ln2_st.sets_unk, (unsigned long long)ln2_st.extra_draws,
            (unsigned long long)ln2_st.prim_bad, (unsigned long long)ln2_st.count_bad, (unsigned long long)ln2_st.bytes_bad, (unsigned long long)ln2_st.tex_bad);
}
static void ln2_present(void *c, const sa2v_gfx_state *st) {
    (void)c;
    if (ln2_trace) { fprintf(ln2_trace, "%u %u %016llx\n", g_frames_presented(), ln2_tr_n, (unsigned long long)ln2_tr_h); fflush(ln2_trace); ln2_tr_h = 0; ln2_tr_n = 0; } ln2_frame++; ln2_bk_frame(); ln2_tie_frame(); if (ln2_fields) ln2_fields_frame(); if (ln2_side) fflush(ln2_side); if (ln2_ties_out) fflush(ln2_ties_out);
    if (ln2_frame % 300u == 0u) { ln2_report("window"); ln2_fields_report(); }
    if (ln2_emit && ln2_frame % 500u == 0u) ln2_emit_report("window");
    if (ln2_in_be.present) ln2_in_be.present(ln2_in_be.ctx, st);
}
static void ln2_exit(void) { if (ln2_on) ln2_report("final"); ln2_emit_report("final"); ln2_fields_report(); if (ln2_side) fflush(ln2_side); }
static void ln2_install(void) {
    sa2v_d3d9 *d = g_rtp ? sa2v_d3d9_of(g_rtp) : NULL;
    if (!d) { fprintf(stderr, "LN2: no D3D9 front end\n"); return; }
    if (getenv("SA2V_LN2_DUMP")) ln2_dump = (uint32_t)atoi(getenv("SA2V_LN2_DUMP"));
    if (getenv("SA2V_LN2_TEXOFF")) ln2_texoff = (uint32_t)strtoul(getenv("SA2V_LN2_TEXOFF"), NULL, 0);
    ln2_in_be = d->be;
    sa2v_gfx_backend sh = d->be; sh.ctx = NULL; sh.draw_packet = NULL; sh.resource_update_borrowed = NULL; sh.upload_wait = NULL;
    sh.draw = ln2_draw; sh.present = ln2_present; sh.resource_create = ln2_res_create; sh.resource_update = ln2_res_update; sh.resource_destroy = ln2_res_destroy;
    sh.device_create = sg_dev_create; sh.device_reset = sg_dev_reset; sh.device_destroy = sg_dev_destroy; sh.begin_scene = sg_begin; sh.end_scene = sg_end;
    sh.clear = sg_clear; sh.draw_up = ln2_draw_up; sh.on_call = sg_on_call; sh.on_d3dx = sg_on_d3dx;
    sg_inner = ln2_in_be; sg_rec = ln2_in_be;
    sa2v_d3d9_set_backend(d, &sh);
    if (getenv("SA2V_LN2_FIELDS")) ln2_fields = atoi(getenv("SA2V_LN2_FIELDS"));
    if (getenv("SA2V_LN2_TIES")) ln2_ties = atoi(getenv("SA2V_LN2_TIES"));
    if (getenv("SA2V_LN2_EMIT")) { ln2_emit = atoi(getenv("SA2V_LN2_EMIT")); ln2_emit_init(); }
    if (getenv("SA2V_LN2_TIES_OUT")) ln2_ties_out = fopen(getenv("SA2V_LN2_TIES_OUT"), "w");
    if (getenv("SA2V_LN2_SIDE")) ln2_side = fopen(getenv("SA2V_LN2_SIDE"), "w");
    if (getenv("SA2V_LN2_TRACE")) ln2_trace = fopen(getenv("SA2V_LN2_TRACE"), "w");
    ln2_on = 1; atexit(ln2_exit);
    fprintf(stderr, "LN2 on (dump %u)\n", ln2_dump);
}
