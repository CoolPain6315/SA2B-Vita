/* sa2v_ln2_conv.inc: GC ("Ginja") mesh-set converter of sa2v_ln2.inc (host research only).
 *
 * Formats (read from City Escape guest memory by SA2V_LN2_DUMP, 2026-10-29; VERIFIED by the comparison, not assumed):
 *   model +0 vertex-attribute table {u8 attr (1 position, 2 normal, 3 colour0, 5 tex0, FF end), u8 elem bytes, u16 count,
 *         u32 format, u32 data, u32 bytes} x n; +8/+0Ch opaque / translucent mesh sets; +10h/+12h their counts (u16)
 *   mesh set (10h bytes) {params, param count, GX display list, display list bytes}
 *   params {u32 type, u32 value}: 1 = index attribute flags (8 has pos / 4 pos16, 20h/10h normal, 80h/40h colour,
 *         800h/400h uv), 4 blend, 8 texture (low 16 bits: texlist index), 0/2/5/9/10 other state. A mesh set without a
 *         type 1 inherits the previous set's flags (the state-list diff of 0x42BDB0).
 *   display list (big endian): {u8 op (90h triangles, 98h strip, 0 = padding), u16 n, n x vertex (one index per present
 *         attribute, u8 or u16 BE)}.
 *   PC converted vertex (stride from the attributes): float3 position, [float3 normal], [D3DCOLOR], [float2 uv];
 *   uv = s16 / 255 (dump: 0x3F22A2A3 = 162/255). Conversion details the comparison checks: colour byte order, strip
 *   joining (SA2V_LN2_JOIN candidates below), uv arithmetic. */
