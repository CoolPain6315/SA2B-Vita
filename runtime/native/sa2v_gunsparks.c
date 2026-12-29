/* sa2v_gunsparks.c: GUN BOARD orange sparks (Jast 2026-12-04, docs/GUN_BOARD_SPARKS_TRACE.md). Jast first picked streaks, then (after the Mac
 * screenshots) DOTS like the Dreamcast / GameCube: gun_sparks_style=dot (default: one solid 2.3 px square, the DC/GC 2 px point at 544 lines), streak or plus.
 *
 * The board sparks are PowderExecute-style particles: spawner 0x754A20 (cdecl count, &pos, player byte; usercall EBX = &velocity) makes
 * `count` tasks (exec 0x754DF0, display 0x754EA0) with 0x20-byte data: +1 player, +2 life (word), +4 colour, +8 pos, +0x14 velocity
 * (VERIFIED by disassembly 0x754A20..0x754DA8; data byte +0 is zeroed and never read). The display pushes the position as a type-3 POINT
 * into the line buffer 0x44B770(&pos, &colour, type); the Vita GXM backend drops every point list (draw_points=0), so nothing shows.
 *
 * This module (run.cfg gun_sparks=1, default on; 0 = the stock behaviour exactly):
 *  - spawner wrapper: when the call comes from the board-ride function's two spark sites (gsp_board_caller) and the ridden board is the GUN board,
 *    the particles it just made (the tail of task list 3: LoadObject 0x46F680 inserts before the head, VERIFIED 0x46F711..0x46F71C) get
 *    the tag byte GSP_TAG at data +0. Other spawner users (rings, mechs, objects: 13 call sites) are never tagged.
 *  - display wrapper: a tagged particle is drawn as a short TYPE-1 LINE (the line path 0x44B310 -> 0x77FF90; GXM draws D3D line
 *    lists 2 px wide) from its position back along its velocity, in orange, INSTEAD of the point (which the Vita drops anyway). Untagged
 *    particles call the original display unchanged.
 *  - colour: two oranges only (two line buffers of the eight 0x44B770 slots); Downtown Race's grey dust colours (stage 52 branch of the
 *    spawner) map to the same oranges, so the gun board sparks orange in both stages.
 * Gun board = City Escape (13) while the board picker / character-board rule is not choosing a 2P board (the game's own 1P board IS the
 * gun board), or the board picker's armed board is BP_GUN (13 or 52). The board-picker functions are weak: without that branch the rule
 * is City Escape story / sa2v_raceboard_city_escape=0 only. No rand(), no allocation; one list walk of `count` entries per board spawn. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "sa2v_guestcall.h"

int sa2v_gun_sparks = 1;          /* run.cfg gun_sparks=0/1 */
int sa2v_gun_sparks_all = 0;      /* Jast 2026-12-04: GUN BOARD ONLY (default 0). run.cfg gun_sparks_all=1: sparks for EVERY board in City Escape (13) / Downtown Race (52), each at
                                   * its own scrape point (same spawner call sites), same oranges; 0 = gun board only (the earlier rule) */
float sa2v_gun_sparks_len = 1.0f; /* run.cfg gun_sparks_len=N: streak length in tenths of a tick of velocity (10 = 1.0 tick) */
int sa2v_gun_sparks_style = 0;   /* run.cfg gun_sparks_style=dot|streak|plus: 0 dot = one solid SQUARE (default, authentic: DC njPtclDrawPolygon half side 1.0
                                  * = 2x2 px at 480 lines; GC/PC point size 1.0 x 12 = 2 px), 1 streak, 2 plus (the 3x3 cross of 895777ac) */
float sa2v_gun_sparks_dot = 2.3f; /* run.cfg gun_sparks_dot=N: dot size in tenths of a Vita pixel (default 23 = 2 px at 480 lines -> 2.3 px at 544) */
int sa2v_gun_sparks_colour = 0;  /* run.cfg gun_sparks_colour=game|orange: 0 = the game's own speck colours (default; Downtown Race's grey dust
                                  * becomes the game's City Escape set at spawn, Jast 2026-12-04), 1 = the two-orange remap of 74942869 */
