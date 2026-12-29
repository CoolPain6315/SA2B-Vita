/* sa2v_homingtp.c: Shadow Teleport Homing (option homing_teleport, SA2B-Vita only). See docs/HOMING_TELEPORT_RETICLE_PLAN.md
 * for the disassembly facts (game-files/steam/sonic2app.exe.unpacked.exe).
 *   0x720F00: EAX = data1, cdecl (arg0, co2, sco2), plain ret. Called from the homing start (return address 0x720EA3, from
 *   0x720E9E) and from the per-tick steering (0x71872A). Near list per player (P1 0x1DE6FA0): {u32 ent, float dist} pairs, ent 0 ends it.
 *   Selection: skip ent+2 == 0x0A, [ent+0x2C] == 0, [ci+0xC] == 0; centre = arr[0]+8/+0xC/+0x10 (+ ent x/z at +0x14/+0x1C when
 *   attr +4 & 0x20 is clear); angle = atan2(dz, dx) in BAMS (flipped 0x8000-a when [0x8AF004] < [0x1DE94A4]); keep when
 *   |angle - rot.y| (16 bit) <= 0x5000 (skipped when co2+0x24 & 0x8000; relaxed when [0x1934B70] == 0x40) and dist < best
 *   (best starts at [0x905664]). 0x46DE60 (EDX = player) returns an index into 0x1DEA6C0 for a pre-locked object, else -1. */
#include <math.h>
#include <stdint.h>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sa2v_homingtp.h"

#define HT_LIST_P1     0x01DE6FA0u
#define HT_LEVEL_WORD  0x01934B70u
#define HT_MAXDIST     0x00905664u
#define HT_FLIP_A      0x008AF004u
#define HT_FLIP_B      0x01DE94A4u
#define HT_START_RET   0x00720EA3u
#define HT_FN_PRELOCK  0x0046DE60u
#define HT_ANGLE_LIMIT 0x5000
#define HT_STANDOFF    8.0f
#define HT_BAMS_SCALE  10430.378350470453   /* 65536 / (2 pi), the game's constant at 0x904DB8 */

int sa2v_homing_teleport;
volatile uint32_t sa2v_homingtp_count;
void (*sa2v_homingtp_log)(const char *line);

static uint32_t r32(const uint8_t *g, uint32_t va) { uint32_t v; memcpy(&v, g + va, 4); return v; }
static uint16_t r16(const uint8_t *g, uint32_t va) { uint16_t v; memcpy(&v, g + va, 2); return v; }
static float rf(const uint8_t *g, uint32_t va) { float f; memcpy(&f, g + va, 4); return f; }
static void wf(uint8_t *g, uint32_t va, float f) { memcpy(g + va, &f, 4); }
static void w32(uint8_t *g, uint32_t va, uint32_t v) { memcpy(g + va, &v, 4); }

int sa2v_homing_is_enemy(const uint8_t *g, uint32_t ent) {
    if (!ent) return 0;
    const uint32_t ci = r32(g, ent + 0x2C);
    if (!ci) return 0;
    const uint32_t arr = r32(g, ci + 0xC);
    if (!arr) return 0;
    if (r16(g, ci) == 4) return 0;                        /* springs */
    return (g[arr + 3] & 0x20) != 0 && (r32(g, arr + 4) & 0x400u) != 0;
}

/* the game's angle to a point (dx, dz) in BAMS, before the 16-bit compare */
static int32_t ht_angle(float dx, float dz, int flip) {
    int32_t a = (int32_t)(atan2f(dz, dx) * HT_BAMS_SCALE);   /* ftol truncates */
    return flip ? 0x8000 - a : a;
}

uint32_t sa2v_homing_select(const uint8_t *g, uint32_t list, uint32_t data1, const sa2v_homing_sel_in *in, sa2v_homing_pick *out) {
    const float px = rf(g, data1 + 0x14), pz = rf(g, data1 + 0x1C);
    float best = in->max_dist;
    uint32_t pick = 0;
    for (uint32_t p = list; r32(g, p) != 0; p += 8) {
        const uint32_t ent = r32(g, p);
        if (g[ent + 2] == 0x0A) continue;
        const uint32_t ci = r32(g, ent + 0x2C);
        if (!ci) continue;
        const uint32_t arr = r32(g, ci + 0xC);
        if (!arr) continue;
        float c[3] = { rf(g, arr + 8), rf(g, arr + 0xC), rf(g, arr + 0x10) };
        if (!(r32(g, arr + 4) & 0x20u)) { c[0] += rf(g, ent + 0x14); c[1] += rf(g, ent + 0x18); c[2] += rf(g, ent + 0x1C); }
        /* Match SA2 0x72103E..0x721158: no vertical rejection during target selection (0x7212B8 only zeroes dy post-pick). */
        const int32_t ang = ht_angle(c[0] - px, c[2] - pz, in->flip);
        if (!in->any_angle) {
            int d = (int16_t)((uint16_t)ang - (uint16_t)in->rot_y);
            d = d < 0 ? (d == -32768 ? 0x8000 : -d) : d;
            if (d > HT_ANGLE_LIMIT && !in->relax) continue;
        }
        const float dist = rf(g, p + 4);
        if (best > dist) {
            best = dist; pick = ent;
            if (out) { out->ent = ent; out->dist = dist; memcpy(out->centre, c, sizeof c); out->angle = ang; }
        }
    }
    return pick;
}

int sa2v_homing_tp_point(const float player[3], const float centre[3], float out[3]) {
    const float dx = centre[0] - player[0], dz = centre[2] - player[2];
    const float h = sqrtf(dx * dx + dz * dz);
    if (!(h > HT_STANDOFF)) return 0;
    out[0] = centre[0] - dx / h * HT_STANDOFF;
    out[1] = centre[1] + 2.0f;
    out[2] = centre[2] - dz / h * HT_STANDOFF;
    return 1;
}

/* the flash is drawn by sa2v_homingret.c (its strong definition replaces this weak no-op; host tests of this file alone link the no-op) */
__attribute__((weak)) void sa2v_homingret_flash(float x, float y, float z) { (void)x; (void)y; (void)z; }
void sa2v_homingtp_flash(float x, float y, float z) { sa2v_homingret_flash(x, y, z); }
__attribute__((weak)) void sa2v_homingret_flash_k(float x, float y, float z, int kind) { (void)x; (void)y; (void)z; (void)kind; }

int sa2v_homingtp_pick_p1(const uint8_t *g, uint32_t data1, uint32_t co2, sa2v_homing_pick *out) {
    if (!data1 || !co2) return 0;
    sa2v_homing_sel_in in;
    in.rot_y = (int32_t)r32(g, data1 + 0xC);
    in.any_angle = (r32(g, co2 + 0x24) & 0x8000u) != 0;
    in.relax = r16(g, HT_LEVEL_WORD) == 0x40;
    in.max_dist = rf(g, HT_MAXDIST);
    in.flip = rf(g, HT_FLIP_A) < rf(g, HT_FLIP_B);
    return sa2v_homing_select(g, HT_LIST_P1, data1, &in, out) != 0;
}

