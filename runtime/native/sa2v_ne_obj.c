/* sa2v_ne_obj.c: the native object registry and the first native objects (docs/NATIVE_ENGINE.md section 4).
 *
 * Each entry replaces ONE guest MainSub/DisplaySub completely (plain C on the guest structures, native floats), switchable by a
 * ne_obj bit. Verified by disassembly of the unpacked exe (research/OpenSA2 map; SA2 Mod Loader names: ClipObject = 0x488C80 usercall
 * EDX = ObjectMaster, stack float; DeleteObject_ = 0x46F720) and by the run.cfg ne_verify=1 hardware/host verify mode.
 *
 *   bit 0  0x5B4250  Security Hall decorative object  MainSub = ClipObject(task, ocp ? ocp->+0xC : 168100.0f)            [SH 24.8 display/frame]
 *   bit 1  0x638530  Security Hall                    ClipObject then Data1->+6 (Timer) += 0x200                      [SH 5.5]
 *   bit 2  0x4D4EE0  Aquatic Mine                     [task+0x4C] != 0 -> Data1->+4 &= 0xFEFF, MainSub = DeleteObject [AM 6.4]
 *   bit 3  0x641470  Dry Lagoon                       ClipObject, Action<-NextAction swap, action table 0xE26E20 call   [DL 11.6]
 * Counts are the census display callbacks/frame of the same task (tools/relax/census_classify.py on the RELAX logs).
 *
 * ClipObject (the shared core of almost every SET object's MainSub, and of all four above): the x87 sequence of 0x488C80 / 0x488340
 * is reproduced for CW precision control 24 (float arithmetic) and 53 (double arithmetic, floats stored at each fstp); any other CW
 * (PC64, rounding control != nearest) calls the translated 0x488C80. */
#include "sa2v_ne.h"
#include "sa2v_relax.h"

#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

/* host mutation testing (tools/native/mutants.sh builds with -DSA2V_NE_MUTANTS): the verify mode must flag each one */
#ifdef SA2V_NE_MUTANTS
int sa2v_ne_mut;
#define MUT(n) (sa2v_ne_mut == (n))
#else
#define MUT(n) 0
#endif
#define A_PLAYER0  0x01DEA6C0u
#define A_PLAYER1  0x01DEA6C4u
#define A_CAMOBJ   0x01A5A784u
#define A_NOCAM    0x0174AFC0u   /* byte: 1 = skip the camera-object distance test */
#define DELETE_OBJ 0x0046F720u

/* ---- ClipObject: distance test of the object's position against the camera object and both players ---- */
#define CLIP_BODY(T) \
static int within_##T(const uint8_t *g, uint32_t p, float x, float y, float z, float range) { \
    const uint32_t pp = p + 0x14; \
    const float px = ne_rdf(g + pp), py = ne_rdf(g + pp + 4), pz = ne_rdf(g + pp + 8); \
    const float dx = (float)((T)x - (T)px); \
    const float dx2 = (float)((T)dx * (T)dx); \
    if (range < dx2) return 0; \
    const float dy = (float)((T)y - (T)py); \
    const T sq = (T)dy * (T)dy; \
    const float sum = (float)((T)dx2 + sq); \
    if (sum > range) return 0; \
    const float dz = (float)((T)z - (T)pz); \
    const T sqz = (T)dz * (T)dz; \
    const float sum2 = (float)((T)sum + sqz); \
    return MUT(1) ? !(sum2 >= range) : !(sum2 > range); \
}
CLIP_BODY(float)
CLIP_BODY(double)

