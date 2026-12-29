/* sa2v_pkland.inc: hybrid render packet, FIRST TEST = the capture cost of the landscape pieces (branch ov26-packet, 2026-11-26). Included by sa2v_chunkdraw.c before cdw_42bed0.
 *
 * run.cfg pk_land=0|1|2 (env SA2V_PK_LAND on the host), default 0:
 *   1 = at every land model (0x42BED0 inside a land pass, sa2v_cdw_land > 0) the inputs a packet draw would need are COPIED into a per-frame packet: model pointer, the
 *       0x25F02D8 flag word, the pass flags, the current matrix ([0x1A557FC], 48 bytes); once per land pass a header: the 0x42BDB0 cache / force words (22 words) and the
 *       first 0x800 bytes of the render-state struct [0x1A557BC] (lights, constants, fog words the handlers read).
 *   2 = 1 + the textures of the piece resolved at capture (every state-8 entry of its mesh sets: texlist entry -> texture record -> the D3D object word), as a hold list.
 *   4 = BOUND probe, timing only: the LandManager walk 0x47C2E0 is skipped whole (sa2v_nland.c; no land on screen, no capture) = the main-thread time a land packet could remove at most.
 * NOTHING IS DRAWN FROM THE PACKET YET: the stock / land_nat3 path still makes every draw, so the frame is the non-split frame by construction. This step only answers the
 * kill rule (capture must cost <= 15 us per land piece on the Vita). Line "PKLAND" (with the LN3 line): pieces and bytes per pass, capture ns per piece measured two ways:
 * inline (two clock reads per piece; the Vita clock ticks in 1 us, so this figure is coarse and includes the clock) and a re-run (the pass's pieces captured again 8 times in a
 * row into a scratch packet, one clock pair around the whole loop: fine, but cache-warm = a LOWER bound). The texture hold itself (AddRef / release) is not made or timed. */
