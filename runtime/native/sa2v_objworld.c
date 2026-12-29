/* sa2v_objworld.c: general cross-copy world-space static object merger emitting R_V2_BATCH (2026-12-13).
 *
 * run.cfg / ab_live:
 *   obj_world=0  off (default)
 *   obj_world=1  curated static scenery callbacks (WB 0x76F060, EE 0x78xxxx/0x79xxxx/0x6C2AF0/0x6C2C70/0x511570,
 *                DC 0x4F6040/0x6Axxxx/0x6Bxxxx/0x6E8970)
 *   obj_world=2  auto-learn any eligible opaque disp callback (excluding players, land, particles, HUD)
 *
 * Design (same proven principles as sa2v_landbake.c + land_merge=2):
 *   - Every candidate (task, cb) instance is sampled on 3 frames via sa2v_d3d9_lbk_tap.
 *   - Proven static iff: kind == 0 (VB draw), prim 4/5, opaque (rs[27] == 0), FLOAT3 position (+ optional FLOAT3 normal),
 *     E_k = inv(camV) * MV_k constant across all 3 samples, shaders/decl/vb/off/stride/prim/start/count/tex/rs/ss/consts constant.
 *   - Triangles are converted to world space (prim 5 strips -> prim 4 lists with exact winding), packed into state-key-grouped
 *     32 KB pages inside GPU VB pools (sa2v_d3d9_lbk_vb_new; zero newlib malloc for large buffers).
 *   - Per frame: if task's d1 pointer + 28 bytes (action/status/pos/rot) are unchanged and no shadow caster reaches its
 *     world bounding sphere, disp_cb skips the callback completely and marks the task visited.
 *   - At the end of the opaque display list (before pass 2), visited draws are sorted by (vb, start), adjacent draws in the
 *     same state page are coalesced into 1 draw, and submitted via sa2v_d3d9_v2_batch (v2_def slots 192..255). */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#if defined(__vita__)
#include <psp2/kernel/sysmem.h>
#endif
#include "sa2v_guestcall.h"
#include "sa2v_d3d9.h"
#include "sa2v_landmt.h"

int sa2v_obj_world;
uint8_t sa2v_ow_p3_pend;
volatile uint32_t sa2v_495eb0_n;
static __attribute__((noinline, hot)) void ow_flush_vis(const uint8_t *g, int pass_tag);
void sa2v_ow_flush_mid(const uint8_t *g) { if (sa2v_ow_p3_pend) ow_flush_vis(g, 3); }

extern void (*sa2v_d3d9_lbk_tap)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
extern void (*sa2v_d3d9_lbk_tap_up)(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes);
extern uint8_t sa2v_fr_anim_cur;
extern float sa2v_fr_anim_uv[9][2];
extern float sa2v_fr_anim_pulse[4];
int sa2v_d3d9_ar_v2_prep(uint32_t vs, uint32_t ps, uint32_t gpu, uint32_t *vb, uint32_t *ib);
uint32_t sa2v_d3d9_lbk_devgen(void);
uint32_t sa2v_d3d9_lbk_vb_new(uint32_t bytes);
void sa2v_d3d9_lbk_vb_free(uint32_t id);
void sa2v_d3d9_lbk_vb_put(uint32_t id, uint32_t off, const void *data, uint32_t n);
const uint8_t *sa2v_d3d9_lbk_vb_bytes(uint32_t id, uint32_t *bytes, uint32_t *wgen);
const uint8_t *sa2v_d3d9_lbk_ib_bytes(uint32_t id, uint32_t *bytes, uint32_t *fmt);
uint32_t sa2v_d3d9_lbk_decl(uint32_t id, const uint8_t **elems);
const uint8_t *sa2v_d3d9_lbk_shader(uint32_t id, uint32_t *bytes);
int sa2v_d3d9_v2_ok(void);
int sa2v_d3d9_mbk_ok(void);
int sa2v_d3d9_v2_def(uint32_t kind, uint32_t idx, const void *data, uint32_t bytes);
int sa2v_d3d9_mbk_batch(const sa2v_v2_hdr *h, const sa2v_v2_item *it);
extern int sa2v_d3d9_v2_land_ok(void) __attribute__((weak));
extern int sa2v_d3d9_v2_land(sa2v_v2_land_fn fn, const void *rec, uint32_t bytes) __attribute__((weak));
extern int64_t sa2v_d3d9_lbk_tex_id(uint32_t com_addr) __attribute__((weak));
void sa2v_d3d9_lbk_begin(void);
uint32_t sa2v_d3d9_nce_draw_count(void);
void sa2v_lf_chain_pub(const uint8_t *g, const float *top, int p24, float A[16], float B[16], float M1160[16], float M14E0[16]);

static inline uint32_t ow_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float ow_rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

/* ---- shader bytecode analysis (registers read, lanes, samplers; cached) ---- */
enum { OW_NSH = 128 };
static struct { uint32_t id, m[8]; uint16_t samp; uint8_t ln[256]; } ow_sh[OW_NSH];
static unsigned ow_nsh;

static void ow_parse_shader(uint32_t id, const uint32_t **rm, uint16_t *rsamp, const uint8_t **rln) {
    for (unsigned i = 0; i < ow_nsh; i++) if (ow_sh[i].id == id) {
        *rm = ow_sh[i].m; if (rsamp) *rsamp = ow_sh[i].samp; if (rln) *rln = ow_sh[i].ln; return;
    }
    const unsigned k = ow_nsh < OW_NSH ? ow_nsh++ : OW_NSH - 1u;
    memset(&ow_sh[k], 0, sizeof ow_sh[k]);
    ow_sh[k].id = id;
    uint32_t n = 0; const uint8_t *b = sa2v_d3d9_lbk_shader(id, &n);
    if (!b || n < 8u) { memset(ow_sh[k].ln, 15, 256); *rm = ow_sh[k].m; if (rsamp) *rsamp = 0; if (rln) *rln = ow_sh[k].ln; return; }
    const uint32_t nt = n / 4u, ver = (ow_rd32(b) >> 8) & 0xFFu, sm3 = ver >= 3u;
    for (uint32_t i = 1; i < nt; ) {
        const uint32_t t = ow_rd32(b + 4u * i), op = t & 0xFFFFu; i++;
        if (op == 0xFFFFu) break;
        if (op == 0xFFFEu) { i += (t >> 16) & 0x7FFFu; continue; }
        const uint32_t len = (t >> 24) & 0xFu, end = i + len;
        if (op == 31u && len == 2u && i + 1u < nt) {
            const uint32_t p = ow_rd32(b + 4u * (i + 1u));
            const uint32_t rt = ((p >> 28) & 7u) | ((p >> 8) & 0x18u);
            if (rt == 10u && (p & 0x7FFu) < 16u) ow_sh[k].samp |= (uint16_t)(1u << (p & 0x7FFu));
            i = end; continue;
        }
        if (op == 81u || op == 31u) { i = end; continue; }
        while (i < end && i < nt) {
            const uint32_t q = ow_rd32(b + 4u * i), rt = ((q >> 28) & 7u) | ((q >> 8) & 0x18u), rn = q & 0x7FFu; i++;
            if (((q >> 13) & 1u) && sm3) i++;
            if (rt == 2u && rn < 256u) {
                ow_sh[k].m[rn >> 5] |= 1u << (rn & 31u);
                for (unsigned j = 0; j < 4u; j++) ow_sh[k].ln[rn] |= (uint8_t)(1u << ((q >> (16u + 2u * j)) & 3u));
            }
        }
        i = end;
    }
    *rm = ow_sh[k].m; if (rsamp) *rsamp = ow_sh[k].samp; if (rln) *rln = ow_sh[k].ln;
}

/* ---- 3x4 double matrix helpers ---- */
static __attribute__((noinline, cold)) int ow_inv34(const double *m, double *o) {
    const double c00 = m[5] * m[10] - m[6] * m[9], c01 = m[6] * m[8] - m[4] * m[10], c02 = m[4] * m[9] - m[5] * m[8];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (det == 0.0 || det != det) return 0;
    const double id = 1.0 / det;
    o[0] = c00 * id; o[1] = (m[2] * m[9] - m[1] * m[10]) * id; o[2] = (m[1] * m[6] - m[2] * m[5]) * id;
    o[4] = c01 * id; o[5] = (m[0] * m[10] - m[2] * m[8]) * id; o[6] = (m[2] * m[4] - m[0] * m[6]) * id;
    o[8] = c02 * id; o[9] = (m[1] * m[8] - m[0] * m[9]) * id; o[10] = (m[0] * m[5] - m[1] * m[4]) * id;
    for (int i = 0; i < 3; i++) o[4 * i + 3] = -(o[4 * i] * m[3] + o[4 * i + 1] * m[7] + o[4 * i + 2] * m[11]);
    return 1;
}
static void ow_mul34(const double *a, const double *b, double *o) {
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) o[4 * i + j] = a[4 * i] * b[j] + a[4 * i + 1] * b[4 + j] + a[4 * i + 2] * b[8 + j];
        o[4 * i + 3] = a[4 * i] * b[3] + a[4 * i + 1] * b[7] + a[4 * i + 2] * b[11] + a[4 * i + 3];
    }
}
static int ow_row_eq(const float *a, const float *b) {
    for (int i = 0; i < 4; i++) {
        double d = (double)a[i] - (double)b[i]; if (d < 0) d = -d;
        double s = (double)a[i]; if (s < 0) s = -s;
        if (d > 1e-4 * (1.0 + s)) return 0;
    }
    return 1;
}
static inline uint32_t ow_lane_diff(const float *af, const float *bf, unsigned l) {
    uint32_t a[4], b[4]; memcpy(a, af, 16); memcpy(b, bf, 16);
    if (!l) l = 15u;
    return ((l & 1u) ? a[0] ^ b[0] : 0u) | ((l & 2u) ? a[1] ^ b[1] : 0u) | ((l & 4u) ? a[2] ^ b[2] : 0u) | ((l & 8u) ? a[3] ^ b[3] : 0u);
}
static void ow_cam_rows(const uint8_t *g, const float *top, int p24, float out[16][4]) {
    float A[16], B[16], M1[16], M2[16];
    sa2v_lf_chain_pub(g, top, p24, A, B, M1, M2);
    memcpy(out[0], A, 64); memcpy(out[4], B, 64);
    for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) { out[8 + k][j] = M1[4 * j + k]; out[12 + k][j] = M2[4 * j + k]; }
}

/* ---- curated target table (obj_world=1) + O(1) hash exclusion table (obj_world>=2) ---- */
static uint32_t ow_excl_ht[256];
static uint8_t  ow_excl_inited;
static __attribute__((noinline, cold)) void ow_excl_init(void) {
    static const uint32_t vas[] = {
        0x47C200u, 0x47C270u, 0x492970u, 0x491BF0u, 0x48A390u, 0x48A4F0u,
        0x747DD0u, 0x7444F0u, 0x730970u, 0x72EF20u, 0x71E520u, 0x720090u,
        0x54FF80u, 0x53FCE0u, 0x569B80u, 0x56A9B0u, 0x5698A0u,
        0x647B30u, 0x50A9C0u, 0x50AB50u, 0x653A20u, 0x658050u,
        0x44B410u, 0x755170u, 0x4AFBD0u, 0x4B0DC0u, 0x4B3070u,
        0x4B5450u, 0x4B4010u, 0x4B8D50u, 0x6D5C10u, 0x6AC010u, 0x5DD5B0u, 0x5DD850u,
        0x5EB260u, 0x5EB3D0u, 0x5E0430u, 0x5ED840u, 0x5ED970u, 0x6C4AA0u, 0x6C50E0u, 0x6C5340u, 0x6D94D0u,
        0x5011B0u, 0x510A00u, 0x4D54F0u, 0x63DD00u, 0x63EB90u,
        0x6E8970u, 0x6C2AF0u, 0x6C2C70u, 0x64F420u, 0x637E40u, 0x635C80u, 0x6DC900u, 0x4ADE70u, 0x4B33A0u, 0x4B2E70u, 0x4B24B0u, 0x623E10u, 0x4D9AD0u,
        0x6569D0u, 0x65CC00u, 0x65AF90u, 0x65B770u, 0x65C2A0u, 0x65B230u, 0x6C83B0u,
        0x6C8280u, 0x6C93C0u, 0x6C9500u,
        0x5D5730u, 0x75E8F0u, 0x5DA8A0u, 0x5D97B0u, 0x5D74E0u, 0x75E560u,
        /* Wave 47: animated/pulsing/camera-fading boss callbacks (Egg Golem Hero body 0x4BED20 froze static while attacks ran!) + Rockets (0x6D5900 / 0x6CF500) */
        0x4BED20u, 0x4C4450u, 0x4A15F0u, 0x6CDF90u, 0x6D5900u, 0x6CF500u,
        /* Wave 47/48: dynamic VFX/trail/afterimage/moving/beam callbacks that only waste OW sample taps */
        0x44B310u, 0x7593B0u, 0x756520u, 0x757040u, 0x756040u, 0x756960u, 0x75AE70u, 0x75BC00u, 0x75D0F0u, 0x75D3D0u,
        0x761D80u, 0x762660u, 0x476A60u, 0x5D89B0u, 0x5D8B90u, 0x4C9190u, 0x713B00u, 0x5E25D0u, 0x754EA0u, 0x4893C0u, 0x4DCC20u,
        0x5D6BA0u, 0x5D6AA0u, 0x5CBB60u, 0x6CF960u,
        /* Stage skyboxes / camera-following backdrops (never bake into world space: player walks through the dome!) */
        0x6F2E40u, 0x4DEF00u, 0x5ADCB0u, 0x630080u, 0x6A2ED0u, 0x4AFAA0u, 0x641160u, 0x62F100u, 0x62F220u,
        /* Jast playtest 2026-12-22 (Downtown Race, level 52: "sky textures in front of you you can actually go through"): the kart stages'
         * backdrop 0x51DDC0 translates to the camera position ([0x1DD92B0 + 4*screen]) and draws dome 0x1409040; it has no Data1 that moves,
         * so the bake froze it where the race started (Vita log dtr1: OBJWORLD_CBS p0:51ddc0:1/3). Never baked. */
        0x51DDC0u,
        /* Jast 2026-12-19 (White Jungle / Green Forest pulley vine TATETUTA, main 0x6337F0): "the pulley itself just stays still but Shadow will still do
         * the animation to go up". Its handle height is not in the Data1 words ow_d1_eq compares, so the baked copy stayed at the bottom
         * (Vita log r6: OBJWORLD_CBS p0:633f30:5/35). Never baked. */
        0x633F30u,
        /* Jast 2026-12-20: Green Forest vines (ROLTUTA 5F3650, ROLTUTAT 5F4470, BANGIETUTA 5F0CF0, KARAMI 5F63F0), White Jungle vines/pulleys
         * (YOKOTUTA 631890, BANGIETUTA 633300, ROLTUTA 630180, UDREEL 6E6170/6E6320/6E63F0) mutate Data2 / NJS_OBJECT chain without changing Data1;
         * Kart Race start gantry countdown (KartStartLight 6246D0) mutates plist texture IDs 3-2-1-GO in-place while Data1 is static;
         * SAVEPOINT checkpoints (6D9EB0) have 3 separate cull spheres (cones r=18.56 vs poles/balls r=6.98), so approaching from a corner bakes cones only. */
        0x5F3650u, 0x5F4470u, 0x5F0CF0u, 0x5F63F0u, 0x631890u, 0x633300u, 0x630180u,
        0x6E6170u, 0x6E6320u, 0x6E63F0u, 0x6246D0u, 0x6D9EB0u,
        /* Jast 2026-12-19 (Chao lobby: "missing central teleporter thing you spawn on", "missing hero garden gate invisible", entered from the
         * kindergarten door). Vita logs: his visit baked 57f980 with 1 draw and 57ef30 with 15; a boot straight onto the pad bakes 57f980 with 13 draws
         * and the pad is there (/tmp/vrun/lobby3). These displays draw a different number of parts depending on where the player stands, so a bake
         * taken from the door kept 1 of 13 for good. Never baked (the lobby has frame time to spare). */
        0x57F980u, 0x57EF30u,
        /* 2026-12-29 playtest fixes:
         * - Weapons Bed 1P/2P skybox dome & cloud layer (76AF60 / 626C70 / 626DA0): camera-following BgExec; soft-restart evicted OWS_REJ and baked at respawn.
         * - Green Forest end falling rock pillars GAKE (5F23A0) & vertical lifts SHOUKOU (5F1490): mutate parent->field_40 without changing Data1.
         * - Crazy Gadget entrance/exit teleporter capsules o_cg_tube (775C90 / 7754B0): 8 independently frustum-culled parts (top cap p1 at y+92.8 entered first and baked alone). */
        0x76AF60u, 0x626C70u, 0x626DA0u,
        0x5F23A0u, 0x5F1490u,
        0x775C90u, 0x7754B0u,
    };
    memset(ow_excl_ht, 0, sizeof ow_excl_ht);
    for (unsigned i = 0; i < (unsigned)(sizeof vas / sizeof vas[0]); i++) {
        unsigned h = ((vas[i] >> 4) * 2654435761u) >> 24;
        while (ow_excl_ht[h]) h = (h + 1u) & 255u;
        ow_excl_ht[h] = vas[i];
    }
    ow_excl_inited = 1u;
}
static inline int ow_want_cb(uint32_t va) {
    if (__builtin_expect(sa2v_obj_world >= 2, 1)) {
        if (__builtin_expect(!ow_excl_inited, 0)) ow_excl_init();
        unsigned h = ((va >> 4) * 2654435761u) >> 24;
        for (;;) {
            const uint32_t e = ow_excl_ht[h];
            if (!e) return 1;
            if (e == va) return 0;
            h = (h + 1u) & 255u;
        }
    }
    switch (va) {
        /* Weapons Bed */
        case 0x76F060u:
        /* Lost Colony */
        case 0x763F00u: case 0x764400u: case 0x4F7450u: case 0x4F8EA0u:
        case 0x767860u: case 0x6CF500u: case 0x76A1C0u: case 0x7688D0u:
        /* Eternal Engine */
        case 0x788AE0u: case 0x787140u: case 0x78EC70u: case 0x78E970u:
        case 0x791180u: case 0x78C370u: case 0x7904B0u: case 0x78BF40u:
        case 0x78F7E0u: case 0x78F150u: case 0x78E350u: case 0x78ED60u:
        case 0x789610u: case 0x6C2C70u: case 0x511570u:
        /* Death Chamber */
        case 0x4F6040u: case 0x6ABF40u: case 0x6AAD40u: case 0x6B3160u:
        case 0x6AE990u: case 0x6AE8A0u: case 0x6B0B90u: case 0x6AC010u:
        case 0x6E8970u: case 0x6AEC40u:
            return 1;
        default: return 0;
    }
}

/* ---- storage ---- */
#define OW_V2_IDX0   512u     /* 512..639 in SA2V_V2_TAB (objworld base, 128 blocks: eliminates Pumpkin Hill Spot 4 OWR_TAB) */
#define OW_SH_IDX0   640u     /* 640..767 in SA2V_V2_TAB (objworld shadowed, 128 blocks) */
#define OW_MAX_BLK   128u
#define OW_MAX_SHM    16u
#define OW_SH_MAXG    16u
#define OW_SH_MAXD  2048u
_Static_assert(OW_V2_IDX0 + OW_MAX_BLK <= OW_SH_IDX0 && OW_SH_IDX0 + OW_MAX_BLK <= SA2V_V2_TAB, "objworld v2 block ranges");
#define OW_HT      2048u
#define OW_MAX_ENT 1536u
#define OW_MAX_DR  8192u
#define OW_CAP_D     96u
#define OW_CAP_DM    24u     /* Wave 48: slots 1..7 hold 24 draws so 9-24 draw scenery (Mad Space/DL/PH) bakes 8x in parallel */
#define OW_NMED       8u
#define OW_CAP_DS     8u
#define OW_NSAMP     64u     /* Wave 52: 48->64 concurrent sampler slots so Dry Lagoon Spot 4 379-entity foliage settles cleanly inside 1.0s */
#define OW_SAMP_TOT (OW_CAP_D + (OW_NMED - 1u) * OW_CAP_DM + (OW_NSAMP - OW_NMED) * OW_CAP_DS)
#define OW_POOLS     32u
#define OW_POOL_B  (512u * 1024u)
#define OW_PAGE_B  (32u * 1024u)
#define OW_PGT     1024u
#define OW_SCR_B   (256u * 1024u)
#define OW_UP_SCR_B (512u * 1024u)
#define OW_UP_SCR_S (64u * 1024u)
#define OW_UP_TOT   (OW_UP_SCR_B + (OW_NSAMP - 1u) * OW_UP_SCR_S)
#define OW_MAX_Q   1024u
#define OW_CAP_Q     32u
#define OW_CAP_QS     8u
#define OW_QSAMP_TOT (OW_CAP_Q + (OW_NSAMP - 1u) * OW_CAP_QS)
#define OWR_RETRY_BIG 0xFEu
#define OWR_RETRY_SH  0xFDu

typedef struct {
    double E[12];
    float Ef[12];
    uint32_t model;
    uint8_t tail[56];
    float cx, cy, cz, rad;
    int8_t zsign;
} ow_qrec;

enum { OWS_EMPTY = 0, OWS_NEW, OWS_S1, OWS_S2, OWS_BAKED, OWS_REJ, OWS_EXCL };
enum { OWR_NONE = 0, OWR_KIND, OWR_ALPHA, OWR_DRAWS, OWR_GEOM, OWR_PAIR, OWR_E, OWR_CONST, OWR_TEX, OWR_VB, OWR_POOL, OWR_TAB, OWR_MOVED, OWR_N };
static const char *const owr_nm[OWR_N] = { "none", "kind", "alpha", "draws", "geom", "pair", "E", "const", "tex", "vb", "pool", "tab", "moved" };

typedef struct {
    uint32_t vb, ib, off, stride, decl, vs, ps, prim, start, count, base_vertex, start_index, up_off, up_ntri;
    uint64_t geo_hash;
    uint32_t tex[SA2V_V2_NSTG];
    uint32_t rs[SA2V_GFX_RS], rs_chg[SA2V_GFX_RS / 32u];
    uint32_t ss[SA2V_V2_NSTG][SA2V_GFX_SS_TYPES]; uint16_t ss_chg[SA2V_V2_NSTG];
    uint8_t tex_chg, blend, kind, norm_mode, up_view, anim_tag, tex0_anim;
    float base_uv[2];
    float vsf[256][4], psf[224][4];
    uint32_t vs_chg[8], ps_chg[7];
    uint8_t vkind[256], pkind[224];
    double E[12];
} ow_samp;

typedef struct {
    uint32_t pool_vb, start, count, decl;
    uint32_t tex[SA2V_V2_NSTG];
    uint16_t cb, rsb, ssb;
    uint8_t texm, stride, blend, tex0_anim;
} ow_draw;

typedef struct {
    uint32_t task, cb, d1, sub_sig;
    uint32_t d1_snap[10];         /* d1[0] (action/flag) + rot[3] (0x08..0x13) + pos[3] (0x14..0x1F) + scl[3] (0x20..0x2B); skips 0x04..0x07 timer */
    float cx, cy, cz, R;          /* world bounding sphere for shadow-caster test */
    uint32_t visited, next_fr;
    uint16_t d0, q0, hslot;
    uint8_t has_b2, sh_ok_gen, sh_ok, retry_exp;
    uint8_t nd, nq, state, why, pass_tag, uses_sh, retried, need_big;
} ow_ent;

typedef struct { uint32_t key; uint16_t eidx; uint8_t st, _p; } ow_ht_t;

typedef struct {
    uint16_t cb, rsb, ssb;
    uint32_t decl, tex[SA2V_V2_NSTG];
    uint8_t texm, st, pk, ok;
    uint32_t cur, end;
} ow_page;

typedef struct { uint32_t vb, start; uint16_t didx, seq; uint8_t blend; } ow_ord_t;

static struct {
    ow_ht_t ht[OW_HT];
    ow_ent ent[OW_MAX_ENT];
    unsigned nent;
    ow_draw dr[OW_MAX_DR];
    unsigned ndr;
    ow_qrec qr[OW_MAX_Q];
    unsigned nqr;
    ow_qrec qsamp[OW_QSAMP_TOT];
    sa2v_v2_cblk cb[OW_MAX_BLK]; unsigned ncb, sent_cb;
    uint8_t cb_anim[OW_MAX_BLK];
    float cb_base_uv[OW_MAX_BLK][2];
    uint32_t anim_sent_fr;
    sa2v_v2_rsb  rsb[OW_MAX_BLK]; unsigned nrsb, sent_rs;
    sa2v_v2_ssb  ssb[OW_MAX_BLK]; unsigned nssb, sent_ss;
    uint32_t pool[OW_POOLS], pgused[OW_POOLS]; unsigned npool;
    ow_page pg[OW_PGT];
    uint8_t used_ids[65536u / 8u];