int sa2v_gun_sparks_type = 1;     /* run.cfg gun_sparks_type=: line buffer type 1 (plain colour, default: reads ORANGE on the bright road), 2 (additive,
                                   * the mech laser's: washes to pale yellow on the road in the host render 2026-12-04), 0 */

#define GSP_TAG        0xB5u
#define GSP_LEVEL      0x01934B70u   /* CurrentLevel word (read by the spawner 0x754B2C) */
#define GSP_FRAME      0x0174B03Cu   /* FrameCount */
#define GSP_LIST3      (0x01A5A254u + 3u * 4u)   /* task list head, priority 3 (LoadObject 0x46F6F9) */
#define GSP_DISPLAY    0x00754EA0u
#define GSP_LINEPUSH   0x0044B770u
#define GSP_MAXLEN     8.0f         /* streak cap, world units */
#define GSP_CAMPOS     0x01DCFF0Cu   /* camera point (3 floats) and target 0x1DCFF30: the same pair sa2v_homingret.c / sa2v_emerald_project use */
#define GSP_CAMTGT     0x01DCFF30u
#define GSP_FOCAL544   471.0f        /* Vita pixels per world unit at depth 1: 272 / tan(30 deg) (60 deg vertical FOV) */

/* Board-spark call sites: the two spawner calls of the board-ride function 0x727540 (0x72771C and 0x72778E, one per board edge; VERIFIED
 * by the host trace 2026-12-04: the ONLY spawner callers while boarding City Escape, ~1.6 particles per frame each). The 11 other call
 * sites (Sonic_Main 0x7183F3 / 0x718433 / 0x719190, mechs 0x75D5B8.., objects 0x473A72 / 0x61F47C / 0x6CAB5E, 0x742344) stay untouched. */
static int gsp_board_caller(uint32_t ret) { return ret == 0x00727721u || ret == 0x00727793u; }

unsigned long sa2v_gsp_tagged, sa2v_gsp_lines;   /* counters (host trace / logs) */
#if !defined(__arm__)
#include <time.h>
static unsigned long long gsp_disp_ns, gsp_disp_n;   /* host trace only: time spent drawing tagged particles */
static unsigned long long gsp_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000000000ull + (unsigned long long)t.tv_nsec; }
#endif
static int gsp_trace = -1, gsp_force;   /* gsp_force: host env SA2V_GUN_SPARKS_FORCE=1 = gun board in 13 / 52 (Downtown Race check without the picker) */
static int gsp_host_board = -1;         /* host env SA2V_GUN_SPARKS_BOARD=0..4: stands in for the picker's armed board (no picker on host); -1 on the Vita */
static unsigned long gsp_callers[16][2];

static int gsp_gun_board_now(const uint8_t *g) {
    static uint32_t fc = ~0u; static int cached;
    const uint32_t f = gc_rd32(g + GSP_FRAME);
    if (f == fc) return cached;
    fc = f;
    const unsigned level = gc_rd16(g + GSP_LEVEL);
    if (gsp_force || sa2v_gun_sparks_all) return cached = level == 10u || level == 13u || level == 52u;
    cached = (level == 10u || level == 13u);
    return cached;
}

#if defined(__arm__)
void *__real_sub_754a20(void *state, uint32_t pc, void *memory);
void *__real_sub_754ea0(void *state, uint32_t pc, void *memory);
#  define GSP_SPAWN_REAL   __real_sub_754a20
#  define GSP_DISP_REAL    __real_sub_754ea0
#  define GSP_SPAWN_WRAP   __wrap_sub_754a20
#  define GSP_DISP_WRAP    __wrap_sub_754ea0
#else
void *gsp_754a20(void *state, uint32_t pc, void *memory);   /* host: the translated objects renamed (tools/gunsparks/build_host.sh) */
void *gsp_754ea0(void *state, uint32_t pc, void *memory);
#  define GSP_SPAWN_REAL   gsp_754a20
#  define GSP_DISP_REAL    gsp_754ea0
#  define GSP_SPAWN_WRAP   sub_754a20
#  define GSP_DISP_WRAP    sub_754ea0
#endif

