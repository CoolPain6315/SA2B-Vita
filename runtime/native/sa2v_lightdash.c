/* sa2v_lightdash.c: Light Speed Dash on Triangle (option light_dash_tri; on in SA2B-Vita, off in the classic
 * versions). Behaviour of michael-fadely/sa2-action-remap ("Remaps light dash to something other than B", hook of
 * 0x7230E0) and of the Light Dash part of Sora-yx/SA2-Sonic-New-Tricks (LightDashButton = Y), reimplemented natively;
 * no code copied (neither repository states a licence, read 2026-10-30).
 *
 * The game decides everything: ring objects / the Light Shoes (Sonic) or Air Shoes (Shadow) upgrade put action 0x3B
 * (Light Dash) into the player's action window (CharObj2Base +4 items[8], +0xC count, +0xD selected); the vanilla
 * action button (B or X: Action_Pressed) then makes Sonic_CheckActionWindow call Sonic_PerformLightDash 0x724010
 * (action, animation 0x57, speed, timers, status, sound 0x2012). This file only changes WHICH button triggers it:
 *   option off, character not Sonic/Shadow/Amy/Metal Sonic, window empty or not offering 0x3B -> the game's function
 *   Y pressed and 0x3B offered -> the game's own Sonic_PerformLightDash, result 1 (exactly the vanilla B path)
 *   B/X pressed (no Y) and 0x3B offered -> result 0, so the caller goes on to somersault / spin dash as away from rings
 *   nothing pressed -> the game's function (it returns 0 here, or runs its no-button auto action 0x3C as vanilla)
 * Knuckles, Rouge, the mechs and Super Sonic/Shadow never call 0x7230E0 (all 22 callers are in Sonic's action code
 * 0x719B44..0x71CE15), so Triangle is untouched for them.
 *
 * VERIFIED by disassembly of game-files/steam/sonic2app.exe.unpacked.exe (llvm-objdump, 2026-10-30):
 *   0x7230E0 usercall: EAX = data1 (-> esi), ECX = co2 (movsbl (%ecx) = PlayerNum), EDX = data2, [esp+4] = SonicCharObj2
 *     (-> ebp); plain retl (caller pops the argument). 0x7230EF: cmpb $0, 0x1DEFB00(pnum) (Action_Pressed);
 *     0x72313C..0x723168: action = selected if it is in items[0..count) else items[0]; 0x72316C: co2+0xE = action;
 *     jump table 0x723468/0x723408: action 0x3B -> 0x723189: EDX = co2, EAX = SonicCharObj2, ECX = data1,
 *     call 0x724010, EAX = 1.
 *   0x442428..0x442444: Action_Pressed[p] = Controllers[p].press (0x1DEFC10 + 0x34 p) & 0x402 (B|X); Y (0x200) is not
 *     an action button there (0x71C74E only skips 0x4754F0 on B|X|Y). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_lightdash.h"

#define LD_ACTION_PRESSED 0x01DEFB00u   /* char Action_Pressed[4] */
#define LD_CONTROLLERS    0x01DEFC00u   /* PDS_PERIPHERAL Controllers[4], 0x34 bytes: +8 on, +0x10 press */
#define LD_BTN_Y          0x200u
#define LD_ACT_LIGHTDASH  0x3B
#define LD_PERFORM_FN     0x00724010u   /* Sonic_PerformLightDash(EAX = SonicCharObj2, EDX = co2, ECX = data1) */
#define LD_TRI_GBIX       0x005A2D40u   /* tiny own sa2v_lightdash.pak, no shared console texture is rewritten */

volatile uint32_t sa2v_lightdash_count;
void (*sa2v_lightdash_log)(const char *line);   /* set by sa2v_mods_init */

static int ld_char_ok(int c) { return c == 0 || c == 1 || c == 8 || c == 12; }   /* Sonic, Shadow, Amy, Metal Sonic */