    /* concurrent OW_NSAMP=8 samplers (slot 0: 96 draws / 512 KB UP; slots 1..7: 8 draws / 64 KB UP; zero newlib heap) */
    ow_samp *samp;
    uint8_t *scr;
    uint8_t *up_buf;
    uint32_t up_used[OW_NSAMP];
    uint32_t samp_key[OW_NSAMP], samp_start_fr[OW_NSAMP];
    unsigned cur_sslot;
#if defined(__vita__)
    SceUID mem_uid;
#endif
    int mem_ok;

    /* per-frame camera & state */
    uint32_t frame_id, devgen, level, last_fc;
    uint32_t bakes_frame, bake_us_frame;
    uint32_t taps_frame, tap_us_frame;
    uint64_t tap_t0;
    uint32_t rebind_gen;
    uint16_t rb_ht[2048];   /* Wave 37: secondary (cb, pass, d1_snap) rebind index across stage_restart (0 = empty, else eidx+1) */
    uint32_t rb_ent_gen[OW_MAX_ENT];
    int have_key, rs_pending, frame_ok, cam_set, cam_clean, p24, c2_cull, has_rebind;
    uint8_t cur_pass, sub_only;
    uint16_t seq_pos;
    struct { uint32_t key, d1; uint16_t eidx, pad; } seq[4][1024]; /* Wave 34A: packed 12B sequential cursor (1 cache line for sp & sp+1) */
    uint8_t  sh_map_gen;          /* Wave 32: O(1) ow_ent_sh_mapped generation */
    ow_ht_t  dm[1024];            /* Wave 33: 8 KB direct-mapped cache for Z-sorted pass 3 & seq misses */
    uint16_t vis_ent[1024];
    unsigned n_vis;
    float camV[12], cam_e[16][4];
    double camVi[12];
    int camVi_ok;
    /* Wave 14: pass-hoisted frustum constants */
    int fr_ok;
    float fr_560, fr_564, fr_568, fr_56c, fr_570, fr_574, fr_k0, fr_k4;
    /* Wave 12: per-pass compacted shadow casters + global caster AABB (eliminates 256-entry guest scan per baked object) */
    uint32_t sh_n;
    float sh_lo[3], sh_hi[3];
    float sh_c[64][4];
    /* Wave 31: Core 2 SA2V_V2H_SH shadow-caster offload + animated tex0 override (AM 0x4D54F0) */
    uint8_t  sh_k[64];
    uint8_t  sh_prep_state, sh_ncas, sh_stg[5], vis_has_sh;
    sa2v_lmt_shc sh_cas[SA2V_LMT_MAXSHC];
    struct { uint32_t bvs, bps, svs, sps; } sh_map[OW_MAX_SHM];
    unsigned n_sh_map;
    uint32_t cb_sh_vs[OW_MAX_BLK], cb_sh_ps[OW_MAX_BLK];
    ow_ent  *sh_learn_ent;
    unsigned sh_learn_di;
    uint32_t anim_tex0;
    uint64_t sh_c2_ent, sh_c2_dr;

    /* active sampling call */
    ow_ent *cur;
    uint32_t cur_sh0, cur_q0, cur_dc0;
    const uint8_t *g;
    unsigned cur_di;
    uint8_t cur_bad;
    void (*prev_tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *);
    void (*prev_tap_up)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t);

    /* stats */
    uint64_t baked_ent, baked_dr, baked_verts, skipped_calls, sh_stock, sh_uses_ent, moved_drops, geo_eq_ok, q_replayed, frust_culled;
    uint64_t v2_runs, v2_dr_in, v2_dr_out, v2_fb, resets;
    uint64_t rej[OWR_N], kind_seen[4], pass_baked[4];
    struct { uint32_t cb; uint16_t reg; uint8_t ps; } const_rej[8];
    unsigned n_const_rej;
    struct { uint32_t cb; uint8_t zw, at, sb, db; } alpha_rej[8];
    unsigned n_alpha_rej;
    uint32_t qrej[6];   /* ow_q_sample reject sub-reasons: [0]cap [1]nq_chg [2]ptr8 [3]ztol [4]tail [5]E */
    uint32_t grej[4];   /* OWR_GEOM sub-reasons: [0]kind/meta [1]vbib/hash [2]up_meta [3]up_nonpos */
    struct { uint32_t cb; uint8_t why; uint16_t n; } rej_cb[12];
    unsigned n_rej_cb;
} OW;

static inline ow_samp *ow_slot_samp(unsigned s) {
    if (s == 0u) return OW.samp;
    if (s < OW_NMED) return OW.samp + OW_CAP_D + (s - 1u) * OW_CAP_DM;
    return OW.samp + OW_CAP_D + (OW_NMED - 1u) * OW_CAP_DM + (s - OW_NMED) * OW_CAP_DS;
}
static inline unsigned ow_slot_cap_d(unsigned s) { return (s == 0u) ? OW_CAP_D : (s < OW_NMED ? OW_CAP_DM : OW_CAP_DS); }
static inline uint8_t *ow_slot_up(unsigned s) { return OW.up_buf + (s ? (OW_UP_SCR_B + (s - 1u) * OW_UP_SCR_S) : 0u); }
static inline uint32_t ow_slot_up_cap(unsigned s) { return s ? OW_UP_SCR_S : OW_UP_SCR_B; }
static inline ow_qrec *ow_slot_qsamp(unsigned s) { return OW.qsamp + (s ? (OW_CAP_Q + (s - 1u) * OW_CAP_QS) : 0u); }
static inline unsigned ow_slot_cap_q(unsigned s) { return s ? OW_CAP_QS : OW_CAP_Q; }
static int ow_slot_find(uint32_t key) {
    for (unsigned s = 0; s < OW_NSAMP; s++) if (OW.samp_key[s] == key) return (int)s;
    return -1;
}
static int ow_slot_claim(uint32_t key, int need_big) {
    if (need_big >= 2) {
        if (!OW.samp_key[0]) { OW.samp_key[0] = key; OW.samp_start_fr[0] = OW.frame_id; return 0; }
        return -1;
    }
    if (need_big == 1) {
        for (unsigned s = 1u; s < OW_NMED; s++) if (!OW.samp_key[s]) { OW.samp_key[s] = key; OW.samp_start_fr[s] = OW.frame_id; return (int)s; }
        if (!OW.samp_key[0]) { OW.samp_key[0] = key; OW.samp_start_fr[0] = OW.frame_id; return 0; }
        return -1;
    }
    /* prefer small slots 8..31 first, then medium 1..7, then big slot 0 */
    for (unsigned s = OW_NMED; s < OW_NSAMP; s++) if (!OW.samp_key[s]) { OW.samp_key[s] = key; OW.samp_start_fr[s] = OW.frame_id; return (int)s; }
    for (unsigned s = 1u; s < OW_NMED; s++) if (!OW.samp_key[s]) { OW.samp_key[s] = key; OW.samp_start_fr[s] = OW.frame_id; return (int)s; }
    if (!OW.samp_key[0]) { OW.samp_key[0] = key; OW.samp_start_fr[0] = OW.frame_id; return 0; }
    return -1;
}
static int ow_alloc_mem(void) {
    if (OW.mem_ok) return OW.mem_ok > 0;
    const size_t sb = (size_t)OW_SAMP_TOT * sizeof(ow_samp);
    const size_t tot = ((sb + OW_SCR_B + OW_UP_TOT + 4095u) & ~4095u);
#if defined(__vita__)
    OW.mem_uid = sceKernelAllocMemBlock("sa2v_objworld", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)tot, NULL);
    if (OW.mem_uid < 0) { OW.mem_ok = -1; return 0; }
    void *base = NULL;
    if (sceKernelGetMemBlockBase(OW.mem_uid, &base) < 0 || !base) { sceKernelFreeMemBlock(OW.mem_uid); OW.mem_uid = -1; OW.mem_ok = -1; return 0; }
    OW.samp = (ow_samp *)base;
    OW.scr = (uint8_t *)base + sb;
    OW.up_buf = OW.scr + OW_SCR_B;
#else
    void *base = calloc(1, tot);
    if (!base) { OW.mem_ok = -1; return 0; }
    OW.samp = (ow_samp *)base;
    OW.scr = (uint8_t *)base + sb;
    OW.up_buf = OW.scr + OW_SCR_B;
#endif
    OW.mem_ok = 1;
    return 1;
}
void sa2v_ow_prealloc(void) { (void)ow_alloc_mem(); }

static inline int ow_want_task_cb(const uint8_t *g, uint32_t task, uint32_t va) {
    if (!ow_want_cb(va)) return 0;
    /* Never bake camera-following BgExec skyboxes (task->Name == 0x008BAF70) except Eternal Engine 0x787140. */
    if (va != 0x787140u && task >= 0x10000u && ow_rd32(g + task + 0x44u) == 0x008BAF70u) return 0;
    return 1;
}
static void ow_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
static void ow_tap_up(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes);
static void ow_sh_learn_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g);
static void ow_sh_learn_tap_up(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes);
static inline int ow_is_own_tap(void (*fn)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *)) {
    return fn == ow_tap || fn == ow_sh_learn_tap;
}
static inline int ow_is_own_tap_up(void (*fn)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t)) {
    return fn == ow_tap_up || fn == ow_sh_learn_tap_up;
}
static inline void ow_tap_install(void (*tap)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *),
                                  void (*tap_up)(int, const sa2v_gfx_state *, const sa2v_gfx_draw *, const void *, uint32_t, const void *, uint32_t)) {
    if (!ow_is_own_tap(sa2v_d3d9_lbk_tap)) OW.prev_tap = sa2v_d3d9_lbk_tap;
    if (!ow_is_own_tap_up(sa2v_d3d9_lbk_tap_up)) OW.prev_tap_up = sa2v_d3d9_lbk_tap_up;
    sa2v_d3d9_lbk_tap = tap;
    sa2v_d3d9_lbk_tap_up = tap_up;
}
static inline void ow_tap_restore(void) {
    if (ow_is_own_tap(sa2v_d3d9_lbk_tap)) sa2v_d3d9_lbk_tap = OW.prev_tap;
    if (ow_is_own_tap_up(sa2v_d3d9_lbk_tap_up)) sa2v_d3d9_lbk_tap_up = OW.prev_tap_up;
    OW.prev_tap = NULL;
    OW.prev_tap_up = NULL;
}

static void ow_reset(uint32_t lvl, uint32_t dg, int dev_lost) {
    ow_tap_restore();
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) sa2v_d3d9_v2_land(NULL, NULL, 0);
    memset(OW.ht, 0, sizeof OW.ht);
    memset(OW.ent, 0, sizeof OW.ent);
    OW.nent = 0;
    OW.ndr = 0; OW.nqr = 0; OW.ncb = OW.nrsb = OW.nssb = 0;
    OW.sent_cb = OW.sent_rs = OW.sent_ss = 0;
    memset(OW.cb_anim, 0, sizeof OW.cb_anim);
    memset(OW.cb_base_uv, 0, sizeof OW.cb_base_uv);
    memset(OW.cb_sh_vs, 0, sizeof OW.cb_sh_vs);
    memset(OW.cb_sh_ps, 0, sizeof OW.cb_sh_ps);
    memset(OW.sh_map, 0, sizeof OW.sh_map);
    OW.n_sh_map = 0u;
    OW.sh_learn_ent = NULL; OW.sh_prep_state = 0u; OW.sh_ncas = 0u; OW.vis_has_sh = 0u; OW.anim_tex0 = 0u;
    OW.anim_sent_fr = 0u;
    memset(OW.pg, 0, sizeof OW.pg);
    memset(OW.pgused, 0, sizeof OW.pgused);
    memset(OW.used_ids, 0, sizeof OW.used_ids);
    if (dev_lost) { memset(OW.pool, 0, sizeof OW.pool); OW.npool = 0; }
    OW.cur = NULL; memset(OW.samp_key, 0, sizeof OW.samp_key); memset(OW.samp_start_fr, 0, sizeof OW.samp_start_fr); memset(OW.up_used, 0, sizeof OW.up_used); OW.rs_pending = 0;
    memset(OW.seq, 0, sizeof OW.seq); memset(OW.dm, 0, sizeof OW.dm); OW.seq_pos = 0; OW.cam_clean = 0; OW.sh_map_gen++;
    OW.n_const_rej = 0; OW.n_alpha_rej = 0; OW.n_rej_cb = 0;
    memset(OW.qrej, 0, sizeof OW.qrej); memset(OW.grej, 0, sizeof OW.grej);
    OW.level = lvl; OW.devgen = dg; OW.have_key = 1; OW.has_rebind = 0;
    OW.resets++;
}
/* Release all GPU VB pools (up to 16 MB CDRAM) on stage exit (0x41C150) so menus/rewards never hit CDRAM/LPDDR OOM. */
void sa2v_ow_release_pools(void) {
    if (!OW.have_key && !OW.npool) return;
    ow_reset(0u, sa2v_d3d9_lbk_devgen(), 0);
    OW.have_key = 0;
    for (unsigned k = 0; k < OW_POOLS; k++) {
        const uint32_t id = OW.pool[k];
        OW.pool[k] = 0;
        if (id) sa2v_d3d9_lbk_vb_free(id);
    }
    OW.npool = 0;
}

static inline uint32_t ow_rb_hash(uint32_t cb, uint8_t pass_tag, const uint32_t d1[10]) {
    uint32_t h = cb ^ ((uint32_t)pass_tag * 0x9E3779B9u);
    const unsigned i0 = (cb == 0x657F60u || cb == 0x6246D0u) ? 1u : 0u;
    for (unsigned i = i0; i < 10u; i++) h = (h * 16777619u) ^ d1[i];
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15;
    return h;
}
static inline uint32_t ow_rb_sub_hash(uint32_t cb, uint8_t pass_tag, uint32_t sub_sig) {
    uint32_t h = cb ^ ((uint32_t)pass_tag * 0x9E3779B9u) ^ 0x5A5A5A5Au;
    h = (h * 16777619u) ^ sub_sig;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15;
    return h;
}

/* Wave 37/38: on in-stage respawn (stage_restart, same lvl & devgen, no destroyed VBs/textures), keep all baked pools/draws/blocks
 * intact and index BOTH outer entities (by cb, pass_tag, d1_snap) AND sub-entities (by cb, pass_tag, sub_sig) so respawned tasks re-bind on Frame 1! */
static void ow_soft_restart(uint32_t fc) {
    ow_tap_restore();
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) sa2v_d3d9_v2_land(NULL, NULL, 0);
    memset(OW.ht, 0, sizeof OW.ht);
    memset(OW.dm, 0, sizeof OW.dm);
    memset(OW.seq, 0, sizeof OW.seq);
    OW.seq_pos = 0; OW.cam_clean = 0;
    OW.cur = NULL; OW.sh_learn_ent = NULL;
    memset(OW.samp_key, 0, sizeof OW.samp_key);
    memset(OW.samp_start_fr, 0, sizeof OW.samp_start_fr);
    memset(OW.up_used, 0, sizeof OW.up_used);
    memset(OW.rb_ht, 0, sizeof OW.rb_ht);
    OW.rebind_gen++;
    if (OW.rebind_gen == 0u) { memset(OW.rb_ent_gen, 0, sizeof OW.rb_ent_gen); OW.rebind_gen = 1u; }
    /* Wave 39: compact OW.ent[] to keep only OWS_BAKED entries so dead OWS_REJ/OWS_NEW slots don't fill OW_MAX_ENT. */
    unsigned indexed = 0u, dst = 0u;
    for (unsigned i = 0; i < OW.nent; i++) {
        if (OW.ent[i].state != OWS_BAKED || !OW.ent[i].cb) continue;
        if (dst != i) {
            OW.ent[dst] = OW.ent[i];
            OW.rb_ent_gen[dst] = OW.rb_ent_gen[i];
        }
        OW.ent[dst].hslot = OW_HT;
        const ow_ent *e = &OW.ent[dst];
        const uint32_t h = (e->task & 0x20000000u)
            ? ow_rb_sub_hash(e->cb, e->pass_tag, e->sub_sig)
            : ow_rb_hash(e->cb, e->pass_tag, e->d1_snap);
        for (unsigned p = 0; p < 2048u; p++) {
            const unsigned s = (h + p) & 2047u;
            if (!OW.rb_ht[s]) { OW.rb_ht[s] = (uint16_t)(dst + 1u); indexed++; break; }
        }
        dst++;
    }
    if (dst < OW.nent) memset(&OW.ent[dst], 0, (OW.nent - dst) * sizeof OW.ent[0]);
    OW.nent = dst;
    OW.has_rebind = indexed > 0u;
    OW.last_fc = fc;
}

static inline void ow_set_state(ow_ent *e, uint8_t st) {
    e->state = st;
    if (e->hslot < OW_HT && OW.ht[e->hslot].key == e->task) OW.ht[e->hslot].st = st;
    const unsigned dms = (((e->task >> 4) ^ (e->task >> 28)) * 2654435761u) >> 22;
    if (OW.dm[dms].key == e->task) OW.dm[dms].st = st;
}

void sa2v_ow_destroy(uint32_t id) {
    if (!OW.have_key || !id || id >= 65536u) return;
    if (OW.used_ids[id >> 3] & (1u << (id & 7u))) {
        if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) sa2v_d3d9_v2_land(NULL, NULL, 0);
        int hit_pool = 0;
        for (unsigned k = 0; k < OW_POOLS; k++) if (OW.pool[k] == id) { OW.pool[k] = 0; OW.pgused[k] = 0; hit_pool = 1; }
        if (hit_pool) {
            OW.rs_pending = 1;
            return;
        }
        /* Wave 16/39: per-entity invalidation (fence Core 2 first, check pool_vb, decl, tex, vs, ps!) */
        for (unsigned i = 0; i < OW.nent; i++) {
            ow_ent *e = &OW.ent[i];
            if (e->state == OWS_S1 || e->state == OWS_S2) { ow_set_state(e, OWS_NEW); continue; }
            if (e->state != OWS_BAKED) continue;
            int ref = 0;
            for (unsigned k = 0; k < e->nd && !ref; k++) {
                const ow_draw *d = &OW.dr[e->d0 + k];
                if (d->pool_vb == id || d->decl == id) { ref = 1; break; }
                if (d->cb < OW.ncb && (OW.cb[d->cb].vs == id || OW.cb[d->cb].ps == id)) { ref = 1; break; }
                for (unsigned s = 0; s < SA2V_V2_NSTG; s++) if (d->tex[s] == id) { ref = 1; break; }
            }
            if (ref) ow_set_state(e, OWS_REJ);
        }
        OW.used_ids[id >> 3] &= (uint8_t)~(1u << (id & 7u));
    }
}

static __attribute__((noinline)) int ow_probe_idx(uint32_t key, uint8_t *st_out, uint16_t *eidx_out) {
    const unsigned h = ((key >> 4) * 2654435761u) >> (32 - 11);
    for (unsigned k = 0; k < OW_HT; k++) {
        const unsigned idx = (h + k) & (OW_HT - 1u);
        const ow_ht_t ht = OW.ht[idx];
        if (ht.st == OWS_EMPTY) { *st_out = OWS_EMPTY; return (int)idx; }
        if (ht.key == key) { *st_out = ht.st; *eidx_out = ht.eidx; return (int)idx; }
    }
    return -1;
}
static inline ow_ent *ow_find(uint32_t key, int create) {
    (void)create;
    uint8_t st = OWS_EMPTY; uint16_t eidx = 0;
    const int slot = ow_probe_idx(key, &st, &eidx);
    return (slot >= 0 && st != OWS_EMPTY) ? &OW.ent[eidx] : NULL;
}

static inline __attribute__((always_inline, optimize("no-tree-vectorize"))) int ow_eq32(const void *a_, const void *b_, unsigned nw) {
    /* Wave 32: force scalar ARM 32-bit XOR-OR (no-tree-vectorize + asm barrier prevents GCC -O3 NEON->ARM vmov stalls) */
    typedef uint32_t __attribute__((may_alias, aligned(1))) ow_u32u;
    const ow_u32u *a = (const ow_u32u *)a_, *b = (const ow_u32u *)b_;
    uint32_t d = 0;
    for (unsigned i = 0; i < nw; i++) {
        d |= a[i] ^ b[i];
        __asm__ volatile("" : "+r"(d));
    }
    return d == 0u;
}

static inline __attribute__((always_inline, optimize("no-tree-vectorize"))) int ow_d1_eq(const uint8_t *g, uint32_t d1, uint32_t cb, const uint32_t snap[10]) {
    if (!d1) {
        uint32_t acc = 0;
        for (unsigned i = 0; i < 10u; i++) acc |= snap[i];
        return acc == 0u;
    }
    const uint32_t w0 = (cb == 0x580940u) ? 0u : ow_rd32(g + d1);
    if (w0 != snap[0]) return 0;
    if (cb == 0x569DC0u || cb == 0x569B80u) {
        /* 0x569A10 increments d1+0x10 (rotZ) every tick; 0x569DC0 never reads it, and swaying 0x569B80 trees fail E_k check */
        return ow_eq32(g + d1 + 0x08u, snap + 1, 2u) && ow_eq32(g + d1 + 0x14u, snap + 4, 6u);
    }
    return ow_eq32(g + d1 + 0x08u, snap + 1, 9u);
}

static void ow_d1_read(const uint8_t *g, uint32_t d1, uint32_t cb, uint32_t out[10]) {
    if (!d1) { memset(out, 0, 40); return; }
    out[0] = (cb == 0x580940u) ? 0u : ow_rd32(g + d1); /* Action/NextAction/Index/Status */
    memcpy(out + 1, g + d1 + 0x08u, 36);               /* Rotation[3] + Position[3] + Scale[3]; skips 0x04..0x07 timer */
    if (cb == 0x569DC0u || cb == 0x569B80u) out[3] = 0u;
}

static int ow_shadowed(const uint8_t *g, float cx, float cy, float cz, float R) {
    (void)g;
    const uint32_t n = OW.sh_n;
    if (!n) return 0;
    const float r2 = R + 2.0f;
    if (cx + r2 < OW.sh_lo[0] || cx - r2 > OW.sh_hi[0] ||
        cy + r2 < OW.sh_lo[1] || cy - r2 > OW.sh_hi[1] ||
        cz + r2 < OW.sh_lo[2] || cz - r2 > OW.sh_hi[2]) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const float dx = OW.sh_c[i][0] - cx, dy = OW.sh_c[i][1] - cy, dz = OW.sh_c[i][2] - cz;
        const float s = OW.sh_c[i][3] + r2;
        if (!(dx * dx + dy * dy + dz * dz > s * s)) return 1;
    }
    return 0;
}