uint32_t sa2v_ne_clipcnt[3];   /* ClipObject calls by x87 mode: PC24, PC53, translated fallback (shown in the NE report) */
int ne_clip_object(ne_ctx *c, uint32_t task, float range) {
    const uint8_t *g = c->g;
    const uint16_t cw = ne_rd16((const uint8_t *)c->s + NE_CW);
    const unsigned pc = (cw >> 8) & 3u;
    sa2v_ne_clipcnt[(cw & 0xC00u) != 0 || (pc != 0 && pc != 2) ? 2 : pc == 0 ? 0 : 1]++;
    if ((cw & 0xC00u) != 0 || (pc != 0 && pc != 2)) {   /* unusual FPU mode: the translated function */
        uint32_t rb; memcpy(&rb, &range, 4);
        return (int)ne_call_edx(c, 0x00488C80u, task, 1, &rb);
    }
    const uint32_t ocp = ne_rd32(g + task + 0x30);
    if (ocp && (g[ocp + 2] & 8)) return 0;
    if (range == 0.0f) return 0;
    const uint32_t d1 = ne_rd32(g + task + 0x34);
    const uint32_t pp = d1 + 0x14;
    const float x = ne_rdf(g + pp), y = ne_rdf(g + pp + 4), z = ne_rdf(g + pp + 8);
    int (*within)(const uint8_t *, uint32_t, float, float, float, float) = pc == 0 ? within_float : within_double;
    if (g[A_NOCAM] == 0) {
        const uint32_t cam = ne_rd32(g + A_CAMOBJ);
        if (cam && within(g, cam, x, y, z, range)) return 0;
    }
    const uint32_t p0 = ne_rd32(g + A_PLAYER0);
    if (p0 && within(g, p0, x, y, z, range)) return 0;
    const uint32_t p1 = MUT(2) ? 0 : ne_rd32(g + A_PLAYER1);
    if (p1 && within(g, p1, x, y, z, range)) return 0;
    ne_wr32((uint8_t *)g + task + 0x10, DELETE_OBJ);
    return 1;
}

/* ---- the objects ---- */
static float clip_range(const uint8_t *g, uint32_t task) {
    const uint32_t ocp = ne_rd32(g + task + 0x30);
    return ocp ? ne_rdf(g + ocp + 0xC) : 168100.0f;   /* [0x905BA0] */
}
static void nat_5b4250(ne_ctx *c, uint32_t task) { ne_clip_object(c, task, clip_range(c->g, task)); }
static void nat_638530(ne_ctx *c, uint32_t task) {
    if (ne_clip_object(c, task, clip_range(c->g, task))) return;
    const uint32_t d1 = ne_rd32(c->g + task + 0x34);
    ne_wr16(c->g + d1 + 6, (uint16_t)(ne_rd16(c->g + d1 + 6) + (MUT(3) ? 0x100u : 0x200u)));
}
static void nat_4d4ee0(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    if (ne_rd32(g + task + 0x4C) == 0) return;
    const uint32_t d1 = ne_rd32(g + task + 0x34);
    if (d1) ne_wr16(g + d1 + 4, (uint16_t)(ne_rd16(g + d1 + 4) & (MUT(4) ? 0xFFFFu : 0xFEFFu)));
    ne_wr32(g + task + 0x10, DELETE_OBJ);
}
static void nat_641470(ne_ctx *c, uint32_t task) {
    uint8_t *g = c->g;
    if (ne_clip_object(c, task, clip_range(g, task))) return;
    const uint32_t d1 = ne_rd32(g + task + 0x34);
    if (g[d1 + 1] != 0xFF) { g[d1] = g[d1 + 1]; if (!MUT(5)) g[d1 + 1] = 0xFF; }
    const int32_t act = (int8_t)g[d1];
    const uint32_t target = ne_rd32(g + 0x00E26E20u + (uint32_t)(act * 4));
    ne_call_cdecl(c, target, 1, &task);   /* the guest tail-calls the action function with the task */
}


/* ---- Dry Lagoon ambient emitters 0x6474c0 / 0x640650 / 0x6457c0 (bits 5, 6, 7): 193 of the ~330 MainSub calls per tick of the DL standing scene ----
 * Guest (identical 69-instruction bodies, differing in the box-test callee, two constants, a table and a sound byte):
 *   if (ClipObject(task, ocp ? ocp->+0xC : 168100.0f)) return;
 *   cnt = [task+0x4C];
 *   if (cnt == 0) { if (box(task) && player0 && (player0->+4 & 3) && ((float)[[0x1DE9600]+0x64] > 0.2)) { sound(task, 8, ...); [task+0x4C] = 1; } return; }
 *   [task+0x4C] = ++cnt;  idx = (int)|Data1->+0x28|  C-style "% 2" via the and 0x80000001 trick;  if (cnt >= table[idx]->+4 (unsigned)) [task+0x4C] = 0;
 * box(): player0 inside a cylinder-ish box above the object: all in x87 PC24 = float arithmetic, every constant a float-exact double (checked at first use;
 * anything else, a CW other than PC24 / nearest, runs the translated sub). The sound slot calls 0x437260 (cdecl task,0,0 + ESI = 8, EDI = task) and 0x437f60 (ESI = -1, EDI = task, DL = byte)
 * stay guest calls (skipped in verify's dry run; the write set [task+0x4C] = 1 shows the decision). */