/* Offset spring target world position from grey base (ent->pos) onto the red bounce pad (SPRINGA +7.9, SPRINGB +13.6, rotated by Rz * Rx). */
void sa2v_homing_spring_pad_offset(const uint8_t *g, uint32_t ent, float c[3]) {
    if (!ent) return;
    const uint32_t ci = r32(g, ent + 0x2C);
    if (!ci || r16(g, ci) != 4) return;
    const uint32_t arr = r32(g, ci + 0xC);
    if (!arr) return;
    const float pad_y = (g[arr + 1] == 1) ? 7.9025f : 13.6f;
    const float rx = (float)(int32_t)r32(g, ent + 0x08) * (1.0f / (float)HT_BAMS_SCALE);
    const float rz = (float)(int32_t)r32(g, ent + 0x10) * (1.0f / (float)HT_BAMS_SCALE);
    const float sx = sinf(rx), cx = cosf(rx), sz = sinf(rz), cz = cosf(rz);
    c[0] += -sz * cx * pad_y;
    c[1] +=  cz * cx * pad_y;
    c[2] +=  sx * pad_y;
}

/* Reticle-specific picker: excludes skip_ent (spring just hit), rejects targets too high above player (SA2 0x721274 zeroes dy when above -> horizontal dash cannot climb), and projects springs onto their red bounce pad. */
int sa2v_homingtp_pick_p1_reticle(const uint8_t *g, uint32_t data1, uint32_t co2, uint32_t skip_ent, sa2v_homing_pick *out) {
    if (!data1 || !co2) return 0;
    sa2v_homing_sel_in in;
    in.rot_y = (int32_t)r32(g, data1 + 0xC);
    in.any_angle = (r32(g, co2 + 0x24) & 0x8000u) != 0;
    in.relax = r16(g, HT_LEVEL_WORD) == 0x40;
    in.max_dist = rf(g, HT_MAXDIST);
    in.flip = rf(g, HT_FLIP_A) < rf(g, HT_FLIP_B);
    const float px = rf(g, data1 + 0x14), py = rf(g, data1 + 0x18), pz = rf(g, data1 + 0x1C);
    const float gy = rf(g, 0x01DE94A4u);
    float best = in.max_dist;
    uint32_t pick = 0;
    for (uint32_t p = HT_LIST_P1; r32(g, p) != 0; p += 8) {
        const uint32_t ent = r32(g, p);
        if (ent == skip_ent) continue;
        if (g[ent + 2] == 0x0A) continue;
        const uint32_t ci = r32(g, ent + 0x2C);
        if (!ci) continue;
        const uint32_t arr = r32(g, ci + 0xC);
        if (!arr) continue;
        float c[3] = { rf(g, arr + 8), rf(g, arr + 0xC), rf(g, arr + 0x10) };
        if (!(r32(g, arr + 4) & 0x20u)) { c[0] += rf(g, ent + 0x14); c[1] += rf(g, ent + 0x18); c[2] += rf(g, ent + 0x1C); }
        if (!in.relax && fabsf(gy) > 0.5f) {
            const float up = -gy * (c[1] - py);
            float cr = rf(g, arr + 0x14u);
            if (!(cr >= 4.0f)) cr = 4.0f; else if (cr > 16.0f) cr = 16.0f;
            if (up > 12.0f + cr) continue;
        }
        const int32_t ang = ht_angle(c[0] - px, c[2] - pz, in.flip);
        if (!in.any_angle) {
            int d = (int16_t)((uint16_t)ang - (uint16_t)in.rot_y);
            d = d < 0 ? (d == -32768 ? 0x8000 : -d) : d;
            if (d > HT_ANGLE_LIMIT && !in.relax) continue;
        }
        const float dist = rf(g, p + 4);
        if (best > dist) {
            best = dist; pick = ent;
            if (out) {
                out->ent = ent; out->dist = dist; out->angle = ang;
                sa2v_homing_spring_pad_offset(g, ent, c);
                memcpy(out->centre, c, sizeof c);
            }
        }
    }
    return pick != 0;
}

/* the decision of the Chaos Snap, no side effects: 1 = this start is a snap (fills *pk). Used by the run below AND, before the game's own start sound
 * 0x720E5E, by sa2v_homingtp_stock_sound_skip (the sound plays before 0x720F00 is reached, so the decision has to be made from the same inputs early). */
int sa2v_homingtp_would_snap(const uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int32_t rot_entry, int16_t state364_entry, int prelock, sa2v_homing_pick *pk) {
    if (!data1 || !co2 || !sco2) return 0;
    if (g[co2] != 0 || g[co2 + 3] != 1) return 0;          /* player 1, Shadow (not Super Shadow 10) */
    if (state364_entry > 0) return 0;                      /* the game already holds a target */
    if (prelock != -1) return 0;                           /* pre-locked object (boss weak point?): leave it */
    sa2v_homing_sel_in in;
    in.rot_y = rot_entry;
    in.any_angle = (r32(g, co2 + 0x24) & 0x8000u) != 0;
    in.relax = r16(g, HT_LEVEL_WORD) == 0x40;
    in.max_dist = rf(g, HT_MAXDIST);
    in.flip = rf(g, HT_FLIP_A) < rf(g, HT_FLIP_B);
    if (!sa2v_homing_select(g, HT_LIST_P1, data1, &in, pk)) return 0;
    return sa2v_homing_is_enemy(g, pk->ent);
}

int sa2v_homingtp_run(uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int32_t rot_entry, int16_t state364_entry, int prelock) {
    sa2v_homing_pick pk;
    if (!sa2v_homingtp_would_snap(g, data1, co2, sco2, rot_entry, state364_entry, prelock, &pk)) return 0;
    /* Chaos Snap = vanish (Jast pt1204 item 8: "he doesn't need to actually teleport ... make him invisible while he does the normal homing attack"):
     * nothing is moved; the game's own homing attack runs as usual while Shadow is not drawn (sa2v_homingtp_hide), with the green flash where he
     * vanishes (here) and where he comes back (sa2v_homingtp_hide_step). */
    sa2v_homingtp_flash(rf(g, data1 + 0x14), rf(g, data1 + 0x18), rf(g, data1 + 0x1C));   /* feet; the flash draw lifts it to the body */
    return 1;
}

/* ---- vanish state: Shadow is hidden while his homing attack (action 0x0D, set at 0x71AF32 right after 0x720E00) runs */
static sa2v_homingtp_vanish ht_v;
static int ht_trail_grace;   /* #35 (Jast 12-07): keep suppressing the homing trail / aura / jump ball after the hit. Item 12 (Jast 12-07 12:37: the ball came back
                              * when the trick animation played): no longer 18 frames but until that airtime ends, sa2v_homingtp_after_step */