static int ow_sh_lookup(uint32_t bvs, uint32_t bps, uint32_t *svs, uint32_t *sps) {
    for (unsigned i = 0; i < OW.n_sh_map; i++) {
        if (OW.sh_map[i].bvs == bvs && OW.sh_map[i].bps == bps) {
            if (svs) *svs = OW.sh_map[i].svs;
            if (sps) *sps = OW.sh_map[i].sps;
            return 1;
        }
    }
    return 0;
}
static void ow_sh_record(uint32_t bvs, uint32_t bps, uint32_t svs, uint32_t sps) {
    if (!bvs || !bps || !svs || !sps) return;
    for (unsigned i = 0; i < OW.n_sh_map; i++)
        if (OW.sh_map[i].bvs == bvs && OW.sh_map[i].bps == bps) return;
    if (OW.n_sh_map < OW_MAX_SHM) {
        OW.sh_map[OW.n_sh_map].bvs = bvs; OW.sh_map[OW.n_sh_map].bps = bps;
        OW.sh_map[OW.n_sh_map].svs = svs; OW.sh_map[OW.n_sh_map].sps = sps;
        OW.n_sh_map++;
        OW.sh_map_gen++;
    }
}
static int ow_sh_proj_ok(const sa2v_gfx_state *st, int nsel) {
    if (nsel <= 0 || nsel > 5) return 0;
    if (fabsf(st->vsf[155][0] - (float)(nsel + 1)) > 0.01f) return 0;
    if (OW.camVi_ok) {
        const uint32_t cm = ow_rd32(OW.g + 0x019ED374u);
        if (cm >= 0x10000u) {
            double MV[12], E[12], W[12], S[12];
            for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) MV[4 * r + c] = (double)st->vsf[r][c];
            ow_mul34(OW.camVi, MV, E);
            float wf[12]; memcpy(wf, OW.g + cm, 48u);
            for (int k = 0; k < 12; k++) W[k] = (double)wf[k];
            ow_mul34(W, E, S);
            for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) {
                const float lv = st->vsf[164 + r][c];
                if (fabs(S[4 * r + c] - (double)lv) > 1e-2 * (1.0 + fabs((double)lv))) return 0;
            }
        }
    }
    return 1;
}
static void ow_sh_learn_one(const sa2v_gfx_state *st) {
    ow_ent *e = OW.sh_learn_ent;
    if (!e) return;
    const unsigned di = OW.sh_learn_di++;
    if (di >= e->nd) return;
    const int nsel = (int16_t)gc_rd16(OW.g + 0x01A5A3F0u);
    if (!ow_sh_proj_ok(st, nsel)) return;
    const ow_draw *bd = &OW.dr[e->d0 + di];
    if (bd->cb >= OW.ncb) return;
    const uint32_t bvs0 = OW.cb[OW.dr[e->d0].cb].vs, bps0 = OW.cb[OW.dr[e->d0].cb].ps;
    int same_pair = 1;
    for (unsigned k = 1; k < e->nd; k++) {
        const ow_draw *dk = &OW.dr[e->d0 + k];
        if (OW.cb[dk->cb].vs != bvs0 || OW.cb[dk->cb].ps != bps0) { same_pair = 0; break; }
    }
    if (!same_pair && bd->decl != st->decl) return;
    ow_sh_record(OW.cb[bd->cb].vs, OW.cb[bd->cb].ps, st->vs, st->ps);
}
static void ow_sh_learn_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    if (OW.prev_tap && !ow_is_own_tap(OW.prev_tap)) OW.prev_tap(kind, st, g);
    ow_sh_learn_one(st);
}
static void ow_sh_learn_tap_up(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g,
                               const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes) {
    if (OW.prev_tap_up && !ow_is_own_tap_up(OW.prev_tap_up)) OW.prev_tap_up(kind, st, g, vtx, vbytes, idx, ibytes);
    ow_sh_learn_one(st);
}
static uint32_t ow_map_bc58(const uint8_t *g, uint32_t k) {
    for (unsigned i = 0; i < 6u; i++) if (ow_rd32(g + 0x0174BC58u + 8u * i) == k) return ow_rd32(g + 0x0174BC5Cu + 8u * i);
    return 0u;
}
static int ow_sh_prep(const uint8_t *g) {
    if (OW.sh_prep_state) return OW.sh_prep_state == 1u;
    OW.sh_prep_state = 2u;
    if (!&sa2v_d3d9_lbk_tex_id || !OW.sh_n || OW.sh_n > SA2V_LMT_MAXSHC) return 0;
    const uint32_t rs = ow_rd32(g + 0x01A557BCu), t_filt = ow_rd32(g + 0x0174C1CCu), t_addr = ow_rd32(g + 0x0174C1C0u);
    if (rs < 0x10000u || t_filt < 0x10000u || t_addr < 0x10000u) return 0;
    const uint8_t ov = g[0x01A557A4u];
    const uint32_t sv2 = ow_rd32(g + rs + 0x628u), sv5 = ow_rd32(g + rs + 0x634u);
    if (sv2 >= 16u || sv5 >= 16u) return 0;
    const uint32_t addru = ow_rd32(g + t_addr + 8u * 3u + 4u);
    const uint32_t addrw = ow_rd32(g + t_addr + 8u * sv5 + 4u);
    const uint32_t mipf  = ow_rd32(g + t_filt + 8u * sv2 + 4u);
    for (unsigned slot = 0; slot < 5u; slot++) {
        const int16_t stg = (int16_t)gc_rd16(g + 0x017145BCu + 2u * slot);
        if (stg < 2 || stg >= (int16_t)SA2V_GFX_SAMPLERS) return 0;
        OW.sh_stg[slot] = (uint8_t)stg;
    }
    for (uint32_t i = 0; i < OW.sh_n; i++) {
        const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)OW.sh_k[i];
        const uint32_t mat = ow_rd32(c + 0x14u);
        if (mat < 0x10000u || ow_rd32(g + mat + 0x18u) != 0xFFFFFFFFu) return 0;
        sa2v_lmt_shc *o = &OW.sh_cas[i];
        memset(o, 0, sizeof *o);
        o->x = ow_rdf(c + 4u); o->y = ow_rdf(c + 8u); o->z = ow_rdf(c + 12u); o->r = ow_rdf(c + 16u);
        const uint32_t tw = ow_rd32(g + mat);
        if (tw) {
            if (tw < 0x10000u) return 0;
            const int64_t tid = sa2v_d3d9_lbk_tex_id(ow_rd32(g + tw + 0x0Cu));
            if (tid < 0) return 0;
            o->tex = (uint32_t)tid;
            const uint32_t k3 = (ov & 4u) ? ow_rd32(g + 0x01A557B0u) : ow_rd32(g + mat + 0x0Cu);
            const uint32_t k4 = (ov & 8u) ? ow_rd32(g + 0x01A557B4u) : ow_rd32(g + mat + 0x10u);
            const uint32_t sv0 = ow_map_bc58(g, k3), sv1 = ow_map_bc58(g, k4);
            if (sv0 >= 16u || sv1 >= 16u) return 0;
            o->ss[0] = addru; o->ss[1] = addru; o->ss[2] = addrw; o->ss[3] = 0u;
            o->ss[4] = ow_rd32(g + t_filt + 8u * sv1 + 4u);
            o->ss[5] = ow_rd32(g + t_filt + 8u * sv0 + 4u);
            o->ss[6] = mipf;
            o->ss_valid = 1u;
        }
        const uint32_t cm = ow_rd32(c + 0x1Cu);
        if (cm >= 0x10000u) { memcpy(o->proj, g + cm, 48u); o->cm_valid = 1u; }
    }
    OW.sh_ncas = (uint8_t)OW.sh_n;
    OW.sh_prep_state = 1u;
    return 1;
}
static int ow_ent_sh_mapped(ow_ent *e) {
    if (!e->nd) return 0;
    const uint8_t gen = OW.sh_map_gen ? OW.sh_map_gen : 1u;
    if (__builtin_expect(e->sh_ok_gen == gen, 1)) return e->sh_ok;
    int ok = 1;
    for (unsigned k = 0; k < e->nd; k++) {
        const ow_draw *d = &OW.dr[e->d0 + k];
        if (!d->count) continue;
        if (d->cb >= OW.ncb || !ow_sh_lookup(OW.cb[d->cb].vs, OW.cb[d->cb].ps, NULL, NULL)) { ok = 0; break; }
    }
    e->sh_ok = (uint8_t)ok;
    e->sh_ok_gen = gen;
    return ok;
}
static __attribute__((noinline)) int ow_can_sh_c2(const uint8_t *g, ow_ent *e) {
    if (!OW.c2_cull || e->has_b2 || !e->nd) return 0;
    if (!OW.sh_n || OW.sh_n > SA2V_LMT_MAXSHC) return 0;
    if ((int16_t)gc_rd16(g + 0x01A5A3F0u) != 0) return 0;
    if (!ow_ent_sh_mapped(e)) return 0;
    return ow_sh_prep(g);
}
void sa2v_ow_anim_tex0_set(uint32_t tex_id) { OW.anim_tex0 = tex_id; }
void sa2v_ow_anim_dirty(void) { OW.anim_sent_fr = 0u; }
int sa2v_ow_ensure_cam(const uint8_t *g) {
    if (!OW.frame_ok || !sa2v_obj_world) return 0;
    if (OW.cam_set) return 1;
    const uint32_t top = ow_rd32(g + 0x01A557FCu);
    if (top < 0x10000u) return 0;
    memcpy(OW.camV, g + top, 48);
    double Vd[12]; for (int i = 0; i < 12; i++) Vd[i] = (double)OW.camV[i];
    OW.camVi_ok = ow_inv34(Vd, OW.camVi);
    OW.fr_560 = ow_rdf(g + 0x02670560u); OW.fr_564 = ow_rdf(g + 0x02670564u);
    OW.fr_568 = ow_rdf(g + 0x02670568u); OW.fr_56c = ow_rdf(g + 0x0267056Cu);
    OW.fr_570 = ow_rdf(g + 0x02670570u); OW.fr_574 = ow_rdf(g + 0x02670574u);
    OW.fr_k0  = ow_rdf(g + 0x02670300u); OW.fr_k4  = ow_rdf(g + 0x02670304u);
    OW.fr_ok  = ((ow_rd32(g + 0x025F02D8u) & 0x100u) != 0u) && (OW.fr_564 > 0.0f && OW.fr_560 > OW.fr_564);
    OW.cam_set = 1;
    return 1;
}
void sa2v_ow_flush_now(const uint8_t *g) {
    if (OW.n_vis) ow_flush_vis(g, OW.cur_pass);
}

/* ---- intern tables ---- */
static unsigned ow_intern_cb(const sa2v_v2_cblk *b, uint8_t anim_tag, const float base_uv[2]) {
    for (unsigned i = 0; i < OW.ncb; i++) {
        if (OW.cb_anim[i] != anim_tag || OW.cb[i].vs != b->vs || OW.cb[i].ps != b->ps || OW.cb[i].n != b->n) continue;
        if (!anim_tag) {
            if (!memcmp(OW.cb[i].r, b->r, b->n * sizeof b->r[0])) return i;
        } else {
            if (anim_tag <= 8u && (OW.cb_base_uv[i][0] != base_uv[0] || OW.cb_base_uv[i][1] != base_uv[1])) continue;
            int eq = 1;
            for (unsigned k = 0; k < b->n; k++) {
                const sa2v_v2_creg *a = &OW.cb[i].r[k], *c = &b->r[k];
                if (a->reg != c->reg || a->ps != c->ps || a->kind != c->kind) { eq = 0; break; }
                if (a->kind) continue;
                if (!a->ps && anim_tag <= 8u && (a->reg == 160u || a->reg == 161u)) {
                    if (memcmp(a->v, c->v, 12u) != 0) { eq = 0; break; }
                } else if (!a->ps && anim_tag == 9u && a->reg == 66u) {
                    continue;
                } else {
                    if (memcmp(a->v, c->v, 16u) != 0) { eq = 0; break; }
                }
            }
            if (eq) return i;
        }
    }
    if (OW.ncb >= OW_MAX_BLK) return 0xFFFFu;
    OW.cb[OW.ncb] = *b;
    OW.cb_anim[OW.ncb] = anim_tag;
    OW.cb_base_uv[OW.ncb][0] = base_uv[0];
    OW.cb_base_uv[OW.ncb][1] = base_uv[1];
    return OW.ncb++;
}
static unsigned ow_intern_rsb(const sa2v_v2_rsb *b) {
    for (unsigned i = 0; i < OW.nrsb; i++) if (!memcmp(&OW.rsb[i], b, sizeof *b)) return i;
    if (OW.nrsb >= OW_MAX_BLK) return 0xFFFFu;
    OW.rsb[OW.nrsb] = *b; return OW.nrsb++;
}
static unsigned ow_intern_ssb(const sa2v_v2_ssb *b) {
    for (unsigned i = 0; i < OW.nssb; i++) if (!memcmp(&OW.ssb[i], b, sizeof *b)) return i;
    if (OW.nssb >= OW_MAX_BLK) return 0xFFFFu;
    OW.ssb[OW.nssb] = *b; return OW.nssb++;
}

static int ow_page_alloc(const ow_draw *bd, uint32_t st_, uint32_t bytes, unsigned *ppk, uint32_t *pat) {
    if (bytes + st_ > OW_POOL_B) return 0;
    uint32_t h = 2166136261u;
    h = (h ^ bd->cb) * 16777619u; h = (h ^ bd->rsb) * 16777619u; h = (h ^ bd->ssb) * 16777619u;
    h = (h ^ bd->decl) * 16777619u; h = (h ^ st_) * 16777619u; h = (h ^ bd->texm) * 16777619u;
    for (unsigned t = 0; t < SA2V_V2_NSTG; t++) h = (h ^ bd->tex[t]) * 16777619u;
    ow_page *pg = NULL;
    for (unsigned n = 0, i = h & (OW_PGT - 1u); n < OW_PGT; n++, i = (i + 1u) & (OW_PGT - 1u)) {
        ow_page *q = &OW.pg[i];
        if (!q->ok) {
            pg = q; q->ok = 1; q->cb = bd->cb; q->rsb = bd->rsb; q->ssb = bd->ssb; q->decl = bd->decl;
            q->st = (uint8_t)st_; q->texm = bd->texm; memcpy(q->tex, bd->tex, sizeof q->tex); q->cur = q->end = 0; break;
        }
        if (q->cb == bd->cb && q->rsb == bd->rsb && q->ssb == bd->ssb && q->decl == bd->decl &&
            q->st == st_ && q->texm == bd->texm && !memcmp(q->tex, bd->tex, sizeof q->tex)) { pg = q; break; }
    }
    if (!pg) return 0;
    uint32_t at = (pg->cur + st_ - 1u) / st_ * st_;
    if (!pg->end || !OW.pool[pg->pk] || at + bytes > pg->end) {
        const uint32_t need_pg = ((bytes + st_ + OW_PAGE_B - 1u) / OW_PAGE_B) * OW_PAGE_B;
        unsigned k;
        for (k = 0; k < OW_POOLS; k++) if (OW.pool[k] && OW.pgused[k] + need_pg <= OW_POOL_B) break;
        if (k == OW_POOLS) {
            for (k = 0; k < OW_POOLS; k++) if (!OW.pool[k]) break;
            if (k == OW_POOLS) return 0;
            OW.pool[k] = sa2v_d3d9_lbk_vb_new(OW_POOL_B);
            if (!OW.pool[k]) return 0;
            if (OW.npool < k + 1u) OW.npool = k + 1u;
            OW.pgused[k] = 0;
        }
        pg->pk = (uint8_t)k; pg->cur = OW.pgused[k]; pg->end = OW.pgused[k] + need_pg; OW.pgused[k] += need_pg;
        at = (pg->cur + st_ - 1u) / st_ * st_;
        if (at + bytes > pg->end) return 0;
    }
    pg->cur = at + bytes; *ppk = pg->pk; *pat = at; return 1;
}

static void ow_note_arej(uint32_t cb, uint8_t zw, uint8_t at, uint8_t sb, uint8_t db) {
    for (unsigned i = 0; i < OW.n_alpha_rej; i++)
        if (OW.alpha_rej[i].cb == cb && OW.alpha_rej[i].zw == zw && OW.alpha_rej[i].db == db) return;
    if (OW.n_alpha_rej < 8u) {
        OW.alpha_rej[OW.n_alpha_rej].cb = cb; OW.alpha_rej[OW.n_alpha_rej].zw = zw;
        OW.alpha_rej[OW.n_alpha_rej].at = at; OW.alpha_rej[OW.n_alpha_rej].sb = sb; OW.alpha_rej[OW.n_alpha_rej].db = db;
        OW.n_alpha_rej++;
    }
}
static __attribute__((noinline, cold)) void ow_note_rcb(uint32_t cb, uint8_t why) {
    for (unsigned i = 0; i < OW.n_rej_cb; i++)
        if (OW.rej_cb[i].cb == cb && OW.rej_cb[i].why == why) { OW.rej_cb[i].n++; return; }
    if (OW.n_rej_cb < 12u) { OW.rej_cb[OW.n_rej_cb].cb = cb; OW.rej_cb[OW.n_rej_cb].why = why; OW.rej_cb[OW.n_rej_cb].n = 1; OW.n_rej_cb++; }
}

static uint64_t ow_geo_hash(int kind, uint32_t vb_id, uint32_t ib_id, uint32_t off, uint32_t stride,
                            uint32_t prim, uint32_t start, uint32_t count, uint32_t base_v, uint32_t start_i) {
    uint32_t vbytes = 0, wg = 0;
    const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(vb_id, &vbytes, &wg);
    if (!vb || !count || stride < 12u || stride > 64u) return 0u;
    uint64_t h = UINT64_C(14695981039346656037);
    if (kind == 1) {
        uint32_t ibytes = 0, ifmt = 0;
        const uint8_t *ib = sa2v_d3d9_lbk_ib_bytes(ib_id, &ibytes, &ifmt);
        if (!ib || (ifmt != 101u && ifmt != 102u)) return 0u;
        const uint32_t ni = prim == 4u ? 3u * count : count + 2u;
        const uint32_t isz = (ifmt == 102u) ? 4u : 2u;
        if ((uint64_t)(start_i + ni) * isz > ibytes) return 0u;
        for (uint32_t i = 0; i < ni; i++) {
            uint32_t idx;
            if (ifmt == 102u) idx = ow_rd32(ib + (size_t)(start_i + i) * 4u);
            else { uint16_t w16; memcpy(&w16, ib + (size_t)(start_i + i) * 2u, 2); idx = w16; }
            const uint32_t vi = base_v + idx;
            if ((uint64_t)off + ((uint64_t)vi + 1u) * stride > vbytes) return 0u;
            const uint8_t *vp = vb + off + (size_t)vi * stride;
            uint32_t b = 0u;
            for (; b + 4u <= stride; b += 4u) { h ^= ow_rd32(vp + b); h *= UINT64_C(1099511628211); }
            for (; b < stride; b++) { h ^= vp[b]; h *= UINT64_C(1099511628211); }
        }
    } else {
        const uint32_t nv = prim == 4u ? 3u * count : count + 2u;
        if ((uint64_t)off + (uint64_t)(start + nv) * stride > vbytes) return 0u;
        const uint8_t *vp = vb + off + (size_t)start * stride;
        const size_t nbytes = (size_t)nv * stride;
        size_t b = 0u;
        for (; b + 4u <= nbytes; b += 4u) { h ^= ow_rd32(vp + b); h *= UINT64_C(1099511628211); }
        for (; b < nbytes; b++) { h ^= vp[b]; h *= UINT64_C(1099511628211); }
    }
    return h ? h : 1u;
}

/* ---- draw tap during sampling ---- */
static void ow_tap(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g) {
    if (OW.prev_tap && !ow_is_own_tap(OW.prev_tap)) OW.prev_tap(kind, st, g);
    ow_ent *e = OW.cur; if (!e || OW.cur_bad) return;
    OW.kind_seen[kind & 3]++;
    if ((kind != 0 && kind != 1) || (g->prim != 4u && g->prim != 5u) || st->stream[0].stride < 12u || st->stream[0].stride > 64u) { OW.cur_bad = OWR_KIND; return; }
    if (kind == 1 && (!g->indexed || !st->indices)) { OW.cur_bad = OWR_KIND; return; }
    /* Never bake Z-disabled or opaque Z-write-disabled draws (skyboxes / camera-attached backdrops). */
    if (st->rs[7] == 0u || (!st->rs[27] && st->rs[14] == 0u)) { OW.cur_bad = OWR_KIND; return; }
    /* blend classes:
     *   0 = opaque (rs[27]==0) or Z-writing non-additive cutout (rs[14]!=0 && rs[20]!=2): freely sorted & coalesced
     *   1 = sortable cutout foliage (DL LEAF 0x6475A0, FLOWER 0x6458A0, PLANTS 0x640730): sorted & coalesced after opaque
     *   2 = standard alpha: preserves exact per-pass draw order (never reordered!)
     *   3 = commutative additive glow (rs[14]==0 && rs[20]==2 && (rs[19]==2 || rs[19]==5)): order-independent, sorted & coalesced */
    uint8_t bcls = 0u;
    if (st->rs[27]) {
        if (st->rs[14] != 0u && st->rs[20] != 2u) bcls = 0u;
        else if (st->rs[14] == 0u && st->rs[20] == 2u && (st->rs[19] == 2u || st->rs[19] == 5u)) bcls = 3u;
        else if ((e->cb == 0x6475A0u || e->cb == 0x6458A0u || e->cb == 0x640730u) && st->rs[19] == 5u && st->rs[20] == 6u) bcls = 1u;
        else if (st->rs[19] != 7u && st->rs[19] != 8u && st->rs[20] != 7u && st->rs[20] != 8u) bcls = 2u;   /* Wave 30B: order-preserving alpha in all passes (Pass 3 flushes before any stock draw) */
        else {
            ow_note_arej(e->cb, (uint8_t)(st->rs[14] != 0u), (uint8_t)(st->rs[15] != 0u), (uint8_t)st->rs[19], (uint8_t)st->rs[20]);
            OW.cur_bad = OWR_ALPHA; return;
        }
    }
    const unsigned cap_d = ow_slot_cap_d(OW.cur_sslot);
    if (OW.cur_di >= cap_d) { OW.cur_bad = (OW.cur_sslot && e->state == OWS_NEW) ? OWR_RETRY_BIG : OWR_DRAWS; return; }
    if (!OW.camVi_ok) { OW.cur_bad = OWR_E; return; }
    extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
    const uint64_t tap_t0 = (&sa2v_plat_mono_us) ? sa2v_plat_mono_us() : 0ull;
    {
        const int nsel_cur = (int16_t)gc_rd16(OW.g + 0x01A5A3F0u);
        if (nsel_cur > 0) {
            e->uses_sh = 1;
            if (e->state != OWS_NEW && OW.cur_di < e->nd) {
                const ow_samp *sp0 = &ow_slot_samp(OW.cur_sslot)[OW.cur_di];
                if (ow_sh_proj_ok(st, nsel_cur)) ow_sh_record(sp0->vs, sp0->ps, st->vs, st->ps);
            }
            OW.cur_bad = OWR_RETRY_SH;
            return;
        }
    }
    const unsigned di = OW.cur_di++;
    ow_samp *sp = &ow_slot_samp(OW.cur_sslot)[di];
    const uint32_t *vm, *pm; uint16_t smp = 0; const uint8_t *vln, *pln;
    ow_parse_shader(st->vs, &vm, NULL, &vln);
    ow_parse_shader(st->ps, &pm, &smp, &pln);
    double MV[12], E[12];
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) MV[4 * r + c] = (double)st->vsf[r][c];
    ow_mul34(OW.camVi, MV, E);
    float cam[16][4];
    float mv_f[12]; memcpy(mv_f, st->vsf[0], 48);
    ow_cam_rows(OW.g, mv_f, OW.p24, cam);
    float a3[3][4];
    for (int r = 0; r < 3; r++) { a3[r][0] = st->vsf[r][0]; a3[r][1] = st->vsf[r][1]; a3[r][2] = st->vsf[r][2]; a3[r][3] = 0.0f; }
    if (e->state == OWS_NEW) {
        memset(sp, 0, sizeof *sp);
        sp->kind = (uint8_t)kind;
        sp->anim_tag = sa2v_fr_anim_cur;
        if (sp->anim_tag >= 1u && sp->anim_tag <= 8u) {
            const float du = sa2v_fr_anim_uv[sp->anim_tag][0], dv = sa2v_fr_anim_uv[sp->anim_tag][1];
            sp->base_uv[0] = st->vsf[160][3] - (st->vsf[160][0] * du + st->vsf[160][1] * dv);
            sp->base_uv[1] = st->vsf[161][3] - (st->vsf[161][0] * du + st->vsf[161][1] * dv);
        }
        sp->vb = st->stream[0].vb; sp->ib = kind ? st->indices : 0u;
        sp->off = st->stream[0].offset; sp->stride = st->stream[0].stride;
        sp->decl = st->decl; sp->vs = st->vs; sp->ps = st->ps; sp->blend = bcls;
        sp->prim = g->prim; sp->start = g->start_vertex; sp->count = g->prim_count;
        sp->base_vertex = kind ? g->base_vertex : 0u; sp->start_index = kind ? g->start_index : 0u;
        sp->geo_hash = ow_geo_hash(kind, sp->vb, sp->ib, sp->off, sp->stride, sp->prim, sp->start, sp->count, sp->base_vertex, sp->start_index);
        memcpy(sp->E, E, sizeof E);
        for (uint32_t sm = smp & ((1u << SA2V_V2_NSTG) - 1u); sm; ) {
            const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u;
            sp->tex[t] = st->tex[t]; memcpy(sp->ss[t], st->ss[t], sizeof sp->ss[t]);
        }
        if (OW.anim_tex0 && (smp & 1u) && st->tex[0] == OW.anim_tex0) sp->tex0_anim = 1u;
        memcpy(sp->rs, st->rs, sizeof sp->rs);
        for (unsigned w = 0; w < 8u; w++) {
            uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
            while (m) { const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b; memcpy(sp->vsf[r], st->vsf[r], 16); }
            uint32_t mp = w < 7u ? pm[w] : 0u;
            while (mp) { const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b; memcpy(sp->psf[r], st->psf[r], 16); }
        }
        for (unsigned r = 0; r < 4u; r++) if (ow_row_eq(st->vsf[r], cam[r])) sp->vkind[r] = (uint8_t)(1u + r);
        int b_match = 1, a3_match = 1;
        for (unsigned r = 0; r < 3u; r++) {
            if (!ow_row_eq(st->vsf[12u + r], cam[4u + r])) b_match = 0;
            if (!ow_row_eq(st->vsf[12u + r], a3[r])) a3_match = 0;
        }
        if (b_match) {
            for (unsigned r = 12u; r < 15u; r++) sp->vkind[r] = (uint8_t)(5u + r - 12u);
            sp->norm_mode = 0;
        } else if (a3_match) {
            /* NCX sets vsf[12..14] = {MV_3x3, 0}; with orthonormal camV, B_cam[0..2] == {camV_3x3, 0}, so pre-transforming normals by E_3x3 is exact */
            for (unsigned r = 12u; r < 15u; r++) sp->vkind[r] = (uint8_t)(5u + r - 12u);
            sp->norm_mode = 1;
        } else {
            for (unsigned r = 12u; r < 15u; r++) if (ow_row_eq(st->vsf[r], cam[4u + r - 12u])) sp->vkind[r] = (uint8_t)(5u + r - 12u);
        }
        if (ow_row_eq(st->vsf[15], cam[7])) sp->vkind[15] = 8u;
        for (unsigned r = 100u; r < 104u; r++) if (ow_row_eq(st->psf[r], cam[r - 100u])) sp->pkind[r] = (uint8_t)(1u + r - 100u);
        for (unsigned r = 160u; r < 184u; r++) if ((vm[r >> 5] | pm[r >> 5]) >> (r & 31) & 1u)
            for (unsigned k = 8u; k < 16u; k++) if ((k & 3u) == ((r - 160u) & 3u)) {
                if (!sp->vkind[r] && ow_row_eq(st->vsf[r], cam[k])) sp->vkind[r] = (uint8_t)(1u + k);
                if (!sp->pkind[r] && ow_row_eq(st->psf[r], cam[k])) sp->pkind[r] = (uint8_t)(1u + k);
            }
        return;
    }
    /* subsequent sample: verify static identity (allow content-equal dynamic ring VBs via 64-bit vertex hash) */
    if (sp->kind != (uint8_t)kind || sp->stride != st->stream[0].stride ||
        sp->decl != st->decl || sp->prim != g->prim || sp->count != g->prim_count) { OW.cur_bad = OWR_GEOM; OW.grej[0]++; return; }
    const uint32_t cur_ib = kind ? st->indices : 0u;
    const uint32_t cur_bv = kind ? g->base_vertex : 0u, cur_si = kind ? g->start_index : 0u;
    if (sp->vb != st->stream[0].vb || sp->ib != cur_ib || sp->off != st->stream[0].offset ||
        sp->start != g->start_vertex || sp->base_vertex != cur_bv || sp->start_index != cur_si) {
        const uint64_t gh = sp->geo_hash ? ow_geo_hash(kind, st->stream[0].vb, cur_ib, st->stream[0].offset,
                                                       st->stream[0].stride, g->prim, g->start_vertex, g->prim_count, cur_bv, cur_si) : 0u;
        if (!gh || gh != sp->geo_hash) { OW.cur_bad = OWR_GEOM; OW.grej[1]++; return; }
        sp->vb = st->stream[0].vb; sp->ib = cur_ib; sp->off = st->stream[0].offset;
        sp->start = g->start_vertex; sp->base_vertex = cur_bv; sp->start_index = cur_si;
        OW.geo_eq_ok++;
    }
    if (sp->vs != st->vs || sp->ps != st->ps) { OW.cur_bad = OWR_PAIR; return; }
    if (sp->anim_tag != sa2v_fr_anim_cur) { OW.cur_bad = OWR_CONST; return; }
    for (int i = 0; i < 12; i++) {
        const double d = fabs(E[i] - sp->E[i]), lim = (i & 3) == 3 ? 0.05 : 1e-3;
        if (d > lim) { OW.cur_bad = OWR_E; return; }
    }
    for (uint32_t sm = smp & ((1u << SA2V_V2_NSTG) - 1u); sm; ) {
        const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u;
        if (t == 0u && sp->tex0_anim) {
            if (!OW.anim_tex0 || st->tex[0] != OW.anim_tex0) sp->tex_chg |= 1u;
        } else if (sp->tex[t] != st->tex[t]) {
            sp->tex_chg |= (uint8_t)(1u << t);
        }
        for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (sp->ss[t][k] != st->ss[t][k]) sp->ss_chg[t] |= (uint16_t)(1u << k);
    }
    for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (sp->rs[r] != st->rs[r]) sp->rs_chg[r >> 5] |= 1u << (r & 31);
    for (unsigned w = 0; w < 8u; w++) {
        uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
        while (m) {
            const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b;
            if (sp->vkind[r]) {
                const float *want = (sp->norm_mode && r >= 12u && r < 15u) ? a3[r - 12u] : cam[sp->vkind[r] - 1u];
                if (!ow_row_eq(st->vsf[r], want)) sp->vkind[r] = 0;
            }
            if (!(sp->vs_chg[w] & (1u << b)) && ow_lane_diff(sp->vsf[r], st->vsf[r], r == 155u ? 1u : vln[r])) sp->vs_chg[w] |= 1u << b;
        }
        uint32_t mp = w < 7u ? pm[w] : 0u;
        while (mp) {
            const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b;
            if (sp->pkind[r] && !ow_row_eq(st->psf[r], cam[sp->pkind[r] - 1u])) sp->pkind[r] = 0;
            if (!(sp->ps_chg[w] & (1u << b)) && ow_lane_diff(sp->psf[r], st->psf[r], pln[r])) sp->ps_chg[w] |= 1u << b;
        }
    }
    if (tap_t0 && &sa2v_plat_mono_us) OW.tap_us_frame += (uint32_t)(sa2v_plat_mono_us() - tap_t0);
}

