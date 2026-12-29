/* sa2v_alight.c: Ancient Light Colour (options alc_col_*).
 * Swaps entries 25..26 of the speed character effect texlist while charge glow tasks 0x757B30 / 0x757CD0 draw. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_options.h"
#include "sa2v_alight.h"

#define AL_MODE     0x0174B040u
#define AL_GSTATE   0x01934BE0u
#define AL_CARD     0x01A5A284u
#define AL_MAIN_CO2 0x01DE9600u
#define AL_S_TL     0x00A08B94u
#define AL_SH_TL    0x00A08D94u

void (*sa2v_alight_log)(const char *line);

static struct { uint32_t tl; int col, tried; } al;

static void al_say(const char *m) { if (sa2v_alight_log) sa2v_alight_log(m); }
static int al_ptr(uint32_t p) { return p >= 0x00400000u && p < 0x0C000000u; }
static const char *al_root(void) {
#if defined(__arm__)
    return "ux0:data/sa2v/mods/alight";
#else
    const char *e = getenv("SA2V_ALIGHT_ROOT");
    return e && *e ? e : "build/alight";
#endif
}

int sa2v_alight_colour(int c) {
    int v = 0;
    switch (c) {
    case 0:   v = sa2v_opt.alc_col_sonic;  break;
    case 1:   v = sa2v_opt.alc_col_shadow; break;
    case 8:   v = sa2v_opt.alc_col_amy;    break;
    case 0xC: v = sa2v_opt.alc_col_metal;  break;
    default:  return 0;
    }
    return (v >= 1 && v <= SA2V_ALC_COLOURS) ? v : 0;   /* 0 = Original */
}

static int al_col_of(const uint8_t *g, uint32_t co2) {
    return sa2v_alight_colour((int8_t)g[co2 + 3]);
}

static void al_free(void *state, uint8_t *g) {
    if (al.tl) sa2v_menu_free_texlist(state, g, al.tl);
    memset(&al, 0, sizeof al);
}
void sa2v_alight_before_bank_reset(void *state, void *memory) { if (al.tl || al.tried) al_free(state, (uint8_t *)memory); }

void sa2v_alight_frame(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    int col = 0;
    if (GM32(g, AL_MODE) == 5u) {
        const uint32_t co2 = GM32(g, AL_MAIN_CO2);
        if (!al_ptr(co2)) return;
        col = al_col_of(g, co2);
    }
    if (col == al.col) return;
    if (al.tl || al.tried) al_free(state, g);
    if (!col) return;
    if (GM32(g, AL_CARD) && (int16_t)gc_rd16(g + AL_GSTATE) != 2) return;
    al.tried = 1; al.col = col;
    char pak[300], m[400];
    snprintf(pak, sizeof pak, "%s/%d/sa2v_alight.pak", al_root(), col);
    FILE *f = fopen(pak, "rb");
    if (!f) { snprintf(m, sizeof m, "ALIGHT: missing %s", pak); al_say(m); return; }
    fclose(f);
    sa2v_menu_pak_redirect("sa2v_alight", pak);
    al.tl = sa2v_menu_load_texlist(state, g, "sa2v_alight");
    if (al.tl && (!GM32(g, al.tl) || GM32(g, al.tl + 4) < SA2V_ALC_TEX_N)) { sa2v_menu_free_texlist(state, g, al.tl); al.tl = 0; }
    snprintf(m, sizeof m, "ALIGHT: colour %d pak %s, texlist %08x", col, al.tl ? "loaded" : "LOAD FAILED", (unsigned)al.tl); al_say(m);
}

void *sa2v_alight_task(void *state, uint32_t pc, void *memory, sa2v_alight_fn *real) {
    if (__builtin_expect(!al.tl, 1)) return real(state, pc, memory);
    uint8_t *g = (uint8_t *)memory;
    const uint32_t obj = GM32(g, gc_rd32((uint8_t *)state + GC_ESP) + 4u), d1 = al_ptr(obj) ? GM32(g, obj + 0x34u) : 0;
    const uint32_t pn = al_ptr(d1) ? GM8(g, d1 + 1u) : 2u, co2 = pn < 2u ? GM32(g, AL_MAIN_CO2 + 4u * pn) : 0;
    if (!al_ptr(co2) || al_col_of(g, co2) != al.col) return real(state, pc, memory);
    const uint32_t tl = g[co2 + 1] == 0 ? AL_S_TL : AL_SH_TL, arr = GM32(g, tl), ours = GM32(g, al.tl);
    if (!al_ptr(arr) || GM32(g, tl + 4) < SA2V_ALC_FIRST + SA2V_ALC_TEX_N) return real(state, pc, memory);
    uint32_t old[SA2V_ALC_TEX_N];
    for (unsigned i = 0; i < SA2V_ALC_TEX_N; i++) {
        const uint32_t at = arr + 12u * (SA2V_ALC_FIRST + i) + 8u, t = GM32(g, ours + 12u * i + 8u);
        old[i] = GM32(g, at);
        if (old[i] && t) gc_wr32(g + at, t);
    }
    void *r = real(state, pc, memory);
    for (unsigned i = 0; i < SA2V_ALC_TEX_N; i++) gc_wr32(g + arr + 12u * (SA2V_ALC_FIRST + i) + 8u, old[i]);
    return r;
}

void *__real_sub_757b30(void *state, uint32_t pc, void *memory);
void *__wrap_sub_757b30(void *state, uint32_t pc, void *memory) {
    return sa2v_alight_task(state, pc, memory, __real_sub_757b30);
}
void *__real_sub_757cd0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_757cd0(void *state, uint32_t pc, void *memory) {
    return sa2v_alight_task(state, pc, memory, __real_sub_757cd0);
}
