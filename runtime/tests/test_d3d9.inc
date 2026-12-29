/* D3D9 front end tests (included into test_runtime.c after test_ui.inc; shares CALL, SCALL, CHECK, g_rt, g_mem, g_com...).
 * Device and resources through the COM thunks, the state shadow and its dirty bits, a scripted frame through the recording backend
 * (re-parsed with a small stream reader), D3DX decode (DDS/TGA/BMP), CTAB, trap-by-name and reference counting. */
#include "sa2v_d3d9.h"
#include "sa2v_d3d9_int.h"

static sa2v_d3d9 g_d3; static sa2v_rec g_rec; static sa2v_rec_mem g_recmem; static uint8_t *g_recbuf;
#define D9 "d3d9.dll"
#define DX "d3dx9_42.dll"
#define DT (SCRATCH + 0x8000u)               /* test data area */
#define DEVSLOT_Present 17

/* counting backend with draw snapshots */
typedef struct { uint32_t dirty, rs_dirty0, vsf_dirty0, tex_dirty, stream_dirty; uint32_t prim, count, up, vs, ps, tex0, vb; } draw_snap;
static draw_snap g_snap[16]; static unsigned g_nsnap;
static unsigned g_be_create, g_be_destroy, g_be_update, g_be_clear, g_be_present, g_be_scene;
static uint32_t g_last_update_bytes, g_last_update_level;
static unsigned g_capture_tracking, g_capture_triangles, g_capture_seen, g_capture_calls;
static uint32_t g_capture_src, g_capture_dst;
static void be_copy_order(void *c, const sa2v_gfx_d3dx *k) {
    (void)c; CHECK_EQ(k->entry, SA2V_D3DX_LOAD_SURFACE);
    CHECK_EQ(k->src_id, g_capture_src); CHECK_EQ(k->dst_id, g_capture_dst);
    g_capture_seen = g_capture_triangles; ++g_capture_calls;
}
static void be_draw(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *g) {
    (void)c;
    if (g_nsnap < 16) { draw_snap *d = &g_snap[g_nsnap++]; d->dirty = s->dirty; d->rs_dirty0 = s->rs_dirty[0]; d->vsf_dirty0 = s->vsf_dirty[0];
        d->tex_dirty = s->tex_dirty; d->stream_dirty = s->stream_dirty; d->prim = g->prim; d->count = g->prim_count; d->up = g->up; d->vs = s->vs; d->ps = s->ps; d->tex0 = s->tex[0]; d->vb = s->stream[0].vb; }
}
static void be_draw_up(void *c, const sa2v_gfx_state *s, const sa2v_gfx_draw *g, const void *v, uint32_t vb, const void *i, uint32_t ib) {
    (void)i; (void)ib; (void)vb;
    if (g_capture_tracking && g->prim == 5 && v) {
        const uint8_t *p = v;
        for (uint32_t t = 0; t + 2 < g->vertices; ++t) {
            const uint8_t *a = p + t * g->stride, *b = a + g->stride, *cc = b + g->stride;
            if (memcmp(a,b,g->stride) && memcmp(b,cc,g->stride) && memcmp(a,cc,g->stride)) ++g_capture_triangles;
        }
    }
    be_draw(c, s, g);
}
static void be_create(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; g_be_create++; }
static void be_destroy(void *c, const sa2v_gfx_resource *r) { (void)c; (void)r; g_be_destroy++; }
static void be_update(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; (void)r; g_be_update++; g_last_update_bytes = u->bytes; g_last_update_level = u->level; }
static void be_clear(void *c, const sa2v_gfx_state *s, const sa2v_gfx_clear *k) { (void)c; (void)s; (void)k; g_be_clear++; }
static void be_present(void *c, const sa2v_gfx_state *s) { (void)c; (void)s; g_be_present++; }
static void be_scene(void *c) { (void)c; g_be_scene++; }

/* lending (zero-copy) hooks: record what was lent and which ticket a lock / release waited for */
static unsigned g_be_lent, g_be_waits; static uint32_t g_lent_ticket, g_waited_ticket; static const uint8_t *g_lent_data;
static uint32_t be_lend(void *c, const sa2v_gfx_resource *r, const sa2v_gfx_update *u) { (void)c; (void)r; g_be_lent++; g_lent_data = u->data; return ++g_lent_ticket; }
static void be_wait(void *c, uint32_t tk) { (void)c; g_be_waits++; g_waited_ticket = tk; }
static sa2v_gfx_backend counting_backend(void) {
    sa2v_gfx_backend b = sa2v_gfx_null_backend;
    b.name = "count"; b.draw = be_draw; b.draw_up = be_draw_up; b.resource_create = be_create; b.resource_destroy = be_destroy;
    b.resource_update = be_update; b.clear = be_clear; b.present = be_present; b.begin_scene = be_scene;
    return b;
}
static void d3_setup(int attach) {
    setup();
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    g_nsnap = 0; g_be_create = g_be_destroy = g_be_update = g_be_clear = g_be_present = g_be_scene = 0;
    if (attach) { sa2v_gfx_backend b = counting_backend(); CHECK_EQ(sa2v_d3d9_attach(&g_d3, &g_com, &b), 0); }
}
static uint32_t make_device(void) {
    uint32_t d3d = CALL(D9, "Direct3DCreate9", 32);
    uint32_t pp = DT + 0x100;
    sa2v_fill(&g_rt, pp, 0, 56);
    sa2v_wr32(&g_rt, pp, 960); sa2v_wr32(&g_rt, pp + 4, 544); sa2v_wr32(&g_rt, pp + 8, 22); sa2v_wr32(&g_rt, pp + 12, 1);
    sa2v_wr32(&g_rt, pp + 24, 1); sa2v_wr32(&g_rt, pp + 32, 1); sa2v_wr32(&g_rt, pp + 36, 1); sa2v_wr32(&g_rt, pp + 40, 75);
    CHECK_EQ(SCALL(d3d, 16, 0, 1, 0, 0x40, pp, DT + 0x40), 0);
    return sa2v_rd32(&g_rt, DT + 0x40);
}
/* device slots */
enum { S_Reset = 16, S_Present = 17, S_GetBackBuffer = 18, S_CreateTexture = 23, S_CreateCube = 25, S_CreateVB = 26, S_CreateIB = 27,
       S_CreateDS = 29, S_SetRT = 37, S_GetRT = 38, S_SetDS = 39, S_GetDS = 40, S_BeginScene = 41, S_EndScene = 42, S_Clear = 43,
       S_SetViewport = 47, S_GetViewport = 48, S_SetRS = 57, S_GetRS = 58, S_GetTexture = 64, S_SetTexture = 65, S_SetSS = 69,
       S_SetScissor = 75, S_DrawPrim = 81, S_DrawIdx = 82, S_DrawUP = 83, S_DrawIdxUP = 84, S_CreateDecl = 86, S_SetDecl = 87,
       S_CreateVS = 91, S_SetVS = 92, S_SetVSF = 94, S_SetVSI = 96, S_SetVSB = 98, S_SetStream = 100, S_GetStream = 101, S_SetFreq = 102,
       S_SetIndices = 104, S_CreatePS = 106, S_SetPS = 107, S_SetPSF = 109 };

/* a tiny vs_3_0 with a CTAB comment holding two constants ("gMat" float4x4 at c4, "gColor" float4 at c8) */
static uint32_t put_shader(uint32_t at, int with_ctab) {
    uint32_t p = at;
    sa2v_wr32(&g_rt, p, 0xFFFE0300u); p += 4;
    if (with_ctab) {
        uint8_t ct[200]; memset(ct, 0, sizeof ct);
        /* CTAB struct: Size 28, Creator, Version, Constants 2, ConstantInfo 28, Flags, Target */
        uint32_t *w = (uint32_t *)(void *)ct;
        w[0] = 28; w[1] = 0; w[2] = 0xFFFE0300u; w[3] = 2; w[4] = 28; w[5] = 0; w[6] = 0;
        /* info[0] at 28: name@108 set 2 idx 4 count 4 typeinfo@68 default 0 ; info[1] at 48: name@113 set 2 idx 8 count 1 typeinfo@84 */
        w[7] = 108; ((uint16_t *)(void *)ct)[16] = 2; ((uint16_t *)(void *)ct)[17] = 4; ((uint16_t *)(void *)ct)[18] = 4; w[10] = 68; w[11] = 0;
        w[12] = 113; ((uint16_t *)(void *)ct)[26] = 2; ((uint16_t *)(void *)ct)[27] = 8; ((uint16_t *)(void *)ct)[28] = 1; w[15] = 84; w[16] = 0;
        /* typeinfo[0] at 68: class 3 (matrix columns) type 3 rows 4 cols 4 ; typeinfo[1] at 84: class 1 (vector) type 3 rows 1 cols 4 */
        uint16_t *t0 = (uint16_t *)(void *)(ct + 68), *t1 = (uint16_t *)(void *)(ct + 84);
        t0[0] = 3; t0[1] = 3; t0[2] = 4; t0[3] = 4; t0[4] = 1; t0[5] = 0;
        t1[0] = 1; t1[1] = 3; t1[2] = 1; t1[3] = 4; t1[4] = 1; t1[5] = 0;
        memcpy(ct + 108, "gMat", 5); memcpy(ct + 113, "gColor", 7);
        uint32_t ctlen = 120;                                /* bytes of CTAB after the fourcc */
        sa2v_wr32(&g_rt, p, 0xFFFE | ((ctlen / 4 + 1) << 16)); p += 4;
        sa2v_wr32(&g_rt, p, 0x42415443u); p += 4;
        sa2v_wr(&g_rt, p, ct, ctlen); p += ctlen;
    }
    sa2v_wr32(&g_rt, p, 0x0200001Fu | 0); p += 4;          /* a dcl-like instruction of length 2 (bits 24-27 = 2): token + 2 params */
    sa2v_wr32(&g_rt, p, 0x80000000u); p += 4; sa2v_wr32(&g_rt, p, 0x900F0000u); p += 4;
    sa2v_wr32(&g_rt, p, 0x0000FFFFu); p += 4;
    return p - at;
}
static uint32_t put_decl(uint32_t at) {          /* POSITION float3 @0, TEXCOORD0 float2 @12 + END */
    uint16_t e[3][4] = {{0, 0, 0, 0}, {0, 12, 1, 0}, {0xFF, 0, 17, 0}};
    uint8_t b[24] = {0};
    e[0][0] = 0; b[0] = 0; b[2] = 0; b[3] = 0; b[4] = 2; b[5] = 0; b[6] = 0; b[7] = 0;                    /* stream 0 off 0 type FLOAT3 method 0 usage POSITION idx 0 */
    b[8] = 0; b[10] = 12; b[12] = 1; b[13] = 0; b[14] = 5; b[15] = 0;                                      /* stream 0 off 12 type FLOAT2 usage TEXCOORD */
    b[16] = 0xFF; b[17] = 0; b[20] = 17;                                                                   /* D3DDECL_END */
    (void)e;
    sa2v_wr(&g_rt, at, b, 24);
    return at;
}

/* ------------------------------------------------------------------------------------------- stream reader */
typedef struct { unsigned calls, d3dx, frames, ends, bad; uint32_t first_seq_gap; unsigned by_slot[SA2V_T_COUNT][128]; unsigned unlocks_with_locked; } stream_stats;
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static stream_stats read_stream(const uint8_t *b, uint32_t n) {
    stream_stats s; memset(&s, 0, sizeof s);
    if (n < 16 || memcmp(b, "SA2D3D9S", 8) || le32(b + 8) != 1) { s.bad++; return s; }
    uint32_t hb = le32(b + 12), p = hb, seq = 0;
    while (p + 12 <= n) {
        uint32_t kind = le32(b + p), sz = le32(b + p + 4), sq = le32(b + p + 8);
        if (sz < 12 || (sz & 3) || p + sz > n || sq != seq) { s.bad++; break; }
        seq++;
        if (kind == 1) {
            s.calls++;
            uint32_t ty = le32(b + p + 12) & 0xFFFFu, sl = le32(b + p + 12) >> 16;
            if (ty < SA2V_T_COUNT && sl < 128) s.by_slot[ty][sl]++;
            uint32_t argc = le32(b + p + 24), q = p + 28 + 4 * argc + 4, nb = le32(b + q); q += 4;
            for (uint32_t i = 0; i < nb; i++) { uint32_t role = le32(b + q) & 0xFFFFu, len = le32(b + q + 4); if (role == 3 && len) s.unlocks_with_locked++; q += 8 + ((len + 3) & ~3u); }
            if (q != p + sz) s.bad++;
        } else if (kind == 2) s.d3dx++;
        else if (kind == 3) s.frames++;
        else if (kind == 5) s.ends++;
        p += sz;
    }
    if (p != n) s.bad++;
    return s;
}

/* ------------------------------------------------------------------------------------------- image builders */
static uint32_t put_dds(uint32_t at, uint32_t w, uint32_t h, uint32_t levels, uint32_t fourcc, uint32_t datalen, uint8_t fill) {
    uint8_t hd[128]; memset(hd, 0, sizeof hd);
    uint32_t *d = (uint32_t *)(void *)hd;
    memcpy(hd, "DDS ", 4); d[1] = 124; d[2] = 0x1007u | (levels > 1 ? 0x20000u : 0); d[3] = h; d[4] = w; d[7] = levels; d[19] = 32;
    if (fourcc) { d[20] = 4; d[21] = fourcc; } else { d[20] = 0x41; d[22] = 32; d[23] = 0xFF0000; d[24] = 0xFF00; d[25] = 0xFF; d[26] = 0xFF000000u; }
    d[27] = 0x1000;
    sa2v_wr(&g_rt, at, hd, 128);
    for (uint32_t i = 0; i < datalen; i++) sa2v_wr(&g_rt, at + 128 + i, &(uint8_t){(uint8_t)(fill + i)}, 1);
    return 128 + datalen;
}
static uint32_t load_tex(uint32_t dev, uint32_t src, uint32_t size, uint32_t out, uint32_t info, uint32_t fmt, uint32_t levels) {
    return CALL(DX, "D3DXCreateTextureFromFileInMemoryEx", dev, src, size, 0xFFFFFFFFu, 0xFFFFFFFFu, levels, 0, fmt, 1, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, info, 0, out);
}