static int ow_decl_pos_norm(uint32_t decl, uint32_t stride, uint32_t *poff_o, uint32_t *noff_o, uint64_t *cmask_o) {
    const uint8_t *el = NULL; const uint32_t ne = sa2v_d3d9_lbk_decl(decl, &el);
    if (!el || !ne) return 0;
    uint32_t poff = 0xFFFFu, noff = 0xFFFFu;
    uint64_t cmask = 0ull;
    for (uint32_t k = 0; k < ne; k++) {
        const uint32_t strm = el[8 * k] | ((uint32_t)el[8 * k + 1] << 8);
        if (strm == 0xFFu) break;
        if (strm != 0u) return 0;
        const uint8_t ty = el[8 * k + 4], us = el[8 * k + 6], ui = el[8 * k + 7];
        const uint32_t off = el[8 * k + 2] | ((uint32_t)el[8 * k + 3] << 8);
        if (us == 0u && ui == 0u) { if (ty != 2u) return 0; poff = off; }
        else if (us == 3u) { if (ui != 0u || ty != 2u) return 0; noff = off; }
        else if (us == 10u && ty == 4u && off + 4u <= stride && off + 4u <= 64u) { cmask |= 0xFull << off; }
        else if (us == 1u || us == 2u || us == 6u || us == 7u) return 0;
    }
    if (poff == 0xFFFFu || poff + 12u > stride || (noff != 0xFFFFu && noff + 12u > stride)) return 0;
    *poff_o = poff; *noff_o = noff; if (cmask_o) *cmask_o = cmask;
    return 1;
}
static int ow_is_id34(const float m[3][4]) {
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) if (fabsf(m[r][c] - (r == c ? 1.0f : 0.0f)) > 1e-4f) return 0;
    return 1;
}
static int ow_is_id33(const float m[3][4]) {
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) if (fabsf(m[r][c] - (r == c ? 1.0f : 0.0f)) > 1e-4f) return 0;
    return 1;
}
static void ow_tap_up(int kind, const sa2v_gfx_state *st, const sa2v_gfx_draw *g, const void *vtx, uint32_t vbytes, const void *idx, uint32_t ibytes) {
    if (OW.prev_tap_up && !ow_is_own_tap_up(OW.prev_tap_up)) OW.prev_tap_up(kind, st, g, vtx, vbytes, idx, ibytes);
    ow_ent *e = OW.cur; if (!e || OW.cur_bad) return;
    OW.kind_seen[kind & 3]++;
    if ((kind != 2 && kind != 3) || (g->prim != 4u && g->prim != 5u) || !g->prim_count || !vtx || g->stride < 12u || g->stride > 64u) { OW.cur_bad = OWR_KIND; return; }
    if (kind == 3 && (!g->indexed || !idx || g->index_format != 101u)) { OW.cur_bad = OWR_KIND; return; }
    if (st->rs[7] == 0u || (!st->rs[27] && st->rs[14] == 0u)) { OW.cur_bad = OWR_KIND; return; }
    uint8_t bcls = 0u;
    if (st->rs[27]) {
        if (st->rs[14] != 0u && st->rs[20] != 2u) bcls = 0u;
        else if (st->rs[14] == 0u && st->rs[20] == 2u && (st->rs[19] == 2u || st->rs[19] == 5u)) bcls = 3u;
        else if ((e->cb == 0x6475A0u || e->cb == 0x6458A0u || e->cb == 0x640730u) && st->rs[19] == 5u && st->rs[20] == 6u) bcls = 1u;
        else if (st->rs[19] != 7u && st->rs[19] != 8u && st->rs[20] != 7u && st->rs[20] != 8u) bcls = 2u;   /* Wave 30B: order-preserving alpha in all passes (Pass 3 flushes before any stock draw) */
        else {
            ow_note_arej(e->cb, (uint8_t)(st->rs[14] != 0u), (uint8_t)(st->rs[15] != 0u), (uint8_t)st->rs[19], (uint8_t)st->rs[20]);
            OW.cur_bad = OWR_ALPHA; return;
        }
    }
    const unsigned cap_d = ow_slot_cap_d(OW.cur_sslot);
    if (OW.cur_di >= cap_d) { OW.cur_bad = (OW.cur_sslot && e->state == OWS_NEW) ? OWR_RETRY_BIG : OWR_DRAWS; return; }
    if (!OW.camVi_ok) { OW.cur_bad = OWR_E; return; }
    extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
    const uint64_t tap_t0 = (&sa2v_plat_mono_us) ? sa2v_plat_mono_us() : 0ull;
    {
        const int nsel_cur = (int16_t)gc_rd16(OW.g + 0x01A5A3F0u);
        if (nsel_cur > 0) {
            e->uses_sh = 1;
            if (e->state != OWS_NEW && OW.cur_di < e->nd) {
                const ow_samp *sp0 = &ow_slot_samp(OW.cur_sslot)[OW.cur_di];
                if (ow_sh_proj_ok(st, nsel_cur)) ow_sh_record(sp0->vs, sp0->ps, st->vs, st->ps);
            }
            OW.cur_bad = OWR_RETRY_SH;
            return;
        }
    }
    /* Support both CPU-transformed view-space UP draws (MV==I, Nrm==I) AND model-space UP draws (arbitrary affine MV & Nrm), plain UV (c140.x >= 2), universal VS + plain or shadow-receiver PS */
    if (fabsf(st->vsf[3][0]) > 1e-4f || fabsf(st->vsf[3][1]) > 1e-4f || fabsf(st->vsf[3][2]) > 1e-4f || fabsf(st->vsf[3][3] - 1.0f) > 1e-4f ||
        !(st->vsf[140][0] >= 2.0f) || sa2v_d3d9_ar_v2_prep(st->vs, st->ps, 0u, NULL, NULL) == 0) { OW.cur_bad = OWR_KIND; return; }
    const uint32_t st_ = g->stride, ntri = g->prim_count;
    uint32_t poff = 0, noff = 0;
    uint64_t cmask = 0ull;
    if (!ow_decl_pos_norm(st->decl, st_, &poff, &noff, &cmask)) { OW.cur_bad = OWR_VB; return; }
    const uint8_t *vb = (const uint8_t *)vtx;
    const uint16_t *ib16 = (const uint16_t *)idx;
    if (kind == 3) {
        const uint32_t ni = g->prim == 4u ? 3u * ntri : ntri + 2u;
        if ((uint64_t)ni * 2u > ibytes) { OW.cur_bad = OWR_VB; return; }
    } else {
        const uint32_t nv = g->prim == 4u ? 3u * ntri : ntri + 2u;
        if ((uint64_t)nv * st_ > vbytes) { OW.cur_bad = OWR_VB; return; }
    }
    double E[12];
    if (ow_is_id34(st->vsf)) {
        memcpy(E, OW.camVi, sizeof E);
    } else {
        double MV[12];
        for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) MV[4 * r + c] = (double)st->vsf[r][c];
        ow_mul34(OW.camVi, MV, E);
    }
    double Nw[9];
    {
        const double V00 = OW.camV[0], V01 = OW.camV[1], V02 = OW.camV[2];
        const double V10 = OW.camV[4], V11 = OW.camV[5], V12 = OW.camV[6];
        const double V20 = OW.camV[8], V21 = OW.camV[9], V22 = OW.camV[10];
        for (int c = 0; c < 3; c++) {
            const double n0 = (double)st->vsf[12][c], n1 = (double)st->vsf[13][c], n2 = (double)st->vsf[14][c];
            Nw[0 + c] = V00 * n0 + V10 * n1 + V20 * n2;
            Nw[3 + c] = V01 * n0 + V11 * n1 + V21 * n2;
            Nw[6 + c] = V02 * n0 + V12 * n1 + V22 * n2;
        }
    }
    const double det = E[0] * (E[5] * E[10] - E[6] * E[9]) - E[1] * (E[4] * E[10] - E[6] * E[8]) + E[2] * (E[4] * E[9] - E[5] * E[8]);
    if (det <= 1e-9) { OW.cur_bad = OWR_E; return; }
    uint32_t out_v = 0;
    for (uint32_t t = 0; t < ntri; t++) {
        uint32_t km[3], vi[3];
        if (g->prim == 4u) { km[0] = 3u * t; km[1] = 3u * t + 1u; km[2] = 3u * t + 2u; }
        else if (t & 1u) { km[0] = t + 1u; km[1] = t; km[2] = t + 2u; }
        else { km[0] = t; km[1] = t + 1u; km[2] = t + 2u; }
        if (kind == 3) {
            vi[0] = ib16[km[0]]; vi[1] = ib16[km[1]]; vi[2] = ib16[km[2]];
            if (vi[0] == vi[1] || vi[1] == vi[2] || vi[0] == vi[2]) continue;
        } else {
            vi[0] = km[0]; vi[1] = km[1]; vi[2] = km[2];
        }
        if ((uint64_t)(out_v + 3u) * st_ > OW_SCR_B) { OW.cur_bad = OWR_VB; return; }
        for (int v = 0; v < 3; v++) {
            if (((uint64_t)vi[v] + 1u) * st_ > vbytes) { OW.cur_bad = OWR_VB; return; }
            uint8_t *o = OW.scr + (size_t)(out_v++) * st_;
            memcpy(o, vb + (size_t)vi[v] * st_, st_);
            float p[3]; memcpy(p, o + poff, 12);
            const float w3[3] = {
                (float)(E[0] * p[0] + E[1] * p[1] + E[2] * p[2] + E[3]),
                (float)(E[4] * p[0] + E[5] * p[1] + E[6] * p[2] + E[7]),
                (float)(E[8] * p[0] + E[9] * p[1] + E[10] * p[2] + E[11])
            };
            memcpy(o + poff, w3, 12);
            if (noff != 0xFFFFu) {
                float n3[3]; memcpy(n3, o + noff, 12);
                const float nw[3] = {
                    (float)(Nw[0] * n3[0] + Nw[1] * n3[1] + Nw[2] * n3[2]),
                    (float)(Nw[3] * n3[0] + Nw[4] * n3[1] + Nw[5] * n3[2]),
                    (float)(Nw[6] * n3[0] + Nw[7] * n3[1] + Nw[8] * n3[2])
                };
                memcpy(o + noff, nw, 12);
            }
        }
    }
    const uint32_t out_tri = out_v / 3u;
    const unsigned di = OW.cur_di++;
    const unsigned ss = OW.cur_sslot;
    ow_samp *sp = &ow_slot_samp(ss)[di];
    uint8_t *up_base = ow_slot_up(ss);
    const uint32_t up_cap = ow_slot_up_cap(ss);
    const uint32_t *vm, *pm; uint16_t smp = 0; const uint8_t *vln, *pln;
    ow_parse_shader(st->vs, &vm, NULL, &vln);
    ow_parse_shader(st->ps, &pm, &smp, &pln);
    float cam[16][4];
    float mv_f[12]; memcpy(mv_f, st->vsf[0], 48);
    ow_cam_rows(OW.g, mv_f, OW.p24, cam);
    if (e->state == OWS_NEW) {
        if ((uint64_t)OW.up_used[ss] + (uint64_t)out_v * st_ > up_cap) { OW.cur_bad = ss ? OWR_RETRY_BIG : OWR_VB; return; }
        memset(sp, 0, sizeof *sp);
        sp->kind = (uint8_t)kind; sp->up_view = 1u;
        sp->anim_tag = sa2v_fr_anim_cur;
        if (sp->anim_tag >= 1u && sp->anim_tag <= 8u) {
            const float du = sa2v_fr_anim_uv[sp->anim_tag][0], dv = sa2v_fr_anim_uv[sp->anim_tag][1];
            sp->base_uv[0] = st->vsf[160][3] - (st->vsf[160][0] * du + st->vsf[160][1] * dv);
            sp->base_uv[1] = st->vsf[161][3] - (st->vsf[161][0] * du + st->vsf[161][1] * dv);
        }
        sp->up_off = OW.up_used[ss]; sp->up_ntri = out_tri;
        if (out_v) { memcpy(up_base + OW.up_used[ss], OW.scr, (size_t)out_v * st_); OW.up_used[ss] += out_v * st_; }
        sp->stride = st_; sp->decl = st->decl; sp->vs = st->vs; sp->ps = st->ps; sp->blend = bcls;
        sp->prim = g->prim; sp->count = g->prim_count;
        for (uint32_t sm = smp & ((1u << SA2V_V2_NSTG) - 1u); sm; ) {
            const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u;
            sp->tex[t] = st->tex[t]; memcpy(sp->ss[t], st->ss[t], sizeof sp->ss[t]);
        }
        if (OW.anim_tex0 && (smp & 1u) && st->tex[0] == OW.anim_tex0) sp->tex0_anim = 1u;
        memcpy(sp->rs, st->rs, sizeof sp->rs);
        for (unsigned w = 0; w < 8u; w++) {
            uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
            while (m) { const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b; memcpy(sp->vsf[r], st->vsf[r], 16); }
            uint32_t mp = w < 7u ? pm[w] : 0u;
            while (mp) { const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b; memcpy(sp->psf[r], st->psf[r], 16); }
        }
        for (unsigned r = 0; r < 4u; r++) sp->vkind[r] = (uint8_t)(1u + r);
        for (unsigned r = 12u; r < 16u; r++) sp->vkind[r] = (uint8_t)(5u + r - 12u);
        for (unsigned r = 100u; r < 104u; r++) if (ow_row_eq(st->psf[r], cam[r - 100u])) sp->pkind[r] = (uint8_t)(1u + r - 100u);
        for (unsigned r = 160u; r < 184u; r++) if ((vm[r >> 5] | pm[r >> 5]) >> (r & 31) & 1u)
            for (unsigned k = 8u; k < 16u; k++) if ((k & 3u) == ((r - 160u) & 3u)) {
                if (!sp->vkind[r] && ow_row_eq(st->vsf[r], cam[k])) sp->vkind[r] = (uint8_t)(1u + k);
                if (!sp->pkind[r] && ow_row_eq(st->psf[r], cam[k])) sp->pkind[r] = (uint8_t)(1u + k);
            }
        return;
    }
    if (sp->kind != (uint8_t)kind || !sp->up_view || sp->stride != st_ || sp->decl != st->decl ||
        sp->prim != g->prim || sp->up_ntri != out_tri) { OW.cur_bad = OWR_GEOM; OW.grej[2]++; return; }
    if (sp->vs != st->vs || sp->ps != st->ps) { OW.cur_bad = OWR_PAIR; return; }
    if (sp->anim_tag != sa2v_fr_anim_cur) { OW.cur_bad = OWR_CONST; return; }
    if (sp->blend != bcls) { OW.cur_bad = OWR_ALPHA; return; }
    /* Verify world-space geometry is static across frames (pos within 0.05, normal within 0.02, all other vertex bytes identical) */
    const uint8_t *ref = up_base + sp->up_off;
    for (uint32_t v = 0; v < out_v; v++) {
        const uint8_t *a = ref + (size_t)v * st_, *b = OW.scr + (size_t)v * st_;
        float pa[3], pb[3]; memcpy(pa, a + poff, 12); memcpy(pb, b + poff, 12);
        if (fabsf(pa[0] - pb[0]) > 0.05f || fabsf(pa[1] - pb[1]) > 0.05f || fabsf(pa[2] - pb[2]) > 0.05f) { OW.cur_bad = OWR_E; return; }
        if (noff != 0xFFFFu) {
            float na[3], nb[3]; memcpy(na, a + noff, 12); memcpy(nb, b + noff, 12);
            if (fabsf(na[0] - nb[0]) > 0.02f || fabsf(na[1] - nb[1]) > 0.02f || fabsf(na[2] - nb[2]) > 0.02f) { OW.cur_bad = OWR_E; return; }
        }
        for (uint32_t off = 0; off < st_; off++) {
            if (off >= poff && off < poff + 12u) continue;
            if (noff != 0xFFFFu && off >= noff && off < noff + 12u) continue;
            if (a[off] != b[off]) {
                /* Wave 47: allow small D3DCOLOR lighting quantization jitter (+/-8) on static CPU-lit chunks (Mad Space 0x5BFDD0/0x6545B0) while keeping UVs exact! */
                if (off < 64u && ((cmask >> off) & 1ull)) {
                    const int diff = (int)a[off] - (int)b[off];
                    if (diff >= -8 && diff <= 8) continue;
                }
                OW.cur_bad = OWR_GEOM; OW.grej[3]++; return;
            }
        }
    }
    for (uint32_t sm = smp & ((1u << SA2V_V2_NSTG) - 1u); sm; ) {
        const unsigned t = (unsigned)__builtin_ctz(sm); sm &= sm - 1u;
        if (t == 0u && sp->tex0_anim) {
            if (!OW.anim_tex0 || st->tex[0] != OW.anim_tex0) sp->tex_chg |= 1u;
        } else if (sp->tex[t] != st->tex[t]) {
            sp->tex_chg |= (uint8_t)(1u << t);
        }
        for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (sp->ss[t][k] != st->ss[t][k]) sp->ss_chg[t] |= (uint16_t)(1u << k);
    }
    for (unsigned r = 0; r < SA2V_GFX_RS; r++) if (sp->rs[r] != st->rs[r]) sp->rs_chg[r >> 5] |= 1u << (r & 31);
    for (unsigned w = 0; w < 8u; w++) {
        uint32_t m = vm[w] | (w == 5u ? 7u : 0u);
        while (m) {
            const unsigned b = (unsigned)__builtin_ctz(m); m &= m - 1u; const unsigned r = (w << 5) | b;
            if (r < 4u || (r >= 12u && r < 16u)) continue;   /* identity verified above; vkind stays camV/B_cam */
            if (sp->vkind[r] && !ow_row_eq(st->vsf[r], cam[sp->vkind[r] - 1u])) sp->vkind[r] = 0;
            if (!(sp->vs_chg[w] & (1u << b)) && ow_lane_diff(sp->vsf[r], st->vsf[r], r == 155u ? 1u : vln[r])) sp->vs_chg[w] |= 1u << b;
        }
        uint32_t mp = w < 7u ? pm[w] : 0u;
        while (mp) {
            const unsigned b = (unsigned)__builtin_ctz(mp); mp &= mp - 1u; const unsigned r = (w << 5) | b;
            if (sp->pkind[r] && !ow_row_eq(st->psf[r], cam[sp->pkind[r] - 1u])) sp->pkind[r] = 0;
            if (!(sp->ps_chg[w] & (1u << b)) && ow_lane_diff(sp->psf[r], st->psf[r], pln[r])) sp->ps_chg[w] |= 1u << b;
        }
    }
    if (tap_t0 && &sa2v_plat_mono_us) OW.tap_us_frame += (uint32_t)(sa2v_plat_mono_us() - tap_t0);
}

static void ow_note_crej(uint32_t cb, uint8_t ps, uint16_t reg) {
    for (unsigned i = 0; i < OW.n_const_rej; i++)
        if (OW.const_rej[i].cb == cb && OW.const_rej[i].ps == ps && OW.const_rej[i].reg == reg) return;
    if (OW.n_const_rej < 8u) { OW.const_rej[OW.n_const_rej].cb = cb; OW.const_rej[OW.n_const_rej].ps = ps; OW.const_rej[OW.n_const_rej].reg = reg; OW.n_const_rej++; }
}