typedef struct { uint32_t main_va, box_va, k3, k4, table, sndbyte; uint8_t id; } em_cfg;
static const em_cfg EM_6474C0 = { 0x6474C0, 0x647790, 0x904E68, 0x904EA0, 0xDEE548, 0xDEE560, 0 };
static const em_cfg EM_640650 = { 0x640650, 0x640920, 0x9052E0, 0x904EA8, 0xE34778, 0xE291EC, 1 };
static const em_cfg EM_6457C0 = { 0x6457C0, 0x645A90, 0x9052D8, 0x904EA0, 0xE020C0, 0xDF332C, 2 };
uint32_t sa2v_ne_emfb[2];   /* emitter calls: native, translated fallback */
static struct { const uint8_t *g; int8_t ok; float K1, K2, K3, K4, K0; } em_cc[3];
static int em_const_ok(const uint8_t *g, uint32_t va, float *out) {
    const double d = ne_rdd(g + va);
    const float f = (float)d;
    if ((double)f != d) return 0;
    *out = f;
    return 1;
}
static inline __attribute__((always_inline)) void emitter(ne_ctx *c, uint32_t task, const em_cfg *k) {
    uint8_t *g = c->g;
    const uint16_t cw = ne_rd16((const uint8_t *)c->s + NE_CW);
    if (__builtin_expect(em_cc[k->id].g != g, 0)) {
        float t1, t2, t3, t4, t0;
        const int ok = em_const_ok(g, 0x904E70, &t1) && em_const_ok(g, 0x904DC0, &t2) &&
                       em_const_ok(g, k->k3, &t3) && em_const_ok(g, k->k4, &t4) && em_const_ok(g, 0x904E60, &t0);
        em_cc[k->id].K1 = t1; em_cc[k->id].K2 = t2; em_cc[k->id].K3 = t3; em_cc[k->id].K4 = t4; em_cc[k->id].K0 = t0;
        em_cc[k->id].ok = (int8_t)ok;
        em_cc[k->id].g = g;
    }
    if (__builtin_expect(((cw & 0xF00u) != 0) || !em_cc[k->id].ok, 0)) {
        sa2v_ne_emfb[1]++; c->fell_back = 1;
        ne_call_cdecl(c, k->main_va, 1, &task);
        return;
    }
    const float K1 = em_cc[k->id].K1, K2 = em_cc[k->id].K2, K3 = em_cc[k->id].K3, K4 = em_cc[k->id].K4, K0 = em_cc[k->id].K0;
    sa2v_ne_emfb[0]++;
    if (ne_clip_object(c, task, clip_range(g, task))) return;
    const uint32_t cnt = ne_rd32(g + task + 0x4C);
    if (cnt == 0) {
        const uint32_t d = ne_rd32(g + task + 0x34), p = ne_rd32(g + A_PLAYER0);
        const float dy = ne_rdf(g + d + 0x18), py = ne_rdf(g + p + 0x18);
        if (MUT(6) ? !(py > dy - K1) : !(py >= dy - K1)) return;
        const float r2 = ne_rdf(g + d + 0x20) + (MUT(15) ? 0.0f : K2);
        if (MUT(7) ? !(r2 * K3 + dy > py) : !(r2 * K3 + dy >= py)) return;   /* (float)(r2 * K3) + dy: every x87 op rounds to float */
        const float dx = ne_rdf(g + p + 0x14) - ne_rdf(g + d + 0x14), dz = ne_rdf(g + p + 0x1C) - ne_rdf(g + d + 0x1C), h = r2 * K4;
        const float dx2 = dx * dx, dz2 = dz * dz, sum = dz2 + dx2, h2 = h * h;
        if (MUT(8) ? !(h2 >= sum) : !(h2 > sum)) return;
        if (!p) return;
        if (!(g[p + 4] & (MUT(9) ? 1 : 3))) return;
        const uint32_t cp = ne_rd32(g + 0x01DE9600u);
        if (MUT(10) ? !(ne_rdf(g + cp + 0x64) >= K0) : !(ne_rdf(g + cp + 0x64) > K0)) return;
        const uint32_t a3[3] = { task, 0, 0 };
        ne_call_regs(c, 0x437260u, 8, task, 0, 3, a3);
        ne_call_regs(c, 0x437F60u, 0xFFFFFFFFu, task, g[k->sndbyte], 0, 0);
        ne_wr32(g + task + 0x4C, MUT(11) ? 2 : 1);
        return;
    }
    const uint32_t n = cnt + (MUT(14) ? 2u : 1u);
    ne_wr32(g + task + 0x4C, n);
    const float fa = __builtin_fabsf(ne_rdf(g + ne_rd32(g + task + 0x34) + 0x28));
    uint32_t v = fa < 2147483648.0f ? (uint32_t)(int32_t)fa : 0x80000000u;   /* _ftol 0x8287c0: truncation, out of range / NaN = integer indefinite */
    v &= 0x80000001u;
    if (v & 0x80000000u) v = MUT(12) ? 1u : ((v - 1u) | 0xFFFFFFFEu) + 1u;
    const uint32_t ent = ne_rd32(g + k->table + v * 4u);
    if (MUT(13) ? n > ne_rd32(g + ent + 4) : n >= ne_rd32(g + ent + 4)) ne_wr32(g + task + 0x4C, 0);
}
static void nat_6474c0(ne_ctx *c, uint32_t task) { emitter(c, task, &EM_6474C0); }
static void nat_640650(ne_ctx *c, uint32_t task) { emitter(c, task, &EM_640650); }
static void nat_6457c0(ne_ctx *c, uint32_t task) { emitter(c, task, &EM_6457C0); }