static void test_d3d9_basic(void) {
    printf("d3d9: attach, Direct3DCreate9, CreateDevice, caps\n");
    d3_setup(0);
    CALL(D9, "Direct3DCreate9", 32); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "Direct3DCreate9")); g_rt.trapped = 0; g_trap_hits = 0;
    d3_setup(1);
    uint32_t d3d = CALL(D9, "Direct3DCreate9", 32);
    CHECK(d3d >= COMBASE); CHECK(sa2v_d3d9_res(&g_d3, d3d) != NULL);
    CHECK_EQ(SCALL(d3d, 4), 1);                                                     /* GetAdapterCount */
    CHECK_EQ(SCALL(d3d, 5, 0, 0, DT + 0x1000), 0); CHECK(!strncmp((char *)g_mem + DT + 0x1000, "sa2v-d3d9", 9));
    CHECK_EQ(SCALL(d3d, 8, 0, DT + 0x20), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x20), 960); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x24), 544);
    CHECK_EQ(SCALL(d3d, 11, 0, 1, 22, 0, 0, DT + 0x28), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x28), 1);
    CHECK_EQ(SCALL(d3d, 11, 0, 1, 22, 0, 4, DT + 0x28), 0x8876086Au);
    CHECK_EQ(SCALL(d3d, 14, 0, 1, DT + 0x2000), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x2000 + 0xC4), 0xFFFE0300u); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x2000 + 0xCC), 0xFFFF0300u);
    CHECK_EQ(g_com_esp_delta, 4 + 12 + 4);                                          /* stdcall: ret + this + 3 args */
    /* wrong DeviceType (a drifted frame) traps */
    SCALL(d3d, 16, 0, 0x02801b38u, 0, 0x40, DT + 0x100, DT + 0x40); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "frame has drifted")); clear_trap();
    uint32_t fpu_calls = 0; (void)fpu_calls;
    uint32_t dev = make_device();
    CHECK(dev != 0 && dev != d3d); CHECK_EQ(g_d3.device, dev);
    CHECK_EQ(SCALL(d3d, 16, 0, 1, 0, 0x40, DT + 0x100, DT + 0x44), 0x8876086Cu);      /* one device at a time */
    /* implicit back buffer and depth buffer: handed out at refs 1, released back to 0, never freed */
    CHECK_EQ(SCALL(dev, S_GetBackBuffer, 0, 0, 0, DT + 0x50), 0);
    uint32_t bb = sa2v_rd32(&g_rt, DT + 0x50);
    CHECK(bb != 0);
    CHECK_EQ(SCALL(bb, 12, DT + 0x60), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x60 + 24), 960); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x60 + 28), 544);
    CHECK_EQ(SCALL(dev, S_GetDS, DT + 0x54), 0); uint32_t ds = sa2v_rd32(&g_rt, DT + 0x54); CHECK(ds && ds != bb);
    CHECK_EQ(SCALL(dev, S_GetRT, 0, DT + 0x58), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x58), bb);
    SCALL(bb, 2); SCALL(bb, 2); SCALL(ds, 2);
    CHECK(sa2v_d3d9_res(&g_d3, bb)->live);
    CHECK_EQ(SCALL(dev, S_GetRT, 3, DT + 0x58), 0x88760866u);                         /* nothing at RT 3 */
    CHECK_EQ(SCALL(dev, S_GetRT, 4, DT + 0x58), 0x8876086Cu);
    /* the defaults of the shadow */
    CHECK_EQ(SCALL(dev, S_GetRS, 7, DT + 0x70), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x70), 1);        /* ZENABLE with an auto depth buffer */
    SCALL(dev, S_GetRS, 22, DT + 0x70); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x70), 3);                     /* CULLMODE = CCW */
    SCALL(dev, S_GetViewport, DT + 0x80); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x88), 960); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x8C), 544);
    /* unimplemented (named, fixed function) methods trap by name with the right frame */
    SCALL(dev, 44, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "IDirect3DDevice9 slot 44 SetTransform")); clear_trap();
    SCALL(dev, 119); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "not even named")); clear_trap();
    /* Release of the device tears everything down */
    CHECK_EQ(SCALL(dev, 2), 0); CHECK_EQ(g_d3.device, 0u); CHECK(g_be_destroy >= 2);
    CHECK_EQ(SCALL(d3d, 2), 0);
}

static void test_d3d9_resources(void) {
    printf("d3d9: vertex buffers, textures, locks, surfaces, shaders, declarations, reference counting\n");
    d3_setup(1);
    uint32_t dev = make_device();
    /* vertex buffer: lock, write, unlock -> one update with the written range */
    CHECK_EQ(SCALL(dev, S_CreateVB, 4096, 8, 0, 0, DT + 0x200, 0), 0);
    uint32_t vb = sa2v_rd32(&g_rt, DT + 0x200);
    unsigned up0 = g_be_update;
    CHECK_EQ(SCALL(vb, 11, 16, 256, DT + 0x204, 0), 0);
    uint32_t p = sa2v_rd32(&g_rt, DT + 0x204); CHECK(p >= 0x600000u && p < 0x1000000u);
    for (int i = 0; i < 256; i++) g_mem[p + i] = (uint8_t)i;
    CHECK_EQ(SCALL(vb, 11, 0, 0, DT + 0x208, 0), 0x8876086Cu);                        /* already locked */
    CHECK_EQ(SCALL(vb, 12), 0); CHECK_EQ(g_be_update, up0 + 1); CHECK_EQ(g_last_update_bytes, 256u);
    CHECK_EQ(SCALL(vb, 12), 0x8876086Cu);                                              /* not locked */
    CHECK_EQ(SCALL(vb, 11, 4000, 200, DT + 0x204, 0), 0x8876086Cu);                  /* past the end */
    CHECK_EQ(SCALL(vb, 13, DT + 0x210), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x210 + 16), 4096); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x210 + 4), 6);
    SCALL(vb, 11, 0, 0, DT + 0x204, 0x10); unsigned up1 = g_be_update; SCALL(vb, 12); CHECK_EQ(g_be_update, up1);   /* READONLY: no upload */
    /* a texture with a full chain, level locks of the right size, level surfaces forwarding references */
    CHECK_EQ(SCALL(dev, S_CreateTexture, 64, 32, 0, 0, 21, 1, DT + 0x220, 0), 0);
    uint32_t tex = sa2v_rd32(&g_rt, DT + 0x220);
    CHECK_EQ(SCALL(tex, 13), 7);                                                       /* 64x32 -> 7 levels */
    CHECK_EQ(SCALL(tex, 17, 2, DT + 0x230), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 24), 16); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 28), 8);
    CHECK_EQ(SCALL(tex, 17, 7, DT + 0x230), 0x8876086Cu);
    CHECK_EQ(SCALL(tex, 19, 0, DT + 0x250, 0, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x250), 256);
    uint32_t l0 = sa2v_rd32(&g_rt, DT + 0x254);
    CHECK_EQ(SCALL(tex, 20, 0), 0);
    CHECK_EQ(SCALL(tex, 19, 1, DT + 0x250, 0, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x250), 128);
    CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x254), l0 + 64 * 32 * 4);                         /* level 1 follows level 0 in the chain */
    SCALL(tex, 20, 1);
    /* a sub-rectangle lock points at the rectangle */
    sa2v_wr32(&g_rt, DT + 0x260, 8); sa2v_wr32(&g_rt, DT + 0x264, 4); sa2v_wr32(&g_rt, DT + 0x268, 16); sa2v_wr32(&g_rt, DT + 0x26C, 12);
    CHECK_EQ(SCALL(tex, 19, 0, DT + 0x250, DT + 0x260, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x254), l0 + 4 * 256 + 8 * 4);
    SCALL(tex, 20, 0);
    sa2v_wr32(&g_rt, DT + 0x268, 100); CHECK_EQ(SCALL(tex, 19, 0, DT + 0x250, DT + 0x260, 0), 0x8876086Cu);   /* rect outside */
    /* surfaces */
    CHECK_EQ(SCALL(tex, 18, 0, DT + 0x270), 0); uint32_t sf = sa2v_rd32(&g_rt, DT + 0x270);
    CHECK_EQ(SCALL(tex, 18, 0, DT + 0x274), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x274), sf);                    /* the same surface */
    CHECK_EQ(SCALL(sf, 1), 4);                                                         /* texture refs: 1 + two GetSurfaceLevel + AddRef */
    CHECK_EQ(SCALL(sf, 2), 3); SCALL(sf, 2); SCALL(sf, 2);
    CHECK_EQ(SCALL(sf, 12, DT + 0x280), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x280 + 24), 64);
    CHECK_EQ(SCALL(sf, 13, DT + 0x250, 0, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x254), l0);                    /* surface lock = level lock */
    CHECK_EQ(SCALL(tex, 19, 0, DT + 0x290, 0, 0), 0x8876086Cu);                        /* level already locked */
    SCALL(sf, 14);
    CHECK_EQ(SCALL(sf, 11, 0, DT + 0x298), 0);                                         /* GetContainer */
    SCALL(tex, 2);                                                                     /* GetContainer's reference */
    CHECK_EQ(SCALL(tex, 2), 0); CHECK(sa2v_d3d9_res(&g_d3, tex) == NULL);              /* destroyed: texture + its surface */
    /* DXT texture sizes */
    CHECK_EQ(SCALL(dev, S_CreateTexture, 16, 16, 1, 0, 0x35545844u, 1, DT + 0x2A0, 0), 0);
    uint32_t dxt = sa2v_rd32(&g_rt, DT + 0x2A0);
    SCALL(dxt, 19, 0, DT + 0x250, 0, 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x250), 64);                             /* 4 blocks * 16 */
    SCALL(dxt, 20, 0); SCALL(dxt, 2);
    /* shader + declaration */
    uint32_t n = put_shader(DT + 0x400, 0);
    CHECK_EQ(SCALL(dev, S_CreateVS, DT + 0x400, DT + 0x2B0), 0); uint32_t vs = sa2v_rd32(&g_rt, DT + 0x2B0);
    CHECK_EQ(SCALL(vs, 4, 0, DT + 0x2B4), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x2B4), n);
    sa2v_wr32(&g_rt, DT + 0x2B8, n); CHECK_EQ(SCALL(vs, 4, DT + 0x3000, DT + 0x2B8), 0); CHECK_EQ(memcmp(g_mem + DT + 0x400, g_mem + DT + 0x3000, n), 0);
    sa2v_wr32(&g_rt, DT + 0x500, 0xFFFE0300u); sa2v_wr32(&g_rt, DT + 0x504, 0x12345678u);                       /* no end token */
    sa2v_fill(&g_rt, DT + 0x504, 0x11, 0x4000);
    put_decl(DT + 0x600);
    CHECK_EQ(SCALL(dev, S_CreateDecl, DT + 0x600, DT + 0x2C0), 0); uint32_t decl = sa2v_rd32(&g_rt, DT + 0x2C0);
    CHECK_EQ(SCALL(decl, 4, 0, DT + 0x2C4), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x2C4), 3);
    /* binding holds a reference: Release of a bound resource does not free it */
    CHECK_EQ(SCALL(dev, S_SetVS, vs), 0); CHECK_EQ(SCALL(vs, 2), 1); CHECK(sa2v_d3d9_res(&g_d3, vs)->live);
    CHECK_EQ(SCALL(dev, S_SetVS, 0), 0); CHECK(sa2v_d3d9_res(&g_d3, vs) == NULL);
    /* a stale or foreign object passed to a Set* is refused, not trusted */
    CHECK_EQ(SCALL(dev, S_SetTexture, 0, vb), 0x8876086Cu);
    CHECK_EQ(SCALL(dev, S_SetTexture, 0, 0x1234), 0x8876086Cu);
    CHECK_EQ(SCALL(dev, S_SetStream, 0, decl, 0, 24), 0x8876086Cu);
    /* object slot reuse after destroy */
    uint32_t old = tex; CHECK_EQ(SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x2D0, 0), 0);
    uint32_t t2 = sa2v_rd32(&g_rt, DT + 0x2D0); CHECK(sa2v_d3d9_res(&g_d3, t2) != NULL); (void)old;
    SCALL(t2, 2); SCALL(decl, 2); SCALL(vb, 2);
    CHECK_EQ(g_d3.stats.created[SA2V_T_VB], 1u);
    /* many objects: more than the old 128-object pool */
    uint32_t ids[300];
    for (int i = 0; i < 300; i++) { CHECK_EQ(SCALL(dev, S_CreateTexture, 4, 4, 1, 0, 21, 1, DT + 0x2E0, 0), 0); ids[i] = sa2v_rd32(&g_rt, DT + 0x2E0); }
    int live = 0; for (int i = 0; i < 300; i++) live += sa2v_d3d9_res(&g_d3, ids[i]) && sa2v_d3d9_res(&g_d3, ids[i])->live;
    CHECK_EQ(live, 300);
    for (int i = 0; i < 300; i++) SCALL(ids[i], 2);
    CHECK_EQ(g_trap_hits, 0);
    SCALL(dev, 2);
}

