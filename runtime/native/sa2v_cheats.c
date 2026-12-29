/* sa2v_cheats.c: Infinite Lives + test cheats (Jast 2026-11-16).
 *
 * Infinite Lives (a normal gameplay option): LifeCount word[2] at 0x174B024 is held at 99 every frame, so a death
 * (dec at 0x43D7FD) never reaches the game-over test. The HUD number is drawn by 0x44EB00 (EAX = the number object);
 * for the life counter's object (0x173B63C) the draw is skipped while the option is on, so the life ICON stays (it is
 * drawn by the caller 0x44E4C0 before the tail call) and the digits disappear. Nothing new is drawn: no new textures,
 * so nothing to pre-cache. Wiring (Vita build): add this file and -Wl,--wrap=sub_44eb00.
 *
 * Unlock Everything / All Emblems (TEST ONLY, compiled out with -DSA2V_NO_CHEATS): reuse the existing test aid of
 * sa2v_bootstage.c (sa2v_bootstage_unlock_all = every stage rank, upgrades, Super forms, boss fights, characters open
 * in memory) and, because it is on, the two save functions 0x4436A0 / 0x426760 return at once: the player's real save
 * on the card is NEVER written while a test cheat is on (so there is nothing to back up or restore). Shop items:
 * sa2v_shop_owns() answers yes for every known item (see sa2v_shop.c); the per-save shop file is not written either.
 * All Emblems sets, in memory only, the 180 flags that 0x445A40 counts (AUDIT_EMBLEMS.md section 1): Ranks[0..4] of the
 * 29 levels in the table at 0x173D080 (145), Levels[60] / [61] Ranks (10), 0x1DEF824-828, 0x1DEF831-834 (9), kart
 * emblems 0x1DEF5BC / 5C9 / 5D6 (3), and the 13 flags 0x1DEFA8D..99; plus the stored byte 0x1DEC60E = 180. */
#include "sa2v_cheats.h"
#include "sa2v_options.h"
#include "sa2v_guestcall.h"

extern int sa2v_bootstage_unlock_all;
unsigned sa2v_cheats_digits_hidden;

static int wr_ok(uint32_t hi, uint32_t a, uint32_t n) { return a >= 0x1000u && (uint64_t)a + n <= hi; }

#ifndef SA2V_NO_CHEATS
static void give_emblems(uint8_t *g, uint32_t hi) {
    static const uint32_t SAVE_LEVELS = 0x1DEC638u, TABLE = 0x173D080u, EMBLEM_BYTE = 0x1DEC60Eu;
    if (!wr_ok(hi, 0x1DEFA9Au, 1) || !wr_ok(hi, TABLE, 29u * 4u)) return;
    for (unsigned i = 0; i < 29; i++) {
        const uint32_t lv = gc_rd32(g + TABLE + 4u * i);
        if (lv < 62u && wr_ok(hi, SAVE_LEVELS + 0xC4u * lv, 5)) for (unsigned m = 0; m < 5; m++) g[SAVE_LEVELS + 0xC4u * lv + m] |= 1u;
    }
    for (unsigned lv = 60; lv <= 61; lv++) for (unsigned m = 0; m < 5; m++) g[SAVE_LEVELS + 0xC4u * lv + m] |= 1u;
    for (uint32_t a = 0x1DEF824u; a <= 0x1DEF828u; a++) g[a] = 1;
    for (uint32_t a = 0x1DEF831u; a <= 0x1DEF834u; a++) g[a] = 1;
    g[0x1DEF5BCu] = g[0x1DEF5C9u] = g[0x1DEF5D6u] = 1;
    for (uint32_t a = 0x1DEFA8Du; a <= 0x1DEFA99u; a++) g[a] = 1;
    g[EMBLEM_BYTE] = 180;
}
#endif

void sa2v_cheats_frame_mem(uint8_t *g, uint32_t hi, int infinite_lives, int unlock_all, int emblems) {
    if (!g) return;
    if (infinite_lives && wr_ok(hi, SA2V_LIVES_ADDR, 4)) {
        gc_wr16(g + SA2V_LIVES_ADDR, SA2V_LIVES_HELD);
        gc_wr16(g + SA2V_LIVES_ADDR + 2u, SA2V_LIVES_HELD);
    }
#ifndef SA2V_NO_CHEATS
    if (unlock_all || emblems) sa2v_bootstage_unlock_all = 1;   /* the test aid: in-memory unlock + saves skipped */
    if (emblems) give_emblems(g, hi);
#else
    (void)unlock_all; (void)emblems;
#endif
}