static uint32_t ht_after_d1; static int ht_after_left6;
/* after a Chaos Snap hit the game puts Shadow back in action 6 (neon56 log: 13 -> 6) and plays the bounce / trick there. Returns the new grace count (0 = over):
 * over when he stands (Status_Ground 1 / 2), starts another jump (action 6 again after another action) or a jump dash / homing attack (0x0D), or after HT_AFTER_MAX. */
#define HT_AFTER_MAX 600
int sa2v_homingtp_after_step(int grace, int *left6, int action, int status) {
    if (grace <= 0) return 0;
    if ((status & 3) || action == SA2V_HT_HOMING_ACTION || (*left6 && action == 6)) return 0;
    if (action != 6) *left6 = 1;
    return grace - 1;
}
void sa2v_homingtp_vanish_begin(sa2v_homingtp_vanish *v, uint32_t data1) { v->data1 = data1; v->frames = 0; v->left_action = 0; }
int sa2v_homingtp_hide_step(sa2v_homingtp_vanish *v, uint32_t data1, int action, int game_state, const float pos[3]) {
    if (!v->data1) return 0;
    if (data1 != v->data1) return 0;                                       /* another character's display */
    if (game_state != 16 && game_state != 17) { v->data1 = 0; return 0; }  /* death / restart / stage end: back at once, no flash */
    if (game_state == 16) v->frames++;
    /* the homing attack is the game's action 0x0D; the vanish starts inside the start function, before the game writes 0x0D: action 6 is still
     * there on the first frames (left_action is set once 0x0D was seen) */
    if (action == SA2V_HT_HOMING_ACTION) v->left_action = 1;
    const int over = (v->left_action && action != SA2V_HT_HOMING_ACTION) || (!v->left_action && v->frames > SA2V_HT_START_FRAMES) || v->frames > SA2V_HT_MAX_FRAMES;
    if (!over) return 1;
    v->data1 = 0;
    sa2v_homingret_flash_k(pos[0], pos[1], pos[2], 1);                     /* reappear: the enemy cross (Z1) where he is now */
    return 0;
}
/* HOMINGTP hide lines (pt1205j 13c): the first SA2V_HT_HIDE_LOGS calls of the hook, so one Vita run shows whether Sonic_Display 0x720090 is reached
 * while he is meant to be hidden, in which pass (main / delayed-4 glow), and why the vanish ended */
#define SA2V_HT_HIDE_LOGS 40
static unsigned ht_hide_logs;
static void ht_hide_log(const char *what, uint32_t data1, int action, int gs, int frames, int left, int res) {
    if (!sa2v_homingtp_log || ht_hide_logs >= SA2V_HT_HIDE_LOGS) return;
    ht_hide_logs++;
    char m[160]; snprintf(m, sizeof m, "HOMINGTP hide %s: data1 %08x action %d state %d frames %d left0D %d -> %s", what, (unsigned)data1, action, gs, frames, left, res ? "HIDDEN" : "shown");
    sa2v_homingtp_log(m);
}
int sa2v_homingtp_hide(const uint8_t *g, uint32_t data1) {
    if (__builtin_expect(!ht_v.data1, 1)) {
        if (ht_trail_grace > 0 && data1 == ht_after_d1) {
            const int gs = (int)(int16_t)r16(g, 0x01934BE0u);
            if (gs == 16) ht_trail_grace = sa2v_homingtp_after_step(ht_trail_grace, &ht_after_left6, (int)(int8_t)g[data1], (int)r16(g, data1 + 4u));
            else if (gs != 17) ht_trail_grace = 0;
        }
        return 0;
    }
    const float pos[3] = { rf(g, data1 + 0x14), rf(g, data1 + 0x18), rf(g, data1 + 0x1C) };
    const int action = (int)(int8_t)g[data1], gs = (int)(int16_t)r16(g, 0x01934BE0u);
    const int was = ht_v.data1 == data1;
    const int r = sa2v_homingtp_hide_step(&ht_v, data1, action, gs, pos);
    if (was && !r) { ht_trail_grace = HT_AFTER_MAX; ht_after_d1 = data1; ht_after_left6 = 0; }
    if (was) ht_hide_log("main pass", data1, action, gs, ht_v.frames, ht_v.left_action, r);
    return r;
}
/* no step, no flash: is this character's vanish running? (the later glow pass of the same frame, sa2v_super.c) */
int sa2v_homingtp_hidden(const uint8_t *g, uint32_t data1) {
    if (__builtin_expect(!ht_v.data1, 1)) return 0;
    if (data1 != ht_v.data1) return 0;
    ht_hide_log("glow pass", data1, (int)(int8_t)g[data1], (int)(int16_t)r16(g, 0x01934BE0u), ht_v.frames, ht_v.left_action, 1);
    return 1;
}
int sa2v_homingtp_vanished_p0(void) { return ht_v.data1 != 0 || ht_trail_grace > 0; }
void sa2v_homingtp_vanish_clear(void) { ht_v.data1 = 0; ht_trail_grace = 0; }

/* the homing light effect of this start (task made by 0x755EA0 in 0x720E00 just before 0x720F00: object list 3, DisplaySub_Delayed1 0x756C90,
 * player number at data +1): its display slot is cleared so the ball of light does not give Shadow away. Its main (0x756DE0) still ends it. */
int sa2v_homingtp_hide_effect(uint8_t *g, int player) {
    const uint32_t head = r32(g, SA2V_HT_OBJLIST3);
    int n = 0, hid = 0;
    if (head < 0x00400000u || head >= 0x0A000000u) return 0;
    for (uint32_t t = head; n < 512; n++) {
        const uint32_t disp = r32(g, t + 0x1C);
        if (disp == SA2V_HT_FX_DISPLAY || disp == 0x00757040u) {   /* #35: hide both start burst (0x756C90) and yellow homing trail (0x757040) */
            const uint32_t d = r32(g, t + 0x40);
            if (d >= 0x00400000u && d < 0x0A000000u && (int8_t)g[d + 1] == player) { w32(g, t + 0x1C, 0); hid++; }
        }
        t = r32(g, t);
        if (t == head || t < 0x00400000u || t >= 0x0A000000u) break;
    }
    return hid;
}

#if !defined(SA2V_HOMINGTP_TEST)
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
extern int sa2v_homingret_snap_sound(void) __attribute__((weak));
#define HT_SND_GAP_MS      80            /* prevent same-frame double-trigger while letting rapid chained Chaos Snaps each play */

void *__real_sub_720f00(void *state, uint32_t pc, void *memory);

/* The game's own homing start sound (0x720E5E: PlaySoundProbably 0x437260, ESI = 0x2007 or, Metal Sonic, 0x201C; returns to 0x720E63) plays BEFORE
 * 0x720F00 (VERIFIED by disassembly), so it cannot be dropped from the 0x720F00 wrap. The 0x437260 wrapper (sa2v_charsfx.c) asks here: 1 = skip it
 * because this start is a Chaos Snap (our snap sound replaces it). Frame of the call (0x720E00, cdecl (data1, ?, co2), EBX = sco2): [esp] ret,
 * [esp+4..0xC] the three zero args, then the pushed EDI / ESI / EBP / ECX, [esp+0x20] ret to the caller, [esp+0x24] data1, [esp+0x2C] co2. */