static void test_d3d9_state(void) {
    printf("d3d9: state shadow, redundant sets, dirty bits, constants, UP draws unbind\n");
    d3_setup(1);
    uint32_t dev = make_device();
    SCALL(dev, S_BeginScene);
    CHECK_EQ(SCALL(dev, S_BeginScene), 0x8876086Cu);                                  /* nested */
    uint32_t sets0 = g_d3.stats.sets, red0 = g_d3.stats.sets_redundant;
    SCALL(dev, S_SetRS, 27, 1); SCALL(dev, S_SetRS, 27, 1); SCALL(dev, S_SetRS, 27, 1);
    CHECK_EQ(g_d3.stats.sets - sets0, 3); CHECK_EQ(g_d3.stats.sets_redundant - red0, 2);
    CHECK_EQ(SCALL(dev, S_SetRS, 999, 1), 0x8876086Cu);
    SCALL(dev, S_GetRS, 27, DT + 0x70); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x70), 1);
    {   /* native render queue (runtime/native/sa2v_nrq.h): the per-register write generations of the constant file move exactly with CHANGED registers */
        const float v1[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        const uint32_t c0 = g_d3.cgen[0][40], c1 = g_d3.cgen[0][41], p0 = g_d3.cgen[1][40], z = g_d3.cgen[0][42];
        sa2v_d3d9_fe_set_consts_host(&g_d3, 0, 40, v1, 2);                              /* VS c40-41 change */
        CHECK_EQ(g_d3.cgen[0][40], c0 + 1); CHECK_EQ(g_d3.cgen[0][41], c1 + 1); CHECK_EQ(g_d3.cgen[1][40], p0); CHECK_EQ(g_d3.cgen[0][42], z);
        sa2v_d3d9_fe_set_consts_host(&g_d3, 0, 40, v1, 2);                              /* identical: no bump */
        CHECK_EQ(g_d3.cgen[0][40], c0 + 1); CHECK_EQ(g_d3.cgen[0][41], c1 + 1);
        sa2v_d3d9_fe_set_consts_host(&g_d3, 0, 41, v1, 1);                              /* c41 back to {1,2,3,4}: only c41 moves */
        CHECK_EQ(g_d3.cgen[0][40], c0 + 1); CHECK_EQ(g_d3.cgen[0][41], c1 + 2);
        sa2v_d3d9_fe_set_consts_host(&g_d3, 1, 40, v1, 1);                              /* PS c40 is another file */
        CHECK_EQ(g_d3.cgen[1][40], p0 + 1); CHECK_EQ(g_d3.cgen[0][40], c0 + 1);
        const float zero[4] = {0, 0, 0, 0}; sa2v_d3d9_set_const_f(&g_d3, 0, 41, zero, 1);   /* the other writer (d3dx) bumps too */
        CHECK_EQ(g_d3.cgen[0][41], c1 + 3);
    }
    /* resources to draw with */
    SCALL(dev, S_CreateVB, 2400, 8, 0, 0, DT + 0x200, 0); uint32_t vb = sa2v_rd32(&g_rt, DT + 0x200);
    SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x220, 0); uint32_t tex = sa2v_rd32(&g_rt, DT + 0x220);
    put_shader(DT + 0x400, 0); SCALL(dev, S_CreateVS, DT + 0x400, DT + 0x2B0); SCALL(dev, S_CreatePS, DT + 0x400, DT + 0x2B4);
    uint32_t vs = sa2v_rd32(&g_rt, DT + 0x2B0), ps = sa2v_rd32(&g_rt, DT + 0x2B4);
    put_decl(DT + 0x600); SCALL(dev, S_CreateDecl, DT + 0x600, DT + 0x2C0); uint32_t decl = sa2v_rd32(&g_rt, DT + 0x2C0);
    SCALL(dev, S_SetDecl, decl); SCALL(dev, S_SetVS, vs); SCALL(dev, S_SetPS, ps);
    SCALL(dev, S_SetStream, 0, vb, 0, 24); SCALL(dev, S_SetTexture, 0, tex); SCALL(dev, S_SetSS, 0, 6, 2);
    float m[8]; for (int i = 0; i < 8; i++) m[i] = (float)i; sa2v_wr(&g_rt, DT + 0x700, m, 32);
    SCALL(dev, S_SetVSF, 4, DT + 0x700, 2);
    CHECK_EQ(SCALL(dev, S_SetVSF, 250, DT + 0x700, 8), 0x8876086Cu);                  /* past c255 */
    CHECK_EQ(SCALL(dev, S_SetPSF, 223, DT + 0x700, 2), 0x8876086Cu);                  /* ps_3_0 has 224 */
    SCALL(dev, S_DrawPrim, 4, 0, 100);
    CHECK_EQ(g_nsnap, 1u);
    CHECK((g_snap[0].dirty & (SA2V_DIRTY_VS | SA2V_DIRTY_PS | SA2V_DIRTY_DECL | SA2V_DIRTY_STREAMS | SA2V_DIRTY_TEXTURES | SA2V_DIRTY_RS | SA2V_DIRTY_VSF)) != 0);
    CHECK_EQ(g_snap[0].vsf_dirty0 & 0x30u, 0x30u); CHECK_EQ(g_snap[0].prim, 4); CHECK_EQ(g_snap[0].count, 100);
    CHECK(g_snap[0].vs && g_snap[0].ps && g_snap[0].tex0 && g_snap[0].vb);
    /* second draw: nothing changed -> nothing dirty; one constant register changed -> one bit */
    SCALL(dev, S_DrawPrim, 4, 100, 100);
    CHECK_EQ(g_snap[1].dirty, 0u); CHECK_EQ(g_snap[1].vsf_dirty0, 0u);
    SCALL(dev, S_SetVSF, 4, DT + 0x700, 2); SCALL(dev, S_SetRS, 27, 1); SCALL(dev, S_SetTexture, 0, tex);
    SCALL(dev, S_DrawPrim, 4, 0, 10); CHECK_EQ(g_snap[2].dirty, 0u);
    m[0] = 9.0f; sa2v_wr(&g_rt, DT + 0x700, m, 4);
    SCALL(dev, S_SetVSF, 4, DT + 0x700, 2); SCALL(dev, S_DrawPrim, 4, 0, 10);
    CHECK_EQ(g_snap[3].dirty, (uint32_t)SA2V_DIRTY_VSF); CHECK_EQ(g_snap[3].vsf_dirty0, 0x10u);
    SCALL(dev, S_SetRS, 22, 2); SCALL(dev, S_SetTexture, 1, tex); SCALL(dev, S_DrawPrim, 4, 0, 10);
    CHECK_EQ(g_snap[4].dirty, (uint32_t)(SA2V_DIRTY_RS | SA2V_DIRTY_TEXTURES)); CHECK_EQ(g_snap[4].tex_dirty, 2u);
    /* vertex constants read back */
    CHECK_EQ(SCALL(dev, 95, 4, DT + 0x800, 1), 0); { float r; memcpy(&r, g_mem + DT + 0x800, 4); CHECK(r == 9.0f); }
    /* DrawPrimitiveUP: vertex bytes counted, stream 0 unbound afterwards */
    sa2v_fill(&g_rt, DT + 0x900, 0x55, 24 * 6);
    CHECK_EQ(SCALL(dev, S_DrawUP, 5, 4, DT + 0x900, 24), 0);
    CHECK_EQ(g_nsnap, 6u); CHECK_EQ(g_snap[5].up, 1);
    CHECK_EQ(SCALL(dev, S_GetStream, 0, DT + 0x30, DT + 0x34, DT + 0x38), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30), 0);
    SCALL(dev, S_DrawPrim, 4, 0, 1); CHECK_EQ(g_snap[6].stream_dirty & 1u, 1u);
    CHECK_EQ(SCALL(dev, S_DrawUP, 5, 4, 0, 24), 0x8876086Cu);
    /* clear, viewport/scissor, RT switch */
    CHECK_EQ(SCALL(dev, S_Clear, 0, 0, 3, 0xFF000000u, 0x3F800000u, 0), 0); CHECK_EQ(g_be_clear, 1u);
    sa2v_fill(&g_rt, DT + 0xA00, 0, 24); sa2v_wr32(&g_rt, DT + 0xA08, 100); sa2v_wr32(&g_rt, DT + 0xA0C, 50); sa2v_wr32(&g_rt, DT + 0xA14, 0x3F800000u);
    CHECK_EQ(SCALL(dev, S_SetViewport, DT + 0xA00), 0); SCALL(dev, S_GetViewport, DT + 0xB00); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB08), 100);
    SCALL(dev, S_CreateTexture, 32, 32, 1, 1, 22, 0, DT + 0x230, 0); uint32_t rtt = sa2v_rd32(&g_rt, DT + 0x230);
    SCALL(rtt, 18, 0, DT + 0x234); uint32_t rts = sa2v_rd32(&g_rt, DT + 0x234);
    /* a scissor rect smaller than the target, then a new render target: D3D9 resets the viewport (MSDN) and the scissor
     * rect to the full size of the new target (SA2's shadow-mask pass relies on it: 2026-10-27, City Escape rail "copy") */
    sa2v_wr32(&g_rt, DT + 0xA20, 0); sa2v_wr32(&g_rt, DT + 0xA24, 0); sa2v_wr32(&g_rt, DT + 0xA28, 10); sa2v_wr32(&g_rt, DT + 0xA2C, 20);
    CHECK_EQ(SCALL(dev, 75, DT + 0xA20), 0); SCALL(dev, 76, DT + 0xB20); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB28), 10);
    CHECK_EQ(SCALL(dev, S_SetRT, 0, rts), 0); SCALL(rts, 2);
    SCALL(dev, S_GetViewport, DT + 0xB00); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB00), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB08), 32); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB0C), 32);
    CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB14), 0x3F800000u);
    SCALL(dev, 76, DT + 0xB20); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB28), 32); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB2C), 32);
    CHECK_EQ(SCALL(dev, S_SetRT, 0, rts), 0);                                          /* the same target again: no reset */
    SCALL(dev, S_SetViewport, DT + 0xA00); CHECK_EQ(SCALL(dev, S_SetRT, 0, rts), 0); SCALL(dev, S_GetViewport, DT + 0xB00); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0xB08), 100);
    CHECK_EQ(SCALL(dev, S_SetRT, 0, 0), 0x8876086Cu);
    SCALL(dev, S_GetRT, 0, DT + 0x58); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x58), rts); SCALL(rts, 2);
    SCALL(rtt, 2);                                                                     /* the device still holds the render target */
    CHECK(sa2v_d3d9_res(&g_d3, rtt)->live);
    SCALL(dev, S_EndScene); CHECK_EQ(SCALL(dev, S_EndScene), 0x8876086Cu);
    /* Reset */
    CHECK_EQ(SCALL(dev, S_Reset, DT + 0x100), 0);
    SCALL(dev, 2);
    CHECK_EQ(g_trap_hits, 0);
}

static void test_d3d9_stream(void) {
    printf("d3d9: scripted frame through the recording backend, re-parsed\n");
    d3_setup(1);
    free(g_recbuf); g_recbuf = malloc(1u << 22);
    g_recmem.buf = g_recbuf; g_recmem.cap = 1u << 22; g_recmem.len = 0;
    sa2v_rec_init(&g_rec, sa2v_rec_mem_sink, &g_recmem);
    sa2v_gfx_backend be = sa2v_rec_backend(&g_rec, &g_d3);
    sa2v_d3d9_set_backend(&g_d3, &be);
    uint32_t dev = make_device();
    put_shader(DT + 0x400, 1); SCALL(dev, S_CreateVS, DT + 0x400, DT + 0x2B0); SCALL(dev, S_CreatePS, DT + 0x400, DT + 0x2B4);
    uint32_t vs = sa2v_rd32(&g_rt, DT + 0x2B0), ps = sa2v_rd32(&g_rt, DT + 0x2B4);
    put_decl(DT + 0x600); SCALL(dev, S_CreateDecl, DT + 0x600, DT + 0x2C0); uint32_t decl = sa2v_rd32(&g_rt, DT + 0x2C0);
    SCALL(dev, S_CreateVB, 2400, 8, 0, 0, DT + 0x200, 0); uint32_t vb = sa2v_rd32(&g_rt, DT + 0x200);
    SCALL(vb, 11, 0, 2400, DT + 0x204, 0); sa2v_fill(&g_rt, sa2v_rd32(&g_rt, DT + 0x204), 0x7B, 2400); SCALL(vb, 12);
    SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x220, 0); uint32_t tex = sa2v_rd32(&g_rt, DT + 0x220);
    SCALL(tex, 19, 0, DT + 0x250, 0, 0); sa2v_fill(&g_rt, sa2v_rd32(&g_rt, DT + 0x254), 0x40, 8 * 8 * 4); SCALL(tex, 20, 0);
    for (int f = 0; f < 3; f++) {
        SCALL(dev, S_BeginScene);
        SCALL(dev, S_Clear, 0, 0, 7, 0xFF000000u, 0x3F800000u, 0);
        SCALL(dev, S_SetDecl, decl); SCALL(dev, S_SetVS, vs); SCALL(dev, S_SetPS, ps); SCALL(dev, S_SetStream, 0, vb, 0, 24); SCALL(dev, S_SetTexture, 0, tex);
        SCALL(dev, S_SetRS, 27, (uint32_t)(f & 1)); SCALL(dev, S_SetSS, 0, 5, 2);
        float c[4] = {1, 2, 3, (float)f}; sa2v_wr(&g_rt, DT + 0x700, c, 16);
        SCALL(dev, S_SetVSF, 0, DT + 0x700, 1); SCALL(dev, S_SetPSF, 1, DT + 0x700, 1);
        SCALL(dev, S_DrawPrim, 5, 0, 10);
        sa2v_fill(&g_rt, DT + 0x900, 0x33, 24 * 6); SCALL(dev, S_DrawUP, 5, 4, DT + 0x900, 24);
        SCALL(dev, S_EndScene);
        CHECK_EQ(SCALL(dev, S_Present, 0, 0, 0, 0), 0);
    }
    uint32_t td = 0xFFFFFFFFu;
    (void)td;
    CHECK_EQ(g_trap_hits, 0);
    SCALL(dev, 2);
    sa2v_rec_end(&g_rec);
    CHECK(!g_rec.failed); CHECK(g_recmem.len > 2000);
    stream_stats s = read_stream(g_recbuf, g_recmem.len);
    CHECK_EQ(s.bad, 0u); CHECK_EQ(s.frames, 3u); CHECK_EQ(s.ends, 1u); CHECK(s.calls > 40);
    CHECK_EQ(s.by_slot[SA2V_T_DEVICE][S_DrawPrim], 3u); CHECK_EQ(s.by_slot[SA2V_T_DEVICE][S_DrawUP], 3u); CHECK_EQ(s.by_slot[SA2V_T_DEVICE][S_Present], 3u);
    CHECK_EQ(s.by_slot[SA2V_T_VB][12], 1u); CHECK_EQ(s.by_slot[SA2V_T_TEXTURE][20], 1u); CHECK_EQ(s.unlocks_with_locked, 2u);
    CHECK_EQ(s.by_slot[SA2V_T_D3D9][16], 1u);
    FILE *f = fopen("build/d3d9_scripted_frame.sa2s", "wb");
    if (f) { fwrite(g_recbuf, 1, g_recmem.len, f); fclose(f); }
    free(g_recbuf); g_recbuf = NULL;
}