int sa2v_hud_hide_life_digits;   /* read by the HUD mover (runtime/d3d9/sa2v_hud.c) */
void sa2v_cheats_frame(void *memory) {
    sa2v_hud_hide_life_digits = sa2v_opt.infinite_lives;
#ifndef SA2V_NO_CHEATS
    sa2v_cheats_frame_mem((uint8_t *)memory, 0x0A000000u, sa2v_opt.infinite_lives, sa2v_opt.cheat_unlock_all, sa2v_opt.cheat_emblems);
#else
    sa2v_cheats_frame_mem((uint8_t *)memory, 0x0A000000u, sa2v_opt.infinite_lives, 0, 0);
#endif
}

int sa2v_cheats_nosave(void) {
#ifndef SA2V_NO_CHEATS
    return sa2v_opt.cheat_unlock_all || sa2v_opt.cheat_emblems;
#else
    return 0;
#endif
}

/* Immortal Chao. 0x562A20 is the Chao "life is over" check (single caller 0x562BB4; esi = Chao task, edi = timer float*):
 * with Lifespan1 (ChaoData +0x8A, remaining life; Chao Island offsets, VERIFIED in the code at 0x562A32) == 0 it starts the death
 * behaviour 0x568F60, whose end (0x568570: ChaoData +0x8E Reincarnations++) turns the Chao back into an egg. Nothing else sets 0x568F60
 * (xrefs: 0x562A49 only, the others are compares). With the option on this check is skipped (plain ret) and Lifespan1 is kept >= 1. */
unsigned sa2v_cheats_deaths_blocked;
int sa2v_cheats_chao_immortal_mem(uint8_t *g, uint32_t hi, uint32_t task) {
    if (!wr_ok(hi, task + 0x34u, 4)) return 0;
    const uint32_t w = gc_rd32(g + task + 0x34u);
    if (!wr_ok(hi, w + 0x5Cu, 4)) return 0;
    const uint32_t d = gc_rd32(g + w + 0x5Cu);
    if (!wr_ok(hi, d + 0x8Au, 4)) return 0;
    if (gc_rd16(g + d + 0x8Au) == 0) gc_wr16(g + d + 0x8Au, 1);
    return 1;
}
void *__real_sub_562a20(void *state, uint32_t pc, void *memory);
void *__wrap_sub_562a20(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state;
    if (sa2v_opt.chao_immortal && sa2v_cheats_chao_immortal_mem((uint8_t *)memory, 0x0A000000u, gc_rd32(s + GC_ESI))) {
        gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
        sa2v_cheats_deaths_blocked++;
        return memory;
    }
    return __real_sub_562a20(state, pc, memory);
}

/* ---- Wave 35B: Hoisted native HUD digit draw (0x44EB00) + countdown timer (0x451B70) ---- */
void *__real_sub_44eb00(void *state, uint32_t pc, void *memory);

#if defined(SA2V_HAVE_MODS)
typedef void *hud_gfn(void *, uint32_t, void *);
extern hud_gfn sub_41b1f0, sub_429070, sub_4293b0, sub_4292e0, sub_4291b0, sub_41c070, sub_42a870, sub_426420;
extern volatile uint32_t sa2v_cur_fn;
extern int sa2v_d3d9_ptcl_draw_up(uint32_t decl_addr, int set_decl, uint32_t count,
                                  uint32_t guest_ptr, uint32_t stride, const void *alias, const void *src) __attribute__((weak));

static inline float hud_ldf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline void  hud_stf(uint8_t *p, float v) { memcpy(p, &v, 4); }
static inline void hud_call0(uint8_t *s, uint8_t *g, hud_gfn *fn, uint32_t va, uint32_t ret, uint32_t self) {
    const uint32_t e = gc_rd32(s + GC_ESP) - 4u;
    gc_wr32(g + e, ret);
    gc_wr32(s + GC_ESP, e);
    fn(s, va, g);
    sa2v_cur_fn = self;
}