#define LN2_MAXV 65536u
typedef struct { uint8_t b[32]; } ln2_vtx;
static uint32_t ln2_join_ok[4], ln2_col_ok[2];        /* research: which candidate rule matched the stock bytes */
typedef struct { ln2_vtx *v; uint32_t n; } ln2_buf;
static ln2_vtx *ln2_strips[256]; static uint32_t ln2_strip_n[256];
static void ln2_vert(const u8 *g, uint32_t va, const uint32_t idx[4], uint32_t present, int colswap, ln2_vtx *o, uint32_t *stride) {
    uint32_t p = 0;
    memset(o, 0, sizeof *o);
    for (uint32_t k = 0; k < 8; k++) {
        const uint32_t a = va + 16u * k, attr = rd8(g + a);
        if (attr == 0xFFu) break;
        (void)attr;
    }
    /* position */
    for (int pass = 0; pass < 4; pass++) {
        static const uint8_t want[4] = {1, 2, 3, 5};
        if (!(present & (1u << pass))) continue;
        uint32_t a = 0;
        for (uint32_t k = 0; k < 8; k++) { const uint32_t e = va + 16u * k, at = rd8(g + e); if (at == 0xFFu) break; if (at == want[pass]) { a = e; break; } }
        if (!a) continue;
        const uint32_t es = rd8(g + a + 1u), data = rd32(g + a + 8u);
        const u8 *src = g + data + (uint64_t)idx[pass] * es;
        if (pass == 0 || pass == 1) { memcpy(o->b + p, src, 12); p += 12; }
        else if (pass == 2) {   /* GC rgba8 -> D3DCOLOR (memory B,G,R,A) or as-is */
            o->b[p] = src[1]; o->b[p + 1] = src[2]; o->b[p + 2] = src[3]; o->b[p + 3] = src[0];   /* r3 VERIFIED by dump: GC bytes A,x,y,z -> stock x,y,z,A */
            p += 4;
        } else {
            const int16_t u = (int16_t)rd16(src), v = (int16_t)rd16(src + 2);
            /* candidate rule (colswap slot reused): 0 = u / 255 (single division), 1 = u * (1/255) in single (PC24 x87) */
            const float k = 1.0f / 255.0f;
            const float fu = colswap ? (float)u * k : (float)u / 255.0f, fv = colswap ? (float)v * k : (float)v / 255.0f;
            memcpy(o->b + p, &fu, 4); memcpy(o->b + p + 4, &fv, 4); p += 8;
        }
    }
    *stride = p;
}
static void ln2_convert_set(u8 *g, ln2_set_rec *r, uint32_t model, uint32_t ms, int dump) {
    static uint32_t flags_model, flags_cur;   /* inherited index flags (previous set of the same model) */
    r->ok = 0;
    const uint32_t pl = rd32(g + ms), pc = rd32(g + ms + 4u), dl = rd32(g + ms + 8u), dsz = rd32(g + ms + 0xCu);
    if (flags_model != model) { flags_model = model; flags_cur = 0; }
    r->tex_ok = 0;
    for (uint32_t i = 0; i < pc && i < 64; i++) {
        const uint32_t t = rd32(g + pl + 8u * i), v = rd32(g + pl + 8u * i + 4u);
        if (t == 1u) flags_cur = v;
        else if (t == 8u) { r->tex_ok = 1; r->texidx = v & 0xFFFFu; }
        else if (t == 4u) r->blend = v;
    }
    r->texlist = 0;    /* the land table's texlist (ln2_convert sets it) */
    uint32_t present = 0, isz[4];
    static const uint32_t has[4] = {0x8u, 0x20u, 0x80u, 0x800u}, b16[4] = {0x4u, 0x10u, 0x40u, 0x400u};
    for (int k = 0; k < 4; k++) { if (flags_cur & has[k]) present |= 1u << k; isz[k] = (flags_cur & b16[k]) ? 2u : 1u; }
    if (!(present & 1u)) { if (dump) fprintf(stderr, "LN2 DUMP  set %08x: no position flags (%08x)\n", ms, flags_cur); return; }
    const uint32_t va = rd32(g + model);
    static ln2_vtx *lv; if (!lv) { lv = (ln2_vtx *)malloc(LN2_MAXV * sizeof *lv); for (int i = 0; i < 256; i++) ln2_strips[i] = NULL; }
    for (int cs = 0; cs < 2; cs++) {
        uint32_t nl = 0, ns = 0, pos = 0, stride = 0, bad = 0;
        while (pos + 3u <= dsz) {
            const uint32_t op = rd8(g + dl + pos);
            if (op == 0u) break;
            const uint32_t n = ((uint32_t)rd8(g + dl + pos + 1u) << 8) | rd8(g + dl + pos + 2u);
            pos += 3u;
            if (op != 0x90u && op != 0x98u) { bad = 1; break; }
            ln2_vtx *dst;
            if (op == 0x98u) { if (ns >= 256) { bad = 1; break; } if (!ln2_strips[ns]) ln2_strips[ns] = (ln2_vtx *)malloc(4096 * sizeof(ln2_vtx)); if (n > 4096) { bad = 1; break; } dst = ln2_strips[ns]; ln2_strip_n[ns] = n; ns++; }
            else { if (nl + n > LN2_MAXV) { bad = 1; break; } dst = lv + nl; nl += n; }
            for (uint32_t j = 0; j < n; j++) {
                uint32_t idx[4] = {0, 0, 0, 0};
                for (int k = 0; k < 4; k++) if (present & (1u << k)) {
                    idx[k] = isz[k] == 2u ? (((uint32_t)rd8(g + dl + pos) << 8) | rd8(g + dl + pos + 1u)) : rd8(g + dl + pos);
                    pos += isz[k];
                }
                ln2_vert(g, va, idx, present, cs, &dst[j], &stride);
            }
            if (pos > dsz) { bad = 1; break; }
        }
        if (bad) { if (dump) fprintf(stderr, "LN2 DUMP  set %08x: undecodable (op at %u)\n", ms, pos); return; }
        r->stride = stride; r->nlist = nl;
        uint64_t h = 0xCBF29CE484222325ull; for (uint32_t j = 0; j < nl; j++) h = ln2_fnv(h, lv[j].b, stride);
        if (cs == 1) r->hlist = h;
        /* all-list candidate (r3 dump: some sets are drawn as ONE triangle list = list part + the strips triangulated,
         * even t: t,t+1,t+2 / odd t: t+1,t,t+2) */
        if (cs == 1) { uint64_t h2 = h; uint32_t n2 = nl;
            for (uint32_t s = 0; s < ns; s++) for (uint32_t q = 0; q + 2 < ln2_strip_n[s]; q++) {
                const uint32_t a0 = (q & 1u) ? q + 1 : q, a1 = (q & 1u) ? q : q + 1;
                h2 = ln2_fnv(h2, ln2_strips[s][a0].b, stride); h2 = ln2_fnv(h2, ln2_strips[s][a1].b, stride); h2 = ln2_fnv(h2, ln2_strips[s][q + 2].b, stride); n2 += 3; }
            r->hlist2 = h2; r->nlist2 = n2; }
        /* strip candidates: 0 = join with last-of-prev + first-of-next; 1 = 0 + a parity vertex after odd strips;
         * 2 = plain concatenation (no joins) */
        for (int jr = 0; jr < 3; jr++) {
            uint64_t hs = 0xCBF29CE484222325ull; uint32_t tot = 0;
            for (uint32_t s = 0; s < ns; s++) {
                if (s && jr != 2) {
                    hs = ln2_fnv(hs, ln2_strips[s - 1][ln2_strip_n[s - 1] - 1].b, stride); tot++;
                    if (jr == 1 && (tot & 1u)) { hs = ln2_fnv(hs, ln2_strips[s - 1][ln2_strip_n[s - 1] - 1].b, stride); tot++; }
                    hs = ln2_fnv(hs, ln2_strips[s][0].b, stride); tot++;
                }
                for (uint32_t j = 0; j < ln2_strip_n[s]; j++) { hs = ln2_fnv(hs, ln2_strips[s][j].b, stride); tot++; }
            }
            r->hs[cs][jr] = hs; r->ns[jr] = tot;
        }
        r->nstrip = ns ? r->ns[0] : 0; r->nstrips_raw = ns;
        if (dump && cs == 1) {
            fprintf(stderr, "LN2 DUMP  set %08x: flags %04x stride %u list %u strips %u (n %u/%u/%u) tex %u blend %08x\n", ms, flags_cur, stride, nl, ns,
                    r->ns[0], r->ns[1], r->ns[2], r->texidx, r->blend);
            if (nl) ln2_hex("  dec list", lv[0].b, stride * 3u > 96u ? 96u : stride * 3u);
            if (ns) ln2_hex("  dec strip", ln2_strips[0][0].b, stride * 3u > 96u ? 96u : stride * 3u);
        }
    }
    r->ok = 1;
}
/* texture reference -> the FE texture id the stock path binds: NJS_TEXLIST {textures, count}, NJS_TEXNAME 0Ch bytes
 * {filename, attr, texaddr}; texaddr is the game's texture-info object; the bound D3D texture's FE id comes from the front
 * end's object table. Round 1: compared by id through sa2v_d3d9_fe_tex_id of the D3D object the game's texture record
 * points at (research: the record layout is checked by the comparison itself). */
static uint32_t ln2_tex_of(u8 *g, uint32_t texlist, uint32_t idx) { (void)g; (void)texlist; (void)idx; return 0; }