static void test_d3d9_d3dx(void) {
    printf("d3d9: d3dx9_42 imports: CreateTexture, DDS/TGA/BMP decode, mips, CTAB constant table\n");
    d3_setup(1);
    g_d3.cfg.keep_stores = 1;            /* the decode checks read the bytes back through LockRect */
    uint32_t dev = make_device();
    /* D3DXCreateTexture */
    CHECK_EQ(CALL(DX, "D3DXCreateTexture", dev, 16, 8, 0xFFFFFFFFu, 0, 21, 1, DT + 0x20), 0);
    uint32_t t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(SCALL(t, 13), 5);                                     /* 16x8 -> 5 levels */
    SCALL(t, 2);
    CALL(DX, "D3DXCreateTexture", 0x1234, 16, 8, 1, 0, 21, 1, DT + 0x20); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "drifted")); clear_trap();
    /* DDS A8R8G8B8 4x4 with 3 mip levels (84 bytes of data) */
    uint32_t n = put_dds(DT + 0x1000, 4, 4, 3, 0, 84, 0);
    CHECK_EQ(load_tex(dev, DT + 0x1000, n, DT + 0x20, DT + 0x30, 0xFFFFFFFFu, 0xFFFFFFFFu), 0);
    t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(SCALL(t, 13), 3);
    CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30), 4); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30 + 16), 21); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30 + 24), 4);   /* info: w, fmt, DDS=4 */
    SCALL(t, 19, 0, DT + 0x250, 0, 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x250), 16);
    CHECK_EQ(g_mem[sa2v_rd32(&g_rt, DT + 0x254) + 5], 5); SCALL(t, 20, 0);
    SCALL(t, 19, 2, DT + 0x250, 0, 0); CHECK_EQ(g_mem[sa2v_rd32(&g_rt, DT + 0x254)], 80); SCALL(t, 20, 2);                    /* level 2 = bytes 80..83 */
    CHECK(g_be_update >= 3); SCALL(t, 2);
    /* DDS with one level and default mips: the chain is built by box filtering (32-bit) */
    uint32_t n2 = put_dds(DT + 0x1000, 2, 2, 1, 0, 16, 0);
    sa2v_wr(&g_rt, DT + 0x1000 + 128, (uint8_t[]){100, 100, 100, 255, 200, 200, 200, 255, 0, 0, 0, 255, 100, 100, 100, 255}, 16);
    CHECK_EQ(load_tex(dev, DT + 0x1000, n2, DT + 0x20, 0, 0xFFFFFFFFu, 0xFFFFFFFFu), 0);
    t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(SCALL(t, 13), 2);
    SCALL(t, 19, 1, DT + 0x250, 0, 0); CHECK_EQ(g_mem[sa2v_rd32(&g_rt, DT + 0x254)], 100); SCALL(t, 20, 1); SCALL(t, 2);   /* (100+200+0+100)/4 */
    /* DXT5 8x8, one level: block formats copy; the missing mip levels ARE generated now (decode, box filter, re-encode: sa2v_dxtmip.c, commit 9099978d
     * 2026-11-13), so nothing is counted header-only any more (the old expectation was 'block-format mips are not generated, counted') */
    uint32_t n3 = put_dds(DT + 0x1000, 8, 8, 1, 0x35545844u, 64, 7);
    unsigned ho = g_d3.stats.d3dx_header_only;
    CHECK_EQ(load_tex(dev, DT + 0x1000, n3, DT + 0x20, 0, 0xFFFFFFFFu, 0xFFFFFFFFu), 0);
    t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(g_d3.stats.d3dx_header_only, ho); CHECK_EQ(SCALL(t, 13), 4);   /* 8,4,2,1 */
    SCALL(t, 19, 0, DT + 0x250, 0, 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x250), 32); CHECK_EQ(g_mem[sa2v_rd32(&g_rt, DT + 0x254)], 7); SCALL(t, 20, 0); SCALL(t, 2);
    /* BMP 2x2 24bpp, bottom-up: rows (B,G,R): bottom row first */
    uint8_t bmp[70] = {0}; memcpy(bmp, "BM", 2); bmp[2] = 70; bmp[10] = 54; bmp[14] = 40; bmp[18] = 2; bmp[22] = 2; bmp[26] = 1; bmp[28] = 24;
    uint8_t px[16] = {1, 2, 3, 4, 5, 6, 0, 0,   10, 20, 30, 40, 50, 60, 0, 0};   /* bottom row (1,2,3)(4,5,6) then top row */
    memcpy(bmp + 54, px, 16); sa2v_wr(&g_rt, DT + 0x1000, bmp, 70);
    CHECK_EQ(load_tex(dev, DT + 0x1000, 70, DT + 0x20, DT + 0x30, 0xFFFFFFFFu, 1), 0);
    t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30 + 16), 22);                          /* X8R8G8B8 */
    SCALL(t, 19, 0, DT + 0x250, 0, 0); { uint8_t *q = g_mem + sa2v_rd32(&g_rt, DT + 0x254);
        CHECK_EQ(q[0], 10); CHECK_EQ(q[1], 20); CHECK_EQ(q[2], 30); CHECK_EQ(q[3], 255); CHECK_EQ(q[8], 1); CHECK_EQ(q[10], 3); }   /* top row first */
    SCALL(t, 20, 0); SCALL(t, 2);
    /* TGA 2x1 32bpp with alpha, top-left origin */
    uint8_t tga[18 + 8] = {0}; tga[2] = 2; tga[12] = 2; tga[14] = 1; tga[16] = 32; tga[17] = 0x28;
    uint8_t tp[8] = {9, 8, 7, 128, 1, 2, 3, 255}; memcpy(tga + 18, tp, 8); sa2v_wr(&g_rt, DT + 0x1000, tga, 26);
    CHECK_EQ(load_tex(dev, DT + 0x1000, 26, DT + 0x20, DT + 0x30, 0xFFFFFFFFu, 1), 0);
    t = sa2v_rd32(&g_rt, DT + 0x20); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x30 + 16), 21);
    SCALL(t, 19, 0, DT + 0x250, 0, 0); { uint8_t *q = g_mem + sa2v_rd32(&g_rt, DT + 0x254); CHECK_EQ(q[0], 9); CHECK_EQ(q[3], 128); CHECK_EQ(q[4], 1); CHECK_EQ(q[7], 255); }
    SCALL(t, 20, 0); SCALL(t, 2);
    /* TGA RLE 4x1 24bpp: run of 4 */
    uint8_t rle[18 + 5] = {0}; rle[2] = 10; rle[12] = 4; rle[14] = 1; rle[16] = 24; rle[17] = 0x20; rle[18] = 0x83; rle[19] = 5; rle[20] = 6; rle[21] = 7;
    sa2v_wr(&g_rt, DT + 0x1000, rle, 22);
    CHECK_EQ(load_tex(dev, DT + 0x1000, 22, DT + 0x20, 0, 0xFFFFFFFFu, 1), 0); t = sa2v_rd32(&g_rt, DT + 0x20);
    SCALL(t, 19, 0, DT + 0x250, 0, 0); CHECK_EQ(g_mem[sa2v_rd32(&g_rt, DT + 0x254) + 12], 5); SCALL(t, 20, 0); SCALL(t, 2);
    /* transient stores (the default): a D3DX load hands every level to the backend and frees the guest-heap copy; a
     * later lock gets a fresh store (counted as a refill unless DISCARD), freed again at UnlockRect */
    g_d3.cfg.keep_stores = 0;
    {
        unsigned fr = sa2v_d3d9_stores_freed, rl = sa2v_d3d9_store_relocks, up = g_be_update;
        uint32_t live0 = g_rt.heap.live_bytes;
        n = put_dds(DT + 0x1000, 4, 4, 3, 0, 84, 0);
        CHECK_EQ(load_tex(dev, DT + 0x1000, n, DT + 0x20, 0, 0xFFFFFFFFu, 0xFFFFFFFFu), 0); t = sa2v_rd32(&g_rt, DT + 0x20);
        sa2v_d3d_res *tr = sa2v_d3d9_res(&g_d3, t);
        CHECK(g_be_update >= up + 3); CHECK(tr && tr->store != 0);        /* queued: a D3DXFilterTexture may still need it */
        CHECK_EQ(SCALL(dev, 17, 0, 0, 0, 0), 0);                          /* Present frees the queue */
        CHECK_EQ(sa2v_d3d9_stores_freed, fr + 1); CHECK(tr->store == 0 && tr->store_dropped);
        CHECK(g_rt.heap.live_bytes - live0 < 84);                         /* no store left (the object itself may hold a little) */
        CHECK_EQ(SCALL(t, 19, 0, DT + 0x250, 0, 0), 0); CHECK_EQ(sa2v_d3d9_store_relocks, rl + 1); CHECK(tr->store != 0);
        g_mem[sa2v_rd32(&g_rt, DT + 0x254)] = 200;                          /* level 0 written through the lock */
        CHECK_EQ(SCALL(t, 20, 0), 0); CHECK(tr->store != 0);
        up = g_be_update;
        CHECK_EQ(CALL(DX, "D3DXFilterTexture", t, 0, 0, 0xFFFFFFFFu), 0); CHECK_EQ(sa2v_d3d9_store_relocks, rl + 1);   /* mips from the queued store */
        CHECK(g_be_update >= up + 2); CHECK_EQ(tr->store, 0); CHECK_EQ(sa2v_d3d9_stores_freed, fr + 2);           /* freed right after */
        CHECK_EQ(SCALL(t, 19, 1, DT + 0x250, 0, 0x2000), 0); CHECK_EQ(sa2v_d3d9_store_relocks, rl + 1);   /* DISCARD: no old bytes wanted */
        SCALL(t, 20, 1);
        for (int k = 0; k < (int)SA2V_D3D9_PEND; k++) {                    /* pushed out of the queue by later textures */
            CHECK_EQ(load_tex(dev, DT + 0x1000, n, DT + 0x24, 0, 0xFFFFFFFFu, 0xFFFFFFFFu), 0); SCALL(sa2v_rd32(&g_rt, DT + 0x24), 2);
        }
        CHECK_EQ(tr->store, 0);
        CHECK_EQ(CALL(DX, "D3DXFilterTexture", t, 0, 0, 0xFFFFFFFFu), 0); CHECK_EQ(sa2v_d3d9_store_relocks, rl + 2);   /* nothing to filter from */
        CHECK_EQ(tr->store, 0); SCALL(t, 2);
    }
    /* a texture relocked every frame (Black Market shop text) keeps its store after SA2V_D3D9_STICKY relocks: no 1 MB
     * alloc + zero per LockRect, and the game finds its last bytes again (through a level surface, as the shop does) */
    {
        CHECK_EQ(SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x2F0, 0), 0); t = sa2v_rd32(&g_rt, DT + 0x2F0);
        sa2v_d3d_res *tr = sa2v_d3d9_res(&g_d3, t);
        CHECK_EQ(SCALL(t, 18, 0, DT + 0x2F4), 0); uint32_t sf = sa2v_rd32(&g_rt, DT + 0x2F4);   /* GetSurfaceLevel */
        unsigned st = sa2v_d3d9_sticky_stores, up = g_be_update;
        for (unsigned f = 0; f < SA2V_D3D9_STICKY + 3u; f++) {
            CHECK_EQ(SCALL(sf, 13, DT + 0x250, 0, 0), 0);                    /* surface LockRect */
            uint8_t *q = g_mem + sa2v_rd32(&g_rt, DT + 0x254);
            if (f > SA2V_D3D9_STICKY) CHECK_EQ(q[5], (uint8_t)(f - 1u));     /* last frame's bytes are there */
            q[5] = (uint8_t)f;
            CHECK_EQ(SCALL(sf, 14), 0);                                       /* surface UnlockRect */
            CHECK_EQ(SCALL(dev, 17, 0, 0, 0, 0), 0);                          /* Present */
            CHECK_EQ(tr->store != 0, f >= SA2V_D3D9_STICKY);                  /* freed at Present until it is sticky */
        }
        CHECK_EQ(sa2v_d3d9_sticky_stores, st + 1); CHECK_EQ(tr->relocks, SA2V_D3D9_STICKY);
        CHECK_EQ(g_be_update, up + SA2V_D3D9_STICKY + 3u);                    /* every unlock still uploads */
        SCALL(sf, 2); SCALL(t, 2);
    }
    /* Hot full ARGB level writes: duplicate suppression is shared by texture
     * and surface locks, but partial writes, D3DX and resets invalidate it. */
    {
        CHECK_EQ(SCALL(dev, S_CreateTexture, 128, 128, 1, 0, 21, 1, DT + 0x2F0, 0), 0);
        t = sa2v_rd32(&g_rt, DT + 0x2F0);
        sa2v_d3d_res *tr = sa2v_d3d9_res(&g_d3, t);
        CHECK_EQ(SCALL(t, 18, 0, DT + 0x2F4), 0);
        uint32_t sf = sa2v_rd32(&g_rt, DT + 0x2F4);
        for (unsigned f = 0; f <= SA2V_D3D9_STICKY; f++) {
            CHECK_EQ(SCALL(sf, 13, DT + 0x250, 0, 0), 0);
            memset(g_mem + sa2v_rd32(&g_rt, DT + 0x254), 0x35, 65536);
            CHECK_EQ(SCALL(sf, 14), 0); SCALL(dev, 17, 0, 0, 0, 0);
        }
        CHECK(tr->store && tr->upload_cache.valid);
        unsigned up = g_be_update, skipped = g_d3.stats.uploads_skipped;
        CHECK_EQ(SCALL(t, 19, 0, DT + 0x250, 0, 0), 0);
        CHECK_EQ(SCALL(t, 20, 0), 0); CHECK_EQ(g_be_update, up);
        CHECK_EQ(g_d3.stats.uploads_skipped, skipped + 1);
        const uint32_t offsets[] = {0, 4, 8, 12, 16383, 65535};
        for (unsigned k = 0; k < sizeof offsets / sizeof offsets[0]; k++) {
            SCALL(sf, 13, DT + 0x250, 0, 0);
            g_mem[sa2v_rd32(&g_rt, DT + 0x254) + offsets[k]] ^= 0x80;
            SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
            SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, up);
        }
        SCALL(sf, 13, DT + 0x250, 0, 0x10); SCALL(sf, 14); /* READONLY */
        CHECK(tr->upload_cache.valid); CHECK_EQ(g_be_update, up);
        int32_t rect[4] = {3, 2, 11, 9}; sa2v_wr(&g_rt, DT + 0x280, rect, sizeof rect);
        SCALL(sf, 13, DT + 0x250, DT + 0x280, 0); SCALL(sf, 14);
        CHECK(!tr->upload_cache.valid); CHECK_EQ(g_be_update, ++up);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
        sa2v_com_obj *to = sa2v_com_lookup(&g_com, t);
        sa2v_d3d9_level_uploaded(&g_d3, to, 0, 0, 1);
        CHECK(!tr->upload_cache.valid); CHECK_EQ(g_be_update, ++up);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
        SCALL(dev, S_Reset, 0); CHECK(!tr->upload_cache.valid);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
        g_d3.cfg.no_upload_dedup = 1;
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14);
        CHECK(!tr->upload_cache.valid); CHECK_EQ(g_be_update, ++up);
        g_d3.cfg.no_upload_dedup = 0;
        uint64_t hashed = g_d3.stats.upload_hash_bytes;
        for (unsigned f = 0; f < 300; f++) {
            SCALL(sf, 13, DT + 0x250, 0, 0);
            g_mem[sa2v_rd32(&g_rt, DT + 0x254) + 4u * (f % 7u)] = (uint8_t)(f + 1u);
            SCALL(sf, 14); CHECK_EQ(g_be_update, ++up); /* never skip changed bytes, including backoff */
        }
        /* backoff: a texture changing every frame is fingerprinted 4 times, then rests 60, 120, 240 uploads */
        CHECK(g_d3.stats.upload_hash_bytes - hashed <= 13u * 65536u);
        unsigned waited = 0;
        for (; waited < 300; waited++) {
            unsigned before = g_be_update;
            SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14);
            if (g_be_update == before) break;          /* recovers once the animation stops (after the back-off) */
        }
        CHECK(waited < 245u);
        up = g_be_update;
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, up);
        /* a GPU-side write (D3DXLoadSurfaceFromSurface destination) forgets the fingerprint: the same bytes upload again */
        sa2v_d3d9_upload_forget(&g_d3, sf);
        CHECK(!tr->upload_cache.valid);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, up);
        /* single-word changes anywhere are always caught (bijective rounds), also in the last bytes and other lanes */
        for (unsigned k = 0; k < 64; k++) {
            uint32_t off = (k * 4099u * 4u) % 65536u;
            if (k == 63) off = 65532u;
            SCALL(sf, 13, DT + 0x250, 0, 0);
            g_mem[sa2v_rd32(&g_rt, DT + 0x254) + off + (k & 3u)] += 1u;
            SCALL(sf, 14); CHECK_EQ(g_be_update, ++up);
            SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_update, up);
        }
        SCALL(sf, 2); SCALL(t, 2);
        /* structured two-word changes in one lane (bits a and b flipped in words i and i + 4 / i + 64) never collide */
        uint8_t fb[4096]; uint32_t base[4], h2[4]; unsigned coll = 0;
        for (unsigned i = 0; i < sizeof fb; i++) fb[i] = (uint8_t)(i * 2654435761u >> 13);
        sa2v_upload_fingerprint(fb, sizeof fb, base);
        const unsigned pos[3][2] = {{0, 4}, {1000, 1004}, {960, 1020}};
        for (unsigned q = 0; q < 3; q++)
            for (unsigned ba = 0; ba < 32; ba++)
                for (unsigned bb = 0; bb < 32; bb++) {
                    uint32_t *w0 = (uint32_t *)(void *)fb + pos[q][0], *w1 = (uint32_t *)(void *)fb + pos[q][1];
                    *w0 ^= 1u << ba; *w1 ^= 1u << bb;
                    sa2v_upload_fingerprint(fb, sizeof fb, h2); coll += !memcmp(base, h2, sizeof h2);
                    *w0 ^= 1u << ba; *w1 ^= 1u << bb;
                }
        CHECK_EQ(coll, 0);
    }
    /* Lending (zero-copy to the GXM thread): a sticky whole ARGB level is lent (neither copied nor fingerprinted); the next
     * writable lock and the store's release wait for the backend first; READONLY locks do not wait; partial writes copy. */
    {
        sa2v_gfx_backend lb = counting_backend(); lb.resource_update_borrowed = be_lend; lb.upload_wait = be_wait;
        sa2v_d3d9_set_backend(&g_d3, &lb);
        CHECK_EQ(SCALL(dev, S_CreateTexture, 128, 128, 1, 0, 21, 1, DT + 0x2F0, 0), 0);
        t = sa2v_rd32(&g_rt, DT + 0x2F0);
        sa2v_d3d_res *tr = sa2v_d3d9_res(&g_d3, t);
        CHECK_EQ(SCALL(t, 18, 0, DT + 0x2F4), 0);
        uint32_t sf = sa2v_rd32(&g_rt, DT + 0x2F4);
        for (unsigned f = 0; f <= SA2V_D3D9_STICKY; f++) {
            CHECK_EQ(SCALL(sf, 13, DT + 0x250, 0, 0), 0);
            memset(g_mem + sa2v_rd32(&g_rt, DT + 0x254), 0x47, 65536);
            CHECK_EQ(SCALL(sf, 14), 0); SCALL(dev, 17, 0, 0, 0, 0);
        }
        CHECK(tr->store && tr->relocks >= SA2V_D3D9_STICKY);
        unsigned lent = g_be_lent, up = g_be_update, waits = g_be_waits; uint64_t hashed = g_d3.stats.upload_hash_bytes;
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14);
        CHECK_EQ(g_be_lent, lent + 1); CHECK_EQ(g_be_update, up); CHECK_EQ(tr->upload_ticket, g_lent_ticket);
        CHECK(g_lent_data == g_mem + tr->store); CHECK(g_d3.stats.upload_hash_bytes == hashed);
        CHECK_EQ(g_be_waits, waits + 1); waits = g_be_waits;                     /* (the warm-up's last unlock was lent already) */
        SCALL(sf, 13, DT + 0x250, 0, 0x10); SCALL(sf, 14);                        /* READONLY: no wait, no upload */
        CHECK_EQ(g_be_waits, waits); CHECK_EQ(g_be_lent, lent + 1); CHECK_EQ(g_be_update, up);
        uint32_t tk = tr->upload_ticket;
        CHECK_EQ(SCALL(t, 19, 0, DT + 0x250, 0, 0), 0);                            /* writable lock (texture route) waits first */
        CHECK_EQ(g_be_waits, waits + 1); CHECK_EQ(g_waited_ticket, tk); CHECK_EQ(tr->upload_ticket, 0);
        CHECK_EQ(SCALL(t, 20, 0), 0); CHECK_EQ(g_be_lent, lent + 2);
        int32_t rect[4] = {3, 2, 11, 9}; sa2v_wr(&g_rt, DT + 0x280, rect, sizeof rect);
        SCALL(sf, 13, DT + 0x250, DT + 0x280, 0); SCALL(sf, 14);                  /* partial: waits, then copies */
        CHECK_EQ(g_be_waits, waits + 2); CHECK_EQ(g_be_update, up + 1); CHECK_EQ(g_be_lent, lent + 2); CHECK_EQ(tr->upload_ticket, 0);
        g_d3.cfg.dedup_borrowed = 1;                                              /* upload_dedup=2: fingerprint lent ones too */
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_lent, lent + 3);
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_lent, lent + 3); CHECK_EQ(g_be_update, up + 1);
        CHECK(g_d3.stats.upload_hash_bytes == hashed + 2u * 65536u);
        g_d3.cfg.dedup_borrowed = 0; g_d3.cfg.no_upload_borrow = 1;               /* upload_borrow=0: copies */
        SCALL(sf, 13, DT + 0x250, 0, 0); g_mem[sa2v_rd32(&g_rt, DT + 0x254) + 5] ^= 1; SCALL(sf, 14);
        CHECK_EQ(g_be_update, up + 2); CHECK_EQ(g_be_lent, lent + 3);
        g_d3.cfg.no_upload_borrow = 0;
        SCALL(sf, 13, DT + 0x250, 0, 0); SCALL(sf, 14); CHECK_EQ(g_be_lent, lent + 4); CHECK(tr->upload_ticket != 0);
        waits = g_be_waits; tk = tr->upload_ticket;
        SCALL(sf, 2); SCALL(t, 2);                                                /* release frees the store: waits first */
        CHECK_EQ(g_be_waits, waits + 1); CHECK_EQ(g_waited_ticket, tk);
        sa2v_gfx_backend cb = counting_backend(); sa2v_d3d9_set_backend(&g_d3, &cb);
    }
    g_d3.cfg.keep_stores = 1;
    /* unsupported things trap by name instead of guessing */
    uint8_t jpg[32] = {0xFF, 0xD8, 0xFF, 0xE0}; sa2v_wr(&g_rt, DT + 0x1000, jpg, 32);
    load_tex(dev, DT + 0x1000, 32, DT + 0x20, 0, 0xFFFFFFFFu, 1); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "JPEG")); clear_trap();
    n = put_dds(DT + 0x1000, 4, 4, 1, 0, 64, 0);
    CALL(DX, "D3DXCreateTextureFromFileInMemoryEx", dev, DT + 0x1000, n, 8, 8, 1, 0, 0xFFFFFFFFu, 1, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 0, 0, DT + 0x20);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "scaling")); clear_trap();
    CALL(DX, "D3DXCreateTextureFromFileInMemoryEx", dev, DT + 0x1000, n, 0xFFFFFFFFu, 0xFFFFFFFFu, 1, 0, 23, 1, 0xFFFFFFFFu, 0xFFFFFFFFu, 0, 0, 0, DT + 0x20);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "converting")); clear_trap();
    /* Dynamic-Huffman PNG exercises the short-code lookup table and its bit ordering. The 64x32 RGBA pattern is
     * generated from j=(x*13+y*7)%16, then checked in the decoder's BGRA output order. */
    {
        extern int sa2v_png_decode(const uint8_t *, uint32_t, uint8_t *, uint32_t);
        static const uint8_t dynamic_png[] = {
            0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
            0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x20,0x08,0x06,0x00,0x00,0x00,0xA2,0x9D,0x7E,
            0x84,0x00,0x00,0x00,0xD9,0x49,0x44,0x41,0x54,0x78,0xDA,0xED,0x98,0x2B,0x0A,0x02,
            0x51,0x00,0x45,0x6F,0xB1,0x28,0x62,0x11,0x41,0x83,0x20,0x06,0x0D,0x5A,0x44,0x98,
            0x62,0x19,0x83,0x45,0x34,0x0B,0x46,0x8B,0x69,0x9A,0xC1,0x2A,0xF6,0xE9,0x62,0x35,
            0xB8,0x01,0x37,0xE0,0x86,0x9C,0xF1,0xFF,0xD7,0x07,0x3E,0x78,0x5B,0x90,0x7B,0x17,
            0x70,0xC2,0x2D,0x87,0xCB,0x01,0x80,0xF7,0xDA,0x0F,0xE3,0x59,0x23,0x38,0x0E,0xCB,
            0xBD,0x4B,0x33,0x5B,0xBB,0xA7,0x13,0xA9,0xD7,0xA6,0xB3,0x88,0x42,0x6F,0x7A,0x18,
            0x57,0x07,0x67,0x3F,0xEF,0xDD,0x0A,0xC9,0xDC,0x73,0xDB,0x5D,0xED,0x96,0xAD,0xF9,
            0x7E,0x52,0x1F,0x9D,0xFA,0xC5,0xF6,0xB5,0x92,0x29,0x3D,0xFE,0x9E,0xA7,0x1C,0xED,
            0xF0,0x60,0x1C,0xED,0xF2,0x60,0x1C,0xED,0xF2,0x60,0x1C,0xED,0xF2,0x60,0x1C,0xED,
            0xF2,0xA0,0xB5,0xFF,0x8F,0x07,0xAB,0xFD,0x2D,0x0F,0x56,0xFB,0x5B,0x1E,0xAC,0xF6,
            0xB7,0x3C,0x58,0xED,0x6F,0x79,0x50,0xDF,0xE0,0x2F,0x0F,0xE6,0x1B,0x6C,0x78,0x30,
            0xDF,0x60,0xC3,0x83,0xF9,0x06,0x1B,0x1E,0xCC,0x37,0xD8,0xF0,0x50,0x0F,0x50,0x0F,
            0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,
            0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0x50,0x0F,0xA0,0x13,
            0xE1,0x07,0x91,0x92,0x88,0xD3,0x2C,0x37,0xCD,0x3D,0x00,0x00,0x00,0x00,0x49,0x45,
            0x4E,0x44,0xAE,0x42,0x60,0x82,
        };
        uint8_t decoded[64 * 32 * 4], expected[64 * 32 * 4];
        CHECK_EQ(sa2v_png_decode(dynamic_png, sizeof dynamic_png, decoded, sizeof decoded), 0);
        for (unsigned y = 0; y < 32; y++) for (unsigned x = 0; x < 64; x++) {
            const unsigned j = (x * 13 + y * 7) % 16, o = (y * 64 + x) * 4;
            expected[o + 0] = (uint8_t)((j * 11) & 255); expected[o + 1] = (uint8_t)((j * 5) & 255);
            expected[o + 2] = (uint8_t)(j * 13); expected[o + 3] = (uint8_t)(255 - j);
        }
        CHECK(memcmp(decoded, expected, sizeof expected) == 0);
        /* lazy PNG textures (sa2v_d3dx_lazy_png, menu stutter 2026-11-12): created without a decode, decoded at the first bind with the
         * same bytes as the eager texture; one that is never used is dropped with its texture */
        {
            extern int sa2v_d3dx_lazy_png; extern unsigned sa2v_d3dx_lazy_live, sa2v_d3dx_lazy_realised;
            uint32_t pitch, rows, bytes;
            sa2v_wr(&g_rt, DT + 0x1000, dynamic_png, sizeof dynamic_png);
            CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x20, 0, 0xFFFFFFFFu, 1), 0);
            const uint32_t te = sa2v_rd32(&g_rt, DT + 0x20);
            uint8_t eager[64 * 32 * 4];
            const uint8_t *pe = sa2v_d3d9_level_ptr(&g_d3, sa2v_d3d9_obj(&g_d3, te), 0, 0, &pitch, &rows, &bytes, NULL);
            CHECK(pe != NULL); CHECK_EQ(bytes, sizeof eager);
            if (pe && bytes == sizeof eager) memcpy(eager, pe, sizeof eager);
            CHECK(memcmp(eager, expected, sizeof expected) == 0);
            const unsigned dec0 = g_d3.stats.d3dx_decoded, live0 = sa2v_d3dx_lazy_live, real0 = sa2v_d3dx_lazy_realised;
            sa2v_d3dx_lazy_png = 1;
            CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x24, 0, 0xFFFFFFFFu, 1), 0);
            CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x28, 0, 0xFFFFFFFFu, 1), 0);
            sa2v_d3dx_lazy_png = 0;
            const uint32_t tl = sa2v_rd32(&g_rt, DT + 0x24), tn = sa2v_rd32(&g_rt, DT + 0x28);
            CHECK_EQ(sa2v_d3dx_lazy_live, live0 + 2); CHECK_EQ(g_d3.stats.d3dx_decoded, dec0);            /* nothing decoded yet */
            SCALL(tl, 17, 0, DT + 0x230); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 24), 64); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 28), 32);   /* real size */
            CHECK(sa2v_d3d9_fe_tex_id(&g_d3, tl) > 0);                                                   /* the first bind decodes it */
            CHECK_EQ(sa2v_d3dx_lazy_live, live0 + 1); CHECK_EQ(sa2v_d3dx_lazy_realised, real0 + 1); CHECK_EQ(g_d3.stats.d3dx_decoded, dec0 + 1);
            const uint8_t *pl = sa2v_d3d9_level_ptr(&g_d3, sa2v_d3d9_obj(&g_d3, tl), 0, 0, &pitch, &rows, &bytes, NULL);
            CHECK(pl != NULL && bytes == sizeof eager && memcmp(pl, eager, sizeof eager) == 0);
            CHECK(sa2v_d3d9_fe_tex_id(&g_d3, tl) > 0); CHECK_EQ(sa2v_d3dx_lazy_realised, real0 + 1);     /* a second bind does nothing more */
            SCALL(tn, 2); CHECK_EQ(sa2v_d3dx_lazy_live, live0);                                          /* never used: dropped at release */
            SCALL(tl, 2); SCALL(te, 2);
            /* resident PNG pixels (sa2v_d3dx_png_cache, 2026-11-12): the second create of the same file copies the kept pixels: no
             * decode, the same bytes as an eager texture; another file is not served from them; after the drop it decodes again */
            {
                extern int sa2v_d3dx_png_cache; extern unsigned sa2v_d3dx_pngcache_hits, sa2v_d3dx_pngcache_fills; void sa2v_d3dx_pngcache_drop(void);
                const unsigned h0 = sa2v_d3dx_pngcache_hits, f0 = sa2v_d3dx_pngcache_fills;
                sa2v_d3dx_png_cache = 1;
                CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x24, 0, 0xFFFFFFFFu, 1), 0);
                CHECK_EQ(sa2v_d3dx_pngcache_fills, f0 + 1); CHECK_EQ(sa2v_d3dx_pngcache_hits, h0);
                CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x28, 0, 0xFFFFFFFFu, 1), 0);
                CHECK_EQ(sa2v_d3dx_pngcache_fills, f0 + 1); CHECK_EQ(sa2v_d3dx_pngcache_hits, h0 + 1);
                const uint32_t ta = sa2v_rd32(&g_rt, DT + 0x24), tb = sa2v_rd32(&g_rt, DT + 0x28);
                const uint8_t *pa = sa2v_d3d9_level_ptr(&g_d3, sa2v_d3d9_obj(&g_d3, ta), 0, 0, &pitch, &rows, &bytes, NULL);
                CHECK(pa != NULL && bytes == sizeof eager && memcmp(pa, eager, sizeof eager) == 0);
                const uint8_t *pb = sa2v_d3d9_level_ptr(&g_d3, sa2v_d3d9_obj(&g_d3, tb), 0, 0, &pitch, &rows, &bytes, NULL);
                CHECK(pb != NULL && bytes == sizeof eager && memcmp(pb, eager, sizeof eager) == 0);
                SCALL(ta, 2); SCALL(tb, 2);
                sa2v_d3dx_pngcache_drop();
                CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x24, 0, 0xFFFFFFFFu, 1), 0);
                CHECK_EQ(sa2v_d3dx_pngcache_fills, f0 + 2); CHECK_EQ(sa2v_d3dx_pngcache_hits, h0 + 1);     /* decoded again after the drop */
                sa2v_d3dx_png_cache = 0;
                CHECK_EQ(load_tex(dev, DT + 0x1000, sizeof dynamic_png, DT + 0x28, 0, 0xFFFFFFFFu, 1), 0);
                CHECK_EQ(sa2v_d3dx_pngcache_hits, h0 + 1);                                                  /* flag off: the cache is not consulted */
                SCALL(sa2v_rd32(&g_rt, DT + 0x24), 2); SCALL(sa2v_rd32(&g_rt, DT + 0x28), 2);
                sa2v_d3dx_pngcache_drop();
            }
        }
    }
    /* PNG: header only (IHDR 3x5 RGBA), a texture of the right size */
    uint8_t png[40] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 3, 0, 0, 0, 5, 8, 6, 0, 0, 0};
    sa2v_wr(&g_rt, DT + 0x1000, png, 40); unsigned hon = g_d3.stats.d3dx_header_only;
    CHECK_EQ(load_tex(dev, DT + 0x1000, 40, DT + 0x20, 0, 0xFFFFFFFFu, 1), 0); t = sa2v_rd32(&g_rt, DT + 0x20);
    SCALL(t, 17, 0, DT + 0x230); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 24), 3); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230 + 28), 5); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x230), 21);
    CHECK_EQ(g_d3.stats.d3dx_header_only, hon + 1); SCALL(t, 2);
    /* CTAB */
    put_shader(DT + 0x400, 1);
    CHECK_EQ(CALL(DX, "D3DXGetShaderConstantTable", DT + 0x400, DT + 0x40), 0); uint32_t ct = sa2v_rd32(&g_rt, DT + 0x40); CHECK(ct != 0);
    put_str(DT + 0x1100, "gColor");
    uint32_t h = SCALL(ct, 9, 0, DT + 0x1100); CHECK(h != 0);
    put_str(DT + 0x1100, "nope"); CHECK_EQ(SCALL(ct, 9, 0, DT + 0x1100), 0);
    sa2v_wr32(&g_rt, DT + 0x50, 4);
    CHECK_EQ(SCALL(ct, 6, h, DT + 0x1200, DT + 0x50), 0);
    CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x1200 + 8), 8); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x1200 + 12), 1); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x1200 + 4), 2);
    CHECK(!strcmp((char *)g_mem + sa2v_rd32(&g_rt, DT + 0x1200), "gColor")); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x50), 1);
    float v4[4] = {0.5f, 1.5f, 2.5f, 3.5f}; sa2v_wr(&g_rt, DT + 0x1300, v4, 16);
    CHECK_EQ(SCALL(ct, 19, dev, h, DT + 0x1300), 0);
    CHECK_EQ(SCALL(dev, 95, 8, DT + 0x1400, 1), 0); { float r[4]; memcpy(r, g_mem + DT + 0x1400, 16); CHECK(r[0] == 0.5f && r[3] == 3.5f); }
    float mat[16]; for (int i = 0; i < 16; i++) mat[i] = (float)i; sa2v_wr(&g_rt, DT + 0x1500, mat, 64);
    put_str(DT + 0x1100, "gMat"); CHECK_EQ(SCALL(ct, 21, dev, DT + 0x1100, DT + 0x1500), 0);
    SCALL(dev, 95, 4, DT + 0x1400, 4); { float r[16]; memcpy(r, g_mem + DT + 0x1400, 64); CHECK(r[0] == 0.0f && r[1] == 4.0f && r[4] == 1.0f && r[15] == 15.0f); }   /* column major: transposed */
    SCALL(ct, 21, dev, 0x80ffffffu, DT + 0x1500); CHECK_EQ(g_trap_hits, 0);
    SCALL(ct, 12, 0, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); clear_trap();                   /* SetValue: named, not implemented */
    CHECK_EQ(SCALL(ct, 1), 2); CHECK_EQ(SCALL(ct, 2), 1); CHECK_EQ(SCALL(ct, 2), 0);
    put_shader(DT + 0x400, 0); sa2v_wr32(&g_rt, DT + 0x40, 0x77);
    CHECK_EQ(CALL(DX, "D3DXGetShaderConstantTable", DT + 0x400, DT + 0x40), 0x88760B59u); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x40), 0);   /* no CTAB */
    /* cube texture create */
    CHECK_EQ(CALL(DX, "D3DXCreateCubeTexture", dev, 8, 0, 0, 21, 1, DT + 0x60), 0); uint32_t cube = sa2v_rd32(&g_rt, DT + 0x60);
    CHECK_EQ(SCALL(cube, 13), 4); CHECK_EQ(SCALL(cube, 18, 5, 3, DT + 0x64), 0); uint32_t cs = sa2v_rd32(&g_rt, DT + 0x64);
    CHECK_EQ(SCALL(cs, 12, DT + 0x70), 0); CHECK_EQ(sa2v_rd32(&g_rt, DT + 0x70 + 24), 1);
    SCALL(cs, 2); SCALL(cube, 2);
    CHECK_EQ(g_trap_hits, 0);
    SCALL(dev, 2);
}