/* bits 8 / 9: the enemy-light items 0x510FF0 / 0x510EC0 (Prison Lane ~77 per tick), sa2v_ne_elitem_part.c */
#include "sa2v_ne_elitem_part.c"
/* bits 10 / 11 / 12 + ARM 0x6BBBD0 wrap: Wave 64 scrap debris, Metal Harbor seagulls, Chaos Drive ribbons */
#include "sa2v_ne_w64_part.c"

/* bit 4: the camera driver 0x4EB8E0 (sa2v_ne_cam.c). The registry entry only routes the MainSub to sa2v_ne_cam_sub (run_sub in sa2v_ne.c); ne_cam= selects native / verify */
static void nat_camera_unused(ne_ctx *c, uint32_t task) { (void)c; (void)task; }
#define W_MAIN { 1, 4, 0x10 }
static ne_entry g_entries[] = {
    { .va = 0x5B4250, .slot = NE_SLOT_MAIN, .bit = 0, .fn = nat_5b4250, .name = "sh_clip", .relax_tick = 1, .wr = { W_MAIN } },
    { .va = 0x638530, .slot = NE_SLOT_MAIN, .bit = 1, .fn = nat_638530, .name = "sh_clip_spin", .relax_tick = 1, .wr = { W_MAIN, { 2, 8, 0 } } },
    { .va = 0x4D4EE0, .slot = NE_SLOT_MAIN, .bit = 2, .fn = nat_4d4ee0, .name = "am_expire", .relax_tick = 1, .wr = { W_MAIN, { 2, 8, 0 } } },
    { .va = 0x641470, .slot = NE_SLOT_MAIN, .bit = 3, .fn = nat_641470, .name = "dl_clip_action", .relax_tick = 1, .wr = { W_MAIN, { 2, 8, 0 } } },
    { .va = 0x4EB8E0, .slot = NE_SLOT_MAIN, .bit = 4, .fn = nat_camera_unused, .name = "camera", .relax_tick = 0 },
    { .va = 0x6474C0, .slot = NE_SLOT_MAIN, .bit = 5, .fn = nat_6474c0, .name = "dl_emit_6474c0", .relax_tick = 0, .wr = { W_MAIN, { 1, 4, 0x4C } } },
    { .va = 0x640650, .slot = NE_SLOT_MAIN, .bit = 6, .fn = nat_640650, .name = "dl_emit_640650", .relax_tick = 0, .wr = { W_MAIN, { 1, 4, 0x4C } } },
    { .va = 0x6457C0, .slot = NE_SLOT_MAIN, .bit = 7, .fn = nat_6457c0, .name = "dl_emit_6457c0", .relax_tick = 0, .wr = { W_MAIN, { 1, 4, 0x4C } } },
    { .va = 0x510FF0, .slot = NE_SLOT_MAIN, .bit = 8, .fn = nat_510ff0, .name = "el_item", .relax_tick = 1, .wr = { W_MAIN, { 2, 0x1E, 6 } } },
    { .va = 0x510EC0, .slot = NE_SLOT_DISP, .bit = 9, .fn = nat_510ec0, .name = "el_item_disp", .relax_tick = 0, .wr = { { 0, 4, 0x01A5AD90u } } },
    { .va = 0x47A560, .slot = NE_SLOT_MAIN, .bit = 10, .fn = nat_47a560, .name = "scrap_main", .relax_tick = 0, .wr = { W_MAIN, { 4, 0x3C, 0 } } },
    { .va = 0x47A3C0, .slot = NE_SLOT_DISP, .bit = 11, .fn = nat_47a3c0, .name = "scrap_disp", .relax_tick = 0 },
    { .va = 0x6F6590, .slot = NE_SLOT_DISP, .bit = 12, .fn = nat_6f6590, .name = "mh_kamome_disp", .relax_tick = 0 },
    { .va = 0x47A230, .slot = NE_SLOT_DISP, .bit = 13, .fn = nat_47a230, .name = "scrap_fade_disp", .relax_tick = 0 },
    { .va = 0x5011B0, .slot = NE_SLOT_DISP, .bit = 14, .fn = nat_5011b0, .name = "ekumi_disp", .relax_tick = 0 },
    { .va = 0x487D10, .slot = NE_SLOT_DISP, .bit = 15, .fn = nat_487d10, .name = "combo_hud_disp", .relax_tick = 0 },
    { .va = 0x6F6070, .slot = NE_SLOT_MAIN, .bit = 16, .fn = nat_6f6070, .name = "mh_kamome_main", .relax_tick = 0 },
    { .va = 0x6C7AE0, .slot = NE_SLOT_DISP, .bit = 17, .fn = nat_6c7ae0, .name = "sun_flare_disp", .relax_tick = 0 },
    { .va = 0x4F9DA0, .slot = NE_SLOT_DISP, .bit = 18, .fn = nat_4f9da0, .name = "gun_jet_disp", .relax_tick = 0 },
    { .va = 0x6CF960, .slot = NE_SLOT_DISP, .bit = 19, .fn = nat_6cf960, .name = "dash_panel_disp", .relax_tick = 0 },
    { .va = 0x630C90, .slot = NE_SLOT_DISP, .bit = 20, .fn = nat_630c90, .name = "wj_lantern_disp", .relax_tick = 0 },
    { .va = 0x630080, .slot = NE_SLOT_DISP, .bit = 21, .fn = nat_630080, .name = "wj_vine_disp", .relax_tick = 0 },
    { .va = 0x633F30, .slot = NE_SLOT_DISP, .bit = 22, .fn = nat_633f30, .name = "wj_pulley_disp", .relax_tick = 0 },
    { .va = 0x62F520, .slot = NE_SLOT_DISP, .bit = 23, .fn = nat_62f520, .name = "wj_tree_disp", .relax_tick = 0 },
    { .va = 0x716810, .slot = NE_SLOT_DISP, .bit = 24, .fn = nat_716810, .name = "hb_sw1_disp", .relax_tick = 0 },
    { .va = 0x716BD0, .slot = NE_SLOT_DISP, .bit = 25, .fn = nat_716bd0, .name = "hb_sw2_disp", .relax_tick = 0 },
    { .va = 0x713890, .slot = NE_SLOT_DISP, .bit = 26, .fn = nat_713890, .name = "hb_oil_disp", .relax_tick = 0 },
    { .va = 0x50E3A0, .slot = NE_SLOT_DISP, .bit = 27, .fn = nat_50e3a0, .name = "e_saru_disp", .relax_tick = 0 },
    { .va = 0x4CF9E0, .slot = NE_SLOT_DISP, .bit = 28, .fn = nat_4cf9e0, .name = "cc_block2_disp", .relax_tick = 0 },
    { .va = 0x4CE9F0, .slot = NE_SLOT_DISP, .bit = 29, .fn = nat_4ce9f0, .name = "cc_block_disp", .relax_tick = 0 },
    { .va = 0x4D0B00, .slot = NE_SLOT_DISP, .bit = 30, .fn = nat_4d0b00, .name = "cc_shutter_disp", .relax_tick = 0 },
    { .va = 0x4CFE30, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4cfe30, .name = "cc_block2_glow", .relax_tick = 0 },
    { .va = 0x4CEEF0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4ceef0, .name = "cc_block_glow", .relax_tick = 0 },
    { .va = 0x660710, .slot = NE_SLOT_MAIN, .bit = 31, .fn = nat_660710, .name = "cck_dust_main", .relax_tick = 0 },
    { .va = 0x661160, .slot = NE_SLOT_MAIN, .bit = 31, .fn = nat_661160, .name = "cck_stream_main", .relax_tick = 0 },
    { .va = 0x6D7490, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_6d7490, .name = "mh_jumppanel_disp", .relax_tick = 0 },
    { .va = 0x6F8B70, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_6f8b70, .name = "mh_prop1_disp", .relax_tick = 0 },
    { .va = 0x6F96D0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_6f96d0, .name = "mh_prop2_disp", .relax_tick = 0 },
    { .va = 0x509DB0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_509db0, .name = "e_chaos_disp", .relax_tick = 0 },
    { .va = 0x4D23D0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4d23d0, .name = "cc_sw1_disp", .relax_tick = 0 },
    { .va = 0x4D27A0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4d27a0, .name = "cc_sw2_disp", .relax_tick = 0 },
    { .va = 0x4D38F0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4d38f0, .name = "cc_lazer_disp", .relax_tick = 0 },
    { .va = 0x7135D0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_7135d0, .name = "hb_pillar_disp", .relax_tick = 0 },
    { .va = 0x713F00, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_713f00, .name = "hb_statue_disp", .relax_tick = 0 },
    { .va = 0x713B00, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_713b00, .name = "hb_staff_disp", .relax_tick = 0 },
    { .va = 0x711330, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_711330, .name = "hb_jar_disp", .relax_tick = 0 },
    { .va = 0x710870, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_710870, .name = "hb_skywater_disp", .relax_tick = 0 },
    { .va = 0x4FF840, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4ff840, .name = "chaos_draw", .relax_tick = 0 },
    { .va = 0x516210, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_516210, .name = "cc_stage_disp", .relax_tick = 0 },
    { .va = 0x4CE070, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4ce070, .name = "cc_4ce070_disp", .relax_tick = 0 },
    { .va = 0x4D3690, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_4d3690, .name = "cc_lazercap_disp", .relax_tick = 0 },
    { .va = 0x50FD10, .slot = NE_SLOT_MAIN, .bit = 31, .fn = nat_50fd10, .name = "bomb_spark_main", .relax_tick = 0 },
    { .va = 0x50FDC0, .slot = NE_SLOT_DISP, .bit = 31, .fn = nat_50fdc0, .name = "bomb_spark_disp", .relax_tick = 0 },
};
#define NENT (sizeof g_entries / sizeof g_entries[0])