typedef struct {
    uint32_t saved_79c;
    uint32_t last_surf;
    int      started;
    int      last_is_fmtE;
    int      decl_set;
} hud2d_sess;

static void hud2d_draw_num(uint8_t *s, uint8_t *g, uint32_t obj, hud2d_sess *sess, uint32_t self) {
    const uint8_t flags = g[obj + 0u];
    const uint8_t fmt   = g[obj + 1u];
    const uint32_t val0 = gc_rd32(g + obj + 8u);
    const uint32_t col  = gc_rd32(g + obj + 0x1Cu);

    uint32_t cur = val0;
    uint32_t cnt_val = val0;
    if (flags & 0x08u) {
        const uint32_t maxv = gc_rd32(g + obj + 4u);
        if (cur > maxv) cur = maxv;
        cnt_val = maxv;
    }
    int32_t ndigits = 1;
    for (int32_t t = (int32_t)cnt_val; t >= 10; t /= 10) ndigits++;

    const float sc = (flags & 0x01u) ? hud_ldf(g + obj + 0x18u) : 1.0f;
    const float z  = (flags & 0x80u)
        ? 1.0f
        : (float)(0.909089982509613 - (double)(fmt & 7u) * 9.999999747378752e-6);
    const float y_off = (fmt & 0x10u) ? 0.0f
        : (float)(((fmt & 0x20u) ? -32.0 : -16.0) * (double)sc);
    const double gw_d = (double)sc * 32.0;
    const float x_off = (fmt & 0x80u) ? (float)((double)(ndigits - 1) * gw_d)
                      : (fmt & 0x40u) ? (float)gw_d
                                      : (float)((double)(ndigits - 1) * gw_d * 0.5);
    const float gw = (float)gw_d;

    const float bx = hud_ldf(g + 0x01A559E4u);
    const float by = hud_ldf(g + 0x01733ABCu);
    const float x_base = hud_ldf(g + obj + 0x0Cu) + x_off;
    const float y_base = hud_ldf(g + obj + 0x10u) + y_off;
    float x0 = bx + x_base;
    float x1 = bx + (x_base + gw);
    const float y0 = by + y_base;
    const float y1 = by + (y_base + gw);

    const uint32_t ctx = gc_rd32(g + 0x02670544u);
    gc_wr32(g + ctx + 0x20u, 0x0171A64Cu);

    const float invz = (float)(-1.0 / (double)z);
    const float oy0 = y0 * invz, oy1 = y1 * invz;
    const int is_colon = (flags & 0x20u) != 0u;
    const int zero_pad = (flags & 0x40u) != 0u;
    int do_draw = 1;

    for (int32_t rem = ndigits; rem > 0; rem--) {
        uint32_t dig;
        if (is_colon) {
            dig = 10u;
        } else {
            dig = cur % 10u;
            cur /= 10u;
        }
        if (do_draw) {
            const uint32_t cnow   = gc_rd32(g + 0x02670544u);
            const uint32_t tl_arr = gc_rd32(g + gc_rd32(g + cnow + 0x20u));
            const uint32_t texobj = gc_rd32(g + tl_arr + dig * 12u + 8u);
            const uint32_t surf   = gc_rd32(g + texobj + 0x0Cu);
            const uint32_t surf4  = surf + 4u;
            gc_wr32(g + cnow + 0x28u, dig);
            gc_wr32(g + cnow + 0x08u, surf4);
            gc_wr32(g + cnow + 0x14u, gc_rd32(g + surf));

            if (!sess->started) {
                sess->saved_79c = gc_rd32(g + 0x01A5579Cu);
                gc_wr32(s + GC_EAX, 0u);
                hud_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0077F6C8u, self);
                hud_call0(s, g, sub_429070, 0x00429070u, 0x0077F6CDu, self);
                gc_wr32(g + 0x01A557A4u, 3u);
                gc_wr32(g + 0x01A557A8u, 0u); gc_wr32(g + 0x01A557ACu, 0u);
                gc_wr32(g + 0x01A557B0u, 0u); gc_wr32(g + 0x01A557B4u, 0u);
                hud_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077F6FCu, self);
                hud_call0(s, g, sub_4292e0, 0x004292E0u, 0x0077F701u, self);
                sess->started = 1;
                sess->last_surf = surf4;
                sess->last_is_fmtE = (gc_rd32(g + surf4) == 0xEu);
            } else if (surf4 != sess->last_surf) {
                const int is_fmtE = (gc_rd32(g + surf4) == 0xEu);
                if (is_fmtE != sess->last_is_fmtE) {
                    hud_call0(s, g, sub_4293b0, 0x004293B0u, 0x0077F6FCu, self);
                    sess->last_is_fmtE = is_fmtE;
                }
                hud_call0(s, g, sub_4291b0, 0x004291B0u, 0x00429479u, self);
                sess->last_surf = surf4;
            }

            const float ox0 = x0 * invz, ox1 = x1 * invz;
            const uint32_t base = gc_rd32(g + 0x01933EF8u);
            const uint32_t off  = gc_rd32(g + 0x01933F0Cu);
            uint8_t *d = g + base + off;
            hud_stf(d +  0u, ox0); hud_stf(d +  4u, oy0); hud_stf(d +  8u, invz); gc_wr32(d + 12u, col); hud_stf(d + 16u, 0.0f); hud_stf(d + 20u, 0.0f);
            hud_stf(d + 24u, ox0); hud_stf(d + 28u, oy1); hud_stf(d + 32u, invz); gc_wr32(d + 36u, col); hud_stf(d + 40u, 0.0f); hud_stf(d + 44u, 1.0f);
            hud_stf(d + 48u, ox1); hud_stf(d + 52u, oy0); hud_stf(d + 56u, invz); gc_wr32(d + 60u, col); hud_stf(d + 64u, 1.0f); hud_stf(d + 68u, 0.0f);
            hud_stf(d + 72u, ox1); hud_stf(d + 76u, oy1); hud_stf(d + 80u, invz); gc_wr32(d + 84u, col); hud_stf(d + 88u, 1.0f); hud_stf(d + 92u, 1.0f);
            gc_wr32(g + 0x01933F0Cu, off + 96u);

            const uint32_t w_dev = gc_rd32(g + 0x01A557C0u), fmt = gc_rd32(g + 0x0174F7E8u);
            const uint32_t decl = (w_dev >= 0x10000u && fmt >= 0x10000u && gc_rd32(g + fmt + 0x24u) == 24u) ? gc_rd32(g + fmt + 0x1Cu) : 0u;
            const int decl_cached = decl && g[w_dev + 0x374u] && gc_rd32(g + w_dev + 0x60u) == decl;
            if (&sa2v_d3d9_ptcl_draw_up && decl &&
                sa2v_d3d9_ptcl_draw_up(decl, !decl_cached, 2u, base + off, 24u, NULL, NULL)) {
                gc_wr32(g + w_dev + 0x60u, decl); gc_wr32(g + w_dev + 0x64u, 0u);
                sess->decl_set = 1;
            } else {
                gc_wr32(g + 0x01933EFCu, 0x98u);
                gc_wr32(g + 0x01933F00u, 0u);
                gc_wr32(g + 0x01933F04u, 4u);
                gc_wr32(g + 0x01933F08u, off);
                gc_wr32(g + 0x01933F10u, 0u);
                gc_wr32(g + 0x01933F14u, 0u);
                hud_call0(s, g, sub_41c070, 0x0041C070u, 0x0077F7DEu, self);
                sess->decl_set = 1;
            }
        }
        do_draw = (zero_pad || cur != 0u);
        x0 -= gw;
        x1 -= gw;
    }
}