static void gsp_trace_init(void) {
#if !defined(__arm__)
    const char *e = getenv("SA2V_GUN_SPARKS"); if (e) sa2v_gun_sparks = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_LEN"); if (e) sa2v_gun_sparks_len = (float)atof(e);
    e = getenv("SA2V_GUN_SPARKS_STYLE"); if (e) sa2v_gun_sparks_style = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_DOT"); if (e) sa2v_gun_sparks_dot = (float)atof(e);
    e = getenv("SA2V_GUN_SPARKS_COLOUR"); if (e) sa2v_gun_sparks_colour = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_TYPE"); if (e) sa2v_gun_sparks_type = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_FORCE"); gsp_force = e ? atoi(e) : 0;
    e = getenv("SA2V_GUN_SPARKS_ALL"); if (e) sa2v_gun_sparks_all = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_BOARD"); if (e) gsp_host_board = atoi(e);
    e = getenv("SA2V_GUN_SPARKS_TRACE"); gsp_trace = e ? atoi(e) : 0;
#else
    gsp_trace = 0;
#endif
}

static void gsp_trace_caller(const uint8_t *g, uint32_t ret, uint32_t count) {
    int i;
    for (i = 0; i < 16 && gsp_callers[i][0] && gsp_callers[i][0] != ret; i++) {}
    if (i == 16) return;
    gsp_callers[i][0] = ret; gsp_callers[i][1] += count;
    static uint32_t last; const uint32_t f = gc_rd32(g + GSP_FRAME);
    if (f / 60u != last / 60u) {
        last = f;
        char m[400]; int n = snprintf(m, sizeof m, "GUNSPARKS f=%u level %u all %d board %d gun %d tagged %lu lines %lu callers:", f, gc_rd16(g + GSP_LEVEL),
                                      sa2v_gun_sparks_all, gsp_host_board, gsp_gun_board_now(g), sa2v_gsp_tagged, sa2v_gsp_lines);
#if !defined(__arm__)
        n += snprintf(m + n, sizeof m - n, " | draw %llu particles %.0f ns each |", gsp_disp_n, gsp_disp_n ? (double)gsp_disp_ns / (double)gsp_disp_n : 0.0);
#endif
        for (int k = 0; k < 16 && gsp_callers[k][0] && n < (int)sizeof m - 32; k++) n += snprintf(m + n, sizeof m - n, " %06lx:%lu", gsp_callers[k][0], gsp_callers[k][1]);
        puts(m);
    }
}

void *GSP_SPAWN_WRAP(void *state, uint32_t pc, void *memory) {
    uint8_t *s = state, *g = memory;
    if (__builtin_expect(gsp_trace < 0, 0)) gsp_trace_init();
    const uint32_t esp = gc_rd32(s + GC_ESP), ret = gc_rd32(g + esp), count = gc_rd32(g + esp + 4u);
    if (gsp_trace) gsp_trace_caller(g, ret, count);
    if (!sa2v_gun_sparks || !gsp_board_caller(ret) || !gsp_gun_board_now(g)) return GSP_SPAWN_REAL(state, pc, memory);
    void *r = GSP_SPAWN_REAL(state, pc, memory);
    /* tag the new particles: the list tail, walking back through +4 (prev) */
    const uint32_t head = gc_rd32(g + GSP_LIST3);
    uint32_t t = head ? gc_rd32(g + head + 4u) : 0;
    for (uint32_t n = 0; t && n < count && n < 64u; n++) {
        if (gc_rd32(g + t + 0x14u) != GSP_DISPLAY) break;
        const uint32_t d = gc_rd32(g + t + 0x40u);
        if (d && !g[d]) {
            g[d] = (uint8_t)GSP_TAG; sa2v_gsp_tagged++;
            /* Downtown Race (Jast 2026-12-04: ORANGE): the spawner's stage-52 grey dust -> the game's own City Escape set, index for index
             * (jump tables 0x754DB8 / 0x754DC8): E0E0E0 life 44 -> FF9060 life 14, D8D8F0 60 -> FF9070 30, E0D8E8 90 -> FFA090 60
             * (D0E8E8 / 70B0FF are the unreachable default arms). Other boards and stages untouched. */
            uint32_t nc = 0; uint16_t nl = 0;
            switch (gc_rd32(g + d + 4u)) {
            case 0xFFE0E0E0u: nc = 0xFFFF9060u; nl = 14; break;
            case 0xFFD8D8F0u: nc = 0xFFFF9070u; nl = 30; break;
            case 0xFFE0D8E8u: case 0xFFD0E8E8u: nc = 0xFFFFA090u; nl = 60; break;
            }
            if (nc) { gc_wr32(g + d + 4u, nc); g[d + 2u] = (uint8_t)nl; g[d + 3u] = 0; }
        }
        if (t == head) break;
        t = gc_rd32(g + t + 4u);
    }
    return r;
}