#define HT_SND_RET   0x00720E63u
static uint32_t ht_stock_skipped;        /* the id of the stock sound we skipped this start (replayed by htp_on when the snap then does not happen) */
int sa2v_homingtp_stock_sound_skip(void *state, void *memory, uint32_t ret) {
    if (ret != HT_SND_RET || !sa2v_homing_teleport) return 0;
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t esp = gc_rd32(s + GC_ESP), co2 = gc_rd32(s + GC_EBP), sco2 = gc_rd32(s + GC_EBX);
    const uint32_t data1 = GM32(g, esp + 0x24u), snd_id = gc_rd32(s + GC_ESI);
    /* 0x720E1A overwrites [esp+0x2C] (arg2) with player_num=0; EBP holds co2 and [0x1DEA6C0] holds P1 data1. */
    if (!data1 || !co2 || g[co2] != 0 || g[co2 + 3] != 1) return 0;
    if (r16(g, HT_LEVEL_WORD) == 0x5A) return 0;            /* 0x720E77: this level never reaches 0x720F00 */
    gc_regs rg = { GC_SET_EDX, 0, 0, 0, 0, 0, 0 };
    const int prelock = (int)gc_call(state, HT_FN_PRELOCK, &rg, 0, NULL);
    sa2v_homing_pick pk;
    if (!sa2v_homingtp_would_snap(g, data1, co2, sco2, (int32_t)GM32(g, data1 + 0xC), -1, prelock, &pk)) return 0;
    ht_stock_skipped = snd_id;
    return 1;
}

/* ---- Chaos Snap afterimage (Z1, Jast 2026-12-08): where Shadow vanishes, his model as it was (the model of his current animation, motion and frame,
 * his own texlist: costumes included) stays for HT_GHOST_S, tinted the snap colour and fading. Drawn as the Light Dash afterimage is
 * (sa2v_afterimages.c: push / translate / rotate / 0x476C20 / pop), with the constant material in ADD mode (alpha - 1, tint - 1: texture x tint, see-through)
 * and the chunk blend forced to SRC_ALPHA / INV_SRC_ALPHA (_nj_control_3d_flag_ 0x8000 keeps [0x25F0264] = 0x2500). One extra model draw per frame
 * for 0.7 s. Called from Sonic_Display (sa2v_super.c sub_720090, main pass) for player 1's task. Look on the Vita: HYPOTHESIS until a screenshot. */
extern int sa2v_ai_plan(const uint8_t *g, uint32_t co2, uint32_t extra, uint32_t extra_off, uint32_t out[5]) __attribute__((weak));
extern void sa2v_homingret_snap_rgb(int idx, float rgb[3]) __attribute__((weak));
extern uint32_t sa2v_homingret_white_tl(void *state, uint8_t *g, int col, int step) __attribute__((weak));
#define HT_GHOST_S      0.7f
#define HT_GHOST_ALPHA  0.65f
#define HT_CNST_FLAGS   0x025F02D8u
#define HT_CNST_MAT     0x025EFFD0u
#define HT_BLEND        0x025F0264u
#define HT_MTXTOP       0x01A557FCu
static struct { uint32_t d1, args[5], pos[3], rot[3], own_tl; float t, alpha; uint64_t last; int on, col_tl, view_frame; unsigned drawn; } ht_gh;
/* Chaos Snap afterimage as a sprite (Jast 12-08 14:28): this frame's place, facing (BAMS) and alpha; 0 = none this frame. Called by the HUD pass after
 * ht_ghost_render (which keeps the timing and the fade). */
int sa2v_homingtp_ghost_view(float pos[3], uint32_t *yaw, float *alpha) {
    if (!ht_gh.on || !ht_gh.view_frame) return 0;
    for (int i = 0; i < 3; i++) memcpy(&pos[i], &ht_gh.pos[i], 4);
    *yaw = ht_gh.rot[1]; *alpha = ht_gh.alpha;
    return 1;
}
static uint64_t ht_now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }
/* the afterimage's pose: his standing model (animation 0 = idle, its model / motion, frame 0) from his own tables, so a costume's model shows. NOT the
 * current animation: at the homing start he is the spin ball (Jast 12-08 09:03: "not seeing any afterimage"; the ball's model slot is not a body). */
/* sa2v_snap_pose (run.cfg snap_pose=N, default 15 = the fall, Jast's pick 12-08 10:44 (pose 3 of the survey); 0 = standing): non-zero poses show the
 * motion's middle frame. */