/* ---- bake completed 3-sample entry into world-space pages ---- */
static int ow_bake_ent(ow_ent *e, unsigned nd, unsigned ss) {
    if (OW.ndr + nd > OW_MAX_DR) return OWR_TAB;
    const unsigned d0 = OW.ndr;
    ow_samp *sarr = ow_slot_samp(ss);
    const uint8_t *up_base = ow_slot_up(ss);
    float bmin[3] = { 1e30f, 1e30f, 1e30f }, bmax[3] = { -1e30f, -1e30f, -1e30f };
    for (unsigned i = 0; i < nd; i++) {
        ow_samp *sp = &sarr[i];
        ow_draw *bd = &OW.dr[d0 + i]; memset(bd, 0, sizeof *bd);
        const uint32_t *vm, *pm; uint16_t smp = 0; const uint8_t *vln, *pln;
        ow_parse_shader(sp->vs, &vm, NULL, &vln);
        ow_parse_shader(sp->ps, &pm, &smp, &pln);
        if ((vm[4] >> 12 & 1u) && sp->vsf[140][0] >= 2.0f) for (unsigned q = 160u; q < 163u; q++) { sp->vkind[q] = 0; sp->pkind[q] = 0; }
        if (sp->anim_tag >= 1u && sp->anim_tag <= 8u) { sp->vkind[160] = 0; sp->vkind[161] = 0; }
        /* verify matrix registers are recognized */
        for (unsigned r = 0; r < 3u; r++) if ((vm[0] >> r & 1u) && sp->vkind[r] != 1u + r) { ow_note_crej(e->cb, 0, (uint16_t)r); return OWR_CONST; }
        for (unsigned r = 12u; r < 15u; r++) if ((vm[0] >> r & 1u) && sp->vkind[r] != 5u + r - 12u) { ow_note_crej(e->cb, 0, (uint16_t)r); return OWR_CONST; }
        if ((vm[0] >> 15 & 1u) && (sp->vs_chg[0] >> 15 & 1u) && sp->vkind[15] != 8u) { ow_note_crej(e->cb, 0, 15u); return OWR_CONST; }
        for (unsigned r = 160u; r < 163u; r++) {
            if (sp->anim_tag >= 1u && sp->anim_tag <= 8u && (r == 160u || r == 161u)) continue;
            if ((sp->vs_chg[r >> 5] >> (r & 31) & 1u) && !sp->vkind[r]) { ow_note_crej(e->cb, 0, (uint16_t)r); return OWR_CONST; }
        }
        /* build v2 constant block */
        static sa2v_v2_cblk cb; memset(&cb, 0, sizeof cb); cb.vs = sp->vs; cb.ps = sp->ps; cb.n = 0;
        for (int ps = 0; ps < 2; ps++) for (unsigned w_ = 0; w_ < (ps ? 7u : 8u); w_++) {
            for (uint32_t bits = (ps ? pm : vm)[w_]; bits; ) {
                const unsigned r = (w_ << 5) | (unsigned)__builtin_ctz(bits); bits &= bits - 1u;
                if (!ps && (r == 155u || (r >= 163u && r < 184u))) continue;
                if (ps && (r == 50u || r == 51u)) continue;   /* stage fog (underwater/above-water): always inherited */
                const uint8_t kind = ps ? sp->pkind[r] : sp->vkind[r];
                const int chg = (int)(((ps ? sp->ps_chg : sp->vs_chg)[r >> 5] >> (r & 31)) & 1u);
                const int is_anim_reg = !ps && ((sp->anim_tag >= 1u && sp->anim_tag <= 8u && (r == 160u || r == 161u)) || (sp->anim_tag == 9u && r == 66u));
                if (!kind && chg && !is_anim_reg) {
                    if ((!ps && (r == 20u || (r == 66u && sp->vsf[42][0] <= 0.5f && !(sp->vs_chg[1] & (1u << 10))))) || (ps && (r == 1u || r == 2u || r == 50u || r == 51u))) continue;   /* benign per-frame inherited constant / dead c66 when c42.x <= 0.5 (unlocks SH 0x635C80) */
                    ow_note_crej(e->cb, (uint8_t)ps, (uint16_t)r);
                    return OWR_CONST;
                }
                if (cb.n >= SA2V_V2_CREG) return OWR_TAB;
                sa2v_v2_creg *c = &cb.r[cb.n++]; c->reg = (uint8_t)r; c->ps = (uint8_t)ps; c->kind = kind;
                if (!kind) {
                    memcpy(c->v, ps ? sp->psf[r] : sp->vsf[r], 16);
                    if (!ps) { const unsigned l = vln[r] ? vln[r] : 15u; for (unsigned j = 0; j < 4u; j++) if (!(l >> j & 1u)) c->v[j] = 0.0f; }
                    if (is_anim_reg) {
                        if (sp->anim_tag <= 8u) c->v[3] = sp->base_uv[r - 160u];
                        else { c->v[0] = 1.0f; c->v[1] = 1.0f; c->v[2] = 1.0f; c->v[3] = 1.0f; }
                    }
                }
            }
        }
        /* Wave 39: NEVER let critical raster/blend/cull/alpha/depth/fog states (7,14,15,19,20,22,23,24,25,27,28)
         * become inherited if they varied across samples — otherwise baked planes inherit stale cull/alpha-test and flash invisible! */
        if (sp->rs_chg[0] & 0x1BD8C080u) return OWR_ALPHA;
        static sa2v_v2_rsb rb; memset(&rb, 0, sizeof rb);
        for (unsigned w = 0; w < SA2V_GFX_RS / 32u; w++) {
            const uint32_t keep = ~sp->rs_chg[w] & (w == (154u >> 5) ? ~(1u << (154u & 31)) : ~0u);
            rb.m[w] = keep;
            for (unsigned j = 0; j < 32u; j++) rb.v[32u * w + j] = (keep >> j & 1u) ? sp->rs[32u * w + j] : 0u;
        }
        static sa2v_v2_ssb sb; memset(&sb, 0, sizeof sb);
        for (unsigned t = 0; t < SA2V_V2_NSTG; t++) if (smp >> t & 1u)
            for (unsigned k = 1; k < SA2V_GFX_SS_TYPES; k++) if (!(sp->ss_chg[t] >> k & 1u)) { sb.v[t][k] = sp->ss[t][k]; sb.m[t] |= (uint16_t)(1u << k); }
        const unsigned cbi = ow_intern_cb(&cb, sp->anim_tag, sp->base_uv), rbi = ow_intern_rsb(&rb), sbi = ow_intern_ssb(&sb);
        if (cbi == 0xFFFFu || rbi == 0xFFFFu || sbi == 0xFFFFu) return OWR_TAB;
        for (unsigned t = 0; t < SA2V_V2_NSTG; t++) if (smp >> t & 1u) {
            if (sp->tex_chg >> t & 1u) return OWR_TEX;
            bd->tex[t] = (t == 0u && sp->tex0_anim) ? 0xFFFFFFFFu : sp->tex[t];
            bd->texm |= (uint8_t)(1u << t);
        }
        bd->tex0_anim = sp->tex0_anim;
        bd->cb = (uint16_t)cbi; bd->rsb = (uint16_t)rbi; bd->ssb = (uint16_t)sbi; bd->decl = sp->decl; bd->blend = sp->blend;
        /* vertex declaration: FLOAT3 pos (usage 0) + optional FLOAT3 normal (usage 3) */
        const uint8_t *el = NULL; const uint32_t ne = sa2v_d3d9_lbk_decl(sp->decl, &el);
        uint32_t poff = 0xFFFFu, noff = 0xFFFFu;
        for (uint32_t k = 0; k < ne; k++) {
            const uint32_t strm = el[8 * k] | ((uint32_t)el[8 * k + 1] << 8);
            if (strm == 0xFFu) break;
            if (strm != 0u) return OWR_VB;
            const uint8_t ty = el[8 * k + 4], us = el[8 * k + 6], ui = el[8 * k + 7];
            const uint32_t off = el[8 * k + 2] | ((uint32_t)el[8 * k + 3] << 8);
            if (us == 0u && ui == 0u) { if (ty != 2u) return OWR_VB; poff = off; }
            else if (us == 3u) { if (ui != 0u || ty != 2u) return OWR_VB; noff = off; }
            else if (us == 6u || us == 7u) return OWR_VB;
        }
        const uint32_t st_ = sp->stride, ntri = sp->count;
        if (sp->kind >= 2u) {
            const uint32_t out_tri = sp->up_ntri, out_v = 3u * out_tri;
            const uint8_t *src = up_base + sp->up_off;
            if (poff + 12u > st_) return OWR_VB;
            for (uint32_t v = 0; v < out_v; v++) {
                float p[3]; memcpy(p, src + (size_t)v * st_ + poff, 12);
                if (p[0] < bmin[0]) bmin[0] = p[0];
                if (p[1] < bmin[1]) bmin[1] = p[1];
                if (p[2] < bmin[2]) bmin[2] = p[2];
                if (p[0] > bmax[0]) bmax[0] = p[0];
                if (p[1] > bmax[1]) bmax[1] = p[1];
                if (p[2] > bmax[2]) bmax[2] = p[2];
            }
            if (out_tri > 0u) {
                unsigned pk = 0; uint32_t at = 0;
                if (!ow_page_alloc(bd, st_, out_v * st_, &pk, &at)) return OWR_POOL;
                sa2v_d3d9_lbk_vb_put(OW.pool[pk], at, src, out_v * st_);
                bd->pool_vb = OW.pool[pk]; bd->start = at / st_; bd->count = out_tri; bd->stride = (uint8_t)st_;
                uint32_t ids[4 + SA2V_V2_NSTG] = { bd->pool_vb, bd->decl, cb.vs, cb.ps };
                for (unsigned t = 0; t < SA2V_V2_NSTG; t++) ids[4 + t] = (bd->texm >> t & 1u) ? bd->tex[t] : 0u;
                for (unsigned k = 0; k < 4u + SA2V_V2_NSTG; k++) if (ids[k] && ids[k] < 65536u) OW.used_ids[ids[k] >> 3] |= (uint8_t)(1u << (ids[k] & 7u));
                OW.baked_verts += out_v;
            } else {
                bd->pool_vb = 0u; bd->start = 0u; bd->count = 0u; bd->stride = (uint8_t)st_;
            }
            continue;
        }
        uint32_t vbytes = 0, wg = 0; const uint8_t *vb = sa2v_d3d9_lbk_vb_bytes(sp->vb, &vbytes, &wg);
        if (!vb || poff + 12u > st_ || (noff != 0xFFFFu && noff + 12u > st_)) return OWR_VB;
        const uint8_t *ib = NULL; uint32_t ibytes = 0, ifmt = 0;
        if (sp->kind == 1u) {
            ib = sa2v_d3d9_lbk_ib_bytes(sp->ib, &ibytes, &ifmt);
            if (!ib || (ifmt != 101u && ifmt != 102u)) return OWR_VB;
            const uint32_t ni_src = sp->prim == 4u ? 3u * ntri : ntri + 2u;
            const uint32_t isz = (ifmt == 102u) ? 4u : 2u;
            if ((uint64_t)(sp->start_index + ni_src) * isz > ibytes) return OWR_VB;
        } else {
            const uint32_t nv_src = sp->prim == 4u ? 3u * ntri : ntri + 2u;
            if ((uint64_t)sp->off + (uint64_t)(sp->start + nv_src) * st_ > vbytes) return OWR_VB;
        }
        const double *E = sp->E;
        double Ei[12];
        const double det = E[0] * (E[5] * E[10] - E[6] * E[9]) - E[1] * (E[4] * E[10] - E[6] * E[8]) + E[2] * (E[4] * E[9] - E[5] * E[8]);
        if (det <= 1e-9 || !ow_inv34(E, Ei)) return OWR_E;
        uint32_t out_v = 0;
        for (uint32_t t = 0; t < ntri; t++) {
            uint32_t km[3], vi[3];
            if (sp->prim == 4u) { km[0] = 3u * t; km[1] = 3u * t + 1u; km[2] = 3u * t + 2u; }
            else if (t & 1u) { km[0] = t + 1u; km[1] = t; km[2] = t + 2u; }
            else { km[0] = t; km[1] = t + 1u; km[2] = t + 2u; }
            if (sp->kind == 1u) {
                for (int v = 0; v < 3; v++) {
                    const uint32_t ip = sp->start_index + km[v];
                    uint32_t idx;
                    if (ifmt == 102u) idx = ow_rd32(ib + (size_t)ip * 4u);
                    else { uint16_t w16; memcpy(&w16, ib + (size_t)ip * 2u, 2); idx = w16; }
                    vi[v] = sp->base_vertex + idx;
                }
                if (vi[0] == vi[1] || vi[1] == vi[2] || vi[0] == vi[2]) continue;   /* skip degenerate strip stitch triangles */
            } else {
                vi[0] = sp->start + km[0]; vi[1] = sp->start + km[1]; vi[2] = sp->start + km[2];
            }
            if ((uint64_t)(out_v + 3u) * st_ > OW_SCR_B) return OWR_VB;
            for (int v = 0; v < 3; v++) {
                if ((uint64_t)sp->off + ((uint64_t)vi[v] + 1u) * st_ > vbytes) return OWR_VB;
                uint8_t *o = OW.scr + (size_t)(out_v++) * st_;
                memcpy(o, vb + sp->off + (size_t)vi[v] * st_, st_);
                float p[3]; memcpy(p, o + poff, 12);
                const float wx = (float)(E[0] * p[0] + E[1] * p[1] + E[2] * p[2] + E[3]);
                const float wy = (float)(E[4] * p[0] + E[5] * p[1] + E[6] * p[2] + E[7]);
                const float wz = (float)(E[8] * p[0] + E[9] * p[1] + E[10] * p[2] + E[11]);
                const float w3[3] = { wx, wy, wz }; memcpy(o + poff, w3, 12);
                if (wx < bmin[0]) bmin[0] = wx;
                if (wy < bmin[1]) bmin[1] = wy;
                if (wz < bmin[2]) bmin[2] = wz;
                if (wx > bmax[0]) bmax[0] = wx;
                if (wy > bmax[1]) bmax[1] = wy;
                if (wz > bmax[2]) bmax[2] = wz;
                if (noff != 0xFFFFu) {
                    float n3[3]; memcpy(n3, o + noff, 12);
                    float nw[3];
                    if (sp->norm_mode) {
                        nw[0] = (float)(E[0] * n3[0] + E[1] * n3[1] + E[2] * n3[2]);
                        nw[1] = (float)(E[4] * n3[0] + E[5] * n3[1] + E[6] * n3[2]);
                        nw[2] = (float)(E[8] * n3[0] + E[9] * n3[1] + E[10] * n3[2]);
                    } else {
                        nw[0] = (float)(Ei[0] * n3[0] + Ei[4] * n3[1] + Ei[8] * n3[2]);
                        nw[1] = (float)(Ei[1] * n3[0] + Ei[5] * n3[1] + Ei[9] * n3[2]);
                        nw[2] = (float)(Ei[2] * n3[0] + Ei[6] * n3[1] + Ei[10] * n3[2]);
                    }
                    memcpy(o + noff, nw, 12);
                }
            }
        }
        const uint32_t out_tri = out_v / 3u;
        if (out_tri > 0u) {
            unsigned pk = 0; uint32_t at = 0;
            if (!ow_page_alloc(bd, st_, out_v * st_, &pk, &at)) return OWR_POOL;
            sa2v_d3d9_lbk_vb_put(OW.pool[pk], at, OW.scr, out_v * st_);
            bd->pool_vb = OW.pool[pk]; bd->start = at / st_; bd->count = out_tri; bd->stride = (uint8_t)st_;
            uint32_t ids[4 + SA2V_V2_NSTG] = { bd->pool_vb, bd->decl, cb.vs, cb.ps };
            for (unsigned t = 0; t < SA2V_V2_NSTG; t++) ids[4 + t] = (bd->texm >> t & 1u) ? bd->tex[t] : 0u;
            for (unsigned k = 0; k < 4u + SA2V_V2_NSTG; k++) if (ids[k] && ids[k] < 65536u) OW.used_ids[ids[k] >> 3] |= (uint8_t)(1u << (ids[k] & 7u));
            OW.baked_verts += out_v;
        } else {
            bd->pool_vb = 0u; bd->start = 0u; bd->count = 0u; bd->stride = (uint8_t)st_;
        }
    }
    e->d0 = (uint16_t)d0; e->nd = (uint8_t)nd; OW.ndr = d0 + nd;
    { uint8_t hb2 = 0u; for (unsigned i = 0; i < nd; i++) if (OW.dr[d0 + i].blend == 2u) { hb2 = 1u; break; } e->has_b2 = hb2; }
    if (e->nq) {
        if (OW.nqr + e->nq > OW_MAX_Q) return OWR_TAB;
        e->q0 = (uint16_t)OW.nqr;
        memcpy(&OW.qr[OW.nqr], ow_slot_qsamp(ss), (size_t)e->nq * sizeof(ow_qrec));
        OW.nqr += e->nq;
    }
    if (bmin[0] <= bmax[0]) {
        e->cx = 0.5f * (bmin[0] + bmax[0]); e->cy = 0.5f * (bmin[1] + bmax[1]); e->cz = 0.5f * (bmin[2] + bmax[2]);
        const float dx = bmax[0] - e->cx, dy = bmax[1] - e->cy, dz = bmax[2] - e->cz;
        e->R = sqrtf(dx * dx + dy * dy + dz * dz);
    } else { e->cx = e->cy = e->cz = e->R = 0.0f; }
    ow_set_state(e, OWS_BAKED); OW.baked_ent++; OW.baked_dr += nd; OW.pass_baked[e->pass_tag & 3u]++;
    if (e->uses_sh) OW.sh_uses_ent++;
    return 0;
}

/* ---- frame & callback hooks (called from sa2v_ne.c) ---- */
#if defined(__vita__)
#  define OW_FPU_CW VITA_FPU_CW
#else
#  define OW_FPU_CW HOST_FPU_CW
#endif
void sa2v_ow_pass_begin(void *s, const uint8_t *g, int pass_tag) {
    ow_tap_restore();
    OW.frame_ok = 0; OW.cam_set = 0; OW.cam_clean = 0; OW.camVi_ok = 0; OW.fr_ok = 0; OW.cur = NULL; OW.n_vis = 0; OW.seq_pos = 0; sa2v_ow_p3_pend = 0u;
    OW.sh_prep_state = 0u; OW.sh_ncas = 0u; OW.vis_has_sh = 0u; OW.sh_learn_ent = NULL;
    OW.sub_only = (uint8_t)((pass_tag & 0x80) != 0);
    OW.cur_pass = (uint8_t)(pass_tag & 3);
    if (!sa2v_obj_world) return;
    if (sa2v_obj_world >= 16 && !((sa2v_obj_world >> (4 + (pass_tag & 3))) & 1)) return;
    if (!sa2v_d3d9_mbk_ok()) return;
    if (!ow_alloc_mem()) return;
    /* Include CurrentArea (0x0134046C) in level key so Chao World transitions (Garden <-> Lobby <-> Race) always reset OW. */
    const uint32_t lvl = (ow_rd32(g + 0x01934B70u) & 0xFFFFu) | ((ow_rd32(g + 0x0134046Cu) & 0xFFFFu) << 16);
    const uint32_t dg = sa2v_d3d9_lbk_devgen();
    const uint32_t fc = ow_rd32(g + 0x0174B03Cu);
    const int stage_restart = OW.have_key && OW.last_fc > 30u && fc < 15u;
    if (!OW.have_key || OW.devgen != dg || OW.level != lvl || OW.rs_pending) {
        ow_reset(lvl, dg, OW.have_key && OW.devgen != dg);
        OW.last_fc = fc;
    } else if (stage_restart) {
        if (OW.nent < (OW_MAX_ENT * 3u) / 4u && OW.ndr < (OW_MAX_DR * 3u) / 4u) ow_soft_restart(fc);
        else { ow_reset(lvl, dg, 0); OW.last_fc = fc; }
    }
    if (pass_tag == 0x80) {
        OW.last_fc = fc;
        OW.frame_id++;
        OW.bakes_frame = 0u; OW.bake_us_frame = 0u;
        OW.taps_frame = 0u; OW.tap_us_frame = 0u; OW.tap_t0 = 0ull;
        for (unsigned ss = 0; ss < OW_NSAMP; ss++) {
            if (OW.samp_key[ss] && OW.frame_id - OW.samp_start_fr[ss] > 24u) {
                ow_ent *stale = ow_find(OW.samp_key[ss], 0);
                if (stale && (stale->state == OWS_S1 || stale->state == OWS_S2)) ow_set_state(stale, OWS_NEW);
                OW.samp_key[ss] = 0;
            }
        }
    }
    OW.g = g;
    OW.p24 = (gc_rd16((const uint8_t *)s + OW_FPU_CW) & 0x300u) == 0;
    OW.c2_cull = (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok());
    /* Compact active shadow casters + global AABB once per pass */
    {
        uint32_t sn = 0;
        const int32_t raw_n = (int16_t)gc_rd16(g + 0x01A5A3ECu);
        float lo0 = 1e30f, lo1 = 1e30f, lo2 = 1e30f, hi0 = -1e30f, hi1 = -1e30f, hi2 = -1e30f;
        for (int32_t i = 0; i < raw_n && i < 256 && sn < 64u; i++) {
            const uint8_t *c = g + 0x019ED3F8u + 0x20u * (uint32_t)i;
            if (!c[0]) continue;
            const float x = ow_rdf(c + 4), y = ow_rdf(c + 8), z = ow_rdf(c + 12), r = ow_rdf(c + 16);
            OW.sh_c[sn][0] = x; OW.sh_c[sn][1] = y; OW.sh_c[sn][2] = z; OW.sh_c[sn][3] = r;
            OW.sh_k[sn] = (uint8_t)i;
            if (x - r < lo0) lo0 = x - r; if (x + r > hi0) hi0 = x + r;
            if (y - r < lo1) lo1 = y - r; if (y + r > hi1) hi1 = y + r;
            if (z - r < lo2) lo2 = z - r; if (z + r > hi2) hi2 = z + r;
            sn++;
        }
        OW.sh_n = sn;
        OW.sh_lo[0] = lo0; OW.sh_lo[1] = lo1; OW.sh_lo[2] = lo2;
        OW.sh_hi[0] = hi0; OW.sh_hi[1] = hi1; OW.sh_hi[2] = hi2;
        /* Wave 34A: prep Core 2 shadow caster table once per pass so baked uses_sh entities skip Core 0 ow_shadowed()! */
        if (OW.c2_cull && sn > 0u && sn <= SA2V_LMT_MAXSHC && (int16_t)gc_rd16(g + 0x01A5A3F0u) == 0) ow_sh_prep(g);
    }
    OW.frame_ok = 1;
}
void sa2v_ow_frame_begin(void *s, const uint8_t *g) { sa2v_ow_pass_begin(s, g, 0); }

static int ow_q_sample(const uint8_t *g, ow_ent *e, unsigned ss) {
    const uint32_t q1 = ow_rd32(g + 0x01A5A3CCu);
    if (q1 == OW.cur_q0) {
        if (e->state == OWS_NEW) e->nq = 0;
        return e->nq == 0;
    }
    if (q1 < OW.cur_q0 || !OW.camVi_ok) { OW.qrej[0]++; return 0; }
    const uint32_t nq = q1 - OW.cur_q0;
    if (nq > ow_slot_cap_q(ss)) {
        if (ss && e->state == OWS_NEW) { OW.cur_bad = OWR_RETRY_BIG; return 0; }
        OW.qrej[0]++; return 0;
    }
    const uint32_t ptab = ow_rd32(g + 0x01A5A3C8u);
    if (ptab < 0x00400000u || ptab >= 0x0C000000u) { OW.qrej[0]++; return 0; }
    if (e->state != OWS_NEW && nq != e->nq) { OW.qrej[1]++; return 0; }
    ow_qrec *qarr = ow_slot_qsamp(ss);
    for (uint32_t j = 0; j < nq; j++) {
        const uint32_t ptr = ow_rd32(g + ptab + 4u * (OW.cur_q0 + j));
        if (ptr < 0x00400000u || ptr >= 0x0C000000u) { OW.qrej[2]++; return 0; }
        if (ow_rd32(g + ptr + 8u) != 0u) { OW.qrej[2]++; return 0; }   /* only standard 0x4932C0 model entries */
        const uint32_t mdl = ow_rd32(g + ptr + 4u);
        if (mdl < 0x00400000u || mdl >= 0x0C000000u) { OW.qrej[2]++; return 0; }
        float mvf[12]; memcpy(mvf, g + ptr + 0x0Cu, 48);
        double MV[12], E[12];
        for (int k = 0; k < 12; k++) MV[k] = (double)mvf[k];
        ow_mul34(OW.camVi, MV, E);
        const float cx = ow_rdf(g + mdl + 0x14u), cy = ow_rdf(g + mdl + 0x18u), cz = ow_rdf(g + mdl + 0x1Cu), rad = ow_rdf(g + mdl + 0x20u);
        const float vz = mvf[8] * cx + mvf[9] * cy + mvf[10] * cz + mvf[11];
        const float rec_z = ow_rdf(g + ptr);
        const float ztol = 0.05f + 1e-4f * (fabsf(vz) + fabsf(rad));
        int8_t zs = 0;
        if (fabsf(rec_z - (-vz - rad)) < ztol) zs = -1;
        else if (fabsf(rec_z - (vz - rad)) < ztol) zs = 1;
        else { OW.qrej[3]++; return 0; }
        ow_qrec *qs = &qarr[j];
        if (e->state == OWS_NEW) {
            memcpy(qs->E, E, sizeof E);
            for (int k = 0; k < 12; k++) qs->Ef[k] = (float)E[k];
            qs->model = mdl;
            memcpy(qs->tail, g + ptr + 0x3Cu, 56);
            qs->cx = cx; qs->cy = cy; qs->cz = cz; qs->rad = rad; qs->zsign = zs;
        } else {
            if (qs->model != mdl || qs->zsign != zs || memcmp(qs->tail, g + ptr + 0x3Cu, 56) != 0) { OW.qrej[4]++; return 0; }
            for (int i = 0; i < 12; i++) {
                const double d = fabs(E[i] - qs->E[i]), lim = (i & 3) == 3 ? 0.05 : 1e-3;
                if (d > lim) { OW.qrej[5]++; return 0; }
            }
        }
    }
    if (e->state == OWS_NEW) e->nq = (uint8_t)nq;
    return 1;
}