/* lookup: a 256-slot direct-mapped table built on first use */
static ne_entry *tab[2][256];
static int tab_ready;
static void tab_init(void) {
#ifndef __arm__
    ei_keyfile();
#endif
    for (unsigned i = 0; i < NENT; i++) {
        unsigned h = (g_entries[i].va >> 2) & 255u;
        while (tab[g_entries[i].slot][h]) h = (h + 1) & 255u;
        tab[g_entries[i].slot][h] = &g_entries[i];
    }
    tab_ready = 1;
}
ne_entry *sa2v_ne_find(unsigned slot, uint32_t va) {
    if (__builtin_expect(!tab_ready, 0)) tab_init();
    unsigned h = (va >> 2) & 255u;
    for (;;) {
        ne_entry *e = tab[slot][h];
        if (!e) return 0;
        if (e->va == va) return e;
        h = (h + 1) & 255u;
    }
}
unsigned sa2v_ne_nentries(void) { return (unsigned)NENT; }
ne_entry *sa2v_ne_entry(unsigned i) { return &g_entries[i]; }

#ifndef __arm__
/* ---- host fuzzing of the verify inputs (tools/native, SA2V_NE_FUZZ=1): the translated sub is authoritative and sees the same fuzzed input;
 * globals / SET data the fuzz touches are restored afterwards, the object's own position / action bytes stay as fuzzed ---- */