int sa2v_snap_pose = 15, sa2v_snap_poses[12], sa2v_snap_poses_n;
static int ht_ghost_plan(const uint8_t *g, uint32_t co2, uint32_t sco2, uint32_t out[5], int idx) {
    const uint32_t ai = r32(g, co2 + 0x198);
    if (ai < 0x00400000u || ai >= 0x0A000000u || idx < 0 || idx >= 0x100) return 0;
    const uint32_t e = ai + 16u * (uint32_t)idx;
    const int slot = (int16_t)r16(g, e + 2u), m = (int16_t)r16(g, e);
    if (slot < 0 || slot >= 0x220 || m < 0) return 0;
    const int m2 = (int16_t)r16(g, ai + 16u * (uint32_t)m);
    if (m2 < 0 || m2 >= 0x400) return 0;
    out[0] = r32(g, 0x01DE9624u + 8u * (uint32_t)slot);
    out[1] = r32(g, 0x01DEA704u + 8u * (uint32_t)m2);
    out[2] = r32(g, sco2 + 0x394u);
    {   float f = 0.0f;
        if (idx && out[1] >= 0x00400000u && out[1] < 0x0A000000u) { const uint32_t nb = r32(g, out[1] + 4u); if (nb > 1u && nb < 10000u) f = (float)(nb / 2u); }
        memcpy(&out[3], &f, 4); }
    out[4] = (uint32_t)(int32_t)(int8_t)g[co2];
    return out[0] != 0 && out[1] != 0;
}
static unsigned ht_gh_fail, ht_gh_frames;
static float ht_gh_dur = HT_GHOST_S, ht_gh_up, ht_gh_fwd, ht_gh_side;
float sa2v_snap_off[3] = { 0.0f, 6.0f, 9.0f };   /* TEST AID run.cfg snap_off=fwd,up,side: where the pose survey shows it (he stands on the spot) */   /* demo: held longer, shown ahead of him (he stands where it would be) */
extern void sa2v_snapprof_add(int part, uint64_t us) __attribute__((weak));
extern int sa2v_snap_parts __attribute__((weak));
int sa2v_homingtp_ghost_active(void) { return ht_gh.on; }
static void ht_ghost_begin_pose2(void *state, uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int pose);
static void ht_ghost_begin_pose(void *state, uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int pose) {
    const uint64_t t0 = ht_now_us();
    ht_ghost_begin_pose2(state, g, data1, co2, sco2, pose);
    if (&sa2v_snap_parts && !(sa2v_snap_parts & 2)) ht_gh.on = 0;
    if (&sa2v_snapprof_add) sa2v_snapprof_add(3, ht_now_us() - t0);
}
static void ht_ghost_begin_pose2(void *state, uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int pose) {
    ht_gh.on = 0;
    if (!ht_ghost_plan(g, co2, sco2, ht_gh.args, pose) && !ht_ghost_plan(g, co2, sco2, ht_gh.args, 0) && !(sa2v_ai_plan && sa2v_ai_plan(g, co2, sco2, 0x394u, ht_gh.args))) {
        if (sa2v_homingtp_log && ht_gh_fail++ < 5) sa2v_homingtp_log("HOMINGTP afterimage: NO MODEL (animation tables unreadable), not drawn");
        return;
    }
    ht_gh.own_tl = ht_gh.args[2];
    {   const uint32_t w = sa2v_homingret_white_tl ? sa2v_homingret_white_tl(state, g, sa2v_opt.snap_col, 0) : 0;
        ht_gh.col_tl = w != 0;
        if (w) ht_gh.args[2] = w;                     /* body texture = the snap colour (pak ghost_*), faded by step in the draw */
        else if (sa2v_homingtp_log && ht_gh_fail++ < 5) sa2v_homingtp_log("HOMINGTP afterimage: no white texlist (sa2v_homing.pak too old?): his own textures tinted"); }
    ht_gh.d1 = data1; ht_gh_frames = 0;
    for (int i = 0; i < 3; i++) ht_gh.pos[i] = r32(g, data1 + 0x14u + 4u * (uint32_t)i);
    ht_gh.rot[0] = r32(g, data1 + 0x08u); ht_gh.rot[1] = r32(g, data1 + 0x0Cu); ht_gh.rot[2] = r32(g, data1 + 0x10u);
    if (ht_gh_up != 0.0f || ht_gh_fwd != 0.0f || ht_gh_side != 0.0f) {
        const float a = (float)(ht_gh.rot[1] & 0xFFFFu) * (6.2831853f / 65536.0f);
        float p[3]; for (int i = 0; i < 3; i++) memcpy(&p[i], &ht_gh.pos[i], 4);
        p[0] += ht_gh_fwd * cosf(a) + ht_gh_side * sinf(a); p[1] += ht_gh_up; p[2] += ht_gh_fwd * sinf(a) - ht_gh_side * cosf(a);
        for (int i = 0; i < 3; i++) memcpy(&ht_gh.pos[i], &p[i], 4);
    }
    ht_gh.t = 0.0f; ht_gh.last = ht_now_us(); ht_gh.on = 1;
}
static void ht_ghost_begin(void *state, uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2) { ht_ghost_begin_pose(state, g, data1, co2, sco2, sa2v_snap_pose); }
static void ht_rot(void *state, const uint8_t *g, uint32_t fn, uint32_t angle) {
    gc_regs r = { GC_SET_EBX, 0, 0, 0, r32(g, HT_MTXTOP), 0, 0 };
    gc_call(state, fn, &r, 1, &angle);
}
/* TEST AID run.cfg snap_demo=N (default 0 = off): every N seconds of play, Shadow (player 1) shows the Chaos Snap visuals where he stands (cross,
 * afterimage, sound; the enemy cross 0.28 s later 30 units ahead) WITHOUT a homing attack, so a scripted Vita run can photograph the effect with no enemy
 * in reach. Nothing else changes (no vanish, no move). */
int sa2v_snap_demo;
static void ht_demo(void *state, uint8_t *g, uint32_t data1) {
    static uint64_t last; static float acc, pend = -1.0f; static float pp[3]; static unsigned n, k;
    const uint32_t co2 = r32(g, 0x01DE9600u);
    if (data1 != r32(g, 0x01DEA6C0u) || !co2 || g[co2 + 3] != 1 || r32(g, 0x0174B040u) != 5u || (int16_t)r16(g, 0x01934BE0u) != 16) { last = 0; return; }
    const uint64_t now = ht_now_us();
    float dt = last && now > last ? (float)(now - last) * 1.0e-6f : 0.0f; if (dt > 0.1f) dt = 0.1f; last = now;
    if (pend >= 0.0f && (pend += dt) >= 0.28f) { pend = -1.0f; sa2v_homingret_flash_k(pp[0], pp[1], pp[2], 1); }
    if ((acc += dt) < (float)sa2v_snap_demo) return;
    acc = 0.0f;
    const float x = rf(g, data1 + 0x14), y = rf(g, data1 + 0x18), z = rf(g, data1 + 0x1C);
    const float a = (float)(r32(g, data1 + 0xC) & 0xFFFFu) * (6.2831853f / 65536.0f);
    pp[0] = x + 30.0f * cosf(a); pp[1] = y; pp[2] = z + 30.0f * sinf(a); pend = 0.0f;
    const int pose = sa2v_snap_poses_n ? sa2v_snap_poses[k++ % (unsigned)sa2v_snap_poses_n] : sa2v_snap_pose;
    if (sa2v_snap_poses_n) { ht_gh_dur = 6.0f; ht_gh_fwd = sa2v_snap_off[0]; ht_gh_up = sa2v_snap_off[1]; ht_gh_side = sa2v_snap_off[2]; }   /* pose survey: held, ahead of him and up */
    ht_ghost_begin_pose(state, g, data1, co2, co2, pose);
    ht_gh_up = ht_gh_fwd = ht_gh_side = 0.0f;
    if (!sa2v_snap_poses_n) sa2v_homingret_flash_k(x, y, z, 0);
    const int snd = &sa2v_homingret_snap_sound ? sa2v_homingret_snap_sound() : -2;
    if (sa2v_homingtp_log && n++ < 40) { char m[180]; snprintf(m, sizeof m, "SNAPDEMO #%u at %.1f %.1f %.1f colour %d afterimage %d sound %d pose %d model %08x motion %08x", n, (double)x, (double)y, (double)z, sa2v_opt.snap_col, ht_gh.on, snd, pose, (unsigned)ht_gh.args[0], (unsigned)ht_gh.args[1]); sa2v_homingtp_log(m); }
}
/* Drawn after the whole task display pass (sa2v_skinmenu.c sub_44E9C0 hook, before the Chaos Snap cross sprites), with depth test ALWAYS and no depth write
 * (sa2v_ghost_zstate): scenery never covers it (Jast 12-08 10:44, the spring / floor plate did). snap1208i drew it in the player's DisplaySub_Delayed4 pass
 * with the same depth states and the floor plate / star strip still covered it (drawn later): VERIFIED on the Vita, fix1207-snapi. */
