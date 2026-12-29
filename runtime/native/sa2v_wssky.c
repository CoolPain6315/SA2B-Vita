/* sa2v_wssky.c: widen the opening event's night-city / moon backdrop poster to the 16:9 screen (widescreen=1).
 *
 * Problem (user tracker "Intro: 24/10 15:14 screenshot - sky background not stretched enough"): in the moon scene of
 * event 0x169 (the opening intro) the sharp backdrop covers only about 84 % of the 16:9 screen (x 72..878 of 960); on
 * both sides the stretched 320x240 effect movie quad (sa2v_ws_overlay.c) shows alone = the blurry strips.
 *
 * Cause (VERIFIED on the host, work/sky/bounds.txt, frame 2480 of a 3100-frame recording of event 0x169): the backdrop is
 * two ordinary 3D UP strips (a 64x64 sky/stars texture and a 256x256 city texture) of finite width, drawn at view-space
 * z about -1070 with the game's own CPU-transformed vertices (the VS gets an identity modelview, projection c8.x 2.82,
 * c9.y 4.98 = 960/544). The poster is about 1.49 wide:high, built for 4:3 plus overscan; nothing beyond it exists.
 * No d3d9 state tells the backdrop from the characters (identical VS and constants), but the guest does: the event entry
 * drawer 0x5F9640..0x5F9F0C draws such entries with the motion/object drawer 0x780870 from the call at 0x5F9CB7
 * (return address 0x5F9CBC); the characters come through 0x5F9EA0 (0x42E730).
 *
 * Fix (v2): wrap 0x780870. During event 0x169 (GameState 8) on a wide screen it sets sa2v_ws_sky_active; the chunk model
 * draw 0x42D500 (sa2v_native_ninja2.c) then calls sa2v_ws_sky_chunk, which widens ONLY the poster model (recognised by its
 * content), so characters, eyes and the moon are exactly as unpatched. v1 scaled the whole call and moved 28 draws.
 * The return-address check (0x5F9CBC) of v1 was dropped: not needed, and unverified on the Vita. One-time "WSSKY" log lines
 * show the gate state. (v1 text follows.) When it is entered from 0x5F9CBC during event 0x169 (GameState 8) on a wide screen, the x row
 * (floats 0..3 of the 3x4 row-major NJS matrix at [0x1A557FC]; the same layout njCalcPoint 0x426CC0 reads: x' = m0 px +
 * m1 py + m2 pz + m3) is multiplied by k = (screen aspect / (4:3)) / 1.10 for the duration of the call and restored after.
 * Everything below that call (the poster's vertices) is stretched horizontally about the view centre; vertical size,
 * depth and every other draw stay as they were. 1.10 is the poster's measured overscan beyond 4:3 (poster 1.49 / 1.333 =
 * 1.117, slightly less here so the poster reaches both edges). k <= 1.01 (a 4:3 screen) = untouched.
 *
 * Gate: sa2v_ws_sky (set with the widescreen table patch on the Vita, host env SA2V_WIDESCREEN not 2).
 * Link: the translated 0x780870 renamed wsk_780870 (host: tools/profile/build_mods.sh WRAPS wsk:780870; Vita:
 * tools/vita_fsk_obj.sh, objcopy --redefine-sym sub_780870=wsk_780870). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"

int sa2v_ws_sky;                       /* 1 = widen the backdrop (set where sa2v_ws_overlay is set) */

#define WSK_RET_SITE   0x005F9CBCu     /* return address of the 0x780870 call at 0x5F9CB7 */
#define WSK_MATRIX_PTR 0x01A557FCu     /* current matrix (12 floats, row-major 3x4) */
#define WSK_GAMEMODE   0x0174B040u
#define WSK_EVENT_ID   0x01DB0FCCu
#define WSK_SCREEN_W   0x0174BA64u     /* floats, as sa2v_widescreen.c */
#define WSK_SCREEN_H   0x0174BA68u
#define WSK_EVENT_OPENING 0x169u
#define WSK_OVERSCAN   1.10f

void *wsk_780870(void *state, uint32_t pc, void *memory);   /* the translated original (renamed) */
extern int sa2v_relax_blob_active __attribute__((weak));   /* sa2v_relax_blob.c (weak: host builds without it) */
extern int sa2v_relax_blob_draw(void *state) __attribute__((weak));

/* k for a screen of w x h (<= 1.01 = leave alone) */
float sa2v_ws_sky_k(float w, float h) {
    if (!(w > 0.0f && h > 0.0f)) return 1.0f;
    const float k = (w / h) * 0.75f / WSK_OVERSCAN;
    return (k > 1.01f && k < 2.0f) ? k : 1.0f;
}

static float rdf(const uint8_t *g, uint32_t va) { float f; memcpy(&f, g + va, 4); return f; }

#if !defined(__arm__)
static int wsk_inited, wsk_trace;
static void wsk_init(void) {
    wsk_inited = 1;
    const char *e = getenv("SA2V_WIDESCREEN");
    if (e && atoi(e) != 2) sa2v_ws_sky = 1;
    wsk_trace = getenv("SA2V_WSSKY_TRACE") != NULL;
    if (getenv("SA2V_WSSKY_OFF")) sa2v_ws_sky = 0;     /* host A/B: unpatched reference recording */
}
#endif
unsigned sa2v_ws_sky_hits;
/* The backdrop poster is ONE chunk model (VERIFIED on the host, SA2V_WSSKY_TRACE: model 0x0205088C, drawn once per frame at
 * view-space z -1053 with a scaled matrix; every character, eye and moon node is another model). The address is a heap
 * address, so it is recognised by content: vertex chunk header 0x00650023 / 0x00190000 (25 vertices) and the polygon list
 * that starts with the texture-ID / flag chunks 0x00042513, 0xFFFFFFFF, 0xFF7F7F7F, 0x406A1408. */