static __attribute__((noinline)) int ow_q_replay(const uint8_t *g_const, const ow_ent *e) {
    uint8_t *g = (uint8_t *)(uintptr_t)g_const;
    const uint32_t cap = ow_rd32(g + 0x01A5A3D0u), q = ow_rd32(g + 0x01A5A3CCu);
    const uint32_t arr = ow_rd32(g + 0x01A5A3C4u), ptab = ow_rd32(g + 0x01A5A3C8u);
    if (!cap || q + e->nq > cap || arr < 0x00400000u || ptab < 0x00400000u) return 0;
    const float *V = OW.camV;
    for (unsigned j = 0; j < e->nq; j++) {
        const ow_qrec *qr = &OW.qr[e->q0 + j];
        const float *Ef = qr->Ef;
        float mvf[12];
        for (int i = 0; i < 3; i++) {
            const float a0 = V[4 * i], a1 = V[4 * i + 1], a2 = V[4 * i + 2];
            mvf[4 * i + 0] = a0 * Ef[0] + a1 * Ef[4] + a2 * Ef[8];
            mvf[4 * i + 1] = a0 * Ef[1] + a1 * Ef[5] + a2 * Ef[9];
            mvf[4 * i + 2] = a0 * Ef[2] + a1 * Ef[6] + a2 * Ef[10];
            mvf[4 * i + 3] = a0 * Ef[3] + a1 * Ef[7] + a2 * Ef[11] + V[4 * i + 3];
        }
        const float vz = mvf[8] * qr->cx + mvf[9] * qr->cy + mvf[10] * qr->cz + mvf[11];
        const float sz = (qr->zsign < 0 ? -vz : vz) - qr->rad;
        const uint32_t edx = arr + 0x74u * (q + j);
        const uint32_t zero = 0u;
        memcpy(g + edx, &sz, 4);
        memcpy(g + edx + 4u, &qr->model, 4);
        memcpy(g + edx + 8u, &zero, 4);
        memcpy(g + edx + 0x0Cu, mvf, 48);
        memcpy(g + edx + 0x3Cu, qr->tail, 56);
        memcpy(g + ptab + 4u * (q + j), &edx, 4);
    }
    const uint32_t q_new = q + e->nq;
    memcpy(g + 0x01A5A3CCu, &q_new, 4);
    OW.q_replayed += e->nq;
    return 1;
}

static inline int ow_frustum_culled(const uint8_t *g, float cx, float cy, float cz, float R) {
    (void)g;
    if (!OW.fr_ok || !(R > 0.0f && R < 50000.0f)) return 0;
    const float *V = OW.camV;
    const float vz = V[8] * cx + V[9] * cy + V[10] * cz + V[11];
    const float r = R * 1.15f + 4.0f;
    const float d = r - vz;
    if (OW.fr_564 >= d) return 1;
    if (-vz - r > OW.fr_560) return 1;
    const float vx = V[0] * cx + V[1] * cy + V[2] * cz + V[3];
    if ((vx - r) * OW.fr_k0 > OW.fr_568 * d) return 1;
    if (OW.fr_56c * d > OW.fr_k0 * (vx + r)) return 1;
    const float vy = V[4] * cx + V[5] * cy + V[6] * cz + V[7];
    if (OW.fr_570 * d < (vy + r) * OW.fr_k4) return 1;
    if ((vy - r) * OW.fr_k4 < d * OW.fr_574) return 1;
    return 0;
}

extern uint64_t sa2v_frame_start_us __attribute__((weak));

/* Wave 46: separate actual ow_tap hook overhead from guest stock draw time so large static foliage
 * clusters (Dry Lagoon 6475a0/6458a0, Egg Quarters, Eternal Engine) NEVER deadlock/starve on elapsed frame time! */
static inline int ow_budget_full(int is_bake, uint32_t cb) {
    const int is_tiny = (cb == 0x6475A0u || cb == 0x6458A0u || cb == 0x640730u || cb == 0x657F60u || cb == 0x4B4980u || cb == 0x4B5DC0u || cb == 0x4B5450u);
    if (!is_bake) {
        const uint32_t max_t = is_tiny ? 128u : 32u;
        const uint32_t max_us = is_tiny ? 2000u : 1000u;
        if (OW.taps_frame > 0u && (OW.taps_frame >= max_t || OW.tap_us_frame >= max_us)) return 1;
        return 0;
    }
    const uint32_t max_b = is_tiny ? 128u : 16u;
    const uint32_t max_bus = is_tiny ? 4500u : 2500u;
    if (OW.bakes_frame > 0u && (OW.bakes_frame >= max_b || OW.bake_us_frame >= max_bus)) return 1;
    return 0;
}

/* Wave 33: split cold sampling setup out of sa2v_ow_pre_ex to eliminate stack frame / register spills in hot ow_d1_eq */
static __attribute__((noinline, cold)) int ow_sample_slow(const uint8_t *g, ow_ent *e, uint32_t key, uint32_t d1, uint32_t target) {
    if (OW.cur || OW.sh_learn_ent) return 0;   /* one active callback tap at a time */
    if (!d1 || !ow_want_cb(target)) { ow_set_state(e, OWS_EXCL); return 0; }   /* never bake Data1==NULL skybox/BG controllers or blacklisted cbs */
    if (OW.frame_id < e->next_fr) return 0;   /* Wave 33: check backoff BEFORE ow_slot_find & ow_d1_read (incl. OWS_NEW!) */
    int ss = ow_slot_find(key);
    if (ow_budget_full(e->state == OWS_S2, target)) {
        if (ss >= 0) OW.samp_start_fr[ss] = OW.frame_id;
        return 0;
    }
    if (e->state == OWS_NEW) {
        if (ss < 0) ss = ow_slot_claim(key, e->need_big);
        if (ss < 0) return 0;
        uint32_t d1_now[10]; ow_d1_read(g, d1, target, d1_now);
        e->cb = target; e->d1 = d1; memcpy(e->d1_snap, d1_now, 40); e->pass_tag = OW.cur_pass;
        OW.up_used[ss] = 0;
    } else {
        if (ss < 0) { ow_set_state(e, OWS_NEW); return 0; }
        uint32_t d1_now[10]; ow_d1_read(g, d1, target, d1_now);
        if (e->cb != target || e->d1 != d1 || !ow_eq32(e->d1_snap, d1_now, 10u) || e->pass_tag != OW.cur_pass) {
            ow_set_state(e, OWS_REJ); e->why = OWR_MOVED; OW.rej[OWR_MOVED]++; ow_note_rcb(target, OWR_MOVED); OW.samp_key[ss] = 0; return 0;
        }
    }
    OW.taps_frame++;
    OW.cur = e; OW.cur_sslot = (unsigned)ss; OW.cur_di = 0; OW.cur_bad = 0; OW.cur_sh0 = sa2v_495eb0_n; OW.cur_q0 = ow_rd32(g + 0x01A5A3CCu); OW.cur_dc0 = sa2v_d3d9_nce_draw_count();
    ow_tap_install(ow_tap, ow_tap_up);
    return 2;
}

static int ow_rb_try(const uint8_t *g, uint32_t cb, uint8_t pass_tag, uint32_t d1) {
    if (!OW.has_rebind || !d1) return -1;
    uint32_t d1_now[10]; ow_d1_read(g, d1, cb, d1_now);
    const int skip0 = (cb == 0x657F60u || cb == 0x6246D0u);
    const uint32_t h = ow_rb_hash(cb, pass_tag, d1_now);
    for (unsigned p = 0; p < 64u; p++) {
        const unsigned s = (h + p) & 2047u;
        const uint16_t v = OW.rb_ht[s];
        if (!v) return -1;
        const unsigned idx = (unsigned)(v - 1u);
        if (OW.rb_ent_gen[idx] == OW.rebind_gen) continue;
        ow_ent *e = &OW.ent[idx];
        if (e->state == OWS_BAKED && !(e->task & 0x20000000u) && e->cb == cb && e->pass_tag == pass_tag &&
            (skip0 ? ow_eq32(e->d1_snap + 1, d1_now + 1, 9u) : ow_eq32(e->d1_snap, d1_now, 10u))) {
            OW.rb_ent_gen[idx] = OW.rebind_gen;
            if (skip0) e->d1_snap[0] = d1_now[0];
            return (int)idx;
        }
    }
    return -1;
}

static int ow_rb_sub_try(uint32_t cb, uint8_t pass_tag, uint32_t sub_sig) {
    if (!OW.has_rebind) return -1;
    const uint32_t h = ow_rb_sub_hash(cb, pass_tag, sub_sig);
    for (unsigned p = 0; p < 64u; p++) {
        const unsigned s = (h + p) & 2047u;
        const uint16_t v = OW.rb_ht[s];
        if (!v) return -1;
        const unsigned idx = (unsigned)(v - 1u);
        if (OW.rb_ent_gen[idx] == OW.rebind_gen) continue;
        const ow_ent *e = &OW.ent[idx];
        if (e->state == OWS_BAKED && (e->task & 0x20000000u) && e->cb == cb && e->pass_tag == pass_tag && e->sub_sig == sub_sig) {
            OW.rb_ent_gen[idx] = OW.rebind_gen;
            return (int)idx;
        }
    }
    return -1;
}

/* returns: 0 = run stock untouched, 1 = baked & skipped (do NOT call target), 2 = sampling active (call target then sa2v_ow_post) */
static __attribute__((hot, optimize("no-tree-vectorize"))) int sa2v_ow_pre_ex(const uint8_t *g, uint32_t task, uint32_t target, int allow_sample) {
    if (!OW.frame_ok || !sa2v_obj_world || OW.sub_only) return 0;
    const uint32_t pass = OW.cur_pass & 3u;
#define OW_RET_STOCK(rv) goto ret_stock0
    const uint32_t key = (task & 0x3FFFFFFFu) | (pass << 30);
    uint8_t st = OWS_EMPTY;
    uint16_t eidx = 0;
    int slot = -1;
    const uint16_t sp = OW.seq_pos;
    if (pass != 3u || !allow_sample) {
        /* Wave 17/33/34A: packed 12B sequential cursor (1 cache line for sp & sp+1) */
        if (sp < 1024u && OW.seq[pass][sp].key == key) {
            eidx = OW.seq[pass][sp].eidx;
            OW.seq_pos = (uint16_t)(sp + 1u);
            if (sp + 1u < 1024u) {
                const uint16_t ne_idx = OW.seq[pass][sp + 1u].eidx;
                if (ne_idx < OW_MAX_ENT) {
                    __builtin_prefetch(&OW.ent[ne_idx], 0, 1);
                    const uint32_t nd1 = OW.seq[pass][sp + 1u].d1;
                    if (nd1) { __builtin_prefetch(g + nd1, 0, 1); __builtin_prefetch(g + nd1 + 0x20u, 0, 1); }
                }
            }
            if (eidx == 0xFFFEu) OW_RET_STOCK(0);
            st = OW.ent[eidx].state;
            slot = OW.ent[eidx].hslot;
        } else if (sp + 1u < 1024u && OW.seq[pass][sp + 1u].key == key) {
            eidx = OW.seq[pass][sp + 1u].eidx;
            OW.seq_pos = (uint16_t)(sp + 2u);
            if (eidx == 0xFFFEu) OW_RET_STOCK(0);
            st = OW.ent[eidx].state;
            slot = OW.ent[eidx].hslot;
        } else if (sp > 0u && sp <= 1024u && OW.seq[pass][sp - 1u].key == key) {
            eidx = OW.seq[pass][sp - 1u].eidx;
            if (eidx == 0xFFFEu) OW_RET_STOCK(0);
            st = OW.ent[eidx].state;
            slot = OW.ent[eidx].hslot;
        } else {
            const unsigned dms = (((key >> 4) ^ (key >> 28)) * 2654435761u) >> 22;
            if (OW.dm[dms].st != OWS_EMPTY && OW.dm[dms].key == key) {
                st = OW.dm[dms].st;
                if (st == OWS_REJ || st == OWS_EXCL) {
                    if (sp < 1024u) { OW.seq[pass][sp].key = key; OW.seq[pass][sp].eidx = 0xFFFEu; OW.seq[pass][sp].d1 = 0u; OW.seq_pos = (uint16_t)(sp + 1u); }
                    OW_RET_STOCK(0);
                }
                eidx = OW.dm[dms].eidx; slot = OW.ent[eidx].hslot;
            } else {
                slot = ow_probe_idx(key, &st, &eidx);
                if (slot >= 0) {
                    if (st != OWS_EMPTY) { OW.dm[dms].key = key; OW.dm[dms].eidx = eidx; OW.dm[dms].st = st; }
                    else if (!ow_want_task_cb(g, task, target)) { OW.dm[dms].key = key; OW.dm[dms].eidx = 0; OW.dm[dms].st = OWS_EXCL; }
                }
            }
            if (sp < 1024u) {
                if (st == OWS_BAKED) {
                    OW.seq[pass][sp].key = key; OW.seq[pass][sp].eidx = eidx; OW.seq[pass][sp].d1 = OW.ent[eidx].d1; OW.seq_pos = (uint16_t)(sp + 1u);
                } else if (st == OWS_REJ || (st == OWS_EMPTY && !ow_want_task_cb(g, task, target))) {
                    OW.seq[pass][sp].key = key; OW.seq[pass][sp].eidx = 0xFFFEu; OW.seq[pass][sp].d1 = 0u; OW.seq_pos = (uint16_t)(sp + 1u);
                }
            }
        }
    } else {
        /* Pass 3 (Z-sorted translucent): order changes every frame; use 8 KB direct-mapped cache incl. OWS_EXCL */
        const unsigned dms = (((key >> 4) ^ (key >> 28)) * 2654435761u) >> 22;
        if (OW.dm[dms].st != OWS_EMPTY && OW.dm[dms].key == key) {
            st = OW.dm[dms].st;
            if (st == OWS_REJ || st == OWS_EXCL) OW_RET_STOCK(0);
            eidx = OW.dm[dms].eidx; slot = OW.ent[eidx].hslot;
        } else {
            slot = ow_probe_idx(key, &st, &eidx);
            if (slot >= 0) {
                if (st != OWS_EMPTY) {
                    OW.dm[dms].key = key; OW.dm[dms].eidx = eidx; OW.dm[dms].st = st;
                } else if (!ow_want_task_cb(g, task, target)) {
                    OW.dm[dms].key = key; OW.dm[dms].eidx = 0; OW.dm[dms].st = OWS_EXCL;
                    OW_RET_STOCK(0);
                }
            }
        }
    }
    if (slot < 0 || st == OWS_REJ || st == OWS_EXCL) OW_RET_STOCK(0);
    if (st == OWS_EMPTY) {
        if (!ow_want_task_cb(g, task, target)) OW_RET_STOCK(0);
        if (!allow_sample) return -1;   /* Wave 18: tell sortdisp draw loop this task needs OW sampling */
    } else if (!allow_sample && st != OWS_BAKED) {
        if (OW.frame_id < OW.ent[eidx].next_fr) return 0;   /* Wave 33: still in backoff -> skip redundant 2nd sa2v_ow_pre call */
        return -1;
    }
    if (__builtin_expect(!(OW.cam_set && OW.cam_clean), 0)) {
        const uint32_t top = ow_rd32(g + 0x01A557FCu);
        if (!top) OW_RET_STOCK(0);
        if (__builtin_expect(!OW.cam_set, 0)) {
            memcpy(OW.camV, g + top, 48);
            double Vd[12]; for (int i = 0; i < 12; i++) Vd[i] = (double)OW.camV[i];
            OW.camVi_ok = ow_inv34(Vd, OW.camVi);
            OW.fr_560 = ow_rdf(g + 0x02670560u); OW.fr_564 = ow_rdf(g + 0x02670564u);
            OW.fr_568 = ow_rdf(g + 0x02670568u); OW.fr_56c = ow_rdf(g + 0x0267056Cu);
            OW.fr_570 = ow_rdf(g + 0x02670570u); OW.fr_574 = ow_rdf(g + 0x02670574u);
            OW.fr_k0  = ow_rdf(g + 0x02670300u); OW.fr_k4  = ow_rdf(g + 0x02670304u);
            OW.fr_ok  = ((ow_rd32(g + 0x025F02D8u) & 0x100u) != 0u) && (OW.fr_564 > 0.0f && OW.fr_560 > OW.fr_564);
            OW.cam_set = 1;
        } else if (!ow_eq32(OW.camV, g + top, 12u)) {
            OW_RET_STOCK(0);   /* non-camera matrix on stack: stay stock */
        }
    }
    ow_ent *e;
    const uint32_t d1 = ow_rd32(g + task + 0x34u);
    if (st == OWS_EMPTY) {
        const int ridx = OW.has_rebind ? ow_rb_try(g, target, OW.cur_pass, d1) : -1;
        if (ridx >= 0) {
            eidx = (uint16_t)ridx;
            e = &OW.ent[eidx];
            e->task = key; e->d1 = d1; e->hslot = (uint16_t)slot; e->visited = 0u;
            OW.ht[slot].key = key; OW.ht[slot].eidx = eidx; ow_set_state(e, OWS_BAKED);
            st = OWS_BAKED;
        } else {
            if (OW.nent >= OW_MAX_ENT) OW_RET_STOCK(0);
            eidx = (uint16_t)OW.nent++;
            e = &OW.ent[eidx];
            memset(e, 0, sizeof *e); e->task = key; e->hslot = (uint16_t)slot;
            OW.ht[slot].key = key; OW.ht[slot].eidx = eidx; ow_set_state(e, OWS_NEW);
            e->next_fr = OW.frame_id >= 30u ? OW.frame_id : (OW.frame_id + 5u);
        }
    } else {
        e = &OW.ent[eidx];
    }
    if (st == OWS_BAKED) {
        if (e->cb != target || e->d1 != d1 || !ow_d1_eq(g, d1, target, e->d1_snap)) {
            if ((target == 0x657F60u || target == 0x6246D0u) && e->cb == target && e->d1 == d1 && d1 && ow_eq32(g + d1 + 0x08u, e->d1_snap + 1, 9u))
                OW_RET_STOCK(0);
            ow_set_state(e, OWS_REJ); e->why = OWR_MOVED; OW.rej[OWR_MOVED]++; OW.moved_drops++; ow_note_rcb(target, OWR_MOVED);
            OW_RET_STOCK(0);
        }
        if (e->pass_tag != OW.cur_pass) OW_RET_STOCK(0);
        if (!allow_sample && pass == 3u && e->has_b2) {
            /* Wave 33: cull offscreen Pass-3 has_b2 entities immediately before SHPRE predict() and Z-sort! */
            if (e->nd && ow_frustum_culled(g, e->cx, e->cy, e->cz, e->R)) { OW.frust_culled++; OW.skipped_calls++; OW.cam_clean = 1; return 1; }
            return -1;
        }
        if (e->nd && !OW.c2_cull && ow_frustum_culled(g, e->cx, e->cy, e->cz, e->R)) { OW.frust_culled++; OW.skipped_calls++; OW.cam_clean = 1; return 1; }
        if (e->uses_sh && OW.sh_n > 0u) {
            /* Wave 34A: when Core 2 shadow table is prepped & entity is mapped, offload BOTH frustum & shadow tests to Core 2! */
            if (__builtin_expect(OW.c2_cull && pass != 3u && !e->has_b2 && e->nd && OW.sh_prep_state == 1u &&
                                 (int16_t)gc_rd16(g + 0x01A5A3F0u) == 0 && ow_ent_sh_mapped(e), 1)) {
                OW.vis_has_sh = 1u;
                OW.sh_c2_ent++;
            } else if (ow_shadowed(g, e->cx, e->cy, e->cz, e->R)) {
                if (e->nd && OW.c2_cull && ow_frustum_culled(g, e->cx, e->cy, e->cz, e->R)) { OW.frust_culled++; OW.skipped_calls++; OW.cam_clean = 1; return 1; }
                if (ow_can_sh_c2(g, e)) {
                    OW.vis_has_sh = 1u;
                    OW.sh_c2_ent++;
                } else {
                    if (!allow_sample) return -1;
                    if (!OW.cur && !OW.sh_learn_ent && OW.c2_cull && !e->has_b2 &&
                        e->nd && OW.sh_n > 0u && OW.sh_n <= SA2V_LMT_MAXSHC &&
                        (int16_t)gc_rd16(g + 0x01A5A3F0u) == 0 && !ow_ent_sh_mapped(e)) {
                        if (pass == 3u && sa2v_ow_p3_pend) ow_flush_vis(g, 3);
                        OW.cam_clean = 0;
                        OW.sh_learn_ent = e; OW.sh_learn_di = 0u;
                        ow_tap_install(ow_sh_learn_tap, ow_sh_learn_tap_up);
                        OW.sh_stock++;
                        return 2;
                    }
                    OW.sh_stock++; OW_RET_STOCK(0);
                }
            }
        }
        if (e->nq && !ow_q_replay(g, e)) OW_RET_STOCK(0);
        const uint32_t vis = (OW.frame_id << 2) | OW.cur_pass;
        if (e->visited != vis) {
            e->visited = vis;
            if (OW.n_vis < 1024u) {
                OW.vis_ent[OW.n_vis++] = eidx;
                if (pass == 3u && e->has_b2) sa2v_ow_p3_pend = 1u;
            } else OW_RET_STOCK(0);
        }
        OW.skipped_calls++;
        OW.cam_clean = 1;
        return 1;
    }
    if (allow_sample && pass == 3u && sa2v_ow_p3_pend) ow_flush_vis(g, 3);
    OW.cam_clean = 0;
#undef OW_RET_STOCK
    if (!allow_sample) return 0;
    return ow_sample_slow(g, e, key, d1, target);
ret_stock0:
    if (allow_sample) {
        if (__builtin_expect(pass == 3u && sa2v_ow_p3_pend != 0u, 0)) ow_flush_vis(g, 3);
        OW.cam_clean = 0;
    }
    return 0;
}
int sa2v_ow_try_skip(const uint8_t *g, uint32_t task, uint32_t target) { return sa2v_ow_pre_ex(g, task, target, 0); }
int sa2v_ow_pre(const uint8_t *g, uint32_t task, uint32_t target) { return sa2v_ow_pre_ex(g, task, target, 1); }

void sa2v_ow_post(const uint8_t *g) {
    if (OW.sh_learn_ent) {
        OW.sh_learn_ent = NULL;
        ow_tap_restore();
        return;
    }
    ow_ent *e = OW.cur; OW.cur = NULL;
    const unsigned ss = OW.cur_sslot;
    ow_tap_restore();
    if (!e) return;
    if (sa2v_495eb0_n != OW.cur_sh0) e->uses_sh = 1;
    /* Structural safety invariant: NEVER bake a callback if ANY front-end draw occurred that OBJWORLD did not capture (e.g. CHAOMESH, particle merge, GX_End) */
    if (!OW.cur_bad && (sa2v_d3d9_nce_draw_count() - OW.cur_dc0) != OW.cur_di) OW.cur_bad = OWR_KIND;
    if (!OW.cur_bad && !ow_q_sample(g, e, ss)) { if (!OW.cur_bad) OW.cur_bad = OWR_ALPHA; }   /* verify or replay 0x01A5A3CC translucent queue entries */
    if (OW.cur_bad == OWR_RETRY_BIG) {
        e->need_big = (ss < OW_NMED) ? 2u : 1u; ow_set_state(e, OWS_NEW); e->next_fr = OW.frame_id + 1u; OW.samp_key[ss] = 0; return;
    }
    if (OW.cur_bad == OWR_RETRY_SH) {
        e->uses_sh = 1;
        const uint32_t wait_sh = 2u << (e->retry_exp < 4u ? e->retry_exp++ : 4u);
        if (e->state == OWS_NEW) { ow_set_state(e, OWS_NEW); e->next_fr = OW.frame_id + wait_sh; OW.samp_key[ss] = 0; }
        else { e->next_fr = OW.frame_id + (wait_sh >> 1); }
        return;
    }
    if (OW.cur_bad) {
        if ((OW.cur_bad == OWR_GEOM || OW.cur_bad == OWR_PAIR) && e->state != OWS_NEW && !e->retried) {
            e->retried = 1; ow_set_state(e, OWS_NEW); e->next_fr = OW.frame_id + 8u; OW.samp_key[ss] = 0; return;
        }
        ow_set_state(e, OWS_REJ); e->why = OW.cur_bad; OW.rej[OW.cur_bad]++; ow_note_rcb(e->cb, OW.cur_bad); OW.samp_key[ss] = 0; return;
    }
    if (!OW.cur_di && !e->nq) {
        const int is_fol = (e->cb == 0x6475A0u || e->cb == 0x6458A0u || e->cb == 0x640730u || e->cb == 0x657F60u || e->cb == 0x4B4980u || e->cb == 0x4B5DC0u || e->cb == 0x4B5450u || e->cb == 0x4B5F70u || e->cb == 0x4B5090u || e->cb == 0x4D0B00u || e->cb == 0x4D3690u || e->cb == 0x6DA9A0u || e->cb == 0x62F520u);
        const uint32_t wait_cull = is_fol ? 1u
                                          : (6u << (e->retry_exp < 3u ? e->retry_exp++ : 3u));
        ow_set_state(e, OWS_NEW); e->next_fr = OW.frame_id + wait_cull;
        OW.samp_key[ss] = 0;
        return;
    }
    if (e->state == OWS_NEW) {
        e->nd = (uint8_t)OW.cur_di;
        /* Wave 58/61/62: proven-100%-static Pumpkin Hill props & Chao Karate Podium stage (0 moved across all runs; still per-frame ow_d1_eq verified on every serve!)
         * bake after 1 clean capture to eliminate the unbaked draw burst on Spot 2/3/4 teleports and Podium open. */
        const int fast1 = (e->cb == 0x4B4980u || e->cb == 0x4B5DC0u || e->cb == 0x4B5F70u ||
                           e->cb == 0x4B5090u || e->cb == 0x4B5630u || e->cb == 0x4B6910u ||
                           e->cb == 0x4B6FC0u || e->cb == 0x4B9650u ||
                           e->cb == 0x6D4CC0u || e->cb == 0x6E7A30u || e->cb == 0x6DEA40u || e->cb == 0x6E8B60u ||
                           e->cb == 0x57F7B0u || e->cb == 0x57FC40u || e->cb == 0x62F520u);
        if (!fast1) {
            /* Wave 38/54/55: proven-static foliage/torches/Cannon's Core props verify across 2 distinct frames (NEW -> S2 -> bake) instead of 3 */
            const int fast2 = (e->cb == 0x6475A0u || e->cb == 0x6458A0u || e->cb == 0x640730u || e->cb == 0x657F60u || e->cb == 0x4B5450u || e->cb == 0x4B5090u || e->cb == 0x4D0B00u || e->cb == 0x4D3690u || e->cb == 0x6DA9A0u);
            ow_set_state(e, fast2 ? OWS_S2 : OWS_S1);
            e->next_fr = OW.frame_id + 1u;
            return;
        }
    }
    if (OW.cur_di != e->nd) { ow_set_state(e, OWS_REJ); e->why = OWR_DRAWS; OW.rej[OWR_DRAWS]++; OW.samp_key[ss] = 0; return; }
    if (e->state == OWS_S1) { ow_set_state(e, OWS_S2); e->next_fr = OW.frame_id + 1u; return; }
    extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
    const uint64_t bt0 = (&sa2v_plat_mono_us) ? sa2v_plat_mono_us() : 0ull;
    const int why = ow_bake_ent(e, e->nd, ss);
    OW.bakes_frame++;
    if (bt0) OW.bake_us_frame += (uint32_t)(sa2v_plat_mono_us() - bt0);
    OW.samp_key[ss] = 0;
    if (why) { ow_set_state(e, OWS_REJ); e->why = (uint8_t)why; OW.rej[why]++; ow_note_rcb(e->cb, (uint8_t)why); }
}

