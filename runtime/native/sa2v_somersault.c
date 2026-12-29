/* sa2v_somersault.c: Somersault Colour (options som_col_*).
 * Recolours the somersault flame swipe, sparks, worn Flame Ring, and stage Flame Ring pickup. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_options.h"
#include "sa2v_somersault.h"

#define SC_MODE         0x0174B040u
#define SC_GSTATE       0x01934BE0u
#define SC_CARD         0x01A5A284u
#define SC_MAIN_CO2     0x01DE9600u
#define SC_S_TL         0x00A08B94u
#define SC_SH_TL        0x00A08D94u
#define SC_RING_S       0x01DE96ECu     /* CharacterModels[25].Model */
#define SC_RING_SH      0x01DE9944u     /* CharacterModels[100].Model */
#define SC_TEXLIST_SLOT 0x02670544u     /* [x] + 0x20 = active chunk texlist */
#define SC_LIST_MAX     64u

void (*sa2v_somersault_log)(const char *line);
void sa2v_animreplay_texl_forget(void) __attribute__((weak));
void sa2v_animreplay_b_texl_forget(void) __attribute__((weak));

static struct { uint32_t tl; int col, tried; } sc;
static uint32_t sc_buf[2];

static void sc_say(const char *m) { if (sa2v_somersault_log) sa2v_somersault_log(m); }
static int sc_ptr(uint32_t p) { return p >= 0x00400000u && p < 0x0C000000u; }
static const char *sc_root(void) {
#if defined(__arm__)
    return "ux0:data/sa2v/mods/somersault";
#else
    const char *e = getenv("SA2V_SOMERSAULT_ROOT");
    return e && *e ? e : "build/somersault";
#endif
}

int sa2v_somersault_colour(int c) {
    int v = 0;
    switch (c) {
    case 0:   v = sa2v_opt.som_col_sonic;  break;
    case 1:   v = sa2v_opt.som_col_shadow; break;
    case 8:   v = sa2v_opt.som_col_amy;    break;
    case 0xC: v = sa2v_opt.som_col_metal;  break;
    default:  return 0;
    }
    return (v >= 1 && v <= SA2V_SOM_COLOURS) ? v : 0;   /* 0 = Original (stock orange) */
}

static int sc_col_of(const uint8_t *g, uint32_t co2) {
    return sa2v_somersault_colour((int8_t)g[co2 + 3]);
}

static void sc_free(void *state, uint8_t *g) {
    if (sc.tl) sa2v_menu_free_texlist(state, g, sc.tl);
    memset(&sc, 0, sizeof sc);
}
void sa2v_somersault_before_bank_reset(void *state, void *memory) { if (sc.tl || sc.tried) sc_free(state, (uint8_t *)memory); }

void sa2v_somersault_frame(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    int col = 0;
    if (GM32(g, SC_MODE) == 5u) {
        const uint32_t co2 = GM32(g, SC_MAIN_CO2);
        if (!sc_ptr(co2)) return;
        col = sc_col_of(g, co2);
    }
    if (col == sc.col) return;
    if (sc.tl || sc.tried) sc_free(state, g);
    if (!col) return;
    if (GM32(g, SC_CARD) && (int16_t)gc_rd16(g + SC_GSTATE) != 2) return;
    sc.tried = 1; sc.col = col;
    char pak[300], m[400];
    snprintf(pak, sizeof pak, "%s/%d/sa2v_somersault.pak", sc_root(), col);
    FILE *f = fopen(pak, "rb");
    if (!f) { snprintf(m, sizeof m, "SOMERSAULT: missing %s", pak); sc_say(m); return; }
    fclose(f);
    sa2v_menu_pak_redirect("sa2v_somersault", pak);
    sc.tl = sa2v_menu_load_texlist(state, g, "sa2v_somersault");
    if (sc.tl && (!GM32(g, sc.tl) || GM32(g, sc.tl + 4) < SA2V_SOM_TEX_N)) { sa2v_menu_free_texlist(state, g, sc.tl); sc.tl = 0; }
    snprintf(m, sizeof m, "SOMERSAULT: colour %d pak %s, texlist %08x", col, sc.tl ? "loaded" : "LOAD FAILED", (unsigned)sc.tl); sc_say(m);
}