#define WSK_MODEL_LIM 0x0C000000u
static int wsk_is_backdrop(const uint8_t *g, uint32_t model) {
    if (model < 0x10000u || model > WSK_MODEL_LIM - 16u) return 0;
    const uint32_t vl = gc_rd32(g + model), pl = gc_rd32(g + model + 4);
    if (vl < 0x10000u || vl > WSK_MODEL_LIM - 8u || pl < 0x10000u || pl > WSK_MODEL_LIM - 16u) return 0;
    return gc_rd32(g + vl) == 0x00650023u && gc_rd32(g + vl + 4) == 0x00190000u &&
           gc_rd32(g + pl) == 0x00042513u && gc_rd32(g + pl + 4) == 0xFFFFFFFFu &&
           gc_rd32(g + pl + 8) == 0xFF7F7F7Fu && gc_rd32(g + pl + 12) == 0x406A1408u;
}
int sa2v_ws_sky_active;                /* 1 while an opening-event 0x780870 call from the backdrop site runs */
static float wsk_k;
static int wsk_logged_first, wsk_logged_hit, wsk_logged_off;
static uint32_t wsk_mp; static uint8_t wsk_saved[16]; static int wsk_scaled;

/* Called by the chunk model draw 0x42D500 (sa2v_native_ninja2.c) while sa2v_ws_sky_active: enter=1 before, 0 after. */
void sa2v_ws_sky_chunk(uint8_t *g, uint32_t model, int enter) {
    if (enter) {
        wsk_scaled = 0;
#if !defined(__arm__)
        if (wsk_trace) { const uint32_t mp = gc_rd32(g + WSK_MATRIX_PTR);
            fprintf(stderr, "WSKC model=%08X m=%.1f %.1f %.1f row0=%.3f %.3f %.3f\n", model, rdf(g, mp + 12), rdf(g, mp + 28), rdf(g, mp + 44),
                    rdf(g, mp), rdf(g, mp + 4), rdf(g, mp + 8)); }
#endif
        if (!wsk_is_backdrop(g, model)) return;
        const uint32_t mp = gc_rd32(g + WSK_MATRIX_PTR);
        if (mp < 0x10000u || mp > 0x0C000000u - 48u) return;
        wsk_mp = mp; memcpy(wsk_saved, g + mp, 16);
        for (int i = 0; i < 4; i++) { float f; memcpy(&f, wsk_saved + 4 * i, 4); f *= wsk_k; memcpy(g + mp + 4 * i, &f, 4); }
        wsk_scaled = 1; sa2v_ws_sky_hits++;
        if (!wsk_logged_hit) { wsk_logged_hit = 1; fprintf(stderr, "WSSKY active: k=%.3f poster model %08X widened\n", wsk_k, model); }
    } else if (wsk_scaled) {
        memcpy(g + wsk_mp, wsk_saved, 16); wsk_scaled = 0;
    }
}


void *sub_780870(void *state, uint32_t pc, void *memory) {
#if !defined(__arm__)
    if (!wsk_inited) wsk_init();
#endif
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    /* relax_shadow_blob (sa2v_relax_blob.c): inside a player's shadow callback the skinned character is replaced by a flat disc */
    if (__builtin_expect(&sa2v_relax_blob_active && sa2v_relax_blob_active, 0) && sa2v_relax_blob_draw(state)) {
        gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);   /* the plain `ret` */
        return memory;
    }
    if (!sa2v_ws_sky) {
        if (!wsk_logged_off) { wsk_logged_off = 1; fprintf(stderr, "WSSKY off: sa2v_ws_sky=0 (widescreen=0 or the table patch was not applied)\n"); }
        return wsk_780870(state, pc, memory);
    }
    /* The return-address check of the first version is gone: the poster is recognised by its model content in the chunk draw
     * (wsk_is_backdrop), so the call site no longer has to match; the first call's site is only logged. */
    if (gc_rd32(g + WSK_GAMEMODE) != 8u || gc_rd32(g + WSK_EVENT_ID) != WSK_EVENT_OPENING) return wsk_780870(state, pc, memory);
    const float w = rdf(g, WSK_SCREEN_W), h = rdf(g, WSK_SCREEN_H);
    const float k = sa2v_ws_sky_k(w, h);
    if (!wsk_logged_first) { wsk_logged_first = 1;
        fprintf(stderr, "WSSKY first 0x780870 call in event 0x169: ret=%08X screen=%.0fx%.0f k=%.3f%s\n",
                gc_rd32(g + gc_rd32(s + GC_ESP)), w, h, k, k == 1.0f ? " (k=1: nothing will be widened)" : ""); }
    if (k == 1.0f) return wsk_780870(state, pc, memory);
    wsk_k = k; sa2v_ws_sky_active = 1;
    void *r = wsk_780870(state, pc, memory);
    sa2v_ws_sky_active = 0;
    return r;
}
