/* sa2v_carryrow.c: guard + diagnostic for the in-stage collected-item row (Chaos Drives / animals, bottom right).
 *
 * Playtest 2026-11-13 (rel56, Iron Gate / Mission Street): the Chaos Drive row stayed empty in the stage although the pause
 * screen showed the drives. How the stock row works (VERIFIED by disassembly of the unpacked sonic2app.exe):
 *   - two carry blocks of 0xB4 bytes at 0x1946EC8 (hero side: Sonic, Tails, Knuckles, mechs of Tails) and 0x1946F7C (dark side),
 *     picked by 0x487260 from the character id; 19 entries {int32 id, int32 timer} at +0x00 (entries 0..9 = scrolled-out
 *     history, 10..18 = the list), list count at +0xA0, floats at +0xA4 (slide phase), +0xA8, +0xAC, int at +0xB0;
 *   - the appender 0x4872F0 stores {id, 30} at entry 10 + count;
 *   - the exec 0x487390 adds 0.1 to +0xA4 every tick while the newest timer is > 0; each time it reaches 1.0 it resets it and
 *     counts every timer down by one;
 *   - the live branch of the display 0x4874F0 (0x4876B7..) skips every list entry whose timer is >= 30, the pause branch
 *     (0x487514..) draws all of them.
 * So if +0xA4 is NaN (or any value that never reaches 1.0 by adding 0.1) no timer ever leaves 30: the live row draws nothing
 * while the pause row shows every drive. VERIFIED on the host (tools/profile/run_row_ab.sh, Mission Street as the Tails mech):
 * a NaN poked into 0x1946F6C at frame 1700 hides the drive collected at frame 1761 for the rest of the run; 0.0 poked as the
 * control leaves it visible. What wrote the bad value on the Vita is UNVERIFIED; this file repairs it and says so in the log.
 *
 * Per frame in a stage (GameMode 5): a block float that is not finite or outside +-1000 (stock values stay within -1..2) is
 * reset to 0.0 (what the stage start 0x4872C0 writes) and one CARRYROW line logs the bad bits; independently, a list whose
 * newest timer has stayed >= 30 for 180 frames logs one CARRYROW "stuck" line per stage with the whole block state, so a
 * Vita run tells NaN apart from a stalled exec. run.cfg carry_row=0 turns the repair off (the diagnostic stays). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_carryrow.h"

int sa2v_carry_row = 1;   /* run.cfg carry_row= : 1 repair + diagnostic (default), 0 diagnostic only */

static uint32_t rd32(const uint8_t *g, uint32_t va) { uint32_t v; memcpy(&v, g + va, 4); return v; }
static float rdf(const uint8_t *g, uint32_t va) { float v; memcpy(&v, g + va, 4); return v; }

int sa2v_carryrow_bad_float(float f) { return !(f >= -1000.0f && f <= 1000.0f); }   /* NaN fails both compares */

int sa2v_carryrow_check(uint8_t *g, int k, int repair, sa2v_carryrow_track *t, char *msg, size_t cap) {
    const uint32_t b = SA2V_CARRYROW_BLOCK0 + (uint32_t)k * SA2V_CARRYROW_STRIDE;
    int out = 0;
    if (msg && cap) msg[0] = 0;
    static const uint32_t offs[3] = { 0xA4u, 0xA8u, 0xACu };
    uint32_t badmask = 0, bits[3];
    for (int i = 0; i < 3; i++) {
        bits[i] = rd32(g, b + offs[i]);
        if (sa2v_carryrow_bad_float(rdf(g, b + offs[i]))) badmask |= 1u << i;
    }
    if (badmask && repair) {
        for (int i = 0; i < 3; i++) if (badmask & (1u << i)) memset(g + b + offs[i], 0, 4);
        t->repairs++;
        if (!t->repair_logged && msg) {
            t->repair_logged = 1;
            snprintf(msg, cap, "CARRYROW block %d (%08x): reset non-finite slide floats (mask %x): +A4 %08x +A8 %08x +AC %08x -> 0.0 (count %d)",
                     k, (unsigned)b, (unsigned)badmask, (unsigned)bits[0], (unsigned)bits[1], (unsigned)bits[2], (int)rd32(g, b + 0xA0u));
        }
        out = 1;
    }
    const int32_t count = (int32_t)rd32(g, b + 0xA0u);
    if (count > 0 && count <= 10) {   /* the appender shifts at 10: entries 10..19 */
        const int32_t last = (int32_t)rd32(g, b + (uint32_t)(9 + count) * 8u + 4u);
        if (last >= 30) t->stuck_frames++; else t->stuck_frames = 0;
        if (t->stuck_frames == SA2V_CARRYROW_STUCK_FRAMES && !t->stuck_logged && msg && !msg[0]) {
            t->stuck_logged = 1;
            snprintf(msg, cap, "CARRYROW block %d stuck: count %d, newest timer %d for %u frames, +A4 %08x (%g) +A8 %08x +AC %08x +B0 %d, repairs %u",
                     k, (int)count, (int)last, (unsigned)t->stuck_frames, (unsigned)rd32(g, b + 0xA4u), (double)rdf(g, b + 0xA4u),
                     (unsigned)rd32(g, b + 0xA8u), (unsigned)rd32(g, b + 0xACu), (int)rd32(g, b + 0xB0u), (unsigned)t->repairs);
            out = out ? out : 2;
        }
    } else t->stuck_frames = 0;
    return out;
}

static sa2v_carryrow_track g_track[2];
static void (*g_log)(const char *);
void sa2v_carryrow_set_log(void (*log)(const char *)) { g_log = log; }

/* Once per frame from sa2v_mods_frame (in_stage = GameMode 5). Leaving the stage forgets the per-stage log state. */
void sa2v_carryrow_frame(void *memory, int in_stage) {
#if !defined(__arm__)
    static int env_read;
    if (!env_read) { env_read = 1; const char *e = getenv("SA2V_CARRY_ROW"); if (e && *e) sa2v_carry_row = atoi(e); }   /* host A/B */
#endif
    if (!in_stage) { memset(g_track, 0, sizeof g_track); return; }
    uint8_t *g = (uint8_t *)memory;
    for (int k = 0; k < 2; k++) {
        char m[240];
        if (sa2v_carryrow_check(g, k, sa2v_carry_row, &g_track[k], m, sizeof m) && m[0]) {
            if (g_log) g_log(m);
#if !defined(__arm__)
            else fprintf(stderr, "%s\n", m);
#endif
        }
    }
}