static void test_d3d9_misc(void) {
    printf("d3d9: coverage, object limits, image parser corner cases\n");
    d3_setup(1);
    /* the three needed-before-title d3dx imports and Direct3DCreate9 are now bound */
    const char *names[][2] = {{D9, "Direct3DCreate9"}, {DX, "D3DXCreateTexture"}, {DX, "D3DXCreateTextureFromFileInMemoryEx"}, {DX, "D3DXGetShaderConstantTable"}};
    for (unsigned i = 0; i < 4; i++) { int s = sa2v_find_import(names[i][0], names[i][1]); CHECK(s >= 0 && sa2v_imports[s].fn != NULL); }
    /* COM types: this plus Steam (5) + audio + input stay under the 32-type limit */
    CHECK(g_com.ntypes <= SA2V_COM_TYPES); CHECK_EQ(SA2V_COM_TYPES, 32u); CHECK(SA2V_COM_MAX_OBJ >= 4096u);
    /* image parser */
    sa2v_image im; uint8_t junk[64]; memset(junk, 0x41, sizeof junk);
    CHECK(sa2v_image_parse(junk, 64, &im) != NULL);
    CHECK(sa2v_image_parse(junk, 8, &im) != NULL);
    /* formats */
    CHECK_EQ(sa2v_fmt_pitch(0x31545844u, 9), 24); CHECK_EQ(sa2v_fmt_rows(0x31545844u, 9), 3); CHECK_EQ(sa2v_fmt_bpp(21), 4); CHECK_EQ(sa2v_fmt_bpp(0xDEAD), 0);
    CHECK_EQ(sa2v_chain_bytes(4, 4, 21, 3), 64 + 16 + 4); CHECK_EQ(sa2v_chain_offset(4, 4, 21, 2), 80); CHECK_EQ(sa2v_full_chain(64, 32), 7);
    /* null backend as the default */
    sa2v_gfx_null_counts = (sa2v_gfx_null_stats){0};
    d3_setup(0); CHECK_EQ(sa2v_d3d9_attach(&g_d3, &g_com, NULL), 0);
    uint32_t dev = make_device(); SCALL(dev, S_BeginScene); SCALL(dev, S_DrawPrim, 4, 0, 1); SCALL(dev, S_EndScene); SCALL(dev, S_Present, 0, 0, 0, 0);
    CHECK_EQ(sa2v_gfx_null_counts.begin, 1u); CHECK_EQ(sa2v_gfx_null_counts.draw, 1u); CHECK_EQ(sa2v_gfx_null_counts.present, 1u); CHECK_EQ(sa2v_gfx_null_counts.device_create, 1u);
    SCALL(dev, 2);
}


