/* sa2v_grindfix.c: Grind Input Fix (option grind_input_fix). Analog stick sensitivity curve adjustment
 * for smoother rail grinding and precision steering ("fixed the hyper sensitive analog movement ... a division
 * bug introduced in the GameCube version ... also fixed rail grinding being very hard to perform"); only that fix, none
 * of the mod's SDL / deadzone / keyboard / mouse / cart changes. Nothing copied: reimplemented from our own disassembly
 * of game-files/steam/sonic2app.exe.unpacked.exe (xcrun llvm-objdump, 2026-10-30).
 *
 * VERIFIED (disassembly): GetPlayersInputData 0x441EF0 (called once per logic tick from 0x441D21, and from 0x49E580 for
 *   Final Hazard) loops over 8 players: players 0..1 read PeripheralData x1/y1 (s16 at 0x1DEFC1C + i*0x34, +2), 2..7 use
 *   0. Axial deadzone 14 (0x9052E0 = 14.0, 0x905798 = -14.0: both axes within -> angle 0 / stroke 0, else each axis is
 *   moved 14 toward 0), angle = atan2 * 10430.38 minus the camera's (0x1A5A784 / 0x1DD92B0), and
 *   stroke = min(1, sqrt(m2) * m2 / 125000) with m2 = x'^2 + y'^2 (0x4420C6..0x4420F2, 0x905790 = 125000.0).
 *   Results: input_data 0x1DEFAC0[i] = {angle u16, stroke f32} always; input_dataG 0x1DEFBA0[i] the same when
 *   [0x174AFFE] == 1 && [0x174AFFF + i] == 1, else {0, 0}; AnalogThrust 0x1DEFDA0[i] = stroke >= [0x165DFD4] (0.5) &&
 *   previous input_dataG stroke < [0x165DFD4].
 * VERIFIED: the HD pad layer (0x77E780 -> ControllersRaw 0x1A52918 +0x1C) stores x1 = v * 128 / 72, i.e. the Dreamcast
 *   +-128 value times 16/9, so a full tilt is about 225 (the mod's readme: "-225~224"). 125000 = 50^3: the stroke is
 *   already 1 at |v'| = 50, under a quarter of the stick's travel -> hyper-sensitive stick, rails hard to balance on.
 * VERIFIED: the grind physics 0x725F30 reads the stick through 0x45A870 (call at 0x7264CA), which reads input_dataG.
 *
 * Change (option on): after the original ran, players 0..1 get stroke = min(1, r^3), r = (|raw| - 14) / (224 - 14)
 *   (the mod's ramp: magnitude^3 of a scaled radial magnitude, full tilt = 1 in every direction), still 0 where the game's
 *   own deadzone made it 0; angles, deadzone shape and every other field untouched; AnalogThrust redone from the new
 *   stroke with the game's own rule. Off: the wrapper calls the original and returns (one load + branch). */
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "sa2v_grindfix.h"

#define GF_PER_X1      0x01DEFC1Cu   /* PeripheralData[i].x1 (s16), y1 at +2, stride 0x34 */
#define GF_PER_STRIDE  0x34u
#define GF_INPUT       0x01DEFAC0u   /* input_data[8]  {s32 angle, f32 stroke} */
#define GF_INPUTG      0x01DEFBA0u   /* input_dataG[8] {s32 angle, f32 stroke} */
#define GF_STATUS      0x0174AFFEu   /* ucInputStatus (u8); per player u8 at 0x174AFFF + i */
#define GF_THRUST      0x01DEFDA0u   /* AnalogThrust[8] (u8) */
#define GF_THRUST_THR  0x0165DFD4u   /* f32 threshold (0.5) */
#define GF_DZ          14.0f
#define GF_FULL        224.0f        /* full tilt of x1/y1 (HD range -225..224) */

int sa2v_grind_input_fix;
volatile uint32_t sa2v_gf_calls;

static float gf_axis(float v) { return v > GF_DZ ? v - GF_DZ : (v < -GF_DZ ? v + GF_DZ : 0.0f); }
static int gf_dead(int x1, int y1) { return x1 <= 14 && x1 >= -14 && y1 <= 14 && y1 >= -14; }

float sa2v_gf_stroke_vanilla(int x1, int y1) {
    if (gf_dead(x1, y1)) return 0.0f;
    const float x = gf_axis((float)x1), y = gf_axis((float)y1);
    const float m2 = (float)((double)x * x + (double)y * y);             /* x87 sum, stored as f32 (0x4420A7) */
    const float sq = (float)sqrt((double)m2);                             /* 0x8290A0 result stored as f32 */
    const float s = (float)((double)sq * (double)m2 / 125000.0);
    return s > 1.0f ? 1.0f : s;
}

float sa2v_gf_stroke(int x1, int y1) {
    if (gf_dead(x1, y1)) return 0.0f;
    float r = (sqrtf((float)x1 * (float)x1 + (float)y1 * (float)y1) - GF_DZ) * (1.0f / (GF_FULL - GF_DZ));
    if (r > 1.0f) r = 1.0f;
    if (r < 0.0f) r = 0.0f;                                               /* unreachable (an axis is > 14) */
    return r * r * r;
}

static int16_t gf_rds16(const uint8_t *p) { return (int16_t)(uint16_t)(p[0] | p[1] << 8); }
static float gf_rdf(const uint8_t *p) { float f; memcpy(&f, p, 4); return f; }
static void gf_wrf(uint8_t *p, float f) { memcpy(p, &f, 4); }

int sa2v_gf_after(uint8_t *g, const float prev_gated[2], int opt) {
    if (!opt) return 0;
    int n = 0;
    const float thr = gf_rdf(g + GF_THRUST_THR);
    for (uint32_t i = 0; i < 2; i++) {
        const uint8_t *per = g + GF_PER_X1 + i * GF_PER_STRIDE;
        const int x1 = gf_rds16(per), y1 = gf_rds16(per + 2);
        if (gf_dead(x1, y1)) continue;                                    /* game wrote 0 / 0: nothing to change */
        const float s = sa2v_gf_stroke(x1, y1);
        gf_wrf(g + GF_INPUT + i * 8u + 4u, s);
        float gated = gf_rdf(g + GF_INPUTG + i * 8u + 4u);
        if (g[GF_STATUS] == 1 && g[GF_STATUS + 1u + i] == 1) { gated = s; gf_wrf(g + GF_INPUTG + i * 8u + 4u, s); }
        g[GF_THRUST + i] = (uint8_t)(gated >= thr && prev_gated[i] < thr);
        n++;
    }
    return n;
}

#if defined(SA2V_GF_WRAP)
/* GetPlayersInputData 0x441EF0 (no arguments, plain ret). Linked with -Wl,--wrap=sub_441ef0: both callers (0x441D21 in
 * 0x441BA0 / fsk_441ba0, 0x49E580) are other lifted objects, so no renamed object is needed. */
void *__real_sub_441ef0(void *state, uint32_t pc, void *memory);
/* feature path out of line: the off path stays a load + compare + tail jump (docs/features/DE_ZERO_COST.md) */
static __attribute__((noinline)) void *gf_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    const float prev[2] = { gf_rdf(g + GF_INPUTG + 4u), gf_rdf(g + GF_INPUTG + 12u) };
    void *r = __real_sub_441ef0(state, pc, memory);
    sa2v_gf_after(g, prev, 1);
    sa2v_gf_calls++;
    return r;
}
void *__wrap_sub_441ef0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sa2v_grind_input_fix, 1)) return __real_sub_441ef0(state, pc, memory);
    return gf_on(state, pc, memory);
}
#endif
