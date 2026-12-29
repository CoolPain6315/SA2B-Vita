/* sa2v_landblock.c: land block visibility union (see sa2v_landblock.h; docs/LAND_BLOCKS.md).
 * Vita: -Wl,--wrap=sub_47c8d0 (its one caller 0x47CAE0 is another lifted object). Host harness
 * (tools/profile/build_mods_ss.sh): the translated body is linked renamed lbk_47c8d0 and this file defines sub_47c8d0.
 * SA2V_LANDBLOCK_TEST: the pure parts only (runtime/tests/test_landblock.c). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_landblock.h"

int sa2v_land_block_union = 1;
void (*sa2v_landblock_log)(const char *line);
uint32_t sa2v_lbk_calls, sa2v_lbk_widened, sa2v_lbk_episodes;

static uint32_t lb_rd32(const uint8_t *g, uint32_t va) { uint32_t v; memcpy(&v, g + va, 4); return v; }
static float lb_rdf(const uint8_t *g, uint32_t va) { float v; memcpy(&v, g + va, 4); return v; }

uint32_t sa2v_lbk_cell(const uint8_t *g, float x, float z, int *inside) {
    *inside = 0;
    if (!g[LBK_GRID_ON]) return 0;
    const uint32_t data = lb_rd32(g, LBK_GRID_DATA), tab = lb_rd32(g, LBK_GRID_TABLE);
    if (!data || !tab) return 0;
    /* 0x47C909..0x47C93F: each step stored as a float (fstp dword), as here */
    const float tx = x - lb_rdf(g, LBK_GRID_X0), fx = tx / lb_rdf(g, LBK_GRID_CX);
    const float tz = z - lb_rdf(g, LBK_GRID_Z0), fz = tz / -lb_rdf(g, LBK_GRID_CZ);
    const int32_t w = (int32_t)lb_rd32(g, LBK_GRID_W), h = (int32_t)lb_rd32(g, LBK_GRID_H);
    if (!isfinite(fx) || !isfinite(fz)) return 0;
    if (!((double)fx <= (double)w && fx >= 0.0f && (double)fz <= (double)h && fz >= 0.0f)) return 0;   /* 0x47C943..0x47C98B */
    int32_t xi = (int32_t)floorf(fx), sub = 0, stride;
    const int32_t zi = (int32_t)floorf(fz), bpp = (int32_t)lb_rd32(g, LBK_GRID_BPP);
    if (bpp == 1) { sub = xi & 7; xi >>= 3; stride = w >> 3; }
    else if (bpp == 4) { sub = xi & 1; xi >>= 1; stride = w >> 1; }
    else if (bpp == 8) stride = w;
    else { *inside = 1; return 0; }                          /* 0x47CA76: other depths give mask 0 */
    if (xi >= stride || zi >= h) return 0;                   /* the edge row / column (fx == w): stock reads past it; not here */
    uint8_t b = g[data + (uint32_t)(zi * stride) + (uint32_t)xi];
    if (bpp == 1) { if (sub < 7) b = (uint8_t)(b >> (7 - sub)); b &= 1; }
    else if (bpp == 4) { if (sub == 0) b = (uint8_t)(b >> 4); b &= 0xF; }
    *inside = 1;
    return lb_rd32(g, tab + 8u * b + 4u);
}

uint32_t sa2v_lbk_union(const uint8_t *g, uint32_t stock, uint32_t cam, uint32_t *cells) {
    uint32_t add = 0; int in;
    if (cam < 4) {                                            /* the stock result already is the camera's own cell */
        const uint32_t p = lb_rd32(g, LBK_PLAYERS + 4u * cam);
        if (p) add = sa2v_lbk_cell(g, lb_rdf(g, p + 0x14u), lb_rdf(g, p + 0x1Cu), &in);
    }
    if (cells) *cells = add;
    return stock | add;
}

#if !defined(SA2V_LANDBLOCK_TEST)
#include "sa2v_guestcall.h"
#if defined(__arm__)
void *__real_sub_47c8d0(void *state, uint32_t pc, void *memory);
#define LBK_REAL __real_sub_47c8d0
#define LBK_WRAP __wrap_sub_47c8d0
#else
#include <stdlib.h>
void *lbk_47c8d0(void *state, uint32_t pc, void *memory);
#define LBK_REAL lbk_47c8d0
#define LBK_WRAP sub_47c8d0
/* host-only checks (tools/landblock/test_landblock_host.sh): SA2V_LBK_OFFSET=units + SA2V_LBK_YAW=deg move the looked-up
 * point (the camera's x / z) that far in that world heading: a camera left behind / around a corner, for the map only (the
 * view and the game are unchanged); every 60 calls an LBKHOST line counts the drawable land pieces near the player that the
 * stock mask / the union hides */