extern int sa2v_ghost_zstate(void *state, uint8_t *g, int on) __attribute__((weak));
static int ht_late_ok;
static void ht_ghost_render(void *state, uint8_t *g, uint32_t data1, int late);
void sa2v_homingtp_ghost_draw(void *state, uint8_t *g, uint32_t data1, uint32_t task) {
    if (__builtin_expect(sa2v_snap_demo > 0, 0)) ht_demo(state, g, data1);
    (void)task;
    ht_late_ok = 0;
    if (__builtin_expect(!ht_gh.on, 1) || data1 != ht_gh.d1) return;
    if (&sa2v_ghost_zstate && !(&sa2v_snap_parts && (sa2v_snap_parts & 128))) { ht_late_ok = 1; return; }      /* drawn by sa2v_homingtp_ghost_late this frame (TEST AID 128: main pass) */
    ht_ghost_render(state, g, data1, 0);
}
void sa2v_homingtp_ghost_late(void *state, void *memory) {
    if (__builtin_expect(!ht_late_ok, 1)) return;
    ht_late_ok = 0;
    if (!ht_gh.on) return;
    ht_ghost_render(state, (uint8_t *)memory, ht_gh.d1, 1);
}
static void ht_ghost_render2(void *state, uint8_t *g, uint32_t data1, int late);
static void ht_ghost_render(void *state, uint8_t *g, uint32_t data1, int late) {
    const uint64_t t0 = ht_now_us();
    ht_ghost_render2(state, g, data1, late);
    if (&sa2v_snapprof_add) sa2v_snapprof_add(1, ht_now_us() - t0);
}
static void ht_ghost_render2(void *state, uint8_t *g, uint32_t data1, int late) {
    (void)data1;
    const int gv_early = &sa2v_snap_parts ? sa2v_snap_parts : 7;
    ht_gh.view_frame = 0;
    const int gs = (int)(int16_t)r16(g, 0x01934BE0u);
    if (gs != 16 && gs != 17) { ht_gh.on = 0; return; }
    const uint64_t now = ht_now_us();
    float dt = now > ht_gh.last ? (float)(now - ht_gh.last) * 1.0e-6f : 0.0f; if (dt > 0.1f) dt = 0.1f;
    ht_gh.last = now;
    if (gs == 16) ht_gh.t += dt;
    const float dur = ht_gh_dur > HT_GHOST_S ? ht_gh_dur : HT_GHOST_S;
    if (ht_gh.t >= dur) {
        ht_gh.on = 0;
        if (sa2v_homingtp_log && ht_gh.drawn < 40) { char m[100]; snprintf(m, sizeof m, "HOMINGTP afterimage: %u frames drawn over %.2f s", ht_gh_frames, (double)ht_gh.t); sa2v_homingtp_log(m); }
        return;
    }
    if (g[0x0174AFDEu]) return;      /* 2P: not drawn ([0x174B03C] bit 0 is NOT tested: it alternates, the afterimage would flicker / skip) */
    const float fade = ht_gh.t <= dur - HT_GHOST_S ? 0.0f : (ht_gh.t - (dur - HT_GHOST_S)) / HT_GHOST_S;   /* held at full, then the 0.7 s fade */
    const float a = HT_GHOST_ALPHA * (1.0f - fade);
    ht_gh.alpha = a; ht_gh.view_frame = 1;
    if (!(gv_early & 64)) { ht_gh_frames++; if (!ht_gh.drawn++ && sa2v_homingtp_log) sa2v_homingtp_log("HOMINGTP afterimage: one sprite (sa2v_homing.pak ghostv_*)"); return; }   /* the afterimage is ONE sprite drawn by sa2v_homingret.c (sa2v_homingtp_ghost_view); TEST AID snap_parts 64 = the old 3D body draw */
    float rgb[3] = { 0.3f, 1.0f, 0.45f };
    if (sa2v_homingret_snap_rgb) sa2v_homingret_snap_rgb(sa2v_opt.snap_col, rgb);
    const int gv = &sa2v_snap_parts ? sa2v_snap_parts : 7;   /* TEST AID cost A/B: 8 = no depth hold, 16 = own textures, 32 = no material / blend change */
    const uint32_t fl = r32(g, HT_CNST_FLAGS), bl = r32(g, HT_BLEND);
    uint32_t cm[4]; for (int i = 0; i < 4; i++) cm[i] = r32(g, HT_CNST_MAT + 4u * (uint32_t)i);
    const float add[4] = { a - 1.0f, ht_gh.col_tl ? 0.0f : rgb[0] - 1.0f, ht_gh.col_tl ? 0.0f : rgb[1] - 1.0f, ht_gh.col_tl ? 0.0f : rgb[2] - 1.0f };   /* the colour is in the texture when col_tl */   /* ARGB order of the constant material (index 0 = alpha, as sa2v_super.c) */
    if (!(gv & 32)) {
    w32(g, HT_CNST_FLAGS, (fl & ~0x10u) | 0x20u | 0x8000u);
    w32(g, HT_BLEND, 0x2500u);
    for (int i = 0; i < 4; i++) memcpy(g + HT_CNST_MAT + 4u * (uint32_t)i, &add[i], 4); }
    const int zs = late && !(gv & 8) && sa2v_ghost_zstate(state, g, 1);
    gc_call(state, 0x0044B210u, NULL, 0, NULL);                                        /* matrix push */
    { gc_regs r = { GC_SET_EAX, r32(g, HT_MTXTOP), 0, 0, 0, 0, 0 }; gc_call(state, 0x00427470u, &r, 3, ht_gh.pos); }
    if (ht_gh.rot[2]) ht_rot(state, g, 0x00427680u, ht_gh.rot[2]);
    if (ht_gh.rot[0]) ht_rot(state, g, 0x004274E0u, ht_gh.rot[0]);
    if (ht_gh.rot[1] != 0x8000u) ht_rot(state, g, 0x004275B0u, 0x8000u - ht_gh.rot[1]);
    if (ht_gh.col_tl && !(gv & 16) && sa2v_homingret_white_tl) (void)sa2v_homingret_white_tl(state, g, sa2v_opt.snap_col, (int)(fade * 4.0f));   /* fade step 0..3 */
    { uint32_t args[5]; memcpy(args, ht_gh.args, sizeof args); if (gv & 16) args[2] = ht_gh.own_tl;
      if ((gv & 256) && sa2v_ai_plan) {   /* TEST AID 256: his live pose this frame (the Light Dash afterimage way), our texlist kept */
          const uint32_t co2 = r32(g, 0x01DE9600u), tl = args[2]; uint32_t live[5];
          if (co2 && sa2v_ai_plan(g, co2, co2, 0x394u, live)) { memcpy(args, live, sizeof args); args[2] = tl; } }
      if (gv & 512) { args[1] = 0; args[3] = 0; }   /* TEST AID 512: no motion (the model's own pose) */
      gc_call(state, 0x00476C20u, NULL, 5, args); }
    gc_call(state, 0x00429000u, NULL, 0, NULL);                                        /* matrix pop */
    if (zs) (void)sa2v_ghost_zstate(state, g, 0);
    w32(g, HT_CNST_FLAGS, fl); w32(g, HT_BLEND, bl);
    for (int i = 0; i < 4; i++) w32(g, HT_CNST_MAT + 4u * (uint32_t)i, cm[i]);
    ht_gh_frames++;
    if (!ht_gh.drawn++ && sa2v_homingtp_log) {
        char m[140]; snprintf(m, sizeof m, "HOMINGTP afterimage drawn: model %08x motion %08x texlist %08x colour %d pass %s z %d", (unsigned)ht_gh.args[0], (unsigned)ht_gh.args[1], (unsigned)ht_gh.args[2], sa2v_opt.snap_col, late ? "late" : "main", zs);
        sa2v_homingtp_log(m);
    }
}