static inline void hud2d_end(uint8_t *s, uint8_t *g, hud2d_sess *sess, uint32_t self) {
    if (!sess->started) return;
    gc_wr32(g + 0x01A557A4u, 0u);
    gc_wr32(g + 0x01933EFCu, 0u); gc_wr32(g + 0x01933F00u, 0u); gc_wr32(g + 0x01933F04u, 0u);
    gc_wr32(g + 0x01933F08u, 0u); gc_wr32(g + 0x01933F10u, 0u); gc_wr32(g + 0x01933F14u, 0u);
    gc_wr32(s + GC_EAX, sess->saved_79c);
    hud_call0(s, g, sub_41b1f0, 0x0041B1F0u, 0x0077F7E9u, self);
}
#endif /* SA2V_HAVE_MODS */

/* HUD number draw 0x44EB00: skipped for the life counter while Infinite Lives is on (plain ret: pop the return address) */
__attribute__((used, retain, hot))
void *__wrap_sub_44eb00(void *state, uint32_t pc, void *memory) {
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t obj = gc_rd32(s + GC_EAX);
    if (sa2v_opt.infinite_lives && obj == SA2V_LIFE_NUM_OBJ) {
        gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
        sa2v_cheats_digits_hidden++;
        return memory;
    }
#if defined(SA2V_HAVE_MODS)
    if (g[obj] & 0x10u) return __real_sub_44eb00(state, pc, memory);
    const uint32_t SELF = 0x0044EB00u; sa2v_cur_fn = SELF;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    const uint32_t sv_ebx = gc_rd32(s + GC_EBX), sv_ebp = gc_rd32(s + GC_EBP);
    const uint32_t sv_esi = gc_rd32(s + GC_ESI), sv_edi = gc_rd32(s + GC_EDI);
    hud2d_sess sess = { 0u, 0u, 0, 0, 0 };
    hud2d_draw_num(s, g, obj, &sess, SELF);
    hud2d_end(s, g, &sess, SELF);
    gc_wr32(s + GC_EBX, sv_ebx); gc_wr32(s + GC_EBP, sv_ebp);
    gc_wr32(s + GC_ESI, sv_esi); gc_wr32(s + GC_EDI, sv_edi);
    gc_wr32(s + GC_ESP, esp0 + 4u);
    return memory;
#else
    return __real_sub_44eb00(state, pc, memory);
#endif
}