/* run.cfg speed switches of the front end (2026-10-23): level-surface cache and deferred release */
static uint32_t ucall(uint32_t obj, unsigned slot, unsigned n, const uint32_t *args) {   /* a device method through the unlocked dispatcher */
    uint32_t vt = sa2v_rd32(&g_rt, obj), target = sa2v_rd32(&g_rt, vt + 4 * slot);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 8u;
    sa2v_wr32(&g_rt, esp, 0xBEEF0003u); sa2v_wr32(&g_rt, esp + 4, obj);
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 8 + 4 * i, args[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_EAX, 0x11223344u);
    uint32_t r = sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target);
    uint32_t eax = sa2v_state_get(g_state, SA2V_OFF_EAX);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return r == 0xBEEF0003u ? eax : 0xFFFFFFFFu;               /* 0xFFFFFFFF: refused (would take the locked path) */
}
#define UCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; ucall(obj, slot, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
static void test_d3d9_switches(void) {
    printf("d3d9: level-surface cache (same objects as the scan), deferred release (same destroys, later), unlocked binds\n");
    d3_setup(1);
    uint32_t dev = make_device();
    /* ---- level cache: every answer equals the scan's, through texture destroys and slot reuse */
    enum { NT = 96 };
    uint32_t tx[NT];
#define MKTEX(cube) ((cube) ? SCALL(dev, S_CreateCube, 16, 0, 0, 21, 1, DT + 0x2E0, 0) : SCALL(dev, S_CreateTexture, 16, 16, 0, 0, 21, 1, DT + 0x2E0, 0))
    for (int i = 0; i < NT; i++) { CHECK_EQ(MKTEX(i % 8 == 7), 0); tx[i] = sa2v_rd32(&g_rt, DT + 0x2E0); }
    uint32_t lcg = 12345u, mism = 0, h0 = g_d3.stats.lvl_cache_hits;
    for (int it = 0; it < 4000; it++) {
        lcg = lcg * 1103515245u + 12345u; int i = (int)((lcg >> 8) % NT); uint32_t lv = (lcg >> 20) % 4u, face = (lcg >> 24) % 6u;
        int cube = i % 8 == 7;
        uint32_t got[2];
        for (int c = 0; c < 2; c++) {
            sa2v_d3d9_lvl_cache = c;
            if (cube) CHECK_EQ(SCALL(tx[i], 18, face, lv % 3u, DT + 0x300 + 4 * c), 0);
            else CHECK_EQ(SCALL(tx[i], 18, lv, DT + 0x300 + 4 * c), 0);
            got[c] = sa2v_rd32(&g_rt, DT + 0x300 + 4 * c);
        }
        mism += got[0] != got[1] || !got[0];
        SCALL(got[0], 2); SCALL(got[1], 2);                                  /* the two references GetSurfaceLevel added */
        if (it % 50 == 49) {                                                  /* destroy one, create another (slot reuse) */
            CHECK_EQ(SCALL(tx[i], 2), 0); CHECK(sa2v_d3d9_res(&g_d3, tx[i]) == NULL);
            CHECK_EQ(MKTEX(cube), 0); tx[i] = sa2v_rd32(&g_rt, DT + 0x2E0);
        }
    }
    sa2v_d3d9_lvl_cache = 0;
    CHECK_EQ(mism, 0u); CHECK(g_d3.stats.lvl_cache_hits - h0 > 2000u);
    printf("  level cache: 4000 lookups equal to the scan, %u cache hits\n", g_d3.stats.lvl_cache_hits - h0);
    for (int i = 0; i < NT; i++) SCALL(tx[i], 2);
    /* ---- deferred release: the destroy happens at the next drain, not in the bind */
    sa2v_d3d9_defer_release = 1;
    SCALL(dev, S_BeginScene);
    SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x220, 0); uint32_t tex = sa2v_rd32(&g_rt, DT + 0x220);
    CHECK_EQ(SCALL(dev, S_SetTexture, 0, tex), 0); CHECK_EQ(SCALL(tex, 2), 1);           /* bound: still alive */
    unsigned d0 = g_be_destroy;
    CHECK_EQ(SCALL(dev, S_SetTexture, 0, 0), 0);
    CHECK(sa2v_d3d9_res(&g_d3, tex) != NULL); CHECK_EQ(g_be_destroy, d0); CHECK_EQ(g_d3.nzq, 1u);   /* queued, not destroyed */
    SCALL(dev, S_EndScene);                                                               /* a drain point */
    CHECK(sa2v_d3d9_res(&g_d3, tex) == NULL); CHECK_EQ(g_be_destroy, d0 + 1); CHECK_EQ(g_d3.nzq, 0u);
    /* bound again (stale pointer) before the drain: survives it; the next unbind queues it again */
    SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x220, 0); tex = sa2v_rd32(&g_rt, DT + 0x220);
    SCALL(dev, S_SetTexture, 0, tex); SCALL(tex, 2); SCALL(dev, S_SetTexture, 0, 0); d0 = g_be_destroy;
    CHECK_EQ(SCALL(dev, S_SetTexture, 1, tex), 0);
    SCALL(dev, S_Present, 0, 0, 0, 0); CHECK(sa2v_d3d9_res(&g_d3, tex) != NULL); CHECK_EQ(g_be_destroy, d0);
    SCALL(dev, S_SetTexture, 1, 0); CHECK(sa2v_d3d9_res(&g_d3, tex) != NULL);
    SCALL(dev, S_BeginScene); CHECK(sa2v_d3d9_res(&g_d3, tex) == NULL); CHECK_EQ(g_be_destroy, d0 + 1);
    /* the UP draw's stream-0 unbind and the other binds defer too; creation drains first */
    SCALL(dev, S_CreateVB, 960, 8, 0, 0, DT + 0x200, 0); uint32_t vb = sa2v_rd32(&g_rt, DT + 0x200);
    put_shader(DT + 0x400, 0); SCALL(dev, S_CreateVS, DT + 0x400, DT + 0x2B0); SCALL(dev, S_CreatePS, DT + 0x400, DT + 0x2B4);
    uint32_t vs = sa2v_rd32(&g_rt, DT + 0x2B0), ps = sa2v_rd32(&g_rt, DT + 0x2B4);
    put_decl(DT + 0x600); SCALL(dev, S_CreateDecl, DT + 0x600, DT + 0x2C0); uint32_t decl = sa2v_rd32(&g_rt, DT + 0x2C0);
    SCALL(dev, S_CreateIB, 600, 8, 101, 0, DT + 0x210, 0); uint32_t ib = sa2v_rd32(&g_rt, DT + 0x210);
    SCALL(dev, S_SetStream, 0, vb, 0, 24); SCALL(dev, S_SetVS, vs); SCALL(dev, S_SetPS, ps); SCALL(dev, S_SetDecl, decl); SCALL(dev, S_SetIndices, ib);
    SCALL(vb, 2); SCALL(vs, 2); SCALL(ps, 2); SCALL(decl, 2); SCALL(ib, 2);
    d0 = g_be_destroy;
    sa2v_fill(&g_rt, DT + 0x900, 0x55, 24 * 6);
    CHECK_EQ(SCALL(dev, S_DrawUP, 5, 4, DT + 0x900, 24), 0);                              /* unbinds stream 0 */
    SCALL(dev, S_SetVS, 0); SCALL(dev, S_SetPS, 0); SCALL(dev, S_SetDecl, 0); SCALL(dev, S_SetIndices, 0);
    CHECK_EQ(g_d3.nzq, 5u); CHECK_EQ(g_be_destroy, d0); CHECK(sa2v_d3d9_res(&g_d3, vb) != NULL);
    SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 21, 1, DT + 0x220, 0); tex = sa2v_rd32(&g_rt, DT + 0x220);
    CHECK_EQ(g_d3.nzq, 0u); CHECK_EQ(g_be_destroy, d0 + 5);
    { const uint32_t gone[] = {vb, vs, ps, decl, ib}; int bad = 0;         /* destroyed (the new texture may reuse one slot) */
      for (int k = 0; k < 5; k++) { sa2v_d3d_res *r = sa2v_d3d9_res(&g_d3, gone[k]); bad += r && gone[k] != tex; }
      CHECK_EQ(bad, 0); }
    /* own-core mode: the binds are marked for the unlocked path only with the switch on, and run there */
    sa2v_d3d9_defer_release = 0; CHECK_EQ(sa2v_d3d9_enable_unlocked_binds(&g_d3), 0);
    sa2v_d3d9_defer_release = 1; CHECK_EQ(sa2v_d3d9_enable_unlocked_binds(&g_d3), 8);
    CHECK_EQ(SCALL(dev, S_SetTexture, 0, tex), 0); SCALL(tex, 2);                         /* resolves the slot (locked path) */
    d0 = g_be_destroy;
    CHECK_EQ(UCALL(dev, S_SetTexture, 0, 0), 0);                                          /* ran unlocked (UCALL: 0xFFFFFFFF if refused) */
    CHECK(sa2v_d3d9_res(&g_d3, tex) != NULL); CHECK_EQ(g_be_destroy, d0);                 /* no destroy without the lock */
    SCALL(dev, S_EndScene); CHECK(sa2v_d3d9_res(&g_d3, tex) == NULL); CHECK_EQ(g_be_destroy, d0 + 1);
    sa2v_d3d9_defer_release = 0;
    CHECK_EQ(g_trap_hits, 0);
    SCALL(dev, 2);
}

/* SA2V_BENCH=1: host timings of the switches (build with -O2 and no sanitizers for numbers; see evidence/gxm-perdraw-01) */
#include <time.h>
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e9 + (double)t.tv_nsec; }
static void bench_d3d9(void) {
    d3_setup(1);
    uint32_t dev = make_device();
    enum { NB = 1400 };
    static uint32_t tx[NB];
    for (int i = 0; i < NB; i++) { SCALL(dev, S_CreateTexture, 16, 16, 0, 0, 21, 1, DT + 0x2E0, 0); tx[i] = sa2v_rd32(&g_rt, DT + 0x2E0); SCALL(tx[i], 18, 0, DT + 0x300); SCALL(sa2v_rd32(&g_rt, DT + 0x300), 2); }
    printf("bench: %u COM objects live (%d textures + their level-0 surfaces)\n", g_com.nobjs, NB);
    for (int c = 0; c < 2; c++) {
        sa2v_d3d9_lvl_cache = c;
        const int N = 200000; double t0 = now_ns();
        for (int k = 0; k < N; k++) { uint32_t t = tx[(k * 7) % NB]; SCALL(t, 18, 0, DT + 0x300); SCALL(sa2v_rd32(&g_rt, DT + 0x300), 2); }
        double ns = (now_ns() - t0) / N;
        printf("bench: GetSurfaceLevel+Release, lvl_cache=%d: %.1f ns per pair\n", c, ns);
    }
    sa2v_d3d9_lvl_cache = 0;
    for (int c = 0; c < 2; c++) {
        sa2v_d3d9_defer_release = c;
        const int N = 400000; double t0 = now_ns();
        for (int k = 0; k < N; k++) SCALL(dev, S_SetTexture, 0, tx[k & 63]);
        double ns = (now_ns() - t0) / N;
        printf("bench: SetTexture (changing), defer_release=%d: %.1f ns per call\n", c, ns);
    }
    sa2v_d3d9_defer_release = 0;
    SCALL(dev, S_SetTexture, 0, 0);
}