CDW_GLOBAL int sa2v_pk_land;
#define PKL_BYTES (192u * 1024u)
#define PKL_MAXP 2048u
static struct {
    uint8_t buf[PKL_BYTES], scratch[PKL_BYTES]; uint32_t n, pieces, models[PKL_MAXP];
    uint64_t passes, tot_pieces, tot_bytes, tot_tex, in_ns, in_n, re_ns, re_n, hdr_ns, ovf, max_pieces, max_bytes;
} PKL;
static inline uint32_t pkl_piece(const u8 *g, uint32_t model, uint8_t *out, uint32_t cap, int tex) {
    if (cap < 64u + 16u) return 0;
    uint32_t n = 0, w[4] = { model, rd32(g + 0x025F02D8u), rd8(g + CDW_PASS_FLAGS), 0 };
    const uint32_t mp = rd32(g + 0x01A557FCu);
    memcpy(out + 16, g + mp, 48); n = 64;
    if (tex) {
        const uint32_t tl = rd32(g + rd32(g + rd32(g + 0x02670544u) + 0x20u)); uint32_t nt = 0;
        for (uint32_t pass = 0; pass < 2u; pass++) {
            uint32_t ms = rd32(g + model + 8u + 4u * pass); int32_t cnt = (int32_t)rd16(g + model + 0x10u + 2u * pass);
            for (; cnt > 0; cnt--, ms += 0x10u) {
                uint32_t ents = rd32(g + ms); int32_t ec = (int32_t)rd32(g + ms + 4u);
                for (; ec > 0; ec--, ents += 8u) {
                    if (rd8(g + ents) != 8u) continue;
                    const uint32_t tx = rd32(g + rd32(g + tl + 12u * (rd32(g + ents + 4u) & 0x1FFFu) + 8u) + 0x0Cu);
                    if (n + 4u > cap) return 0;
                    wr32(out + n, tx); n += 4u; nt++;
                }
            }
        }
        w[3] = nt;
    }
    memcpy(out, w, 16);
    return n;
}
static void pkl_pass_begin(const u8 *g) {
    if (!sa2v_pk_land) return;
    const uint64_t t0 = sa2v_nlt_now();
    PKL.n = 0; PKL.pieces = 0;
    memcpy(PKL.buf, g + 0x019346E8u, 44); memcpy(PKL.buf + 44, g + 0x01934714u, 44);
    memcpy(PKL.buf + 88, g + rd32(g + 0x01A557BCu), 0x800u); PKL.n = 88u + 0x800u;
    PKL.hdr_ns += sa2v_nlt_now() - t0;
}
static inline void pkl_model(const u8 *g, uint32_t model) {
    const uint64_t t0 = sa2v_nlt_now();
    const uint32_t k = pkl_piece(g, model, PKL.buf + PKL.n, PKL_BYTES - PKL.n, sa2v_pk_land >= 2);
    if (!k || PKL.pieces >= PKL_MAXP) { PKL.ovf++; return; }
    PKL.tot_tex += rd32(PKL.buf + PKL.n + 12u);
    PKL.n += k; PKL.models[PKL.pieces++] = model;
    PKL.in_ns += sa2v_nlt_now() - t0; PKL.in_n++;
}
static void pkl_pass_end(const u8 *g) {
    PKL.passes++; PKL.tot_pieces += PKL.pieces; PKL.tot_bytes += PKL.n;
    if (PKL.pieces > PKL.max_pieces) PKL.max_pieces = PKL.pieces; if (PKL.n > PKL.max_bytes) PKL.max_bytes = PKL.n;
    if (PKL.pieces && PKL.passes % 16u == 1u) {   /* the re-run measurement, one pass in 16 */
        const int tex = sa2v_pk_land >= 2; const uint64_t t0 = sa2v_nlt_now();
        for (int rep = 0; rep < 8; rep++) { uint32_t n = 0; for (uint32_t i = 0; i < PKL.pieces; i++) n += pkl_piece(g, PKL.models[i], PKL.scratch + n, PKL_BYTES - n, tex); }
        PKL.re_ns += sa2v_nlt_now() - t0; PKL.re_n += 8u * PKL.pieces;
    }
}
void sa2v_pkl_report(void (*sink)(const char *)) {
    if (!sa2v_pk_land || !PKL.passes) return;
    char b[520]; const double np = (double)PKL.passes;
    snprintf(b, sizeof b, "PKLAND pk_land %d | land passes %llu | per pass: pieces %.1f (max %llu), packet %.0f bytes (max %llu), textures %.1f, header copy %.2f us | "
             "capture per piece: inline %.0f ns (%llu pieces, clock included), re-run %.0f ns (%llu pieces, cache-warm) = %.1f us per pass | kill line 15000 ns | overflow %llu",
             sa2v_pk_land, (unsigned long long)PKL.passes, PKL.tot_pieces / np, (unsigned long long)PKL.max_pieces, PKL.tot_bytes / np, (unsigned long long)PKL.max_bytes, PKL.tot_tex / np,
             PKL.hdr_ns / 1000.0 / np, PKL.in_n ? (double)PKL.in_ns / (double)PKL.in_n : 0.0, (unsigned long long)PKL.in_n, PKL.re_n ? (double)PKL.re_ns / (double)PKL.re_n : 0.0,
             (unsigned long long)PKL.re_n, PKL.in_n ? (double)PKL.in_ns / (double)PKL.in_n * (PKL.tot_pieces / np) / 1000.0 : 0.0, (unsigned long long)PKL.ovf);
    sink(b);
}
/* land pass boundaries: the wrappers raise sa2v_cdw_land around the pass; the first model of a pass opens the packet, the wrapper's leave closes it (sa2v_pkl_pass_leave) */
static int pkl_open;
#ifndef __vita__
static void pkl_sink(const char *l) { fprintf(stderr, "%s\n", l); }
#endif
void sa2v_pkl_pass_leave(const void *g) {
    if (!pkl_open) return;
    pkl_open = 0; pkl_pass_end((const u8 *)g);
#ifndef __vita__
    if (PKL.passes % 200u == 0) sa2v_pkl_report(pkl_sink);   /* host: the harness leaves through _exit, no destructor */
#endif
}
#ifndef __vita__
__attribute__((constructor)) static void pkl_env(void) { const char *e = getenv("SA2V_PK_LAND"); if (e) sa2v_pk_land = atoi(e); }
__attribute__((destructor)) static void pkl_exit(void) { sa2v_pkl_report(pkl_sink); }
#endif