/* Sub-entity / partial callback hook (e.g. static cabinet of Hint Monitor 0x6E8970, static shadow nodes of 0x6C2C70).
 * Uses bit 29 of key so it never collides with outer task keys; does not require [0x1A557FC] == OW.camV (child matrix already pushed). */
__attribute__((hot))
int sa2v_ow_sub_pre(const uint8_t *g, uint32_t id, uint32_t cb, uint32_t sig) {
    if (!OW.frame_ok || !sa2v_obj_world || !OW.cam_set) return 0;
#define OW_SUB_RET(rv) goto ret_sub0
    const uint32_t key = (id & 0x1FFFFFFFu) | 0x20000000u | ((uint32_t)OW.cur_pass << 30);
    uint8_t st = OWS_EMPTY;
    uint16_t eidx = 0;
    const unsigned dms = (((key >> 4) ^ (key >> 28)) * 2654435761u) >> 22;
    int slot;
    if (OW.dm[dms].st != OWS_EMPTY && OW.dm[dms].key == key) {
        st = OW.dm[dms].st;
        if (st == OWS_REJ || st == OWS_EXCL) OW_SUB_RET(0);
        eidx = OW.dm[dms].eidx; slot = OW.ent[eidx].hslot;
    } else {
        slot = ow_probe_idx(key, &st, &eidx);
        if (slot >= 0 && st != OWS_EMPTY) { OW.dm[dms].key = key; OW.dm[dms].eidx = eidx; OW.dm[dms].st = st; }
    }
    if (slot < 0 || st == OWS_REJ) OW_SUB_RET(0);
    ow_ent *e;
    if (st == OWS_EMPTY) {
        const int ridx = OW.has_rebind ? ow_rb_sub_try(cb, OW.cur_pass, sig) : -1;
        if (ridx >= 0) {
            eidx = (uint16_t)ridx;
            e = &OW.ent[eidx];
            e->task = key; e->hslot = (uint16_t)slot; e->visited = 0u;
            OW.ht[slot].key = key; OW.ht[slot].eidx = eidx; ow_set_state(e, OWS_BAKED);
            st = OWS_BAKED;
        } else {
            if (OW.nent >= OW_MAX_ENT) OW_SUB_RET(0);
            eidx = (uint16_t)OW.nent++;
            e = &OW.ent[eidx];
            memset(e, 0, sizeof *e); e->task = key; e->hslot = (uint16_t)slot;
            OW.ht[slot].key = key; OW.ht[slot].eidx = eidx; ow_set_state(e, OWS_NEW);
            e->next_fr = OW.frame_id >= 30u ? OW.frame_id : (OW.frame_id + 5u);   /* let NCE/NCX 3-pass probation settle early; fast warmup after */
        }
    } else {
        e = &OW.ent[eidx];
    }
    if (st == OWS_BAKED) {
        if (e->cb != cb || e->pass_tag != OW.cur_pass) OW_SUB_RET(0);
        if (e->sub_sig != sig) OW_SUB_RET(0);   /* transient fade/move: run stock this frame, keep baked entry intact */
        if (e->nd && (e->uses_sh || !OW.c2_cull) && ow_frustum_culled(g, e->cx, e->cy, e->cz, e->R)) { OW.frust_culled++; OW.skipped_calls++; return 1; }
        if (e->uses_sh && ow_shadowed(g, e->cx, e->cy, e->cz, e->R)) {
            if (ow_can_sh_c2(g, e)) {
                OW.vis_has_sh = 1u;
                OW.sh_c2_ent++;
            } else {
                if (!OW.cur && !OW.sh_learn_ent && OW.c2_cull && OW.cur_pass != 3u && !e->has_b2 &&
                    e->nd && OW.sh_n > 0u && OW.sh_n <= SA2V_LMT_MAXSHC &&
                    (int16_t)gc_rd16(g + 0x01A5A3F0u) == 0 && !ow_ent_sh_mapped(e)) {
                    OW.sh_learn_ent = e; OW.sh_learn_di = 0u;
                    ow_tap_install(ow_sh_learn_tap, ow_sh_learn_tap_up);
                    OW.sh_stock++;
                    return 2;
                }
                OW.sh_stock++; OW_SUB_RET(0);
            }
        }
        const uint32_t vis = (OW.frame_id << 2) | OW.cur_pass;
        if (e->visited != vis) {
            e->visited = vis;
            if (OW.n_vis < 1024u) {
                OW.vis_ent[OW.n_vis++] = eidx;
                if (OW.cur_pass == 3u && e->has_b2) sa2v_ow_p3_pend = 1u;
            } else OW_SUB_RET(0);
        }
        OW.skipped_calls++;
        return 1;
    }
    if (OW.cur_pass == 3u && sa2v_ow_p3_pend) ow_flush_vis(g, 3);
#undef OW_SUB_RET
    if (OW.cur || OW.sh_learn_ent) return 0;
    if (OW.frame_id < e->next_fr) return 0;
    int ss = ow_slot_find(key);
    if (ow_budget_full(e->state == OWS_S2, cb)) {
        if (ss >= 0) OW.samp_start_fr[ss] = OW.frame_id;
        return 0;
    }
    if (e->state == OWS_NEW) {
        if (ss < 0) ss = ow_slot_claim(key, e->need_big);
        if (ss < 0) return 0;
        e->cb = cb; e->sub_sig = sig; e->pass_tag = OW.cur_pass;
        OW.up_used[ss] = 0;
    } else {
        if (ss < 0) { ow_set_state(e, OWS_NEW); return 0; }
        if (e->cb != cb || e->sub_sig != sig || e->pass_tag != OW.cur_pass) {
            /* Wave 17: do not permanently OWS_REJ transiently bobbing/fading sub-entities (e.g. search_box 0x6E8970); retry once idle */
            ow_set_state(e, OWS_NEW); e->next_fr = OW.frame_id + 10u; OW.samp_key[ss] = 0; return 0;
        }
    }
    OW.taps_frame++;
    OW.cur = e; OW.cur_sslot = (unsigned)ss; OW.cur_di = 0; OW.cur_bad = 0; OW.cur_sh0 = sa2v_495eb0_n; OW.cur_q0 = ow_rd32(g + 0x01A5A3CCu); OW.cur_dc0 = sa2v_d3d9_nce_draw_count();
    ow_tap_install(ow_tap, ow_tap_up);
    return 2;
ret_sub0:
    if (__builtin_expect(OW.cur_pass == 3u && sa2v_ow_p3_pend != 0u, 0)) ow_flush_vis(g, 3);
    return 0;
}
void sa2v_ow_sub_post(const uint8_t *g) { sa2v_ow_post(g); }
int sa2v_ow_capturing(void) { return OW.cur != NULL; }

static void ow_patch_anim_cb(unsigned i) {
    const uint8_t tag = OW.cb_anim[i];
    if (!tag) return;
    sa2v_v2_cblk *b = &OW.cb[i];
    if (tag <= 8u) {
        const float du = sa2v_fr_anim_uv[tag][0], dv = sa2v_fr_anim_uv[tag][1];
        for (unsigned k = 0; k < b->n; k++) {
            sa2v_v2_creg *c = &b->r[k];
            if (!c->ps && !c->kind && (c->reg == 160u || c->reg == 161u))
                c->v[3] = OW.cb_base_uv[i][c->reg - 160u] + c->v[0] * du + c->v[1] * dv;
        }
    } else if (tag == 9u) {
        for (unsigned k = 0; k < b->n; k++) {
            sa2v_v2_creg *c = &b->r[k];
            if (!c->ps && !c->kind && c->reg == 66u) memcpy(c->v, sa2v_fr_anim_pulse, 16u);
        }
    }
}

static int ow_v2_sync(void) {
    for (; OW.sent_cb < OW.ncb; OW.sent_cb++) {
        if (OW.cb_anim[OW.sent_cb]) ow_patch_anim_cb(OW.sent_cb);
        const sa2v_v2_cblk *b = &OW.cb[OW.sent_cb];
        const uint32_t bytes = 12u + b->n * (uint32_t)sizeof b->r[0];
        if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, OW_V2_IDX0 + OW.sent_cb, b, bytes)) return 0;
    }
    if (OW.anim_sent_fr != OW.frame_id) {
        for (unsigned i = 0; i < OW.sent_cb; i++) {
            if (!OW.cb_anim[i]) continue;
            ow_patch_anim_cb(i);
            const sa2v_v2_cblk *b = &OW.cb[i];
            const uint32_t bytes = 12u + b->n * (uint32_t)sizeof b->r[0];
            if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, OW_V2_IDX0 + i, b, bytes)) return 0;
            OW.cb_sh_vs[i] = 0u; OW.cb_sh_ps[i] = 0u;
        }
        OW.anim_sent_fr = OW.frame_id;
    }
    for (; OW.sent_rs < OW.nrsb; OW.sent_rs++)
        if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_RSB, OW_V2_IDX0 + OW.sent_rs, &OW.rsb[OW.sent_rs], sizeof OW.rsb[0])) return 0;
    for (; OW.sent_ss < OW.nssb; OW.sent_ss++)
        if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_SSB, OW_V2_IDX0 + OW.sent_ss, &OW.ssb[OW.sent_ss], sizeof OW.ssb[0])) return 0;
    return 1;
}

static void ow_v2_sync_sh(uint64_t mask[2]) {
    mask[0] = 0ull; mask[1] = 0ull;
    for (unsigned i = 0; i < OW.ncb && i < OW_MAX_BLK; i++) {
        uint32_t svs = 0u, sps = 0u;
        if (!ow_sh_lookup(OW.cb[i].vs, OW.cb[i].ps, &svs, &sps)) continue;
        if (OW.cb_sh_vs[i] != svs || OW.cb_sh_ps[i] != sps) {
            sa2v_v2_cblk shb = OW.cb[i];
            shb.vs = svs; shb.ps = sps;
            const uint32_t bytes = 12u + shb.n * (uint32_t)sizeof shb.r[0];
            if (!sa2v_d3d9_v2_def(SA2V_V2_DEF_CB, OW_SH_IDX0 + i, &shb, bytes)) continue;
            OW.cb_sh_vs[i] = svs; OW.cb_sh_ps[i] = sps;
        }
        mask[i >> 6] |= 1ull << (i & 63u);
    }
}

static int ow_ord_cmp(const void *a_, const void *b_) {
    const ow_ord_t *a = (const ow_ord_t *)a_, *b = (const ow_ord_t *)b_;
    if (a->blend != b->blend) return a->blend < b->blend ? -1 : 1;   /* 0 opaque -> 1 cutout foliage -> 2 order-preserving alpha -> 3 commutative additive */
    if (a->blend == 2u) return a->seq < b->seq ? -1 : (a->seq > b->seq ? 1 : 0);
    if (a->vb != b->vb) return a->vb < b->vb ? -1 : 1;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return 0;
}
static int ow_ord_cmp_p3(const void *a_, const void *b_) {
    const ow_ord_t *a = (const ow_ord_t *)a_, *b = (const ow_ord_t *)b_;
    const uint8_t ba = a->blend != 0u, bb = b->blend != 0u;
    if (ba != bb) return ba < bb ? -1 : 1;   /* opaque Z-writing first (coalesced), all translucent in strict seq order */
    if (ba) return a->seq < b->seq ? -1 : (a->seq > b->seq ? 1 : 0);
    if (a->vb != b->vb) return a->vb < b->vb ? -1 : 1;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return 0;
}

typedef struct {
    float cam[16][4];
    float camV[12];
    float fr[8];      /* A560, A564, A568, A56C, A570, A574, K0, K4 */
    uint32_t fr_flags;
    uint32_t anim_tex0;
    uint64_t sh_cb_mask[2];
    uint16_t n_e, pad;
    uint8_t  n_shc, sh_stg[5], sh_pad[2];
    uint8_t  data[SA2V_LMT_MAXSHC * sizeof(sa2v_lmt_shc) + 1024u * sizeof(uint16_t)];
} ow_v2_rec;

static inline uint64_t ow_c2_sig(const sa2v_lmt_shc *shc, uint32_t nshc, const ow_ent *e) {
    const float cx = e->cx, cy = e->cy, cz = e->cz, ro = e->R;
    uint64_t sig = 0; unsigned nsel = 0;
    for (uint32_t k = 0; k < nshc; k++) {
        const float dx = shc[k].x - cx, dy = shc[k].y - cy, dz = shc[k].z - cz;
        const float sum = shc[k].r + ro;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (sum > 0.0f && d2 < sum * sum) {
            sig = (sig << 8) | (uint64_t)(k + 1u);
            if (++nsel >= 5u) break;
        }
    }
    return sig | ((uint64_t)nsel << 48);
}

static inline int ow_frustum_culled_v2(const float *V, const float *fr, uint32_t fr_flags, float cx, float cy, float cz, float R) {
    if (!(fr_flags & 0x100u) || !(R > 0.0f && R < 50000.0f)) return 0;
    const float a560 = fr[0], a564 = fr[1];
    if (!(a564 > 0.0f && a560 > a564)) return 0;
    const float vz = V[8] * cx + V[9] * cy + V[10] * cz + V[11];
    const float r = R * 1.15f + 4.0f;
    const float d = r - vz;
    if (a564 >= d) return 1;
    if (-vz - r > a560) return 1;
    const float vx = V[0] * cx + V[1] * cy + V[2] * cz + V[3];
    const float k0 = fr[6], a568 = fr[2], a56c = fr[3];
    if ((vx - r) * k0 > a568 * d) return 1;
    if (a56c * d > k0 * (vx + r)) return 1;
    const float vy = V[4] * cx + V[5] * cy + V[6] * cz + V[7];
    const float k4 = fr[7], a570 = fr[4], a574 = fr[5];
    if (a570 * d < (vy + r) * k4) return 1;
    if ((vy - r) * k4 < d * a574) return 1;
    return 0;
}

static __attribute__((hot)) int ow_v2_gxm(const void *recp, uint32_t bytes, sa2v_v2_hdr *h, sa2v_v2_item *it, uint32_t *cur) {
    static ow_ord_t w_ord[OW_MAX_DR], w_sh_ord[OW_SH_MAXD], w_sh_tmp[OW_SH_MAXD];
    static uint8_t  w_sh_grp[OW_SH_MAXD];
    static uint64_t w_sh_sigs[OW_SH_MAXG];
    static sa2v_v2_sh w_sh_cfg[OW_SH_MAXG];
    static uint16_t w_sh_off[OW_SH_MAXG], w_sh_cnt[OW_SH_MAXG];
    static sa2v_v2_item w_mi[OW_MAX_DR], w_sh_mi[OW_SH_MAXD];
    static uint32_t w_n, w_sh_ng;
    const ow_v2_rec *r = (const ow_v2_rec *)recp;
    if (*cur == 0u) {
        w_n = 0u; w_sh_ng = 0u;
        const uint32_t hdr_b = (uint32_t)((uintptr_t)&r->data[0] - (uintptr_t)r);
        if (bytes < hdr_b) return 0;
        const uint32_t ne = r->n_e, nshc = r->n_shc;
        if (ne > 1024u || nshc > SA2V_LMT_MAXSHC) return 0;
        const uint32_t sh_b = nshc * (uint32_t)sizeof(sa2v_lmt_shc);
        if (bytes < hdr_b + sh_b + ne * 2u) return 0;
        const sa2v_lmt_shc *shc = (const sa2v_lmt_shc *)(const void *)r->data;
        const uint16_t *slot = (const uint16_t *)(const void *)(r->data + sh_b);
        uint32_t n = 0u, sh_tot = 0u, ng = 0u;
        for (uint32_t ei = 0u; ei < ne; ei++) {
            const ow_ent *e = &OW.ent[slot[ei]];
            if (ow_frustum_culled_v2(r->camV, r->fr, r->fr_flags, e->cx, e->cy, e->cz, e->R)) { OW.frust_culled++; continue; }
            const uint32_t d0 = e->d0, nd = e->nd;
            uint64_t sig = 0u;
            if (nshc && e->uses_sh && !e->has_b2 && !r->pad) sig = ow_c2_sig(shc, nshc, e);
            uint32_t gi = OW_SH_MAXG;
            if (sig) {
                int all_sh = 1;
                for (uint32_t k = 0u; k < nd; k++) {
                    const ow_draw *dk = &OW.dr[d0 + k];
                    if (dk->count && !((r->sh_cb_mask[dk->cb >> 6] >> (dk->cb & 63u)) & 1ull)) { all_sh = 0; break; }
                }
                if (all_sh) {
                    gi = 0u;
                    while (gi < ng && w_sh_sigs[gi] != sig) gi++;
                    if (gi == ng) {
                        if (ng < OW_SH_MAXG) {
                            w_sh_sigs[ng] = sig;
                            sa2v_v2_sh *cfg = &w_sh_cfg[ng];
                            memset(cfg, 0, sizeof *cfg);
                            const unsigned nsel = (unsigned)(sig >> 48);
                            cfg->nsel = (uint8_t)nsel;
                            for (unsigned sl = 0; sl < nsel; sl++) {
                                const uint32_t ci = (uint32_t)((sig >> (8u * (nsel - 1u - sl))) & 0xFFu) - 1u;
                                const uint8_t stg = r->sh_stg[sl];
                                cfg->stage[sl] = stg;
                                cfg->tex_mask |= (uint16_t)(1u << (unsigned)stg);
                                if (shc[ci].ss_valid) {
                                    cfg->tex[sl] = shc[ci].tex;
                                    memcpy(cfg->ss[sl], shc[ci].ss, sizeof cfg->ss[sl]);
                                    cfg->ss_valid |= (uint8_t)(1u << sl);
                                }
                                if (shc[ci].cm_valid) {
                                    memcpy(cfg->proj[sl], shc[ci].proj, 48u);
                                    cfg->cm_valid |= (uint8_t)(1u << sl);
                                }
                            }
                            ng++;
                        } else gi = OW_SH_MAXG;
                    }
                }
            }
            if (gi < ng && sh_tot + nd <= OW_SH_MAXD) {
                for (uint32_t k = 0u; k < nd; k++) {
                    const uint16_t di = (uint16_t)(d0 + k);
                    if (!OW.dr[di].count) continue;
                    w_sh_ord[sh_tot].vb = OW.dr[di].pool_vb; w_sh_ord[sh_tot].start = OW.dr[di].start;
                    w_sh_ord[sh_tot].didx = di; w_sh_ord[sh_tot].seq = (uint16_t)sh_tot; w_sh_ord[sh_tot].blend = OW.dr[di].blend;
                    w_sh_grp[sh_tot] = (uint8_t)gi;
                    sh_tot++;
                }
            } else {
                for (uint32_t k = 0u; k < nd && n < OW_MAX_DR; k++) {
                    const uint16_t di = (uint16_t)(d0 + k);
                    if (!OW.dr[di].count) continue;
                    w_ord[n].vb = OW.dr[di].pool_vb; w_ord[n].start = OW.dr[di].start;
                    w_ord[n].didx = di; w_ord[n].seq = (uint16_t)n; w_ord[n].blend = OW.dr[di].blend;
                    n++;
                }
            }
        }
        if (!n && !sh_tot) return 0;
        if (n) {
            qsort(w_ord, n, sizeof w_ord[0], r->pad ? ow_ord_cmp_p3 : ow_ord_cmp);
            OW.v2_dr_in += n;
            uint32_t i = 0u;
            while (i < n && w_n < OW_MAX_DR) {
                const ow_draw *d = &OW.dr[w_ord[i].didx];
                sa2v_v2_item c;
                c.vb = d->pool_vb; c.start = d->start; c.prim = 4u; c.count = d->count; c.decl = d->decl;
                memcpy(c.tex, d->tex, sizeof c.tex);
                if (d->tex0_anim && r->anim_tex0) c.tex[0] = r->anim_tex0;
                c.cb = (uint16_t)(OW_V2_IDX0 + d->cb); c.rsb = (uint16_t)(OW_V2_IDX0 + d->rsb); c.ssb = (uint16_t)(OW_V2_IDX0 + d->ssb);
                c.texm = d->texm; c.stride = d->stride;
                i++;
                while (i < n) {
                    const ow_draw *nx = &OW.dr[w_ord[i].didx];
                    uint32_t nt0 = (nx->tex0_anim && r->anim_tex0) ? r->anim_tex0 : nx->tex[0];
                    if (nx->pool_vb == c.vb && nx->start == c.start + 3u * c.count &&
                        nx->tex0_anim == d->tex0_anim && nt0 == c.tex[0] &&
                        (uint16_t)(OW_V2_IDX0 + nx->cb) == c.cb && (uint16_t)(OW_V2_IDX0 + nx->rsb) == c.rsb &&
                        (uint16_t)(OW_V2_IDX0 + nx->ssb) == c.ssb && nx->decl == c.decl &&
                        nx->stride == c.stride && nx->texm == c.texm && !memcmp(&nx->tex[1], &c.tex[1], (SA2V_V2_NSTG - 1u) * 4u)) {
                        c.count += nx->count; i++;
                    } else break;
                }
                w_mi[w_n++] = c;
            }
            OW.v2_dr_out += w_n;
        }
        if (ng && sh_tot) {
            OW.v2_dr_in += sh_tot;
            OW.sh_c2_dr += sh_tot;
            uint32_t out_off = 0u;
            for (uint32_t gi = 0u; gi < ng; gi++) {
                uint32_t gn = 0u;
                for (uint32_t j = 0u; j < sh_tot; j++) if (w_sh_grp[j] == gi) w_sh_tmp[gn++] = w_sh_ord[j];
                w_sh_off[gi] = (uint16_t)out_off;
                if (!gn) { w_sh_cnt[gi] = 0u; continue; }
                qsort(w_sh_tmp, gn, sizeof w_sh_tmp[0], ow_ord_cmp);
                uint32_t i = 0u, wn = 0u;
                while (i < gn && out_off + wn < OW_SH_MAXD) {
                    const ow_draw *d = &OW.dr[w_sh_tmp[i].didx];
                    sa2v_v2_item c;
                    c.vb = d->pool_vb; c.start = d->start; c.prim = 4u; c.count = d->count; c.decl = d->decl;
                    memcpy(c.tex, d->tex, sizeof c.tex);
                    if (d->tex0_anim && r->anim_tex0) c.tex[0] = r->anim_tex0;
                    c.cb = (uint16_t)(OW_SH_IDX0 + d->cb); c.rsb = (uint16_t)(OW_V2_IDX0 + d->rsb); c.ssb = (uint16_t)(OW_V2_IDX0 + d->ssb);
                    c.texm = d->texm; c.stride = d->stride;
                    i++;
                    while (i < gn) {
                        const ow_draw *nx = &OW.dr[w_sh_tmp[i].didx];
                        uint32_t nt0 = (nx->tex0_anim && r->anim_tex0) ? r->anim_tex0 : nx->tex[0];
                        if (nx->pool_vb == c.vb && nx->start == c.start + 3u * c.count &&
                            nx->tex0_anim == d->tex0_anim && nt0 == c.tex[0] &&
                            (uint16_t)(OW_SH_IDX0 + nx->cb) == c.cb && (uint16_t)(OW_V2_IDX0 + nx->rsb) == c.rsb &&
                            (uint16_t)(OW_V2_IDX0 + nx->ssb) == c.ssb && nx->decl == c.decl &&
                            nx->stride == c.stride && nx->texm == c.texm && !memcmp(&nx->tex[1], &c.tex[1], (SA2V_V2_NSTG - 1u) * 4u)) {
                            c.count += nx->count; i++;
                        } else break;
                    }
                    w_sh_mi[out_off + wn++] = c;
                }
                w_sh_cnt[gi] = (uint16_t)wn;
                out_off += wn;
            }
            OW.v2_dr_out += out_off;
        }
        w_sh_ng = ng;
    }
    uint32_t phase = (*cur) >> 24, gi = ((*cur) >> 16) & 0xFFu, pos = (*cur) & 0xFFFFu;
    if (phase == 0u) {
        if (pos < w_n) {
            const uint32_t k = (w_n - pos < SA2V_V2_RUN) ? (w_n - pos) : SA2V_V2_RUN;
            memset(h, 0, sizeof *h);
            memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
            memcpy(it, w_mi + pos, k * sizeof *it);
            pos += k;
            if (pos >= w_n) { phase = 1u; gi = 0u; pos = 0u; }
            *cur = (phase << 24) | (gi << 16) | pos;
            OW.v2_runs++;
            return 1;
        }
        phase = 1u; gi = 0u; pos = 0u;
    }
    while (gi < w_sh_ng && pos >= w_sh_cnt[gi]) { gi++; pos = 0u; }
    if (gi < w_sh_ng) {
        const uint32_t rem = (uint32_t)w_sh_cnt[gi] - pos;
        const uint32_t k = (rem < SA2V_V2_RUN) ? rem : SA2V_V2_RUN;
        memset(h, 0, sizeof *h);
        memcpy(h->cam, r->cam, sizeof h->cam); h->n = k;
        const sa2v_v2_sh *sh_ptr = &w_sh_cfg[gi];
        memcpy(&h->pad[0], &sh_ptr, sizeof sh_ptr);
        h->pad[2] = SA2V_V2H_SH;
        memcpy(it, w_sh_mi + w_sh_off[gi] + pos, k * sizeof *it);
        pos += k;
        if (pos >= w_sh_cnt[gi]) { gi++; pos = 0u; }
        *cur = (1u << 24) | (gi << 16) | pos;
        OW.v2_runs++;
        return 1;
    }
    return 0;
}