/* sa2v_hud.c: which 2D sprites move where (left/right sideways; top-left up, bottom-left down, top-right up + right) */
int sa2v_hud_gameplay(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture);
int sa2v_hud_gameplay_draw(uint32_t mode, uint16_t state, int16_t level, uint32_t title_texture, uint32_t stride, uint32_t bytes, float z);
const void *sa2v_hud_adjust(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame, void *scratch, uint32_t scratch_bytes);
int sa2v_hud_row_candidate_state(const void *v, uint32_t stride, uint32_t bytes, uint16_t state);
const void *sa2v_hud_adjust_state(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, uint32_t frame, uint16_t state, void *scratch, uint32_t scratch_bytes);
static void hud_quad(float *q, float u0, float v0, float u1, float v1, float z) {
    const float uv[4][2] = {{u0, v0}, {u0, v1}, {u1, v0}, {u1, v1}};
    memset(q, 0, 4 * 24);
    for (int i = 0; i < 4; i++) { q[6 * i] = uv[i][0] * z; q[6 * i + 1] = uv[i][1] * z; q[6 * i + 2] = z; }
}
static int hud_moved_z(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, uint32_t frame, float u0, float v0, float u1, float v1, float z, float *du, float *dv) {
    static float q[24], out[24];
    hud_quad(q, u0, v0, u1, v1, z);
    const float *r = sa2v_hud_adjust(st, g, q, sizeof q, frame, out, sizeof out);
    *du = r[0] / r[2] - u0; *dv = r[1] / r[2] - v0;     /* screen u = x/z of the output (the pickup icon's z is nudged) */
    return r != q;
}
static int hud_moved(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, uint32_t frame, float u0, float v0, float u1, float v1, float *du, float *dv) {
    return hud_moved_z(st, g, frame, u0, v0, u1, v1, -1.1f, du, dv);
}
/* stride-16 quad (x y z colour, no texcoord): the square drawn with each pickup icon */
static int hud16_moved(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, uint32_t frame, float u0, float v0, float u1, float v1, float z, float *du, float *dv) {
    static float q[16], out[16];
    const float uv[4][2] = {{u0, v0}, {u0, v1}, {u1, v0}, {u1, v1}};
    sa2v_gfx_draw g16 = *g; g16.stride = 16;
    memset(q, 0, sizeof q);
    for (int i = 0; i < 4; i++) { q[4 * i] = uv[i][0] * z; q[4 * i + 1] = uv[i][1] * z; q[4 * i + 2] = z; }
    const float *r = sa2v_hud_adjust(st, &g16, q, sizeof q, frame, out, sizeof out);
    *du = r[0] / r[2] - u0; *dv = r[1] / r[2] - v0;
    return r != q;
}
const void *sa2v_hud_chao(const sa2v_gfx_state *st, const sa2v_gfx_draw *d, const void *v, uint32_t bytes, int32_t area, uint16_t state, void *scratch, uint32_t scratch_bytes);
static int hud_chao_moved(const sa2v_gfx_state *st, const sa2v_gfx_draw *g, int area, float u0, float v0, float u1, float v1, float z, float *du, float *dv) {
    float q[24], out[24];
    hud_quad(q, u0, v0, u1, v1, z);
    const float *r = sa2v_hud_chao(st, g, q, sizeof q, area, 16u, out, sizeof out);
    if (r == q) return 0;
    *du = r[0] / r[2] - u0; *dv = r[1] / r[2] - v0;
    return 1;
}
static void test_d3d9_hud(void) {
    const unsigned c0 = g_checks;
    static sa2v_gfx_state st; memset(&st, 0, sizeof st);
    st.vsf[104][3] = 1.0f / 1.3235f;                       /* 960x544: E = 103.5 u */
    sa2v_gfx_draw g; memset(&g, 0, sizeof g); g.up = 1; g.stride = 24; g.prim = 5; g.vertices = 4;
    sa2v_gfx_draw g3 = g; g3.stride = 32;                   /* any non-2D draw marks the frame as 3D */
    static float big[64];
    float du, dv;
    /* The caller gates this transform to stage play/pause. On an eligible
     * transition frame the 2D HUD may be submitted before the first 3D draw. */
    CHECK(hud_moved(&st, &g, 1, -33, 35, 95, 51, &du, &dv));
    sa2v_hud_adjust(&st, &g3, big, sizeof big, 2, NULL, 0);
    CHECK(hud_moved(&st, &g, 2, -33, 35, 95, 51, &du, &dv));            /* score (top-left) */
    CHECK(fabsf(du + 51) < 0.01f && fabsf(dv + 23.8f) < 0.01f);
    CHECK(hud_moved(&st, &g, 2, 20, 418, 52, 450, &du, &dv));           /* life counter (bottom-left) */
    CHECK(fabsf(du + 54.5f) < 0.01f && fabsf(dv - 17.6f) < 0.01f);
    CHECK(hud_moved(&st, &g, 2, 641, 47, 673, 79, &du, &dv));           /* action prompt (top-right) */
    CHECK(fabsf(du - 48) < 0.01f && fabsf(dv + 34) < 0.01f);
    CHECK(hud_moved(&st, &g, 2, 600, 400, 640, 440, &du, &dv));         /* bottom-right collector: sideways and down with lives */
    CHECK(fabsf(du - 33.4f) < 0.01f && fabsf(dv - 25.5f) < 0.01f);
    CHECK(!hud_moved(&st, &g, 2, 10, 220, 60, 260, &du, &dv));          /* middle-band panels/gauges stay attached */
    CHECK(!hud_moved(&st, &g, 2, 560, 220, 590, 260, &du, &dv));
    /* mech gauge: lifted by SA2V_MECH_GAUGE_LIFT = 10 v, no corner move (Jast 2026-11-12/13: the old +18 pushed it into the Chaos Drive row; the lift
     * of 26 put it under the subtitle band; sa2v_hud.c). The expected dv was +18 before cef9e033 / the 11-13 lift rework. */
    CHECK(hud_moved_z(&st, &g, 2, 240, 420, 399, 440, -1.0f, &du, &dv)); /* H1 mech gauge sits above the Chaos Drive row */
    CHECK(fabsf(du) < 0.01f && fabsf(dv + 10.0f) < 0.01f);
    CHECK(hud_moved_z(&st, &g, 2, 250, 421, 330, 439, -1.0f, &du, &dv)); /* the depleted fill moves with its border */
    CHECK(fabsf(du) < 0.01f && fabsf(dv + 10.0f) < 0.01f);
    CHECK(!hud_moved_z(&st, &g, 2, 240, 390, 399, 410, -1.0f, &du, &dv)); /* same shape above the gauge band is untouched */
    /* Timed-stage digits straddle the old right_min=520 boundary: keep one baseline. */
    CHECK(hud_moved(&st, &g, 2, 460, 47, 492, 79, &du, &dv));
    CHECK(fabsf(du - 48) < 0.01f && fabsf(dv + 34) < 0.01f);
    CHECK(hud_moved(&st, &g, 2, 525, 47, 557, 79, &du, &dv));
    CHECK(fabsf(du - 48) < 0.01f && fabsf(dv + 34) < 0.01f);
    CHECK(!hud_moved(&st, &g, 2, 68, 220, 74, 350, &du, &dv));       /* results-panel side rail: stays attached */
    CHECK(!hud_moved(&st, &g, 2, 566, 220, 572, 350, &du, &dv));
    CHECK(!hud_moved(&st, &g, 2, 96, 100, 108, 112, &du, &dv));     /* results top-left corner cap */
    CHECK(!hud_moved(&st, &g, 2, 532, 100, 544, 112, &du, &dv));   /* results top-right corner cap */
    CHECK(!hud_moved(&st, &g, 2, 96, 340, 108, 352, &du, &dv));    /* results bottom-left corner cap */
    CHECK(!hud_moved(&st, &g, 2, 532, 340, 544, 352, &du, &dv));  /* results bottom-right corner cap */
    CHECK(sa2v_hud_gameplay(5, 16, 13, 0) && sa2v_hud_gameplay(5, 17, 13, 0));
    CHECK(!sa2v_hud_gameplay(5, 16, 90, 0));
    CHECK(!sa2v_hud_gameplay(5, 16, 13, 0x04001000u)); /* live title-card snapshot: never reposition its strip */
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 24, 96, -1.1f)); /* real HUD before title snapshot release */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 24, 96, -1.001f)); /* title-card spike strip */
    /* Issue L / 27 (2026-11-19): in states 1..6 under a live card ONLY the -1.1 HUD-depth quads are admitted, so the mech gauge / radar can be held back */
    CHECK(sa2v_hud_gameplay_draw(5, 1, 13, 0x04001000u, 24, 96, -1.1f));   /* card animation before play: admitted to be held back */
    CHECK(!sa2v_hud_gameplay_draw(5, 1, 13, 0x04001000u, 24, 96, -1.001f) && !sa2v_hud_gameplay_draw(5, 1, 13, 0x04001000u, 24, 96, -1.0f));   /* the card's own tiles are not
    CHECK(sa2v_hud_gameplay(5, 7, 13, 0));                                  /* LoadFinished: HUD shown, card gone (frameskip) */
    CHECK(sa2v_hud_gameplay_draw(5, 7, 13, 0x04001000u, 24, 96, -1.1f));   /* LoadFinished HUD under the live card */
    CHECK(!sa2v_hud_gameplay_draw(5, 7, 13, 0x04001000u, 24, 96, -1.001f)); /* its strip tiles stay */
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 24, 96, -1.0f));    /* lives icon (z -1.0) moves with its digits */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 16, 96, -1.0f));   /* the card's opaque stride-16 quad */
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 24, 96, -2.0f));    /* Shadow's lives icon (zanki_shadow, z -2.0) */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 24, 96, -1.5f) && !sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 16, 96, -2.0f));
    CHECK(hud_moved_z(&st, &g, 2, 20, 418, 52, 450, -2.0f, &du, &dv));      /* and it moves like Sonic's */
    CHECK(fabsf(du + 54.5f) < 0.01f && fabsf(dv - 17.6f) < 0.01f);
    CHECK(!sa2v_hud_gameplay(5, 2, 13, 0));                                 /* loading states draw no HUD */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 90, 0x04001000u, 24, 96, -1.1f)); /* Chao UI */
    CHECK(!sa2v_hud_gameplay(5, 20, 13, 0) && !sa2v_hud_gameplay(8, 16, 13, 0));
    /* death and exit fades keep drawing the HUD (host traces 2026-10-27): 16 -> 9 -> 7 (fall death), 16 -> 8 (results exit) */
    CHECK(sa2v_hud_gameplay(5, 9, 13, 0) && sa2v_hud_gameplay(5, 8, 13, 0));
    CHECK(sa2v_hud_gameplay(5, 12, 13, 0) && sa2v_hud_gameplay(5, 13, 13, 0) && sa2v_hud_gameplay(5, 19, 13, 0));
    CHECK(!sa2v_hud_gameplay(5, 6, 13, 0) && !sa2v_hud_gameplay(5, 0, 13, 0));
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 16, 64, -1.099f));  /* pickup square under the live card */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 16, 64, -1.001f)); /* the card's opaque quad */
    CHECK(!sa2v_hud_gameplay_draw(5, 16, 13, 0x04001000u, 12, 64, -1.1f));
    /* the square drawn with each pickup icon: stride 16, z -1.099, moves exactly like its stride-24 icon (bottom-right) */
    CHECK(hud16_moved(&st, &g, 2, 658, 401, 704, 443, -1.099f, &du, &dv));
    CHECK(fabsf(du - 33.4f) < 0.01f && fabsf(dv - 25.5f) < 0.01f);
    CHECK(hud_moved_z(&st, &g, 2, 658, 401, 704, 443, -1.099f, &du, &dv));
    CHECK(fabsf(du - 33.4f) < 0.01f && fabsf(dv - 25.5f) < 0.01f);
    CHECK(!hud16_moved(&st, &g, 2, 200, 20, 440, 60, -1.099f, &du, &dv));   /* centred stride-16 quads stay */
    /* Card gone: every real draw then passes title_texture 0, and sa2v_hud_gameplay_draw sets hud_title_live from it. The live-card checks above
     * leave it set, and since Issue L (5a95bdb3, 2026-11-19) the title hold also collapses every HUD-depth sprite in the gauge / radar area
     * (u 250..400, v 400..446): pickup-row slots 9-10 and the lower pause icons were 'held back' by this stale state, not by the game. */
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0, 24, 96, -1.1f));   /* card gone (see above) */
    /* the whole pickup row moves as one group (user shot s_2026-10-27-154523.png: with 7 items the two left-hand icons,
     * u < right_min 520, stayed at the 4:3 place): every bottom-band -1.099 sprite right of the left HUD moves */
    for (int slot = 0; slot < 9; slot++) {
        const float u0 = 658.0f - 38.0f * (float)slot;
        CHECK(hud_moved_z(&st, &g, 2, u0, 401, u0 + 46, 443, -1.099f, &du, &dv));
        CHECK(fabsf(du - 33.4f) < 0.05f && fabsf(dv - 25.5f) < 0.05f);
        CHECK(hud16_moved(&st, &g, 2, u0, 401, u0 + 46, 443, -1.099f, &du, &dv));
        CHECK(fabsf(du - 33.4f) < 0.05f && fabsf(dv - 25.5f) < 0.05f);
    }
    sa2v_hud_adjust(&st, &g3, big, sizeof big, 2, NULL, 0);            /* (the loop ended on a square: next draw is not its icon) */
    CHECK(!hud_moved(&st, &g, 2, 430, 401, 476, 443, &du, &dv));        /* other bottom sprites (z -1.1) left of 520 stay */
    /* 10 items (user shot s_2026-10-27-163700.png: slots 6-10 stayed put with the -1.099 rule): each item = a 28x28
     * stride-16 square then its 32x32 icon; membership comes from that pairing, not from u or the exact depth */
    for (int slot = 0; slot < 10; slot++) {
        const float u0 = 690.0f - 38.0f * (float)slot, zz = slot < 5 ? -1.099f : -1.1f;
        CHECK(hud16_moved(&st, &g, 2, u0, 410, u0 + 28, 438, zz, &du, &dv));
        CHECK(fabsf(du - 33.4f) < 0.05f && fabsf(dv - 25.5f) < 0.05f);
        CHECK(hud_moved_z(&st, &g, 2, u0 + 34, 430, u0 + 66, 462, zz, &du, &dv));   /* its icon, drawn next */
        CHECK(fabsf(du - 33.4f) < 0.05f && fabsf(dv - 25.5f) < 0.05f);
    }
    {   /* Original4874F0 pause path: ten32x32 icons with no preceding squares.
         * Depth comes from input .98+slot*.001, then77F510 emits -1/inputDepth.
         * All slots must pass the frontend matrix fallback and receive one common offset. */
        float q[24], out[24];
        for (int slot = 10; slot < 20; ++slot) {
            const float input_depth = (float)(0.9800000190734863 + slot * 0.0010000000474974513);
            const float z = -1.0f / input_depth, u = 700.0f - 40.0f * (slot - 10);
            hud_quad(q, u, 408, u + 32, 440, z);
            sa2v_hud_adjust(&st, &g3, big, sizeof big, 20u + slot, NULL, 0); /* unrelated draw: no square pairing */
            CHECK(sa2v_hud_row_candidate_state(q, 24, sizeof q, 17u));
            CHECK(!sa2v_hud_row_candidate_state(q, 24, sizeof q, 16u));
            const float *r = sa2v_hud_adjust_state(&st, &g, q, sizeof q, 20u + slot, 17u, out, sizeof out);
            CHECK(r == out);
            CHECK(fabsf(r[0] / r[2] - u - 27.9f) < 0.01f);
            CHECK(fabsf(r[1] / r[2] - 408.0f - 27.3f) < 0.01f);
            CHECK(r[2] == z); /* pause icons have no backing square; preserve original depth */
        }
        const float z = -1.0f / 0.995f;
        hud_quad(q, 400, 408, 432, 440, z);
        CHECK(sa2v_hud_adjust_state(&st, &g, q, sizeof q, 50, 16u, out, sizeof out) == q);
        hud_quad(q, 400, 408, 432, 440, -1.1f); /* old rejected guess's depth is not a pause icon */
        CHECK(sa2v_hud_adjust_state(&st, &g, q, sizeof q, 51, 17u, out, sizeof out) == q);
        hud_quad(q, 400, 200, 432, 232, z); /* middle menu tile */
        CHECK(!sa2v_hud_row_candidate_state(q, 24, sizeof q, 17u));
        CHECK(sa2v_hud_adjust_state(&st, &g, q, sizeof q, 52, 17u, out, sizeof out) == q);
        hud_quad(q, 400, 408, 464, 440, z); /* a wide pause panel */
        CHECK(!sa2v_hud_row_candidate_state(q, 24, sizeof q, 17u));
        CHECK(sa2v_hud_adjust_state(&st, &g, q, sizeof q, 53, 17u, out, sizeof out) == q);
        hud_quad(q, 400, 408, 432, 440, -0.5f); /* world-quad guard */
        CHECK(!sa2v_hud_row_candidate_state(q, 24, sizeof q, 17u));
    }
    CHECK(hud_chao_moved(&st, &g, 1, 641, 47, 673, 79, -1.1f, &du, &dv));   /* Chao World: action prompt, as in a stage */
    CHECK(fabsf(du - 48) < 0.01f && fabsf(dv + 34) < 0.01f);
    CHECK(!hud_chao_moved(&st, &g, 5, 641, 47, 673, 79, -1.1f, &du, &dv));  /* race entrance menus stay */
    CHECK(!hud_chao_moved(&st, &g, 10, 641, 47, 673, 79, -1.1f, &du, &dv)); /* karate stays */
    CHECK(!hud_chao_moved(&st, &g, 1, 641, 90, 673, 120, -1.1f, &du, &dv)); /* stats panel below the prompt stays */
    CHECK(hud_chao_moved(&st, &g, 4, 396, 40, 452, 56, -1.15f, &du, &dv));  /* race: TIME */
    CHECK(fabsf(du - 176.5f) < 0.01f && fabsf(dv + 26) < 0.01f);
    CHECK(hud_chao_moved(&st, &g, 4, 481, 62, 489, 70, -1.15f, &du, &dv));  /* its colon */
    CHECK(fabsf(du - 176.5f) < 0.01f && fabsf(dv + 26) < 0.01f);
    CHECK(hud_chao_moved(&st, &g, 4, 396, 66, 452, 82, -1.15f, &du, &dv));  /* podium: TIME */
    CHECK(fabsf(du - 176.5f) < 0.01f && fabsf(dv + 52) < 0.01f);
    CHECK(!hud_chao_moved(&st, &g, 4, 396, 117, 404, 129, -1.0f, &du, &dv)); /* stamina bar stays under the name */
    CHECK(!hud_chao_moved(&st, &g, 4, 294, 55, 354, 79, -1.0f, &du, &dv));  /* the rank in the middle stays */
    CHECK(!hud_chao_moved(&st, &g, 4, 80, 60, 92, 72, -1.1f, &du, &dv));    /* the course map stays */
    CHECK(sa2v_hud_gameplay_draw(5, 16, 13, 0, 24, 96, -1.1f));   /* card gone */
    CHECK(!hud_moved(&st, &g, 2, 300, 400, 340, 440, &du, &dv));        /* a lone bottom-centre sprite (radar) stays */
    CHECK(!hud16_moved(&st, &g, 2, 200, 400, 440, 440, -1.1f, &du, &dv)); /* a wide bottom bar is no row square */
    CHECK(!hud_moved(&st, &g, 2, 300, 400, 340, 440, &du, &dv));        /* ...and the draw after it is no icon */
    {   /* the front end's matrix gate lets row quads through (sa2v_hud_row_candidate), never posters (z -0.5) */
        int sa2v_hud_row_candidate(const void *v, uint32_t stride, uint32_t bytes);
        static float rq[24];
        hud_quad(rq, 400, 410, 432, 442, -1.1f); CHECK(sa2v_hud_row_candidate(rq, 24, sizeof rq));
        hud_quad(rq, 400, 410, 432, 442, -0.5f); CHECK(!sa2v_hud_row_candidate(rq, 24, sizeof rq));
        hud_quad(rq, 400, 100, 432, 132, -1.1f); CHECK(!sa2v_hud_row_candidate(rq, 24, sizeof rq));   /* not bottom band */
        hud_quad(rq, 20, 410, 52, 442, -1.1f);   CHECK(!sa2v_hud_row_candidate(rq, 24, sizeof rq));   /* lives cluster */
    }
    {   /* the icon is pulled in front of its square: same screen place, depth (2D shader: 1 + 1/z) below the square's */
        static float q[24], out[24], q16[16], out16[16];
        hud_quad(q, 658, 401, 704, 443, -1.099f);
        const float *r = sa2v_hud_adjust(&st, &g, q, sizeof q, 2, out, sizeof out);
        sa2v_gfx_draw g16 = g; g16.stride = 16;
        for (int i = 0; i < 4; i++) { q16[4 * i] = q[6 * i]; q16[4 * i + 1] = q[6 * i + 1]; q16[4 * i + 2] = q[6 * i + 2]; q16[4 * i + 3] = 0; }
        const float *r16 = sa2v_hud_adjust(&st, &g16, q16, sizeof q16, 2, out16, sizeof out16);
        CHECK(r16[2] == -1.099f);                                        /* the square keeps the game's depth */
        CHECK(r[2] > -1.0985f && r[2] < -1.0975f);
        CHECK((1.0f + 1.0f / r[2]) < (1.0f + 1.0f / r16[2]) - 0.0005f);  /* icon nearer than the square by ~1 % */
        for (int i = 0; i < 4; i++)                                      /* and icon and square cover the same pixels */
            CHECK(fabsf(r[6 * i] / r[6 * i + 2] - r16[4 * i] / r16[4 * i + 2]) < 0.01f && fabsf(r[6 * i + 1] / r[6 * i + 2] - r16[4 * i + 1] / r16[4 * i + 2]) < 0.01f);
        hud_quad(q, 300, 250, 346, 292, -1.099f);                        /* in flight (middle band): not moved, still nudged */
        r = sa2v_hud_adjust(&st, &g, q, sizeof q, 2, out, sizeof out);
        CHECK(r != q && r[2] > -1.0985f && fabsf(r[0] / r[2] - 300.0f) < 0.01f && fabsf(r[1] / r[2] - 250.0f) < 0.01f);
        hud_quad(q, 300, 250, 346, 292, -1.1f);                          /* other middle-band sprites untouched */
        CHECK(sa2v_hud_adjust(&st, &g, q, sizeof q, 2, out, sizeof out) == q);
    }
    CHECK(!hud_moved(&st, &g, 2, 200, 20, 440, 60, &du, &dv));          /* centred (pause menu, banners): untouched */
    CHECK(!hud_moved(&st, &g, 2, -100, 0, 740, 480, &du, &dv));         /* full-screen fade */
    {   /* stage title card: 3D, then an opaque full-screen stride-16 quad (z -1.001), then the strip tiles: not HUD */
        static float w[16]; const float z = -1.001f, uv[4][2] = {{-103.5f, 0}, {-103.5f, 544}, {960, 0}, {960, 544}};
        for (int i = 0; i < 4; i++) { w[4 * i] = uv[i][0] * z; w[4 * i + 1] = uv[i][1] * z; w[4 * i + 2] = z; }
        sa2v_gfx_draw g16 = g; g16.stride = 16;
        sa2v_hud_adjust(&st, &g3, big, sizeof big, 3, NULL, 0);
        CHECK(hud_moved(&st, &g, 3, 45, 160, 77, 192, &du, &dv));        /* before the quad: tile 5 moves (old behaviour) */
        st.rs[27] = 1;                                                   /* blended (a fade): the HUD still moves */
        sa2v_hud_adjust(&st, &g16, w, sizeof w, 3, NULL, 0);
        CHECK(hud_moved(&st, &g, 3, 45, 160, 77, 192, &du, &dv));
        st.rs[27] = 0;                                                   /* opaque: the rest of the frame is 2D */
        sa2v_hud_adjust(&st, &g16, w, sizeof w, 3, NULL, 0);
        CHECK(!hud_moved_z(&st, &g, 3, 45, 160, 77, 192, -1.001f, &du, &dv));   /* the card's strip tiles (z -1.001) stay */
        CHECK(!hud_moved_z(&st, &g, 3, -33, 35, 95, 51, -1.001f, &du, &dv));
        CHECK(!hud_moved_z(&st, &g, 3, -33, 35, 95, 51, -1.05f, &du, &dv));
        /* the HUD itself still moves after a wipe: the results screen opens with one opaque white frame under the
         * HUD (host results_314.png: lives icon flashed at the 4:3 position) */
        CHECK(hud_moved(&st, &g, 3, -33, 35, 95, 51, &du, &dv));
        CHECK(hud_moved_z(&st, &g, 3, 20, 418, 52, 450, -1.0f, &du, &dv));      /* lives icon (Sonic) */
        CHECK(hud_moved_z(&st, &g, 3, 20, 418, 52, 450, -2.0f, &du, &dv));      /* lives icon (Shadow) */
        CHECK(hud16_moved(&st, &g, 3, 658, 401, 704, 443, -1.099f, &du, &dv));  /* pickup square */
        sa2v_hud_adjust(&st, &g3, big, sizeof big, 3, NULL, 0);           /* 3D drawn again after it: everything moves again */
        CHECK(hud_moved(&st, &g, 3, -33, 35, 95, 51, &du, &dv));
        CHECK(hud_moved_z(&st, &g, 3, 45, 160, 77, 192, -1.001f, &du, &dv));
        /* an opaque full-screen quad with stride 24 is a wipe too */
        static float w24[24]; hud_quad(w24, -103.5f, 0, 960, 544, -1.0f);
        sa2v_hud_adjust(&st, &g, w24, sizeof w24, 3, NULL, 0);
        CHECK(!hud_moved_z(&st, &g, 3, 45, 160, 77, 192, -1.001f, &du, &dv));
        CHECK(hud_moved(&st, &g, 3, -33, 35, 95, 51, &du, &dv));
    }
    printf("d3d9: HUD placement (hud_corners + vertical): %u checks\n", g_checks - c0);
}