static uint32_t sc_tex(const uint8_t *g, uint32_t co2, unsigned i) {
    if (!sc.tl || !sc_ptr(co2) || sc_col_of(g, co2) != sc.col) return 0;
    return GM32(g, GM32(g, sc.tl) + 12u * i + 8u);
}

typedef void *sc_fn(void *, uint32_t, void *);
static void *sc_draw(void *state, uint32_t pc, void *memory, sc_fn *real, uint32_t co2, unsigned first, unsigned n, unsigned ours) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t tl = g[co2 + 1] == 0 ? SC_S_TL : SC_SH_TL, arr = GM32(g, tl);
    if (!arr || GM32(g, tl + 4) < first + n) return real(state, pc, memory);
    uint32_t old[8];
    for (unsigned i = 0; i < n; i++) {
        const uint32_t at = arr + 12u * (first + i) + 8u, t = sc_tex(g, co2, ours + i);
        old[i] = GM32(g, at);
        if (old[i] && t) gc_wr32(g + at, t);
    }
    void *r = real(state, pc, memory);
    for (unsigned i = 0; i < n; i++) gc_wr32(g + arr + 12u * (first + i) + 8u, old[i]);
    return r;
}
static void sc_forget(void) {
    if (sa2v_animreplay_texl_forget) sa2v_animreplay_texl_forget();
    if (sa2v_animreplay_b_texl_forget) sa2v_animreplay_b_texl_forget();
}

sc_fn __real_sub_7599d0, __real_sub_757810, __real_sub_6d8300;
void *__wrap_sub_7599d0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sc.tl, 1) || pc != 0x7599D0u) return __real_sub_7599d0(state, pc, memory);
    const uint32_t p = gc_rd32((uint8_t *)state + GC_EAX), co2 = p < 2u ? GM32(memory, SC_MAIN_CO2 + 4u * p) : 0;
    if (!sc_tex((uint8_t *)memory, co2, SA2V_SOM_FLAME)) return __real_sub_7599d0(state, pc, memory);
    sc_forget();
    void *r = sc_draw(state, pc, memory, __real_sub_7599d0, co2, 38, 1, SA2V_SOM_FLAME);
    sc_forget();
    return r;
}
void *__wrap_sub_757810(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sc.tl, 1) || pc != 0x757810u) return __real_sub_757810(state, pc, memory);
    const uint32_t task = GM32(memory, gc_rd32((uint8_t *)state + GC_ESP) + 4u), d = sc_ptr(task) ? GM32(memory, task + 0x40u) : 0;
    const uint32_t p = sc_ptr(d) ? GM8(memory, d + 1u) : 2u, co2 = p < 2u ? GM32(memory, SC_MAIN_CO2 + 4u * p) : 0;
    if (!sc_tex((uint8_t *)memory, co2, SA2V_SOM_FIRE)) return __real_sub_757810(state, pc, memory);
    return sc_draw(state, pc, memory, __real_sub_757810, co2, 27, 8, SA2V_SOM_FIRE);
}

static int sc_plist_texid(const uint8_t *g, uint32_t p, int id) {
    for (unsigned k = 0; k < 4096u && sc_ptr(p); k++) {
        const unsigned h = gc_rd16(g + p), t = h & 0xFFu;
        if (t == 0xFFu) break;
        if (t < 8u) { p += 2u; continue; }
        if (t == 8u || t == 9u) {
            const int v = gc_rd16(g + p + 2u) & 0x1FFF;
            if (id == -1) id = v; else if (id != v) return -2;
            p += 4u; continue;
        }
        p += 4u + 2u * gc_rd16(g + p + 2u);
    }
    return id;
}
static int sc_obj_texid(const uint8_t *g, uint32_t o, int id, int depth) {
    for (int k = 0; k < 16 && depth < 8 && sc_ptr(o) && id != -2; k++) {
        const uint32_t m = GM32(g, o + 4u);
        if (sc_ptr(m)) id = sc_plist_texid(g, GM32(g, m + 4u), id);
        if (id != -2) id = sc_obj_texid(g, GM32(g, o + 0x2Cu), id, depth + 1);
        o = GM32(g, o + 0x30u);
    }
    return id;
}
int sa2v_somersault_texid(const uint8_t *g, uint32_t obj) { const int id = sc_obj_texid(g, obj, -1, 0); return id < 0 ? -1 : id; }