static __attribute__((noinline, hot)) void ow_flush_vis(const uint8_t *g, int pass_tag) {
    const unsigned n_vis = OW.n_vis;
    const uint8_t had_b2 = sa2v_ow_p3_pend;
    const uint8_t has_sh = OW.vis_has_sh;
    OW.n_vis = 0;
    sa2v_ow_p3_pend = 0u;
    OW.vis_has_sh = 0u;
    if (!OW.frame_ok || !OW.cam_set || !sa2v_obj_world || !OW.ndr || !n_vis) return;
    const uint32_t want_vis = (OW.frame_id << 2) | (uint32_t)(pass_tag & 3);
    const int strict_p3 = ((pass_tag & 3) == 3 && had_b2 != 0u);
    if (&sa2v_d3d9_v2_land && &sa2v_d3d9_v2_land_ok && sa2v_d3d9_v2_land_ok()) {
        static ow_v2_rec rec;
        uint16_t slots_tmp[1024];
        unsigned ne = 0u;
        for (unsigned vi = 0; vi < n_vis && ne < 1024u; vi++) {
            const uint16_t sl = OW.vis_ent[vi];
            const ow_ent *e = &OW.ent[sl];
            if (e->state != OWS_BAKED || e->visited != want_vis || !e->nd) continue;
            slots_tmp[ne++] = sl;
        }
        if (!ne) return;
        sa2v_d3d9_lbk_begin();
        if (!sa2v_d3d9_v2_ok() || !ow_v2_sync()) { OW.v2_fb++; return; }
        ow_cam_rows(g, OW.camV, OW.p24, OW.cam_e);
        memcpy(rec.cam, OW.cam_e, sizeof rec.cam);
        memcpy(rec.camV, OW.camV, sizeof rec.camV);
        rec.fr_flags = ow_rd32(g + 0x025F02D8u);
        rec.anim_tex0 = OW.anim_tex0;
        rec.fr[0] = ow_rdf(g + 0x02670560u); rec.fr[1] = ow_rdf(g + 0x02670564u);
        rec.fr[2] = ow_rdf(g + 0x02670568u); rec.fr[3] = ow_rdf(g + 0x0267056Cu);
        rec.fr[4] = ow_rdf(g + 0x02670570u); rec.fr[5] = ow_rdf(g + 0x02670574u);
        rec.fr[6] = ow_rdf(g + 0x02670300u); rec.fr[7] = ow_rdf(g + 0x02670304u);
        rec.n_e = (uint16_t)ne; rec.pad = (uint16_t)strict_p3;
        const uint8_t nshc = (has_sh && !strict_p3 && OW.sh_prep_state == 1u) ? OW.sh_ncas : 0u;
        rec.n_shc = nshc;
        if (nshc) ow_v2_sync_sh(rec.sh_cb_mask); else { rec.sh_cb_mask[0] = 0ull; rec.sh_cb_mask[1] = 0ull; }
        if (nshc) memcpy(rec.sh_stg, OW.sh_stg, 5u); else memset(rec.sh_stg, 0, 5u);
        const uint32_t sh_b = (uint32_t)nshc * (uint32_t)sizeof(sa2v_lmt_shc);
        if (sh_b) memcpy(rec.data, OW.sh_cas, sh_b);
        memcpy(rec.data + sh_b, slots_tmp, ne * 2u);
        const uint32_t rb = (uint32_t)((uintptr_t)&rec.data[0] - (uintptr_t)&rec) + sh_b + ne * 2u;
        if (sa2v_d3d9_v2_land(ow_v2_gxm, &rec, rb)) return;
    }
    static ow_ord_t ord[OW_MAX_DR];
    unsigned n = 0;
    for (unsigned vi = 0; vi < n_vis; vi++) {
        const ow_ent *e = &OW.ent[OW.vis_ent[vi]];
        if (e->state != OWS_BAKED || e->visited != want_vis) continue;
        for (unsigned k = 0; k < e->nd && n < OW_MAX_DR; k++) {
            const uint16_t di = (uint16_t)(e->d0 + k);
            if (!OW.dr[di].count) continue;
            ord[n].vb = OW.dr[di].pool_vb; ord[n].start = OW.dr[di].start; ord[n].didx = di; ord[n].seq = (uint16_t)n; ord[n].blend = OW.dr[di].blend; n++;
        }
    }
    if (!n) return;
    sa2v_d3d9_lbk_begin();
    if (!sa2v_d3d9_v2_ok() || !ow_v2_sync()) { OW.v2_fb++; return; }
    qsort(ord, n, sizeof ord[0], strict_p3 ? ow_ord_cmp_p3 : ow_ord_cmp);
    ow_cam_rows(g, OW.camV, OW.p24, OW.cam_e);
    static sa2v_v2_hdr h; static sa2v_v2_item it[SA2V_V2_RUN];
    memset(&h, 0, sizeof h);
    memcpy(h.cam, OW.cam_e, sizeof h.cam);
    unsigned out = 0, i = 0;
    OW.v2_dr_in += n;
    while (i < n) {
        const ow_draw *d = &OW.dr[ord[i].didx];
        sa2v_v2_item cur;
        cur.vb = d->pool_vb; cur.start = d->start; cur.prim = 4u; cur.count = d->count; cur.decl = d->decl;
        memcpy(cur.tex, d->tex, sizeof cur.tex);
        if (d->tex0_anim && OW.anim_tex0) cur.tex[0] = OW.anim_tex0;
        cur.cb = (uint16_t)(OW_V2_IDX0 + d->cb); cur.rsb = (uint16_t)(OW_V2_IDX0 + d->rsb); cur.ssb = (uint16_t)(OW_V2_IDX0 + d->ssb);
        cur.texm = d->texm; cur.stride = d->stride;
        i++;
        /* coalesce adjacent draws in the same page + state key */
        while (i < n) {
            const ow_draw *nx = &OW.dr[ord[i].didx];
            const uint32_t nt0 = (nx->tex0_anim && OW.anim_tex0) ? OW.anim_tex0 : nx->tex[0];
            if (nx->pool_vb == cur.vb && nx->start == cur.start + 3u * cur.count &&
                nx->tex0_anim == d->tex0_anim && nt0 == cur.tex[0] &&
                (uint16_t)(OW_V2_IDX0 + nx->cb) == cur.cb && (uint16_t)(OW_V2_IDX0 + nx->rsb) == cur.rsb &&
                (uint16_t)(OW_V2_IDX0 + nx->ssb) == cur.ssb && nx->decl == cur.decl &&
                nx->stride == cur.stride && nx->texm == cur.texm && !memcmp(&nx->tex[1], &cur.tex[1], (SA2V_V2_NSTG - 1u) * 4u)) {
                cur.count += nx->count; i++;
            } else break;
        }
        it[out++] = cur;
        if (out == SA2V_V2_RUN || i == n) {
            h.n = out;
            if (!sa2v_d3d9_mbk_batch(&h, it)) { OW.v2_fb++; return; }
            OW.v2_dr_out += out; OW.v2_runs++;
            out = 0;
        }
    }
}
void sa2v_ow_pass_flush(void *s, const uint8_t *g, int pass_tag) {
    (void)s;
    ow_flush_vis(g, pass_tag);
    OW.frame_ok = 0;
}
void sa2v_ow_frame_flush(void *s, const uint8_t *g) { sa2v_ow_pass_flush(s, g, 0); }

void sa2v_ow_report(void (*sink)(const char *)) {
    if (!sa2v_obj_world && !OW.baked_ent && !OW.skipped_calls) return;
    char l[1024];
    int o = snprintf(l, sizeof l,
        "OBJWORLD mode %d: baked %llu ent (%llu dr, %llu verts, %u pools; p0 %llu p1 %llu p2 %llu p3 %llu; k0 %llu k1 %llu k2 %llu k3 %llu; sh_ent %llu geq %llu qr %llu) | skipped %llu fcull %llu sh_stock %llu sh_c2 %llu/%llu shm %u moved %llu | "
        "v2 runs %llu dr_in %llu -> dr_out %llu fb %llu | blk cb %u rs %u ss %u | resets %llu | rej",
        sa2v_obj_world, (unsigned long long)OW.baked_ent, (unsigned long long)OW.baked_dr, (unsigned long long)OW.baked_verts,
        OW.npool, (unsigned long long)OW.pass_baked[0], (unsigned long long)OW.pass_baked[1], (unsigned long long)OW.pass_baked[2], (unsigned long long)OW.pass_baked[3],
        (unsigned long long)OW.kind_seen[0], (unsigned long long)OW.kind_seen[1], (unsigned long long)OW.kind_seen[2], (unsigned long long)OW.kind_seen[3],
        (unsigned long long)OW.sh_uses_ent, (unsigned long long)OW.geo_eq_ok, (unsigned long long)OW.q_replayed,
        (unsigned long long)OW.skipped_calls, (unsigned long long)OW.frust_culled, (unsigned long long)OW.sh_stock, (unsigned long long)OW.sh_c2_ent, (unsigned long long)OW.sh_c2_dr, OW.n_sh_map, (unsigned long long)OW.moved_drops,
        (unsigned long long)OW.v2_runs, (unsigned long long)OW.v2_dr_in, (unsigned long long)OW.v2_dr_out, (unsigned long long)OW.v2_fb,
        OW.ncb, OW.nrsb, OW.nssb, (unsigned long long)OW.resets);
    for (int k = 1; k < OWR_N && o < (int)sizeof l - 24; k++)
        if (OW.rej[k]) o += snprintf(l + o, sizeof l - (size_t)o, " %s %llu", owr_nm[k], (unsigned long long)OW.rej[k]);
    if (OW.n_const_rej && o < (int)sizeof l - 32) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | crej");
        for (unsigned j = 0; j < OW.n_const_rej && o < (int)sizeof l - 24; j++)
            o += snprintf(l + o, sizeof l - (size_t)o, " %06x:%c%u", OW.const_rej[j].cb, OW.const_rej[j].ps ? 'p' : 'v', OW.const_rej[j].reg);
    }
    if (OW.n_alpha_rej && o < (int)sizeof l - 32) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | arej");
        for (unsigned j = 0; j < OW.n_alpha_rej && o < (int)sizeof l - 28; j++)
            o += snprintf(l + o, sizeof l - (size_t)o, " %06x:%u/%u/%u/%u", OW.alpha_rej[j].cb, OW.alpha_rej[j].zw, OW.alpha_rej[j].at, OW.alpha_rej[j].sb, OW.alpha_rej[j].db);
    }
    if ((OW.qrej[0] | OW.qrej[1] | OW.qrej[2] | OW.qrej[3] | OW.qrej[4] | OW.qrej[5]) && o < (int)sizeof l - 48) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | qrej %u/%u/%u/%u/%u/%u", OW.qrej[0], OW.qrej[1], OW.qrej[2], OW.qrej[3], OW.qrej[4], OW.qrej[5]);
    }
    if ((OW.grej[0] | OW.grej[1] | OW.grej[2] | OW.grej[3]) && o < (int)sizeof l - 40) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | grej %u/%u/%u/%u", OW.grej[0], OW.grej[1], OW.grej[2], OW.grej[3]);
    }
    if (OW.n_rej_cb && o < (int)sizeof l - 32) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | rcb");
        for (unsigned j = 0; j < OW.n_rej_cb && o < (int)sizeof l - 28; j++)
            o += snprintf(l + o, sizeof l - (size_t)o, " %06x:%s*%u", OW.rej_cb[j].cb, owr_nm[OW.rej_cb[j].why], OW.rej_cb[j].n);
    }
    /* summarize distinct baked callbacks */
    uint32_t cbs[16]; uint16_t cbe[16], cbd[16]; unsigned ncb_ = 0;
    for (unsigned i = 0; i < OW.nent; i++) if (OW.ent[i].state == OWS_BAKED) {
        unsigned j = 0; for (; j < ncb_; j++) if (cbs[j] == OW.ent[i].cb) break;
        if (j < ncb_) { cbe[j]++; cbd[j] += OW.ent[i].nd; }
        else if (ncb_ < 16u) { cbs[ncb_] = OW.ent[i].cb; cbe[ncb_] = 1; cbd[ncb_] = OW.ent[i].nd; ncb_++; }
    }
    if (ncb_ && o < (int)sizeof l - 40) {
        o += snprintf(l + o, sizeof l - (size_t)o, " | cbs");
        for (unsigned j = 0; j < ncb_ && o < (int)sizeof l - 24; j++)
            o += snprintf(l + o, sizeof l - (size_t)o, " %06x:%u/%u", cbs[j], cbe[j], cbd[j]);
    }
    sink(l);
    /* full per-(pass, cb) list on its own line so log truncation never hides baked callbacks */
    uint32_t cbs2[32]; uint16_t cbe2[32], cbd2[32]; uint8_t cbp2[32]; unsigned ncb2 = 0;
    for (unsigned i = 0; i < OW.nent; i++) if (OW.ent[i].state == OWS_BAKED) {
        const uint8_t pt = OW.ent[i].pass_tag & 3u;
        unsigned j = 0; for (; j < ncb2; j++) if (cbs2[j] == OW.ent[i].cb && cbp2[j] == pt) break;
        if (j < ncb2) { cbe2[j]++; cbd2[j] += OW.ent[i].nd; }
        else if (ncb2 < 32u) { cbs2[ncb2] = OW.ent[i].cb; cbp2[ncb2] = pt; cbe2[ncb2] = 1; cbd2[ncb2] = OW.ent[i].nd; ncb2++; }
    }
    if (ncb2) {
        int o2 = snprintf(l, sizeof l, "OBJWORLD_CBS (%u):", ncb2);
        for (unsigned j = 0; j < ncb2 && o2 < (int)sizeof l - 28; j++)
            o2 += snprintf(l + o2, sizeof l - (size_t)o2, " p%u:%06x:%u/%u", cbp2[j], cbs2[j], cbe2[j], cbd2[j]);
        sink(l);
    }
}

#if defined(__arm__)
/* rv1214y: Native 0x5BFDD0 (space/skybox static land-table drawer: Mad Space 0x64F420, Meteor Herd, Cosmic Wall,
 * Final Rush, Final Chase, Crazy Gadget). Exact 1:1 port of 0x5BFDD0..0x5BFF62 with per-entry OBJWORLD sub-entity
 * baking so static space backdrop chunks coalesce into ~2-4 R_V2_BATCH draws instead of running translated x86. */
extern void *tsx_5bfdd0(void *, uint32_t, void *);
extern void *sub_427470(void *, uint32_t, void *);
extern void *sub_427680(void *, uint32_t, void *);
extern void *sub_4275b0(void *, uint32_t, void *);
extern void *sub_4274e0(void *, uint32_t, void *);
extern void *sub_42e6c0(void *, uint32_t, void *);
extern volatile uint32_t sa2v_cur_fn;
void *sub_5bfdd0(void *state, uint32_t pc, void *memory) {
    if (!sa2v_obj_world || !OW.frame_ok || pc != 0x005BFDD0u) return tsx_5bfdd0(state, pc, memory);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp0 = gc_rd32(s + VITA_ESP);
    const uint32_t lt = ow_rd32(g + esp0 + 4u);
    const uint32_t mtx0 = ow_rd32(g + 0x01A557FCu);
    if (lt < 0x10000u || mtx0 < 0x10000u) return tsx_5bfdd0(state, pc, memory);
    if (!OW.cam_set) {
        memcpy(OW.camV, g + mtx0, 48);
        double Vd[12]; for (int k = 0; k < 12; k++) Vd[k] = (double)OW.camV[k];
        OW.camVi_ok = ow_inv34(Vd, OW.camVi);
        OW.fr_560 = ow_rdf(g + 0x02670560u); OW.fr_564 = ow_rdf(g + 0x02670564u);
        OW.fr_568 = ow_rdf(g + 0x02670568u); OW.fr_56c = ow_rdf(g + 0x0267056Cu);
        OW.fr_570 = ow_rdf(g + 0x02670570u); OW.fr_574 = ow_rdf(g + 0x02670574u);
        OW.fr_k0  = ow_rdf(g + 0x02670300u); OW.fr_k4  = ow_rdf(g + 0x02670304u);
        OW.fr_ok  = ((ow_rd32(g + 0x025F02D8u) & 0x100u) != 0u) && (OW.fr_564 > 0.0f && OW.fr_560 > OW.fr_564);
        OW.cam_set = 1;
    } else if (!ow_eq32(OW.camV, g + mtx0, 12u)) {
        return tsx_5bfdd0(state, pc, memory);
    }
    const uint32_t sv_ebx = gc_rd32(s + VITA_EBX), sv_ebp = gc_rd32(s + VITA_EBP);
    const uint32_t sv_esi = gc_rd32(s + VITA_ESI), sv_edi = gc_rd32(s + VITA_EDI);
    const uint32_t vis_mask = ow_rd32(g + (ow_rd32(g + 0x01DD92A0u) == 0u ? 0x0174B068u : 0x0174B06Cu));
    const int32_t cnt = (int32_t)(int16_t)gc_rd16(g + lt);
    const uint32_t arr = ow_rd32(g + lt + 0x10u);
    const float clip_dist = ow_rdf(g + lt + 0x0Cu);
    const uint32_t texlist = ow_rd32(g + lt + 0x1Cu);
    uint32_t mtx = mtx0;
    const uint32_t mhi = ow_rd32(g + 0x02670588u);
    if (mtx + 0x30u <= mhi) { memcpy(g + mtx + 0x30u, g + mtx, 48); mtx += 0x30u; gc_wr32(g + 0x01A557FCu, mtx); }
    float mv[12]; memcpy(mv, g + mtx, 48);
    gc_wr32(g + ow_rd32(g + 0x02670544u) + 0x20u, texlist);
    const uint32_t tex0 = (texlist >= 0x10000u && texlist < 0x10000000u) ? ow_rd32(g + texlist) : 0u;
    const int skip_ow = (OW.level == 32u) || (texlist >= esp0 - 0x4000u && texlist <= esp0 + 0x4000u);
    const uint32_t fp = esp0 - 0x200u;
    for (int32_t i = 0; i < cnt; i++) {
        const uint32_t e = arr + 0x20u * (uint32_t)i;
        const uint32_t fl = ow_rd32(g + e + 0x18u);
        if (fl && !(vis_mask & fl)) continue;
        const float ex = ow_rdf(g + e), ey = ow_rdf(g + e + 4u), ez = ow_rdf(g + e + 8u), rad = ow_rdf(g + e + 0x0Cu);
        const float nz = -(mv[8] * ex + mv[9] * ey + mv[10] * ez + mv[11]);
        if (!(ow_rd32(g + e + 0x1Cu) & 0x800000u) && !(clip_dist > nz)) continue;
        if (!(-rad <= nz)) continue;
        const uint32_t obj = ow_rd32(g + e + 0x10u);
        const uint32_t mdl = ow_rd32(g + obj + 4u);
        const uint32_t key = ((lt * 2654435761u) ^ ((uint32_t)(i + 1) * 0x9E3779B9u)) & 0x1FFFFFFFu;
        const uint32_t sig = obj ^ (mdl * 374761393u) ^ (texlist * 668265263u) ^ (tex0 * 2246822519u);
        const int ow_sub = skip_ow ? 0 : sa2v_ow_sub_pre(g, key, 0x005BFDD0u, sig);
        if (ow_sub == 1) continue;
        /* translate (0x427470: eax=mtx, [esp+4..12]=x,y,z) */
        gc_wr32(g + fp, 0x005BFEC7u);
        gc_wr32(g + fp + 4u, ow_rd32(g + obj + 8u));
        gc_wr32(g + fp + 8u, ow_rd32(g + obj + 0x0Cu));
        gc_wr32(g + fp + 12u, ow_rd32(g + obj + 0x10u));
        gc_wr32(s + VITA_EAX, mtx); gc_wr32(s + VITA_ESP, fp);
        sa2v_cur_fn = 0x00427470u; sub_427470(state, 0x00427470u, memory);
        const uint32_t az = ow_rd32(g + obj + 0x1Cu);
        if (az) { gc_wr32(g + fp, 0x005BFED7u); gc_wr32(g + fp + 4u, az); gc_wr32(s + VITA_EBX, mtx); gc_wr32(s + VITA_ESP, fp); sa2v_cur_fn = 0x00427680u; sub_427680(state, 0x00427680u, memory); }
        const uint32_t ay = ow_rd32(g + obj + 0x18u);
        if (ay) { gc_wr32(g + fp, 0x005BFEE7u); gc_wr32(g + fp + 4u, ay); gc_wr32(s + VITA_EBX, mtx); gc_wr32(s + VITA_ESP, fp); sa2v_cur_fn = 0x004275B0u; sub_4275b0(state, 0x004275B0u, memory); }
        const uint32_t ax = ow_rd32(g + obj + 0x14u);
        if (ax) { gc_wr32(g + fp, 0x005BFEF7u); gc_wr32(g + fp + 4u, ax); gc_wr32(s + VITA_EBX, mtx); gc_wr32(s + VITA_ESP, fp); sa2v_cur_fn = 0x004274E0u; sub_4274e0(state, 0x004274E0u, memory); }
        gc_wr32(g + fp, 0x005BFF02u); gc_wr32(s + VITA_EAX, mdl); gc_wr32(s + VITA_ESP, fp);
        sa2v_cur_fn = 0x0042E6C0u; sub_42e6c0(state, 0x0042E6C0u, memory);
        if (ow_sub == 2) sa2v_ow_sub_post(g);
        mtx = ow_rd32(g + 0x01A557FCu);
        const uint32_t mlo = ow_rd32(g + 0x0267053Cu);
        if (mtx - 0x30u >= mlo) { mtx -= 0x30u; gc_wr32(g + 0x01A557FCu, mtx); }
        if (mtx + 0x30u <= ow_rd32(g + 0x02670588u)) { memcpy(g + mtx + 0x30u, g + mtx, 48); mtx += 0x30u; gc_wr32(g + 0x01A557FCu, mtx); }
    }
    const uint32_t mlo = ow_rd32(g + 0x0267053Cu);
    if (mtx - 0x30u >= mlo) gc_wr32(g + 0x01A557FCu, mtx - 0x30u);
    gc_wr32(s + VITA_EBX, sv_ebx); gc_wr32(s + VITA_EBP, sv_ebp);
    gc_wr32(s + VITA_ESI, sv_esi); gc_wr32(s + VITA_EDI, sv_edi);
    gc_wr32(s + VITA_ESP, esp0 + 4u);
    return memory;
}
#endif