static int lbk_env_done; static float lbk_yaw, lbk_off; static uint32_t lbk_h_calls, lbk_h_near_stock, lbk_h_near_final, lbk_h_pass_stock, lbk_h_pass_final;
static void lbk_host_env(void) {
    lbk_env_done = 1;
    const char *e = getenv("SA2V_LAND_BLOCK_UNION"); if (e) sa2v_land_block_union = atoi(e);
    e = getenv("SA2V_LBK_YAW"); if (e) lbk_yaw = (float)atof(e) * 3.14159265f / 180.0f;
    e = getenv("SA2V_LBK_OFFSET"); if (e) lbk_off = (float)atof(e);
}
static void lbk_host_census(const uint8_t *g, uint32_t cam, uint32_t stock, uint32_t final) {
    const uint32_t lt = LBK_GC_LAND, p = cam < 4 ? lb_rd32(g, LBK_PLAYERS + 4u * cam) : 0;
    if (!lt || !p) return;
    const int16_t n = (int16_t)(g[lt] | g[lt + 1] << 8); const uint32_t cols = lb_rd32(g, lt + 0x10u);
    const float px = lb_rdf(g, p + 0x14u), py = lb_rdf(g, p + 0x18u), pz = lb_rdf(g, p + 0x1Cu);
    for (int i = 0; i < n; i++) {
        const uint32_t e = cols + 0x20u * (uint32_t)i, blk = lb_rd32(g, e + 0x18u);
        if (!lb_rd32(g, e + 0x10u) || !(lb_rd32(g, e + 0x1Cu) & 0x80000000u) || !blk) continue;
        lbk_h_pass_stock += (blk & stock) != 0; lbk_h_pass_final += (blk & final) != 0;
        const float dx = lb_rdf(g, e) - px, dy = lb_rdf(g, e + 4u) - py, dz = lb_rdf(g, e + 8u) - pz, r = lb_rdf(g, e + 0xCu) + 60.0f;
        if (dx * dx + dy * dy + dz * dz > r * r) continue;   /* a piece within 60 units of the player */
        lbk_h_near_stock += (blk & stock) == 0; lbk_h_near_final += (blk & final) == 0;
    }
    if (++lbk_h_calls % 60u == 0) {
        fprintf(stderr, "LBKHOST calls %u: near-player land pieces hidden stock %u union %u | pieces passing the block test per call stock %.1f union %.1f | offset %.0f yaw %.0f union %d\n",
                lbk_h_calls, lbk_h_near_stock, lbk_h_near_final, (double)lbk_h_pass_stock / lbk_h_calls, (double)lbk_h_pass_final / lbk_h_calls,
                (double)lbk_off, (double)(lbk_yaw * 180.0f / 3.14159265f), sa2v_land_block_union);
    }
}
#endif

static uint32_t lbk_prev_widened_call, lbk_log_lines;
static __attribute__((noinline)) void *lbk_on(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
#if !defined(__arm__)
    const uint32_t esp = gc_rd32(s + GC_ESP); float ax = 0, az = 0;
    if (lbk_off != 0.0f) {                                    /* host test: the camera's map point moved away from the camera */
        memcpy(&ax, g + esp + 4u, 4); memcpy(&az, g + esp + 8u, 4);
        const float nx = ax + lbk_off * sinf(lbk_yaw), nz = az + lbk_off * cosf(lbk_yaw);
        memcpy(g + esp + 4u, &nx, 4); memcpy(g + esp + 8u, &nz, 4);
    }
#endif
    const uint32_t cam = lb_rd32(g, LBK_CAM_INDEX);
    void *r = LBK_REAL(state, pc, memory);
    const uint32_t stock = gc_rd32(s + GC_EAX);
    uint32_t cells = 0, final = stock;
    if (sa2v_land_block_union) final = sa2v_lbk_union(g, stock, cam, &cells);
    sa2v_lbk_calls++;
    if (final != stock) {
        gc_wr32(s + GC_EAX, final);
        if (!lbk_prev_widened_call || sa2v_lbk_calls - lbk_prev_widened_call > 1u) {   /* a new episode (the previous call was not widened) */
            sa2v_lbk_episodes++;
            if (sa2v_landblock_log && lbk_log_lines < 40u) {  /* hardware evidence, bounded */
                char m[160];
                snprintf(m, sizeof m, "LANDBLK union widened the land blocks: camera cell %08x + player cell %08x -> %08x (episode %u, call %u)",
                         (unsigned)stock, (unsigned)cells, (unsigned)final, (unsigned)sa2v_lbk_episodes, (unsigned)sa2v_lbk_calls);
                sa2v_landblock_log(m); lbk_log_lines++;
            }
        }
        sa2v_lbk_widened++; lbk_prev_widened_call = sa2v_lbk_calls;
    }
#if !defined(__arm__)
    if (lbk_off != 0.0f) { memcpy(g + esp + 4u, &ax, 4); memcpy(g + esp + 8u, &az, 4); }
    lbk_host_census(g, cam, stock, final);
#endif
    return r;
}

/* 0x47C8D0: cdecl (float x, float z), ECX = the caller's mask (returned outside the map), result EAX, plain ret */
void *LBK_WRAP(void *state, uint32_t pc, void *memory) {
#if !defined(__arm__)
    if (!lbk_env_done) lbk_host_env();
    return lbk_on(state, pc, memory);                         /* the host counts the stock case too */
#else
    if (__builtin_expect(!sa2v_land_block_union, 0)) return LBK_REAL(state, pc, memory);
    return lbk_on(state, pc, memory);
#endif
}
#endif
