/* sa2v_volume.c: see sa2v_volume.h. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_volume.h"

int sa2v_vol_music = 100, sa2v_vol_sfx = 100, sa2v_vol_voice = 100, sa2v_vol_sfx_cut = 100;
void (*sa2v_vol_log)(const char *line);

static int clamp_pct(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }
void sa2v_volume_set(int music, int sfx, int voice, int sfx_cut) {
    sa2v_vol_music = clamp_pct(music); sa2v_vol_sfx = clamp_pct(sfx); sa2v_vol_voice = clamp_pct(voice); sa2v_vol_sfx_cut = clamp_pct(sfx_cut);
}

float sa2v_vol_gain(int pct) { return (float)clamp_pct(pct) * 0.01f; }

int sa2v_vol_cb(int pct) {
    if (pct >= 100) return 0;
    if (pct <= 0) return SA2V_VOL_MIN_CB;
    const float x = (float)log10((double)((float)pct * 0.01f)) * 200.0f;   /* the mod: cvtps2pd, log10, cvtsd2ss, mulss 200, cvttss2si */
    int cb = (int)x;
    return cb < SA2V_VOL_MIN_CB ? SA2V_VOL_MIN_CB : cb;
}

float sa2v_vol_scale_guest(void *memory, uint32_t va, int pct) {
    uint8_t *p = (uint8_t *)memory + va;
    float f; memcpy(&f, p, 4);
    if (pct < 100) { f = f * sa2v_vol_gain(pct); memcpy(p, &f, 4); }
    return f;
}

void sa2v_volume_frame(void *state, void *memory) {
    (void)state;
    uint8_t *g = (uint8_t *)memory;
    if (sa2v_vol_sfx_cut != sa2v_vol_sfx) {   /* log the selector's changes (the Vita run confirms what the byte means) */
        static int last = -1, n;
        const int ev = g[SA2V_VOL_EVENT_ADDR];
        if (ev != last) {
            last = ev;
            if (n++ < 12 && sa2v_vol_log) { char b[96]; snprintf(b, sizeof b, "VOLUME event byte [0x1934B60] = %d (sfx now %d %%)", ev, ev ? sa2v_vol_sfx_cut : sa2v_vol_sfx); sa2v_vol_log(b); }
        }
    }
    if (sa2v_vol_voice >= 100) return;        /* the game's own level: no store at all */
    const int cb = sa2v_vol_cb(sa2v_vol_voice);
    int32_t cur; memcpy(&cur, g + SA2V_VOL_VOICE_ADDR, 4);
    if (cur != cb) {
        memcpy(g + SA2V_VOL_VOICE_ADDR, &cb, 4);
        static int logged;
        if (!logged++ && sa2v_vol_log) { char b[96]; snprintf(b, sizeof b, "VOLUME voice %d %% -> %d cB at 0x1A55990", sa2v_vol_voice, cb); sa2v_vol_log(b); }
    }
}

#ifdef SA2V_VOLUME_HOOKS
#include "sa2v_guestcall.h"
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_860460, tsx_82f8e0;   /* the translated bodies (objcopy --redefine-sym sub_X=tsx_X) */
/* music: 0x860460 */
void *sub_860460(void *state, uint32_t pc, void *memory) {
    const int p = sa2v_vol_music;
    if (p < 100) sa2v_vol_scale_guest(memory, gc_rd32((uint8_t *)state + GC_ESP) + 4u, p);
    return tsx_860460(state, pc, memory);
}
/* sound effects: 0x82F8E0 */
void *sub_82f8e0(void *state, uint32_t pc, void *memory) {
    const int p = ((uint8_t *)memory)[SA2V_VOL_EVENT_ADDR] ? sa2v_vol_sfx_cut : sa2v_vol_sfx;
    if (p < 100) sa2v_vol_scale_guest(memory, gc_rd32((uint8_t *)state + GC_ESP) + 4u, p);
    return tsx_82f8e0(state, pc, memory);
}
#endif