/* A framebuffer copy is a rendering boundary even without a state change or
 * EndScene. The final font batch must reach the backend before snapshotting. */
static void test_d3d9_capture_order(void) {
    printf("d3d9: queued glyph draws precede surface copy (merge modes0/1/2)\n");
    for (int mode = 0; mode <= 2; ++mode) {
        d3_setup(1);
        uint32_t dev = make_device();
        CHECK_EQ(SCALL(dev, S_GetBackBuffer, 0, 0, 0, DT+0x50), 0);
        const uint32_t bb = sa2v_rd32(&g_rt, DT+0x50);
        CHECK_EQ(SCALL(dev, S_CreateTexture, 8, 8, 1, 0, 22, 1, DT+0x54, 0), 0);
        const uint32_t tex = sa2v_rd32(&g_rt, DT+0x54);
        CHECK_EQ(SCALL(tex, 18, 0, DT+0x58), 0);
        const uint32_t dst = sa2v_rd32(&g_rt, DT+0x58);
        g_capture_src = sa2v_d3d9_idx(&g_d3, bb); g_capture_dst = sa2v_d3d9_idx(&g_d3, dst);
        sa2v_gfx_backend b = counting_backend(); b.on_d3dx = be_copy_order;
        sa2v_d3d9_set_backend(&g_d3, &b);
        const float quad[24] = {0,0,1,1,0,0, 0,1,1,1,0,1, 1,0,1,1,1,0, 1,1,1,1,1,1};
        sa2v_wr(&g_rt, DT+0x1000, quad, sizeof quad);
        sa2v_d3d9_pmerge = mode;
        g_capture_tracking = 1; g_capture_triangles = g_capture_seen = g_capture_calls = 0;
        CHECK_EQ(SCALL(dev, S_DrawUP, 5, 2, DT+0x1000, 24), 0);
        CHECK_EQ(SCALL(dev, S_DrawUP, 5, 2, DT+0x1000, 24), 0);
        CHECK_EQ(g_capture_triangles, mode == 1 ? 0u : 4u);
        CHECK_EQ(CALL(DX, "D3DXLoadSurfaceFromSurface", dst,0,0,bb,0,0,0,0), 0);
        CHECK_EQ(g_capture_calls, 1u); CHECK_EQ(g_capture_seen, 4u);
        CHECK_EQ(g_capture_triangles, 4u);
        SCALL(dev, S_Present, 0,0,0,0);
        CHECK_EQ(g_capture_triangles, 4u); /* Present must not draw them again */
        CHECK_EQ(SCALL(dev, S_DrawUP, 5, 2, DT+0x1000, 24), 0);
        CHECK_EQ(CALL(DX, "D3DXLoadSurfaceFromSurface", dst,0,0,bb,0,0,0,0), 0);
        CHECK_EQ(g_capture_calls, 2u); CHECK_EQ(g_capture_seen, 6u);
        SCALL(dev, S_Present, 0,0,0,0); CHECK_EQ(g_capture_triangles, 6u);
        g_capture_tracking = 0; sa2v_d3d9_pmerge = 0;
        SCALL(dst,2); SCALL(tex,2); SCALL(bb,2); SCALL(dev,2);
        CHECK_EQ(g_trap_hits, 0);
    }
}

static void test_d3d9_comlive_sites(void) {
    d3_setup(1);
    sa2v_com_obj *vb = sa2v_com_new(&g_com, g_d3.ty[SA2V_T_VB], NULL);
    sa2v_com_obj *ib = sa2v_com_new(&g_com, g_d3.ty[SA2V_T_IB], NULL);
    CHECK(vb != NULL); CHECK(ib != NULL);
    if (vb && ib) {
        g_d3.res[vb - g_com.objs].kind = SA2V_T_VB;
        g_d3.res[vb - g_com.objs].live = 1;
        g_d3.res[vb - g_com.objs].refs_owner = 0x00412345u;
        g_d3.stats.created[SA2V_T_VB]++;
        g_d3.res[ib - g_com.objs].kind = SA2V_T_IB;
        g_d3.res[ib - g_com.objs].live = 1;
        g_d3.res[ib - g_com.objs].refs_owner = 0x00456789u;
        g_d3.stats.created[SA2V_T_IB]++;
        char line[768];
        (void)sa2v_d3d9_comlive_line(&g_d3, line, sizeof line);
        CHECK(strstr(line, "top sites") != NULL);
        CHECK(strstr(line, "VB 412345:1") != NULL);
        CHECK(strstr(line, "IB 456789:1") != NULL);
        CHECK(strstr(line, "COMLIVE pool 2/") != NULL);
        g_tracebuf[0] = 0;
        g_rt.trace_fn = trace_cap;
        sa2v_d3d9_comlive_event(&g_d3, "stage-cache-before");
        CHECK(strstr(g_tracebuf, "COMLIVE event=stage-cache-before") != NULL);
        CHECK(strstr(g_tracebuf, "VB 412345:1") != NULL);
        CHECK(strstr(g_tracebuf, "IB 456789:1") != NULL);
        for (unsigned i = 0; i < SA2V_COM_MAX_OBJ; i++) {
            g_com.objs[i].live = 1;
            g_com.objs[i].type = (uint8_t)g_d3.ty[SA2V_T_VB];
        }
        g_com.nobjs = SA2V_COM_MAX_OBJ;
        g_tracebuf[0] = 0;
        CHECK(sa2v_com_new(&g_com, g_d3.ty[SA2V_T_VB], NULL) == NULL);
        CHECK(strstr(g_tracebuf, "COMFULL requested=IDirect3DVertexBuffer9") != NULL);
        CHECK(strstr(g_tracebuf, "IDirect3DVertexBuffer9:8192") != NULL);
        CHECK(strstr(g_tracebuf, "COMLIVE event=pool-full") != NULL);
        CHECK_EQ(g_trap_hits, 1);
    }
}

static void test_d3d9_all(void) {
    test_d3d9_basic(); test_d3d9_resources(); test_d3d9_state(); test_d3d9_stream(); test_d3d9_d3dx(); test_d3d9_misc(); test_d3d9_switches(); test_d3d9_hud(); test_d3d9_capture_order();
    test_d3d9_comlive_sites();
}