int sa2v_ne_fuzz;
static uint32_t fz_rng = 0x1234567u;
static uint32_t fz_next(void) { fz_rng ^= fz_rng << 13; fz_rng ^= fz_rng >> 17; fz_rng ^= fz_rng << 5; return fz_rng; }
void sa2v_ne_fuzz_begin(ne_ctx *c, const ne_entry *e, uint32_t task, uint8_t *save) {
    uint8_t *g = c->g;
    const uint32_t d1 = ne_rd32(g + task + 0x34), ocp = ne_rd32(g + task + 0x30);
    memset(save, 0, 128);
    ne_wr32(save + 0, ne_rd32(g + A_PLAYER1)); ne_wr32(save + 4, ne_rd32(g + A_CAMOBJ)); save[8] = g[A_NOCAM];
    if (ocp) { ne_wr32(save + 12, ne_rd32(g + ocp + 0xC)); save[16] = g[ocp + 2]; }
    ne_wr32(save + 20, ne_rd32(g + task + 0x4C));
    { uint8_t *st = (uint8_t *)c->s; const uint16_t cw = ne_rd16(st + NE_CW); ne_wr16(save + 24, cw); if (fz_next() & 4u) ne_wr16(st + NE_CW, (uint16_t)((cw & ~0x300u) | 0x200u)); }   /* a quarter of the calls run in PC53 */
    const uint32_t r = fz_next();
    if (e->bit == 2) {   /* am_expire */
        ne_wr32(g + task + 0x4C, r & 1u);
        if (d1) ne_wr16(g + d1 + 4, (uint16_t)(fz_next() & 0xFFFFu));
        return;
    }
    if (e->bit >= 5 && e->bit <= 7 && d1) {   /* DL emitters: counter, parity float, in-box placement of player 0, its flags and the character float */
        const uint32_t p0 = ne_rd32(g + A_PLAYER0), cp = ne_rd32(g + 0x01DE9600u);
        memcpy(save + 32, g + d1 + 0x14, 24);
        if (p0) { memcpy(save + 56, g + p0 + 0x14, 12); ne_wr32(save + 68, ne_rd32(g + p0 + 4)); }
        if (cp) ne_wr32(save + 72, ne_rd32(g + cp + 0x64));
        save[76] = 1;
        static const float par[] = { -7.5f, -1.0f, 0.0f, 0.5f, 1.0f, 2.3f, 3.0f, 4.0f, 1e10f, -3.0e9f, 5.0e9f, 0.0f / 0.0f, 7.0f };
        const uint32_t rr = fz_next();
        ne_wrf(g + d1 + 0x28, par[rr % (sizeof par / sizeof par[0])]);
        { const uint32_t m = (rr >> 8) & 7u; ne_wr32(g + task + 0x4C, m < 3 ? 0u : m < 5 ? (rr >> 12) % 7u : m == 5 ? 0xFFFFFFFFu : 18u + ((rr >> 12) & 3u)); }   /* 18..21: around the table limit 20 */
        if (cp) { static const float cf[] = { 0.1f, 0.2f, 0.2000001f, 0.19999999f, 0.5f, 1.0f, 0.0f, 0.0f / 0.0f }; ne_wrf(g + cp + 0x64, cf[(rr >> 16) & 7u]); }
        if (p0) {
            ne_wr32(g + p0 + 4, (ne_rd32(g + p0 + 4) & ~3u) | ((rr >> 20) & 3u));
            if (((rr >> 24) & 3u) < 2) {   /* player 0 placed around the object: inside the box, or a hair outside one face */
                static const float sc[] = { 0.0f, 1.0f, 2.0f, 5.0f, -1.0f, 3.5f };
                static const float off[] = { -15.0f, -14.999f, -15.001f, 0.0f, 1.0f, 30.0f, 100.0f, -100.0f, 0.5f };
                ne_wrf(g + d1 + 0x20, sc[fz_next() % 6u]);
                const float r2 = ne_rdf(g + d1 + 0x20) + 1.0f, h = r2 * (e->bit == 6 ? 4.0f : 7.0f);
                const float x = ne_rdf(g + d1 + 0x14), y = ne_rdf(g + d1 + 0x18), z = ne_rdf(g + d1 + 0x1C);
                const unsigned f = fz_next() % 6u;
                ne_wrf(g + p0 + 0x14, x + (f == 1 ? h * 0.9999f : f == 2 ? h * 1.0001f : off[fz_next() % 9u] * 0.1f));
                ne_wrf(g + p0 + 0x18, f == 5 ? (r2 * (e->bit == 6 ? 14.0f : e->bit == 7 ? 12.0f : 6.0f) + y) : y + off[fz_next() % 9u]);   /* f == 5: the top face exactly */
                ne_wrf(g + p0 + 0x1C, z + (f == 3 ? -h * 0.99999f : off[fz_next() % 9u] * 0.1f));
                return;   /* skip the clip-boundary placement */
            }
        }
    }
    if (e->bit == 3 && d1) { g[d1] = (uint8_t)(fz_next() & 1u); const uint32_t k = fz_next() % 3u; g[d1 + 1] = k == 2 ? 0xFF : (uint8_t)k; }
    if (e->bit == 1 && d1) ne_wr16(g + d1 + 6, (uint16_t)(fz_next() & 0xFFFFu));
    if (!d1) return;
    /* clip inputs: reference = camera object / player 0 / player 1 (player 1 faked as player 0 in half of the cases), distance at the boundary */
    const uint32_t p0 = ne_rd32(g + A_PLAYER0);
    if (!p0) return;
    uint32_t fake = 0;
    if (r & 0x100u) { fake = (c->sp - 0x400u) & ~0xFu; memset(g + fake, 0, 0x40); ne_wr32(g + A_PLAYER1, fake); }   /* a distinct second player: a scratch struct below the guest stack pointer */
    if (r & 0x200u) g[A_NOCAM] = (uint8_t)(r >> 12 & 1u);
    if (r & 0x400u) ne_wr32(g + A_CAMOBJ, p0);
    if (ocp && (r & 0x800u))
        ne_wrf(g + ocp + 0xC, (r & 0x1000u) ? 0.0f : (float)((fz_next() % 4000u) + 1u) * 100.0f);
    if (ocp && (r & 0x2000u)) g[ocp + 2] = (uint8_t)((g[ocp + 2] & ~8u) | ((r >> 14 & 1u) << 3));
    const float range = ocp ? ne_rdf(g + ocp + 0xC) : 168100.0f;
    uint32_t refp = (r & 0x4000u) ? (ne_rd32(g + A_CAMOBJ) ? ne_rd32(g + A_CAMOBJ) : p0) : p0;
    if (fake) { ne_wrf(g + fake + 0x14, 1000.0f * (float)(fz_next() % 7u)); ne_wrf(g + fake + 0x18, 50.0f * (float)(fz_next() % 5u)); ne_wrf(g + fake + 0x1C, -1000.0f * (float)(fz_next() % 7u)); if (r & 0x80000u) refp = fake; }
    const float rx = ne_rdf(g + refp + 0x14), ry = ne_rdf(g + refp + 0x18), rz = ne_rdf(g + refp + 0x1C);
    float rad = range > 0 ? __builtin_sqrtf(range) : 100.0f;
    const unsigned m = (r >> 16) & 7u;
    const float f = m == 0 ? 1.0f : m == 1 ? 0.999999f : m == 2 ? 1.000001f : m == 3 ? 0.9999f : m == 4 ? 1.0001f : m == 5 ? 0.5f : m == 6 ? 2.0f : 1.0f;
    rad *= f;
    float dx = rad, dy = 0, dz = 0;
    const unsigned ax = (r >> 20) & 3u;
    if (ax == 1) { dx = 0; dy = rad; } else if (ax == 2) { dx = 0; dz = rad; } else if (ax == 3) { dx = dy = dz = rad * 0.57735026f; }
    ne_wrf(g + d1 + 0x14, rx + dx); ne_wrf(g + d1 + 0x18, ry + dy); ne_wrf(g + d1 + 0x1C, rz + dz);
}
void sa2v_ne_fuzz_end(ne_ctx *c, const ne_entry *e, uint32_t task, const uint8_t *save) {
    (void)e;
    uint8_t *g = c->g;
    const uint32_t ocp = ne_rd32(g + task + 0x30);
    ne_wr32(g + A_PLAYER1, ne_rd32(save + 0)); ne_wr32(g + A_CAMOBJ, ne_rd32(save + 4)); g[A_NOCAM] = save[8];
    if (ocp) { ne_wr32(g + ocp + 0xC, ne_rd32(save + 12)); g[ocp + 2] = save[16]; }
    ne_wr32(g + task + 0x4C, ne_rd32(save + 20));
    ne_wr16((uint8_t *)c->s + NE_CW, ne_rd16(save + 24));
    if (save[76]) {   /* the emitter inputs */
        const uint32_t d1 = ne_rd32(g + task + 0x34), p0 = ne_rd32(g + A_PLAYER0), cp = ne_rd32(g + 0x01DE9600u);
        if (d1) memcpy(g + d1 + 0x14, save + 32, 24);
        if (p0) { memcpy(g + p0 + 0x14, save + 56, 12); ne_wr32(g + p0 + 4, ne_rd32(save + 68)); }
        if (cp) ne_wr32(g + cp + 0x64, ne_rd32(save + 72));
    }
}
#endif