static uint32_t gsp_colour(uint32_t c) {
    switch (c) {   /* City Escape (FF9060 / FF9070 / FFA090 / 70B0FF) and Downtown Race (E0E0E0 / D8D8F0 / E0D8E8 / D0E8E8) sets */
    case 0xFFFF9060u: case 0xFFFFA090u: case 0xFFE0E0E0u: case 0xFFE0D8E8u: return 0xFFFF6010u;   /* deep orange */
    default: return 0xFFFFA030u;                                                                    /* bright orange */
    }
}

void *GSP_DISP_WRAP(void *state, uint32_t pc, void *memory) {
    uint8_t *s = state, *g = memory;
    const uint32_t esp = gc_rd32(s + GC_ESP), task = gc_rd32(g + esp + 4u), d = task ? gc_rd32(g + task + 0x40u) : 0;
    if (!d || g[d] != GSP_TAG || !sa2v_gun_sparks) {
#if defined(__arm__)
        /* Wave 79: untagged 0x754EA0 (48 Mech hit sparks/f) pushes a type-3 point list which Vita GXM drops (draw_points=0 -> 0 pixels). */
        return gc_return(state, memory, 0);
#else
        return GSP_DISP_REAL(state, pc, memory);
#endif
    }
#if !defined(__arm__)
    static int in;
    if (gsp_trace > 0 && !in) {   /* host trace: time the tagged draw (re-enters once, untimed) */
        const unsigned long long t0 = gsp_now(); in = 1;
        void *r = GSP_DISP_WRAP(state, pc, memory);
        in = 0; gsp_disp_ns += gsp_now() - t0; gsp_disp_n++;
        return r;
    }
#endif
    float p[3];
    memcpy(p, g + d + 8u, 12);
    /* guest scratch below the live stack: 6 floats + colour at ESP-0x60 (gc_call's callee stack starts at ESP-0x140) */
    const uint32_t buf = esp - 0x60u, col = buf + 24u;
    /* alpha byte 0xFE = the spark tag: the D3D front end (sa2v_d3d9.c mech_line_expand) turns tagged line-list draws into camera-facing
     * triangles 2 px wide, alpha back to 0xFF. Without it the lines reach GXM as hardware lines, which the Vita does not show (#20 pu22). */
    gc_wr32(g + col, ((sa2v_gun_sparks_colour ? gsp_colour(gc_rd32(g + d + 4u)) : gc_rd32(g + d + 4u)) & 0x00FFFFFFu) | 0xFE000000u);
    const uint32_t args[3] = { buf, col, (uint32_t)sa2v_gun_sparks_type <= 2u ? (uint32_t)sa2v_gun_sparks_type : 2u };
    if (sa2v_gun_sparks_style != 1) {
        /* DOT (0): one camera-facing horizontal line sa2v_gun_sparks_dot px long; the Vita draws lines 2 px wide, so it is a solid ~2.3x2 px
         * square like the DC/GC point (fixed screen size, no distance shrink). PLUS (2): a camera-facing plus of two short lines (right and up arms, each sa2v_gun_sparks_dot px long on a 544-line screen). The Vita
         * draws line lists 2 px wide, so the plus fills a ~3x3 px blob. Size in world units from the depth along the view, so it stays the same
         * on screen near and far. Behind / at the camera: nothing (the point would have been clipped too). */
        float c[3], t[3];
        memcpy(c, g + GSP_CAMPOS, 12); memcpy(t, g + GSP_CAMTGT, 12);
        float f[3] = { t[0] - c[0], t[1] - c[1], t[2] - c[2] };
        const float fl2 = f[0] * f[0] + f[1] * f[1] + f[2] * f[2];
        if (!(fl2 > 1e-6f)) return gc_return(state, memory, 0);
        const float fi = 1.0f / __builtin_sqrtf(fl2);
        f[0] *= fi; f[1] *= fi; f[2] *= fi;
        const float z = (p[0] - c[0]) * f[0] + (p[1] - c[1]) * f[1] + (p[2] - c[2]) * f[2];
        if (!(z > 1.0f)) return gc_return(state, memory, 0);
        float r[3] = { f[2], 0.0f, -f[0] };                  /* right = forward x world up (sign irrelevant: the plus is symmetric) */
        float rl2 = r[0] * r[0] + r[2] * r[2];
        if (rl2 < 1e-6f) { r[0] = 1.0f; r[2] = 0.0f; rl2 = 1.0f; }   /* looking straight up / down */
        const float ri = 1.0f / __builtin_sqrtf(rl2);
        r[0] *= ri; r[2] *= ri;
        const float u[3] = { f[1] * r[2], f[2] * r[0] - f[0] * r[2], -f[1] * r[0] };   /* forward x right (r[1] = 0) */
        const float h = 0.5f * sa2v_gun_sparks_dot * z * (1.0f / GSP_FOCAL544);
        const float *ax[2] = { r, u };
        const int na = sa2v_gun_sparks_style == 2 ? 2 : 1;
        for (int a = 0; a < na; a++) {
            const float *e = ax[a];
            const float seg[6] = { p[0] - e[0] * h, p[1] - e[1] * h, p[2] - e[2] * h, p[0] + e[0] * h, p[1] + e[1] * h, p[2] + e[2] * h };
            memcpy(g + buf, seg, 24);
            gc_call(state, GSP_LINEPUSH, NULL, 3, args);
        }
        sa2v_gsp_lines += (unsigned long)na;
        return gc_return(state, memory, 0);
    }
    float v[3];
    memcpy(v, g + d + 0x14u, 12);
    float k = sa2v_gun_sparks_len;
    const float l2 = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) * k * k;
    if (l2 > GSP_MAXLEN * GSP_MAXLEN) k *= GSP_MAXLEN / __builtin_sqrtf(l2);
    float seg[6] = { p[0], p[1], p[2], p[0] - v[0] * k, p[1] - v[1] * k, p[2] - v[2] * k };
    memcpy(g + buf, seg, 24);
    gc_call(state, GSP_LINEPUSH, NULL, 3, args);
    sa2v_gsp_lines++;
    return gc_return(state, memory, 0);
}

/* SPARKS line at stop (Vita log; host: the GUNSPARKS trace): proves on the device that the board-ride spawns were tagged, drawn as lines and
 * expanded to triangles by the front end. All zero after boarding = the spawn / board rule did not fire. */
extern unsigned long sa2v_d3d9_spark_segs __attribute__((weak)), sa2v_d3d9_spark_draws __attribute__((weak)), sa2v_d3d9_spark_refused __attribute__((weak));
void sa2v_gunsparks_dump(void (*out)(const char *)) {
    if (!out) return;
    char m[200];
    snprintf(m, sizeof m, "SPARKS gun_sparks=%d all %d style %d tagged %lu lines %lu | front end: expanded segments %lu draws %lu refused %lu",
             sa2v_gun_sparks, sa2v_gun_sparks_all, sa2v_gun_sparks_style, sa2v_gsp_tagged, sa2v_gsp_lines,
             &sa2v_d3d9_spark_segs ? sa2v_d3d9_spark_segs : 0ul, &sa2v_d3d9_spark_draws ? sa2v_d3d9_spark_draws : 0ul,
             &sa2v_d3d9_spark_refused ? sa2v_d3d9_spark_refused : 0ul);
    out(m);
}