static uint32_t sc_copy(void *state, uint8_t *g, int which, uint32_t cur, int id, uint32_t tex) {
    const uint32_t arr = sc_ptr(cur) ? GM32(g, cur) : 0, n = arr ? GM32(g, cur + 4) : 0;
    if (!tex || !sc_ptr(arr) || id < 0 || (uint32_t)id >= n || n > SC_LIST_MAX || !GM32(g, arr + 12u * (uint32_t)id + 8u)) return 0;
    if (!sc_buf[which]) {
        const uint32_t mm = GM32(g, 0x01D19CACu), args[3] = { 8u + 12u * SC_LIST_MAX + 4u, 0, 0 };
        const uint32_t p = mm ? gc_call(state, GM32(g, mm), NULL, 3, args) : 0;
        if (!p) return 0;
        gc_wr32(g + p, 0x12345678u); sc_buf[which] = p + 4u;
    }
    const uint32_t b = sc_buf[which];
    memcpy(g + b + 8u, g + arr, 12u * n);
    gc_wr32(g + b + 8u + 12u * (uint32_t)id + 8u, tex);
    gc_wr32(g + b, b + 8u); gc_wr32(g + b + 4u, n);
    return b;
}
uint32_t sa2v_somersault_ring_list(void *state, uint8_t *g, uint32_t co2, uint32_t cur) {
    if (__builtin_expect(!sc.tl, 1) || co2 != GM32(g, SC_MAIN_CO2)) return 0;
    const uint32_t up = GM32(g, co2 + 0x24u), tex = (up & 0x40008u) ? sc_tex(g, co2, SA2V_SOM_RING) : 0;
    if (!tex) return 0;
    return sc_copy(state, g, 0, cur, sa2v_somersault_texid(g, GM32(g, (up & 8u) ? SC_RING_S : SC_RING_SH)), tex);
}

/* Hook called from Sonic_Display (SUP_DISP_O) right before drawing worn upgrade models (0x720698 -> njPushMatrix 0x429710). */
void *sub_429710(void *state, uint32_t pc, void *memory);
void *sup_429710(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sc.tl != 0, 0)) {
        uint8_t *g = (uint8_t *)memory;
        const uint32_t r = GM32(g, SC_TEXLIST_SLOT);
        const uint32_t l = r ? sa2v_somersault_ring_list(state, g, gc_rd32((uint8_t *)state + GC_EBX), GM32(g, r + 0x20)) : 0;
        if (l) gc_wr32(g + r + 0x20, l);
    }
    return sub_429710(state, pc, memory);
}

void *__wrap_sub_6d8300(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (__builtin_expect(!sc.tl, 1) || pc != 0x6D8300u) return __real_sub_6d8300(state, pc, memory);
    const uint32_t task = GM32(g, gc_rd32((uint8_t *)state + GC_ESP) + 4u), d = sc_ptr(task) ? GM32(g, task + 0x38u) : 0, row = sc_ptr(d) ? GM32(g, d + 8u) : 0;
    const uint32_t cur = row ? GM32(g, d + 0xCu) : 0;
    uint32_t l = 0;
    if (cur && sc_ptr(row) && (GM32(g, row + 8u) & 0x40008u))
        l = sc_copy(state, g, 1, cur, sa2v_somersault_texid(g, GM32(g, row + 0x1Cu)), sc_tex(g, GM32(g, SC_MAIN_CO2), SA2V_SOM_RING));
    if (!l) return __real_sub_6d8300(state, pc, memory);
    gc_wr32(g + d + 0xCu, l);
    void *r = __real_sub_6d8300(state, pc, memory);
    gc_wr32(g + d + 0xCu, cur);
    return r;
}