int sa2v_ld_decide(int opt, int charid2, int count, const int8_t items[8], int8_t selected, uint32_t press, int action_pressed) {
    if (!opt || !ld_char_ok(charid2) || count <= 0 || count > 8) return SA2V_LD_ORIG;
    int i = 0;
    while (i < count && items[i] != selected) i++;          /* the game's selection rule (0x723150..0x723168) */
    const int action = i == count ? items[0] : selected;
    if (action != LD_ACT_LIGHTDASH) return SA2V_LD_ORIG;
    if (press & LD_BTN_Y) return SA2V_LD_PERFORM;
    return action_pressed ? SA2V_LD_SKIP : SA2V_LD_ORIG;
}

int sa2v_ld_eval(const uint8_t *g, uint32_t co2, int opt) {
    if (!opt || !co2) return SA2V_LD_ORIG;                  /* option off: one branch, nothing read */
    const int p = (int8_t)g[co2];
    if (p < 0 || p > 3) return SA2V_LD_ORIG;
    const uint8_t *c = g + LD_CONTROLLERS + 0x34u * (uint32_t)p + 0x10u;
    const uint32_t press = (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
    return sa2v_ld_decide(opt, (int8_t)g[co2 + 3], (int8_t)g[co2 + 0xC], (const int8_t *)(g + co2 + 4), (int8_t)g[co2 + 0xD],
                          press, g[LD_ACTION_PRESSED + (uint32_t)p] != 0);
}

static uint32_t ld_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void ld_wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
int sa2v_ld_prompt_eval(const uint8_t *g, uint32_t window, uint32_t caller, uint32_t quad, int opt) {
    if (!opt || caller != 0x00794C95u || quad != 0x0096F018u || !window) return 0;
    const int p = (int8_t)g[window];
    if (p < 0 || p > 3) return 0;
    const uint32_t co2 = ld_rd32(g + 0x01DE9600u + 4u * (uint32_t)p);
    if (!co2 || (int8_t)g[co2] != p) return 0;
    return sa2v_ld_decide(1, (int8_t)g[co2 + 3u], (int8_t)g[co2 + 0xCu], (const int8_t *)(g + co2 + 4u),
                          (int8_t)g[co2 + 0xDu], LD_BTN_Y, 0) == SA2V_LD_PERFORM;
}
/* the owned texlist is still the 1-texture Triangle list (the game frees every loaded texlist at a stage end: hand test 6d, Vita 2026-11-05, the
 * glyph fell back to Circle in the second stage of both boots: "owned texlist unavailable or original glyph unexpected" 246.989 / 487.410) */
int sa2v_ld_texlist_ok(const uint8_t *g, uint32_t tl) {
    if (!tl || ld_rd32(g + tl + 4u) != 1u) return 0;
    const uint32_t names = ld_rd32(g + tl);
    if (!names) return 0;
    const uint32_t entry = ld_rd32(g + names + 8u);
    if (!entry) return 0;
    const uint32_t tx = ld_rd32(g + entry + 0xCu);
    if (!tx || ld_rd32(g + tx) != LD_TRI_GBIX || (int32_t)ld_rd32(g + tx + 0x24u) <= 0) return 0;
    const uint32_t wrap = ld_rd32(g + tx + 0x20u);
    return wrap && ld_rd32(g + wrap + 0xCu);
}
int sa2v_ld_prompt_begin(uint8_t *g, uint32_t ctx, uint32_t tl, uint32_t saved[2]) {
    if (!ctx || !tl || ld_rd32(g + tl + 4u) != 1u) return 0;
    const uint32_t names = ld_rd32(g + tl);
    if (!names) return 0;
    const uint32_t entry = ld_rd32(g + names + 8u);
    if (!entry) return 0;
    const uint32_t tx = ld_rd32(g + entry + 0xCu), old = ld_rd32(g + ctx + 8u);
    if (!tx || old < 4u || ld_rd32(g + old - 4u) != 0x13A0u || ld_rd32(g + tx) != LD_TRI_GBIX ||
        (int32_t)ld_rd32(g + tx + 0x24u) <= 0) return 0;
    const uint32_t wrap = ld_rd32(g + tx + 0x20u);
    if (!wrap || !ld_rd32(g + wrap + 0xCu)) return 0;
    saved[0] = old; saved[1] = ld_rd32(g + ctx + 0x14u);
    ld_wr32(g + ctx + 8u, tx + 4u); ld_wr32(g + ctx + 0x14u, LD_TRI_GBIX);
    return 1;
}
void sa2v_ld_prompt_end(uint8_t *g, uint32_t ctx, const uint32_t saved[2]) {
    ld_wr32(g + ctx + 8u, saved[0]); ld_wr32(g + ctx + 0x14u, saved[1]);
}

#if !defined(SA2V_LIGHTDASH_TEST)
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_menu.h"
#include "sa2v_glue.h"

/* GNU --wrap=sub_77f6b0 keeps the original translated object intact. Only the one-prompt glyph draw is intercepted:
 * original 0x7951A0 keeps its window data in ESI; 0x7945C0 saves that ESI at entryESP-0x30, then calls 0x77F6B0
 * with one pushed arg and return address, so [currentESP+0xC] names that saved window. The quad is 0x96F018;
 * the text/background draws use other quad addresses. The lookup just above this call selects GBIX 0x13A0, which
 * console.inf names actionw02. These guards prevent changing any other action, player, prompt or shared texture. */
void *__real_sub_77f6b0(void *state, uint32_t pc, void *memory);
static uint32_t ld_prompt_tl;
static int ld_prompt_tried, ld_prompt_fallback;
static int ld_glyph_ok;   /* the Triangle glyph is on screen for the prompt: only then are B / X refused for Light Dash (a Circle prompt that does nothing was the hand-test report) */
static uint32_t ld_prompt_draws;
static void ld_prompt_log(const char *line) { if (sa2v_lightdash_log) sa2v_lightdash_log(line); }
static int ld_mode4_seen;
void sa2v_lightdash_frame(void *state, void *memory) {
    uint8_t *g = memory;
    if (!sa2v_opt.light_dash_tri || !sa2v_opt.ps_buttons) return;
    if (GM32(g, 0x0174B040u) != 4u) { ld_mode4_seen = 0; return; }      /* StartLevel */
    if (ld_mode4_seen) return;
    ld_mode4_seen = 1;
    if (ld_prompt_tried) {                                                /* a later stage: the game freed the texlists of the last one */
        if (sa2v_ld_texlist_ok(g, ld_prompt_tl)) return;
        ld_prompt_log("LIGHTDASH glyph: the owned texlist is gone after the last stage; loading it again");
        ld_prompt_tl = 0; ld_prompt_fallback = 0; ld_glyph_ok = 0;
    }
    ld_prompt_tried = 1;
#if defined(__vita__)
    const char *pack = "ux0:data/sa2v/mods/sa2v_lightdash.pak";
#else
    const char *pack = "build/sa2v_lightdash.pak";
#endif
    FILE *f = fopen(pack, "rb");
    if (!f) { ld_prompt_log("LIGHTDASH glyph: standalone pack missing; original action glyph retained"); return; }
    fclose(f);
    static uint8_t saved[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(saved, state, sizeof saved);
    sa2v_menu_pak_redirect("sa2v_lightdash", pack);
    ld_prompt_tl = sa2v_menu_load_texlist(state, g, "sa2v_lightdash");
    memcpy(state, saved, sizeof saved);
    ld_glyph_ok = ld_prompt_tl != 0;
    ld_prompt_log(ld_prompt_tl ? "LIGHTDASH glyph: own 64x64 Triangle texlist loaded at StartLevel (reloaded when a stage has freed it)" :
                                "LIGHTDASH glyph: load failed; original action glyph retained");
}
extern void *sub_41b1f0(void *, uint32_t, void *);
extern void *sub_429070(void *, uint32_t, void *);
extern void *sub_429170(void *, uint32_t, void *);
extern void *sub_4292e0(void *, uint32_t, void *);
extern void *sub_4293b0(void *, uint32_t, void *);
extern void *sub_41c070(void *, uint32_t, void *);
static inline void ld_call0(uint8_t *s, uint8_t *g, void *(*fn)(void *, uint32_t, void *), uint32_t va, uint32_t ret) {
    const uint32_t e = gc_rd32(s + GC_ESP) - 4u;
    gc_wr32(g + e, ret); gc_wr32(s + GC_ESP, e); fn(s, va, g);
}
/* Wave 15 Lever 1B: pure native C replacement for Remill-lifted 0x77F6B0 (4-vert textured quad, 101 callers: HUD/radar/sprites) */
static void *native_77f6b0(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    const uint32_t vptr = gc_rd32(s + GC_EAX);
    const uint32_t alpha_flag = GM32(g, esp0 + 4u);
    const uint32_t prev_79c = GM32(g, 0x01A5579Cu);
    const uint32_t sv_ebx = gc_rd32(s + GC_EBX), sv_ebp = gc_rd32(s + GC_EBP);
    const uint32_t sv_esi = gc_rd32(s + GC_ESI), sv_edi = gc_rd32(s + GC_EDI);
    gc_wr32(s + GC_EAX, 0u);
    ld_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0077F6C8u);
    ld_call0(s, g, sub_429070, 0x00429070u, 0x0077F6CDu);
    gc_wr32(g + 0x01A557A4u, 3u);
    gc_wr32(g + 0x01A557A8u, 0u); gc_wr32(g + 0x01A557ACu, 0u);
    gc_wr32(g + 0x01A557B0u, 0u); gc_wr32(g + 0x01A557B4u, 0u);
    if (alpha_flag) {
        ld_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077F6FCu);
        ld_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077F701u);
    } else {
        ld_call0(s, g, sub_429170, 0x00429170u, 0x0077F708u);
    }
    uint32_t off = GM32(g, 0x01933F0Cu);
    const uint32_t base = GM32(g, 0x01933EF8u);
    gc_wr32(g + 0x01A557A4u, 0u);
    gc_wr32(g + 0x01933EFCu, 0x98u);
    gc_wr32(g + 0x01933F00u, 0u);
    gc_wr32(g + 0x01933F04u, 4u);
    gc_wr32(g + 0x01933F08u, off);
    gc_wr32(g + 0x01933F10u, 0u);
    gc_wr32(g + 0x01933F14u, 0u);
    uint32_t src = vptr;
    for (unsigned i = 0; i < 4u; i++, src += 0x18u, off += 0x18u) {
        float x, y, z;
        memcpy(&x, g + src, 4); memcpy(&y, g + src + 4u, 4); memcpy(&z, g + src + 8u, 4);
        const float invz = (float)(-1.0 / (double)z);
        const float ox = x * invz, oy = y * invz;
        uint8_t *d = g + base + off;
        memcpy(d, &ox, 4); memcpy(d + 4u, &oy, 4); memcpy(d + 8u, &invz, 4);
        memcpy(d + 12u, g + src + 0x14u, 4);
        memcpy(d + 16u, g + src + 0x0Cu, 8);
    }
    gc_wr32(g + 0x01933F0Cu, off);
    ld_call0(s, g, sub_41c070, 0x0041C070u, 0x0077F7DEu);
    gc_wr32(s + GC_EAX, prev_79c);
    gc_wr32(s + GC_EBX, sv_ebx); gc_wr32(s + GC_EBP, sv_ebp);
    gc_wr32(s + GC_ESI, sv_esi); gc_wr32(s + GC_EDI, sv_edi);
    gc_wr32(s + GC_ESP, esp0);
    return sub_41b1f0(state, 0x0041B1F0u, memory);
}
void *__wrap_sub_77f6b0(void *state, uint32_t pc, void *memory) {
    (void)pc;
    if (__builtin_expect(!sa2v_opt.light_dash_tri || !sa2v_opt.ps_buttons, 1)) return native_77f6b0(state, memory);
    uint8_t *g = memory, *s = state;
    const uint32_t esp = gc_rd32(s + GC_ESP), caller = GM32(g, esp), quad = gc_rd32(s + GC_EAX);
    if (caller != 0x00794C95u || quad != 0x0096F018u ||
        !sa2v_ld_prompt_eval(g, GM32(g, esp + 0xCu), caller, quad, 1)) return native_77f6b0(state, memory);
    const uint32_t ctx = GM32(g, 0x02670544u);
    uint32_t saved[2];
    if (!sa2v_ld_prompt_begin(g, ctx, ld_prompt_tl, saved)) {
        ld_glyph_ok = 0;                                  /* the prompt shows Circle: Circle / Square must then perform the Light Dash as in vanilla */
        if (!ld_prompt_fallback++) ld_prompt_log("LIGHTDASH glyph: owned texlist unavailable or original glyph unexpected; retained original");
        return native_77f6b0(state, memory);
    }
    void *result = native_77f6b0(state, memory);
    sa2v_ld_prompt_end(g, ctx, saved);
    /* Restore the actual primary material/binding as well as the Ninja fields, so a following draw that inherits
     * texture state sees the original Circle. 0x4291B0 rebuilds it from ctx+8 (0x41FA60, primary stage0); 0x4243F0
     * alone would bind secondary stage1. Preserve ALL post-draw CPU state, including x87 status/control/stack. */
    static uint8_t after[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(after, s, sizeof after);
    gc_call(state, 0x004291B0u, NULL, 0, NULL);
    memcpy(s, after, sizeof after);
    if (++ld_prompt_draws <= 4u) ld_prompt_log("LIGHTDASH glyph: Triangle drawn for action 0x3B; original texture/state restored");
    return result;
}

/* Sonic_CheckActionWindow 0x7230E0; the translated body is linked renamed lds_7230e0 */
void *lds_7230e0(void *state, uint32_t pc, void *memory);
/* feature path out of line: the off path stays a load + compare + tail jump (docs/features/DE_ZERO_COST.md) */
static __attribute__((noinline)) void *ld_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t co2 = gc_rd32(s + GC_ECX);
    const int d = sa2v_ld_eval(g, co2, 1);
    if (d == SA2V_LD_SKIP && !ld_glyph_ok) return lds_7230e0(state, pc, memory);   /* no Triangle glyph: the prompt says Circle, so Circle works */
    if (d == SA2V_LD_ORIG) return lds_7230e0(state, pc, memory);
    g[co2 + 0xE] = LD_ACT_LIGHTDASH;                       /* as the game does before acting (0x72316C) */
    if (d == SA2V_LD_SKIP) return gc_return(state, memory, 0);
    const uint32_t sonic = GM32(g, gc_rd32(s + GC_ESP) + 4u), data1 = gc_rd32(s + GC_EAX);
    gc_regs r = { GC_SET_EAX | GC_SET_ECX | GC_SET_EDX, sonic, data1, co2, 0, 0, 0 };
    gc_call(state, LD_PERFORM_FN, &r, 0, NULL);
    sa2v_lightdash_count++;
    if (sa2v_lightdash_log && sa2v_lightdash_count <= 50) {   /* hardware evidence; a light dash is rare, the cap bounds the log */
        char m[96]; snprintf(m, sizeof m, "LIGHTDASH Triangle: performed (#%u, player %d)", (unsigned)sa2v_lightdash_count, (int8_t)g[co2]);
        sa2v_lightdash_log(m);
    }
    return gc_return(state, memory, 1);
}
void *sub_7230e0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sa2v_opt.light_dash_tri, 1)) return lds_7230e0(state, pc, memory);
    return ld_on(state, pc, memory);
}
#endif