static __attribute__((noinline)) void *htp_on(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t esp = gc_rd32(s + GC_ESP);
#if !defined(__arm__)
    if (getenv("SA2V_HR_TRACE")) { static int n; if (GM32(g, esp) != 0x0071872Fu && n++ < 40) printf("HRTRACE 720f00 entry: [esp] %08x [esp+4] %08x eax %08x\n", GM32(g, esp), GM32(g, esp + 4), gc_rd32(s + GC_EAX)); }
#endif
    if (GM32(g, esp) != HT_START_RET) return __real_sub_720f00(state, pc, memory);   /* only the homing start, not the per-tick steering */
    const uint32_t data1 = gc_rd32(s + GC_EAX), co2 = GM32(g, esp + 8u), sco2 = GM32(g, esp + 0xCu);
    if (!data1 || !co2 || !sco2 || g[co2] != 0 || g[co2 + 3] != 1)
        return __real_sub_720f00(state, pc, memory);
    const int32_t rot = (int32_t)GM32(g, data1 + 0xC);
    const int16_t st364 = (int16_t)gc_rd16(g + sco2 + 0x364);
    void *r = __real_sub_720f00(state, pc, memory);
#if !defined(__arm__)
    if (getenv("SA2V_HR_TRACE")) { sa2v_homing_sel_in in = { rot, (GM32(g, co2 + 0x24) & 0x8000u) != 0, r16(g, HT_LEVEL_WORD) == 0x40, rf(g, HT_MAXDIST), rf(g, HT_FLIP_A) < rf(g, HT_FLIP_B) };
        sa2v_homing_pick pk; const uint32_t e = sa2v_homing_select(g, HT_LIST_P1, data1, &in, &pk);
        printf("HRTRACE homing start: st364 entry %d now %d, pick %08x enemy %d\n", st364, (int16_t)gc_rd16(g + sco2 + 0x364), e, e ? sa2v_homing_is_enemy(g, e) : -1); }
#endif
    gc_regs rg = { GC_SET_EDX, 0, 0, 0, 0, 0, 0 };       /* 0x46DE60: EDX = player number (0) */
    const int prelock = (int)gc_call(state, HT_FN_PRELOCK, &rg, 0, NULL);
    const int snap = sa2v_homingtp_run(g, data1, co2, sco2, rot, st364, prelock);
    if (!snap && ht_stock_skipped) {                     /* the early decision said snap, this one does not: the game's own sound, late */
        gc_regs sr = { GC_SET_ESI, 0, 0, 0, 0, ht_stock_skipped, 0 };
        const uint32_t z[3] = { 0, 0, 0 };
        (void)gc_call(state, 0x00437260u, &sr, 3, z);
    }
    ht_stock_skipped = 0;
    if (snap) {
        /* Chaos Snap (pt1204 item 8): Shadow vanishes for the game's own homing attack (hidden in Sonic_Display by sa2v_homingtp_hide, called from
         * sa2v_super.c), the light ball of this start is hidden too, green flash at both ends, and the snap sound F6 once (snaps closer than
         * HT_SND_GAP_MS play it once, so a chain of enemies is not a rattle). */
        sa2v_homingtp_vanish_begin(&ht_v, data1);
        ht_ghost_begin(state, g, data1, co2, sco2);
        const int fx = sa2v_homingtp_hide_effect(g, 0);
        static int64_t last_ms = -100000;
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        const int64_t now_ms = (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        int snd = -1;
        if (now_ms - last_ms >= HT_SND_GAP_MS || now_ms < last_ms) { last_ms = now_ms; snd = &sa2v_homingret_snap_sound ? sa2v_homingret_snap_sound() : -2; }
        const uint32_t n = ++sa2v_homingtp_count;
        if (sa2v_homingtp_log && n <= 20) {
            char m[160]; snprintf(m, sizeof m, "HOMINGTP vanish (#%u) at %.1f %.1f %.1f, light effect hidden %d, snap sound %s", (unsigned)n,
                                 (double)rf(g, data1 + 0x14), (double)rf(g, data1 + 0x18), (double)rf(g, data1 + 0x1C), fx,
                                 snd == 1 ? "played" : snd == 0 ? "REFUSED (one-shot voice busy or volume 0)" : snd == -1 ? "skipped (chain gap)" : "MISSING (no audio)");
            sa2v_homingtp_log(m);
        }
    }
    return r;
}

/* plain --wrap of 0x720F00 (both callers are other lifted objects). Off path: load + compare + tail call. */
void *__wrap_sub_720f00(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(!sa2v_homing_teleport, 1)) return __real_sub_720f00(state, pc, memory);
    return htp_on(state, pc, memory);
}

/* Jast 12-08 13:59: "a small yellow circle going towards the target where his body would be" during the snap: an effect task whose data +0x40 byte +1 is
 * not 0 escaped the player check below (HYPOTHESIS: the jump-dash aura keeps another struct there). In 1P every one of these effect tasks is player 1's,
 * so while he is vanished (or in the after-hit grace) they are all hidden; 2P keeps the per-player check. */