#if defined(SA2V_HAVE_MODS)
/* Countdown timer HUD display 0x451B70: shares one hoisted 2D session across all 5 HUD number calls */
__attribute__((used, retain, hot))
void *__wrap_sub_451b70(void *state, uint32_t pc, void *memory) {
    (void)pc;
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t SELF = 0x00451B70u; sa2v_cur_fn = SELF;
    const uint32_t esp0 = gc_rd32(s + GC_ESP);
    const uint32_t task = gc_rd32(g + esp0 + 4u);
    const uint32_t data = gc_rd32(g + task + 0x40u);

    if (g[0x0174AFF9u] != 0u || g[0x0174AFD4u] != 0u || gc_rd16(g + 0x01934BE0u) == 2u) {
        gc_wr32(s + GC_ESP, esp0 + 4u);
        return memory;
    }

    int32_t rem_frm = 60 - (int32_t)(int8_t)g[0x0174AFDDu];
    int32_t rem_min = (int32_t)(int8_t)g[data + 0u] - (int32_t)(int8_t)g[0x0174AFDBu];
    int32_t rem_sec = (int32_t)(int8_t)g[data + 1u] - (int32_t)(int8_t)g[0x0174AFDCu];
    if ((uint32_t)(rem_frm - 1) <= 0x3Au) rem_sec--;
    if (rem_sec < 0) { rem_sec += 60; rem_min--; }
    if (rem_min < 0) { rem_min = 0; rem_sec = 0; rem_frm = 0; }

    if (g[0x0174AFCBu] == 0u) {
        gc_wr32(s + GC_ESP, esp0 + 4u);
        return memory;
    }

    const uint32_t sv_ebx = gc_rd32(s + GC_EBX), sv_ebp = gc_rd32(s + GC_EBP);
    const uint32_t sv_esi = gc_rd32(s + GC_ESI), sv_edi = gc_rd32(s + GC_EDI);

    uint8_t bl = g[0x0174B03Cu];
    g[0x025EFFCCu] = 0u;
    hud_call0(s, g, sub_42a870, 0x0042A870u, 0x00451C07u, SELF);
    {
        const uint32_t sp = esp0 - 8u;
        gc_wr32(g + sp + 4u, 0u);
        gc_wr32(g + sp, 0x00451C13u);
        gc_wr32(s + GC_EAX, 8u);
        gc_wr32(s + GC_ESP, sp);
        sub_426420(s, 0x00426420u, g);
        sa2v_cur_fn = SELF;
        gc_wr32(s + GC_ESP, esp0);
    }

    const uint32_t ctx = gc_rd32(g + 0x02670544u);
    gc_wr32(g + ctx + 0x0Cu, (gc_rd32(g + ctx + 0x0Cu) & 0xF7FFFFFFu) | 0x14000000u);
    gc_wr32(g + ctx + 0x20u, 0x0171A64Cu);

    uint32_t col;
    if (rem_min == 0 && rem_sec == 0 && rem_frm == 0) {
        col = 0xFFFF0000u;
    } else {
        if (rem_min == 0 && rem_sec <= 15) {
            bl = (bl & 8u) ? (uint8_t)(((bl & 0xF0u) - bl + 0x0Fu) << 4)
                           : (uint8_t)((bl - (bl & 0xF0u)) << 4);
        } else if (rem_min <= 0) {
            bl = (bl & 0x10u) ? (uint8_t)(((bl & 0xE0u) - bl + 0x1Fu) << 3)
                              : (uint8_t)((bl - (bl & 0xE0u)) << 3);
        } else {
            if (bl >= 0xC0u)      bl = (uint8_t)(0xFFu - bl);
            else if (bl >= 0x80u) bl = (uint8_t)(bl - 0x80u);
            else if (bl >= 0x40u) bl = (uint8_t)(0x7Fu - bl);
            bl = (uint8_t)((bl << 1) + 0x80u);
        }
        col = 0xFFFF0000u | ((uint32_t)bl << 8);
    }
    gc_wr32(g + 0x0173CA6Cu, col);
    gc_wr32(g + 0x0173CA8Cu, col);
    gc_wr32(g + 0x0173CAACu, col);
    gc_wr32(g + 0x0173CACCu, col);
    gc_wr32(g + 0x0173CAECu, col);

    const uint8_t f_num = g[0x0174AFFAu] ? 0x49u : 0xC9u;
    const uint8_t f_col = g[0x0174AFFAu] ? 0x21u : 0xA1u;
    g[0x0173CAD0u] = f_num; g[0x0173CA90u] = f_num; g[0x0173CA50u] = f_num;
    g[0x0173CAB0u] = f_col; g[0x0173CA70u] = f_col;

    gc_wr32(g + 0x0173CA58u, (uint32_t)rem_min);
    gc_wr32(g + 0x0173CA98u, (uint32_t)rem_sec);

    const float cs_f = (float)((double)(60 - rem_frm) * 100.0 * 0.016659999266266823);
    const int32_t cs_i = (int32_t)__builtin_truncf(cs_f);
    uint32_t cs = (uint32_t)(100 - cs_i);
    if (cs >= 100u) cs = 0u;
    gc_wr32(g + 0x0173CAD8u, cs);

    const float saved_bias = hud_ldf(g + 0x01A559E4u);
    hud_stf(g + 0x01A559E4u, saved_bias - (saved_bias + saved_bias));

    hud2d_sess sess = { 0u, 0u, 0, 0, 0 };
    hud2d_draw_num(s, g, 0x0173CA50u, &sess, SELF);
    hud2d_draw_num(s, g, 0x0173CA70u, &sess, SELF);
    hud2d_draw_num(s, g, 0x0173CA90u, &sess, SELF);
    hud2d_draw_num(s, g, 0x0173CAB0u, &sess, SELF);
    hud2d_draw_num(s, g, 0x0173CAD0u, &sess, SELF);
    hud2d_end(s, g, &sess, SELF);

    hud_stf(g + 0x01A559E4u, saved_bias);
    g[0x025EFFCCu] = 1u;
    hud_call0(s, g, sub_42a870, 0x0042A870u, 0x00451DE7u, SELF);

    gc_wr32(s + GC_EBX, sv_ebx); gc_wr32(s + GC_EBP, sv_ebp);
    gc_wr32(s + GC_ESI, sv_esi); gc_wr32(s + GC_EDI, sv_edi);
    gc_wr32(s + GC_ESP, esp0 + 4u);
    return memory;
}
#endif /* SA2V_HAVE_MODS */