int sa2v_homingtp_fx_hide(const uint8_t *g, uint32_t obj) {
    if (__builtin_expect(ht_v.data1 == 0 && ht_trail_grace <= 0, 1)) return 0;
    if (!g[0x0174AFDEu]) return 1;
    const uint32_t d1 = (obj >= 0x00400000u && obj < 0x0A000000u) ? r32(g, obj + 0x40u) : 0u;
    return !d1 || (d1 >= 0x00400000u && d1 < 0x0A000000u && (int8_t)g[d1 + 1u] == 0);
}
static unsigned ht_fx_logs;
static void ht_fx_log(const uint8_t *g, uint32_t fn, uint32_t obj) {
    if (!sa2v_homingtp_log || ht_fx_logs >= 24 || obj < 0x00400000u || obj >= 0x0A000000u) return;
    ht_fx_logs++;
    const uint32_t a = r32(g, obj + 0x34u), b = r32(g, obj + 0x40u);
    char m[160]; snprintf(m, sizeof m, "HOMINGTP fx hidden %06x: task %08x data34 %08x (+1 %d) data40 %08x (+1 %d)", (unsigned)fn, (unsigned)obj, (unsigned)a,
                          a >= 0x00400000u && a < 0x0A000000u ? (int)(int8_t)g[a + 1u] : -99, (unsigned)b, b >= 0x00400000u && b < 0x0A000000u ? (int)(int8_t)g[b + 1u] : -99);
    sa2v_homingtp_log(m);
}
/* #35 (Jast 12-07): hide JumpDashAura_DispDelay1 (0x757040) and HomingBurst_DispDelay1 (0x756C90) on every frame while Shadow is vanished */
void *__real_sub_757040(void *state, uint32_t pc, void *memory);
void *__wrap_sub_757040(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0 || ht_trail_grace > 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        const uint32_t obj = GM32(g, esp + 4u);
        if (sa2v_homingtp_fx_hide(g, obj)) {
            ht_fx_log(g, 0x757040u, obj);
            gc_wr32(s + GC_ESP, esp + 4u);
            return memory;
        }
    }
    return __real_sub_757040(state, pc, memory);
}
void *__real_sub_756c90(void *state, uint32_t pc, void *memory);
void *__wrap_sub_756c90(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0 || ht_trail_grace > 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        const uint32_t obj = GM32(g, esp + 4u);
        if (sa2v_homingtp_fx_hide(g, obj)) {
            ht_fx_log(g, 0x756c90u, obj);
            gc_wr32(s + GC_ESP, esp + 4u);
            return memory;
        }
    }
    return __real_sub_756c90(state, pc, memory);
}
/* Jast 12-19 (fix1219 playtest, shot 082040-2): three orange see-through balls still drew on the snap path. They are the jump / spin aura
 * (display 0x756960, tasks 0x756AA0 jump and 0x756A60 bounce) and its roll / spin-dash relatives (0x756040, 0x756520): the task wrap in
 * sa2v_newtricks.c removes the jump aura only when its main runs, and a task made this tick is displayed once before that; the bounce
 * aura (0x756A60) was never covered. Same rule as the trail above: hidden only while vanished or in the after-hit grace. */
#define HT_FX_DISPLAY_WRAP(va) \
void *__real_sub_##va(void *state, uint32_t pc, void *memory); \
void *__wrap_sub_##va(void *state, uint32_t pc, void *memory) { \
    if (__builtin_expect(ht_v.data1 != 0 || ht_trail_grace > 0, 0)) { \
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state; \
        const uint32_t esp = gc_rd32(s + GC_ESP); \
        const uint32_t obj = GM32(g, esp + 4u); \
        if (sa2v_homingtp_fx_hide(g, obj)) { ht_fx_log(g, 0x##va##u, obj); gc_wr32(s + GC_ESP, esp + 4u); return memory; } \
    } \
    return __real_sub_##va(state, pc, memory); \
}
HT_FX_DISPLAY_WRAP(756960)
HT_FX_DISPLAY_WRAP(756040)
HT_FX_DISPLAY_WRAP(756520)
/* Hide Shadow's Sonic_DisplayDelayed1 (0x720B50) & Sonic_DisplayDelayed2 (0x720C10) faint yellow spin-ball / glow while vanished */
void *__real_sub_720b50(void *state, uint32_t pc, void *memory);
void *__wrap_sub_720b50(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        const uint32_t task = GM32(g, esp + 4u);
        const uint32_t d1 = (task >= 0x00400000u && task < 0x0A000000u) ? r32(g, task + 0x34u) : 0u;
        if (d1 && d1 == ht_v.data1) { gc_wr32(s + GC_ESP, esp + 4u); return memory; }
    }
    return __real_sub_720b50(state, pc, memory);
}
void *__real_sub_720c10(void *state, uint32_t pc, void *memory);
void *__wrap_sub_720c10(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        const uint32_t task = GM32(g, esp + 4u);
        const uint32_t d1 = (task >= 0x00400000u && task < 0x0A000000u) ? r32(g, task + 0x34u) : 0u;
        if (d1 && d1 == ht_v.data1) { gc_wr32(s + GC_ESP, esp + 4u); return memory; }
    }
    return __real_sub_720c10(state, pc, memory);
}

/* Sonic_Display (0x720090, over SUP_DISP_O's sup_720090): hides Shadow during Homing Warp, queues the fading afterimage,
 * and marks sa2v_in_sonic_disp while Sonic_Display runs. */
void *sup_720090(void *state, uint32_t pc, void *memory);
void *sub_720090(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t esp = gc_rd32(s + GC_ESP), task = GM32(g, esp + 4u);
    if (task >= 0x00400000u && task < 0x0A000000u) {
        const uint32_t d1 = GM32(g, task + 0x34u);
        if (d1) {
            sa2v_homingtp_ghost_draw(state, g, d1, task);
            if (sa2v_homingtp_hide(g, d1)) return gc_return(state, memory, 0);
        }
    }
    {
        extern volatile int sa2v_in_sonic_disp __attribute__((weak));
        if (&sa2v_in_sonic_disp) sa2v_in_sonic_disp = 1;
        void *r = sup_720090(state, pc, memory);
        if (&sa2v_in_sonic_disp) sa2v_in_sonic_disp = 0;
        return r;
    }
}

/* Skip stock homing sound at 0x720E5E (ret 0x720E63) when Shadow Homing Warp plays its own warp sound. */
void *__real_sub_437260(void *state, uint32_t pc, void *memory);
void *__wrap_sub_437260(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_homing_teleport != 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP), ret = GM32(g, esp);
        if (__builtin_expect(ret == HT_SND_RET, 0) && sa2v_homingtp_stock_sound_skip(state, memory, ret)) {
            gc_wr32(s + GC_EAX, 0xFFFFFFFFu);
            gc_wr32(s + GC_ESP, esp + 4u);
            return memory;
        }
    }
    return __real_sub_437260(state, pc, memory);
}

/* Mute Shadow's stock enemy homing voice/sfx 0x301B at 0x71B3EC (ret 0x71B3F1) while vanished. */
void *__real_sub_4372e0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_4372e0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        if (GM32(g, esp) == 0x0071B3F1u && gc_rd32(s + GC_EDI) == 0x301Bu && sa2v_homingtp_hidden(g, GM32(g, 0x01DEA6C0u))) {
            gc_wr32(s + GC_EAX, 0);
            gc_wr32(s + GC_ESP, esp + 4u);
            return memory;
        }
    }
    return __real_sub_4372e0(state, pc, memory);
}

/* Hide Shadow's jump-ball aura task (0x756AA0) while vanished or in post-warp grace. */
void *__real_sub_756aa0(void *state, uint32_t pc, void *memory);
void *__wrap_sub_756aa0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(ht_v.data1 != 0 || ht_trail_grace > 0, 0)) {
        uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP);
        const uint32_t obj = GM32(g, esp + 4u);
        if (sa2v_homingtp_fx_hide(g, obj)) {
            gc_wr32(g + obj + 0x10u, 0x0046F720u); /* DeleteObject_ */
            gc_wr32(g + obj + 0x1Cu, 0);
            gc_wr32(s + GC_ESP, esp + 4u);
            return memory;
        }
    }
    return __real_sub_756aa0(state, pc, memory);
}
#endif
