/* sa2v_homingret.c: Homing Reticle + teleport flash (option homing_reticle, SA2B-Vita only). Plan + decisions: docs/HOMING_TELEPORT_RETICLE_PLAN.md.
 *
 * Art: sa2v_homing.pak (tools/homing/make_reticle_pak.py, our own procedural textures: 0 spinning part, 1 still part, 2 flash), loaded from <root>/sa2v_homing.pak in the
 * loader-safe window (stage, not while the title card owns the loader: sa2v_homingret_frame, same rule as sa2v_emeraldhud_game.c) and freed at the texture bank reset.
 * Drawing: sa2v_homingret_display, called from sub_44e9c0 beside sa2v_emeraldhud_display (the only place a 2D sprite survives in a stage), immediate sprites (njDrawSprite2D).
 *   - reticle: player 1, jump action 6 in the air as Sonic / Shadow / Amy / Metal Sonic, the game's own target selection (replica in sa2v_homingtp.c, same list and angle / range
 *     rules as 0x720F00) finds a target in range -> its centre is projected to the screen and Y9 drawn there, the outer part spinning one turn per 3 s, the still part on top.
 *   - flash: sa2v_homingtp_flash(x, y, z) (start + end of Shadow's teleport) queues a 6 frame billboard, drawn here.
 * Off path (option off): one load + compare. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
#endif
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_homingtp.h"
#include "sa2v_homingret.h"
#if !defined(SA2V_HOMINGRET_TEST_PURE)
#include "sa2v_options.h"
#include "sa2v_homingret_snd.h"
#include "sa2v_homingtp_snd.h"
extern int sa2v_audio_vita_oneshot(const int16_t *pcm, uint32_t frames, uint32_t rate, float vol) __attribute__((weak));
#endif

int sa2v_homing_reticle;
void (*sa2v_homingret_log)(const char *line);

/* ------------------------------------------------------------------ pure part */
static float hr_ease_out3(float u) { const float v = 1.0f - u; return 1.0f - v * v * v; }
static float hr_smooth(float u) { return u * u * (3.0f - 2.0f * u); }

float sa2v_homingret_lock_scale(float t) {
    if (!(t > 0.0f)) return SA2V_HR_LOCK_SCALE0;
    if (t < SA2V_HR_LOCK_MOVE_S) return SA2V_HR_LOCK_SCALE0 + (SA2V_HR_LOCK_PEAK - SA2V_HR_LOCK_SCALE0) * hr_ease_out3(t / SA2V_HR_LOCK_MOVE_S);
    if (t < SA2V_HR_LOCK_SETTLE_S) return SA2V_HR_LOCK_PEAK + (1.0f - SA2V_HR_LOCK_PEAK) * hr_smooth((t - SA2V_HR_LOCK_MOVE_S) / (SA2V_HR_LOCK_SETTLE_S - SA2V_HR_LOCK_MOVE_S));
    return 1.0f;
}
float sa2v_homingret_lock_turn_deg(float t) {
    if (!(t > 0.0f)) return SA2V_HR_LOCK_TURN_DEG;
    if (t >= SA2V_HR_LOCK_MOVE_S) return 0.0f;
    return SA2V_HR_LOCK_TURN_DEG * (1.0f - hr_ease_out3(t / SA2V_HR_LOCK_MOVE_S));
}
uint32_t sa2v_homingret_spin_bams(float t) {
    if (!(t > 0.0f)) return 0;
    float u = fmodf(t, SA2V_HR_SPIN_PERIOD_S) / SA2V_HR_SPIN_PERIOD_S;
    return (uint32_t)(u * 65536.0f) & 0xFFFFu;
}

int sa2v_homingret_char_ok(int c) { return c == 0 || c == 1 || c == 8 || c == 0xC; }
int sa2v_homingret_should_look(const sa2v_homingret_in *in) {
    if (!in->enabled || !in->stage || in->two_player || in->hud_hidden || in->card || in->panel_open || !in->have_player) return 0;
    if (in->game_state != 16) return 0;
    if (!sa2v_homingret_char_ok(in->char_id2)) return 0;
    /* Jump (6) with home_ok; the Bounce Bracelet's dive (0x45 = 69, set at 0x725302) and its rebound off the floor (0x46 = 70, set at 0x71B0BF when the
     * dive lands). The rebound's own handler starts the homing attack (0x71B399 -> 0x720E00) behind the same test as the jump's (0x71B351..0x71B38C =
     * home_ok), so the reticle follows it; before 2026-12-19 only the dive was listed and the reticle vanished for the whole rebound (Jast 12-19). */
    const int can_home = ((in->action == 6 || in->action == 0x46) && in->home_ok) || in->action == 0x45;
    return can_home && !(in->status & 3) && !(in->status & 0x4000);
}
/* 0x71AECA..0x71AF0F: |[0x1DE94A4]| > 1, or |co2 +0x1B4 - pos.y| > 8 (the jump has risen 8 units from where it started), or level word 0x40 */
int sa2v_homingret_home_ok(float g_1de94a4, float co2_1b4, float pos_y, int level_word) {
    return fabsf(g_1de94a4) > 1.0f || fabsf(co2_1b4 - pos_y) > 8.0f || level_word == 0x40;
}

void sa2v_homingret_track_step(sa2v_homingret_track *s, int look, uint32_t target, float dt) {
    if (!look || !target) { s->target = 0; s->t = 0.0f; return; }
    if (target != s->target) { s->target = target; s->t = 0.0f; return; }
    if (dt > 0.0f) s->t += dt;
}

uint32_t sa2v_homingret_ignore_step(sa2v_homingret_ignore *ig, uint32_t shown_prev, int homing, int on_ground, uint32_t target, float dt) {
    if (ig->ent) { if (dt > 0.0f) ig->t += dt; if (ig->t >= SA2V_HR_IGNORE_S) { ig->ent = 0; ig->t = 0.0f; } }
    if (shown_prev && homing) { ig->ent = shown_prev; ig->t = 0.0f; }   /* the homing attack started on the locked target: it went at that one */
    if (on_ground) { ig->ent = 0; ig->t = 0.0f; }                         /* landed: every target counts again */
    return target && target == ig->ent ? 0u : target;
}

typedef struct { float p[3]; float t; int kind; } hr_flash;   /* t = seconds since queued (Chaos Snap Z1 timeline), kind 0 vanish (player) 1 reappear (enemy) */
static hr_flash hr_fl[SA2V_HR_FLASH_MAX];
static int hr_fl_n;
void sa2v_homingret_flash_k(float x, float y, float z, int kind) {
    if (!sa2v_homing_reticle) return;
    if (!(isfinite(x) && isfinite(y) && isfinite(z))) return;
    if (hr_fl_n == SA2V_HR_FLASH_MAX) { memmove(&hr_fl[0], &hr_fl[1], sizeof hr_fl[0] * (SA2V_HR_FLASH_MAX - 1)); hr_fl_n--; }
    hr_fl[hr_fl_n].p[0] = x; hr_fl[hr_fl_n].p[1] = y; hr_fl[hr_fl_n].p[2] = z; hr_fl[hr_fl_n].t = 0.0f; hr_fl[hr_fl_n].kind = kind; hr_fl_n++;
}
void sa2v_homingret_flash(float x, float y, float z) { sa2v_homingret_flash_k(x, y, z, 0); }
int sa2v_homingret_flash_count(void) { return hr_fl_n; }
void sa2v_homingret_flash_clear(void) { hr_fl_n = 0; }
int sa2v_homingret_flash_get(int i, float pos[3], int *age) {
    if (i < 0 || i >= hr_fl_n) return 0;
    memcpy(pos, hr_fl[i].p, sizeof hr_fl[i].p); *age = (int)(hr_fl[i].t * 60.0f + 0.01f); return 1;
}
void sa2v_homingret_flash_look(int age, float *scale, float *alpha) {
    if (age < 0) age = 0;
    const float u = ((float)age + 0.5f) / (float)SA2V_HR_FLASH_FRAMES;
    *scale = 0.5f + 2.5f * (1.0f - (1.0f - u) * (1.0f - u));
    *alpha = 1.0f - u * u;
}
void sa2v_homingret_flash_advance_dt(float dt) {
    int w = 0;
    for (int i = 0; i < hr_fl_n; i++) { hr_fl[i].t += dt; if (hr_fl[i].t * 60.0f < (float)SA2V_HR_FLASH_FRAMES - 0.01f) hr_fl[w++] = hr_fl[i]; }
    hr_fl_n = w;
}
void sa2v_homingret_flash_advance(void) { sa2v_homingret_flash_advance_dt(1.0f / 60.0f); }

/* Chaos Snap effect colour (option snap_col, Jast 2026-12-08 Z1): 0 green 1 blue 2 yellow 3 red (Jast 09:45) */
void sa2v_homingret_snap_rgb(int idx, float rgb[3]) {
    static const float c[4][3] = { {0.25f, 1.0f, 0.35f}, {0.25f, 0.55f, 1.0f}, {1.0f, 0.85f, 0.2f}, {1.0f, 0.2f, 0.15f} };
    if (idx < 0 || idx > 3) idx = 0;
    rgb[0] = c[idx][0]; rgb[1] = c[idx][1]; rgb[2] = c[idx][2];
}

/* per-character reticle colour (options ret_col_*, Jast 2026-12-04): 0 green 1 red 2 light blue 3 dark blue 4 yellow 5 pink 6 dark purple */
static const float hr_cols[7][3] = {
    {0.486f, 1.000f, 0.227f},   /* green  #7CFF3A */
    {1.000f, 0.188f, 0.188f},   /* red    #FF3030 */
    {0.247f, 0.784f, 1.000f},   /* light blue #3FC8FF */
    {0.157f, 0.333f, 1.000f},   /* dark blue  #2855FF (bright enough to read on a dark sky) */
    {1.000f, 0.824f, 0.102f},   /* yellow #FFD21A */
    {1.000f, 0.435f, 0.722f},   /* pink   #FF6FB8 */
    {0.502f, 0.208f, 0.851f},   /* dark purple #8035D9 */
};
int sa2v_homingret_colour_index(int char_id2, int sonic, int shadow, int amy, int metal) {
    int c = char_id2 == 1 ? shadow : char_id2 == 8 ? amy : char_id2 == 0xC ? metal : sonic;
    return c < 0 || c > 6 ? 0 : c;
}
void sa2v_homingret_colour_rgb(int idx, float rgb[3]) {
    if (idx < 0 || idx > 6) idx = 0;
    rgb[0] = hr_cols[idx][0]; rgb[1] = hr_cols[idx][1]; rgb[2] = hr_cols[idx][2];
}

#if !defined(SA2V_HOMINGRET_TEST_PURE)
/* ------------------------------------------------------------------ game side */
#define HR_MODE      0x0174B040u
#define HR_TWO       0x0174AFDEu
#define HR_GSTATE    0x01934BE0u   /* int16: 16 play, 17 pause */
#define HR_CARD      0x01A5A284u
#define HR_MAIN_CO1  0x01DEA6C0u   /* MainCharObj1[0] = EntityData1 *: action int8 +0, status u16 +4, rot.y int +0xC, pos floats +0x14 */
#define HR_MAIN_CO2  0x01DE9600u   /* MainCharObj2[0] = CharObj2Base *: CharID2 at +3 */
#define HR_FN_PROJECT 0x0077FB00u  /* the game's world -> screen projection (ESI = point, EBX = out x y z): the hunt's "!" uses it (sa2v_emeraldhud_game.c, VERIFIED on the Vita) */
enum { TEX_SPIN = 0, TEX_STILL = 1, TEX_FLASH = 2, TEX_STREAK_H = 3, TEX_CORE_H = 4, TEX_STREAK_V = 5, TEX_CORE_V = 6, TEX_FLARE = 7, TEX_GHOST = 8, TEX_N = 24,
       TEX_GHOSTV = 24, TEX_N2 = 32, TEX_GHOSTV_TERIOS = 32, TEX_GHOSTV_MEPHILES = 40, TEX_N3 = 48 };   /* ghostv_0..7: the afterimage sprite, 64x96, 8 directions (0 = his back, 45 deg steps); older paks stop at TEX_N */
#define HR_BASE_SCALE  (SA2V_HR_SIZE_PX * (128.0f / 120.0f) * (480.0f / 544.0f) / 128.0f)   /* 960x544 screen px -> the 640x480 menu space (EH_MK of sa2v_emeraldhud_game.c) -> sprite scale of the 128 px texture */

static struct { uint32_t tl; int tried; sa2v_homingret_track trk; sa2v_homingret_ignore ign; uint64_t last_us; int have_last; unsigned said; int snd; float non_enemy_t; uint32_t non_enemy_ent; uint32_t homing_ent; float homing_pos[3]; int was_homing; uint32_t last_spring_ent; float last_spring_t; uint8_t prev_spr_flag; } hr;
extern int sa2v_hud_hidden __attribute__((weak));

static void hr_say(const char *m) { if (sa2v_homingret_log) sa2v_homingret_log(m); }
static const char *hr_root(void) {
#if defined(__arm__)
    return "ux0:data/sa2v/mods/homing";
#else
    const char *e = getenv("SA2V_HOMING_ROOT");
    return e && *e ? e : "build/homing";
#endif
}
static uint64_t hr_now_us(void) {
#if defined(__arm__)
    return sceKernelGetProcessTimeWide();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}
static int hr_tl_loaded(const uint8_t *g, uint32_t tl) { return tl && GM32(g, tl) && GM32(g, tl + 4) >= 2u && GM32(g, GM32(g, tl) + 8); }

/* ---- pak: loaded in a loader-safe frame (stage, title card not alive or past its loading step), freed with the stage */
static void hr_free(void *state, uint8_t *g) {
    if (hr.tl) sa2v_menu_free_texlist(state, g, hr.tl);
    memset(&hr, 0, sizeof hr);
    sa2v_homingret_flash_clear();
}
void sa2v_homingret_before_bank_reset(void *state, void *memory) { if (hr.tl || hr.tried) hr_free(state, (uint8_t *)memory); sa2v_homingret_flash_clear(); sa2v_homingtp_vanish_clear(); }

void sa2v_homingret_frame(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (__builtin_expect(!sa2v_homing_reticle, 1)) { if (__builtin_expect(hr.tl != 0, 0)) hr_free(state, g); return; }   /* option switched off: let go of the art */
    const uint32_t mode = GM32(g, HR_MODE);
    if (mode != 5u) { if (hr.tl || hr.tried) hr_free(state, g); return; }
    if (hr.tl || hr.tried) return;
    const uint32_t card = gc_rd32(g + HR_CARD);
    if (card && (int16_t)gc_rd16(g + HR_GSTATE) != 2) return;      /* the title card owns the loader: wait for the safe window */
    hr.tried = 1;
    char pak[300]; snprintf(pak, sizeof pak, "%s/sa2v_homing.pak", hr_root());
    FILE *f = fopen(pak, "rb");
    if (!f) { char m[340]; snprintf(m, sizeof m, "HOMINGRET: no %s (reticle and flash hidden; tools/homing/make_reticle_pak.py)", pak); hr_say(m); return; }
    fclose(f);
    sa2v_menu_pak_redirect("sa2v_homing", pak);
    hr.tl = sa2v_menu_load_texlist(state, g, "sa2v_homing");
    char m[200]; snprintf(m, sizeof m, "HOMINGRET: pak %s, texlist %08x", hr.tl ? "loaded" : "LOAD FAILED", (unsigned)hr.tl); hr_say(m);
}

static int hr_project_cam(const float cam[3], const float tgt[3], const float pt[3], float fov_deg, float *sx, float *sy, float *scale) {
    float f[3] = { tgt[0] - cam[0], tgt[1] - cam[1], tgt[2] - cam[2] };
    float fl = __builtin_sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 1e-3f) return 0;
    for (int i = 0; i < 3; i++) f[i] /= fl;
    float r[3] = { f[2], 0.0f, -f[0] };
    float rl = __builtin_sqrtf(r[0] * r[0] + r[2] * r[2]);
    if (rl < 1e-4f) return 0;
    r[0] /= rl; r[2] /= rl;
    const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
    const float d[3] = { pt[0] - cam[0], pt[1] - cam[1], pt[2] - cam[2] };
    const float z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (z < 10.0f) return 0;
    const float x = d[0] * r[0] + d[1] * r[1] + d[2] * r[2], y = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];
    const float focal = 240.0f / __builtin_tanf(fov_deg * 3.14159265f / 360.0f);
    *sx = 320.0f + focal * x / z; *sy = 240.0f - focal * y / z; *scale = focal / z;
    return 1;
}
/* ---- projection: the game's own, else our replica of the camera */
static int hr_project(void *state, const uint8_t *g, const float pt[3], float *sx, float *sy, float *sc) {
    float cp[3], ct[3], rx, ry, rs;
    memcpy(cp, g + 0x01DCFF0Cu, 12); memcpy(ct, g + 0x01DCFF30u, 12);
    const int rep = hr_project_cam(cp, ct, pt, 60.0f, &rx, &ry, &rs);
    if (sc) *sc = rep ? rs : 0.0f;
    if (state) {
        const uint32_t esp = gc_rd32((uint8_t *)state + GC_ESP), at = (esp - 0x130u) & ~0xFu;      /* scratch above gc_call's own stack */
        float out[3] = { 0, 0, 0 }; memcpy((uint8_t *)g + at, pt, 12); memcpy((uint8_t *)g + at + 16u, out, 12);
        gc_regs r = { GC_SET_ESI | GC_SET_EBX, 0, 0, 0, at + 16u, at, 0 };
        gc_call(state, HR_FN_PROJECT, &r, 0, NULL);
        memcpy(out, g + at + 16u, 12);
        if (rep && __builtin_isfinite(out[0]) && __builtin_isfinite(out[1]) && out[0] > -200.0f && out[0] < 840.0f && out[1] > -200.0f && out[1] < 680.0f && (out[0] != 0.0f || out[1] != 0.0f)) { *sx = out[0]; *sy = out[1]; return 1; }
        return 0;                                                 /* behind the camera or off screen: nothing drawn */
    }
    if (!rep) return 0;
    *sx = rx; *sy = ry; return 1;
}

static sa2v_texanim hr_anim(int tex, int w) { sa2v_texanim a = { (int16_t)w, (int16_t)w, (int16_t)(w / 2), (int16_t)(w / 2), 0, 0, 255, 255, (int16_t)tex, 0 }; return a; }
/* every sprite goes through here: finite, on screen, sane scale (the eh_spr rule) */
static void hr_spr(void *state, uint8_t *g, int tex, int w, float x, float y, float z, float k, int32_t ang, uint32_t attr) {
    if (!(__builtin_isfinite(x) && __builtin_isfinite(y) && __builtin_isfinite(k))) return;
    if (x < -64.0f || x > 704.0f || y < -64.0f || y > 544.0f || k < 0.02f || k > 4.0f) return;
    const sa2v_texanim a = hr_anim(tex, w);
    if (ang) sa2v_menu_sprite_now_ang(state, g, hr.tl, &a, x, y, z, k, k, attr, ang);
    else sa2v_menu_sprite_now(state, g, hr.tl, &a, x, y, z, k, k, attr);
}

/* ---- Chaos Snap Z1 cross (Jast 2026-12-08, mockups_chaos_snap_20261208/bodyC.py): sizes in 960x544 screen px, drawn as 2D sprites in the 640x480 menu space */
#define HR_SNAP_BIG 1.75f   /* Jast 12-08 09:03: the + 1.75x the mock-up size (span and line spacing) */
#define HR_MX (640.0f / 960.0f)
#define HR_MY (480.0f / 544.0f)
static void hr_spr_px(void *state, uint8_t *g, int tex, int tw, int th, float x, float y, float wpx, float hpx) {
    if (!(__builtin_isfinite(x) && __builtin_isfinite(y))) return;
    if (x < -400.0f || x > 1040.0f || y < -300.0f || y > 780.0f || wpx < 0.5f || hpx < 0.5f) return;
    const sa2v_texanim a = { (int16_t)tw, (int16_t)th, (int16_t)(tw / 2), (int16_t)(th / 2), 0, 0, 255, 255, (int16_t)tex, 0 };
    sa2v_menu_sprite_now(state, g, hr.tl, &a, x, y, -3.25f, wpx * HR_MX / (float)tw, hpx * HR_MY / (float)th, SA2V_SPR_ALPHA | SA2V_SPR_COLOR);
}
static float hr_eout(float u) { const float v = 1.0f - u; return 1.0f - v * v * v; }
/* the mockup's fixed "random" line set (seed 3): across offset jitter px, length factor, along offset px (x grow x sc), core width px */
static const float hr_ln[2][5][4] = {
    { {-0.9f, 0.88f,  12.0f, 2}, { 1.1f, 0.62f, -21.0f, 1}, {-0.4f, 1.00f,   4.0f, 3}, { 1.3f, 0.71f,  25.0f, 2}, {-1.2f, 0.55f, -9.0f, 2} },
    { { 0.6f, 0.93f, -14.0f, 2}, {-1.4f, 0.58f,  19.0f, 2}, { 0.2f, 1.00f,  -3.0f, 3}, {-0.8f, 0.77f, -26.0f, 1}, { 1.0f, 0.66f, 11.0f, 2} } };
static void hr_arm(void *state, uint8_t *g, float cx, float cy, float u, float span, float sc, int vert, int flare, const float rgb[3]) {
    if (u < 0.0f || u > 1.0f) return;
    const float grow = hr_eout(u * 4.0f > 1.0f ? 1.0f : u * 4.0f), k = powf(1.0f - u, 1.3f);
    const float L = span * grow, band = 40.0f * sc;
    /* soft coloured glow band under the five lines */
    sa2v_menu_color(g, k, rgb[0], rgb[1], rgb[2]);
    if (vert) hr_spr_px(state, g, TEX_STREAK_V, 32, 256, cx, cy, band, L * 0.95f);
    else hr_spr_px(state, g, TEX_STREAK_H, 256, 32, cx, cy, L * 0.95f, band);
    /* five thin bright lines ~4 px apart, white-ish core */
    sa2v_menu_color(g, k, 0.55f + 0.45f * rgb[0], 0.55f + 0.45f * rgb[1], 0.55f + 0.45f * rgb[2]);
    for (int i = 0; i < 5; i++) {
        const float *l = hr_ln[vert][i];
        const float o = ((float)i - 2.0f) * 4.0f * sc + l[0], len = span * l[1] * grow, off = l[2] * grow * sc, w = l[3] * 2.2f;
        if (vert) hr_spr_px(state, g, TEX_CORE_V, 8, 256, cx + o * HR_MX, cy + off * HR_MY, w * 8.0f / 3.0f, len);
        else hr_spr_px(state, g, TEX_CORE_H, 256, 8, cx + off * HR_MX, cy + o * HR_MY, len, w * 8.0f / 3.0f);
    }
    if (flare) {   /* centre flash: coloured, then white, stretched 1.8x along the arm */
        const float r = 178.0f * sc, rw = 80.0f * sc;   /* 12-08: brighter centre (wider white core, drawn twice) */
        sa2v_menu_color(g, k, rgb[0], rgb[1], rgb[2]);
        hr_spr_px(state, g, TEX_FLARE, 64, 64, cx, cy, vert ? r : r * 1.8f, vert ? r * 1.8f : r);
        sa2v_menu_color(g, k, 1.0f, 1.0f, 1.0f);
        hr_spr_px(state, g, TEX_FLARE, 64, 64, cx, cy, vert ? rw : rw * 1.8f, vert ? rw * 1.8f : rw);
        hr_spr_px(state, g, TEX_FLARE, 64, 64, cx, cy, rw * 0.7f, rw * 0.7f);
    }
}

/* the Chaos Snap afterimage's body texlist (sa2v_homingtp.c): 64 entries that all repeat the pak's white texture, so every texture id of his model reads white
 * and the constant material's tint is the colour (his own textures are mostly black: a tinted copy of them did not show, Jast 12-08). 0 = pak not loaded. */
uint32_t sa2v_homingret_white_tl(void *state, uint8_t *g, int col, int step) {
    static uint32_t buf;
    if (!hr_tl_loaded(g, hr.tl) || GM32(g, hr.tl + 4) < TEX_N) return 0;
    if (col < 0 || col > 3) col = 0;
    if (step < 0) step = 0;
    if (step > 3) step = 3;
    if (!buf) {
        const uint32_t mm = GM32(g, 0x01D19CACu);
        if (!mm) return 0;
        const uint32_t args[3] = { 8u + 12u * 64u + 4u, 0, 0 };
        const uint32_t p = gc_call(state, GM32(g, mm), NULL, 3, args);
        if (!p) return 0;
        gc_wr32(g + p, 0x12345678u); buf = p + 4u;          /* syMalloc tag, as sa2v_super.c su_alloc */
    }
    const uint32_t src = GM32(g, hr.tl) + 12u * (uint32_t)(TEX_GHOST + 4 * col + step);
    for (unsigned i = 0; i < 64; i++) memcpy(g + buf + 8u + 12u * i, g + src, 12);
    gc_wr32(g + buf, buf + 8u); gc_wr32(g + buf + 4, 64u);
    return buf;
}

#define HR_GV_W 64
#define HR_GV_H 96
#define HR_GV_HALF 8.625f
#define HR_GV_CY 5.6f
__attribute__((weak)) int sa2v_homingtp_ghost_view(float pos[3], uint32_t *yaw, float *alpha) { (void)pos; (void)yaw; (void)alpha; return 0; }   /* sa2v_homingtp.c */
/* SNAPPROF (Jast 12-08 13:51 "chaos snap makes fps tank"): one log line per Chaos Snap: frame ms while it shows vs the quiet frames before it, and the
 * CPU microseconds of each part (0 cross sprites, 1 afterimage draw, 2 sound start, 3 afterimage set-up). sa2v_snap_parts = run.cfg snap_parts TEST AID. */
int sa2v_snap_parts = 7;
__attribute__((weak)) int sa2v_homingtp_ghost_active(void) { return 0; }   /* sa2v_homingtp.c */
static struct { uint64_t us[4]; unsigned calls[4], n, qn, logs; float sum, max, qsum; } hr_sp;
void sa2v_snapprof_add(int part, uint64_t us) { if (part >= 0 && part < 4) { hr_sp.us[part] += us; hr_sp.calls[part]++; } }
static void hr_snapprof_frame(float dt) {
    const int on = hr_fl_n || sa2v_homingtp_ghost_active();
    if (dt <= 0.0f) return;
    if (on) { hr_sp.n++; hr_sp.sum += dt; if (dt > hr_sp.max) hr_sp.max = dt; return; }
    if (hr_sp.n) {
        if (hr_sp.logs++ < 30 && sa2v_homingret_log) {
            char m[300]; const float f = (float)hr_sp.n;
            snprintf(m, sizeof m, "SNAPPROF parts %d: snap %u frames avg %.2f ms (%.1f fps) worst %.2f ms | quiet before %u frames avg %.2f ms (%.1f fps) | cpu us/frame cross %.0f afterimage %.0f (draws %u) | once: sound %llu us, set-up %llu us",
                     sa2v_snap_parts, hr_sp.n, 1000.0f * hr_sp.sum / f, f / hr_sp.sum, 1000.0f * hr_sp.max, hr_sp.qn, hr_sp.qn ? 1000.0f * hr_sp.qsum / (float)hr_sp.qn : 0.0f, hr_sp.qsum > 0.0f ? (float)hr_sp.qn / hr_sp.qsum : 0.0f,
                     (double)hr_sp.us[0] / f, (double)hr_sp.us[1] / f, hr_sp.calls[1], (unsigned long long)hr_sp.us[2], (unsigned long long)hr_sp.us[3]);
            sa2v_homingret_log(m);
        }
        const unsigned lg = hr_sp.logs; memset(&hr_sp, 0, sizeof hr_sp); hr_sp.logs = lg;
    }
    hr_sp.qn++; hr_sp.qsum += dt;
}
static float hr_dt;
static float hr_fixed_dt;                                         /* host tests: a fixed flash step (0 = real time) */                                               /* seconds since the previous display call (clamped), set once per call */
void sa2v_homingret_display(void *state, void *memory) {
    if (__builtin_expect(!sa2v_homing_reticle, 1)) return;
    uint8_t *g = (uint8_t *)memory;
    if (GM32(g, HR_MODE) != 5u || !hr_tl_loaded(g, hr.tl)) { sa2v_homingret_track_step(&hr.trk, 0, 0, 0.0f); hr.have_last = 0; sa2v_homingret_flash_clear(); return; }
    {   const uint64_t now = hr_now_us();
        float d = hr.have_last && now > hr.last_us ? (float)(now - hr.last_us) * 1.0e-6f : 0.0f;
        hr_dt = d > 0.1f ? 0.1f : d; hr.last_us = now; hr.have_last = 1; }
    hr_snapprof_frame(hr_dt);
    const int gs = (int16_t)gc_rd16(g + HR_GSTATE);
    /* fx_hidden: title card / Costumes panel only. The pause-list "Hide HUD" hides the reticle (HUD) but NOT the Chaos Snap world effects
     * (afterimage, cross, homing state): Jast 12-22 playtest item 2 "when no HUD is activated Shadow's Chaos Snap effects are gone". */
    const int fx_hidden = gc_rd32(g + HR_CARD) != 0;
    const int hidden = (&sa2v_hud_hidden && sa2v_hud_hidden) || fx_hidden;
    const uint32_t flags = SA2V_SPR_ALPHA | SA2V_SPR_COLOR;
    /* ---- the reticle */
    sa2v_homingret_in in; memset(&in, 0, sizeof in);
    const uint32_t co1 = GM32(g, HR_MAIN_CO1), co2 = GM32(g, HR_MAIN_CO2);
    in.enabled = 1; in.stage = 1; in.two_player = g[HR_TWO] != 0; in.hud_hidden = hidden; in.game_state = gs; in.card = 0; in.panel_open = 0;
    in.have_player = co1 >= 0x00400000u && co1 < 0x0A000000u && co2 >= 0x00400000u && co2 < 0x0A000000u;
    if (in.have_player) {
        float u, j, y; memcpy(&u, g + 0x01DE94A4u, 4); memcpy(&j, g + co2 + 0x1B4u, 4); memcpy(&y, g + co1 + 0x18u, 4);
        in.char_id2 = g[co2 + 3]; in.action = (int8_t)g[co1]; in.status = (int)gc_rd16(g + co1 + 4);
        in.home_ok = sa2v_homingret_home_ok(u, j, y, (int16_t)gc_rd16(g + 0x01934B70u));
    }
    const int look = sa2v_homingret_should_look(&in);
    const int is_homing = in.have_player && in.action == SA2V_HT_HOMING_ACTION && gs == 16 && !fx_hidden;
    /* Jast 2026-12-20: ignore the last spring P1 bounced on for 1.0 s (covers walking/jumping/homing into springs) */
    if (hr.last_spring_t > 0.0f) {
        hr.last_spring_t -= hr_dt;
        if (hr.last_spring_t <= 0.0f) { hr.last_spring_t = 0.0f; hr.last_spring_ent = 0u; }
    }
    if (in.have_player && gs == 16) {
        if (hr.was_homing && !is_homing && hr.homing_ent >= 0x00400000u && hr.homing_ent < 0x0A000000u) {
            const uint32_t ci = GM32(g, hr.homing_ent + 0x2Cu);
            if (ci >= 0x00400000u && ci < 0x0A000000u && gc_rd16(g + ci) == 4u) {
                hr.last_spring_ent = hr.homing_ent; hr.last_spring_t = 1.0f;
            }
        }
        const uint8_t spr_flag = (g[0x01AEFD74u] != 0u || (in.status & 0x1000) != 0) ? 1u : 0u;
        const int spr_rise = spr_flag && !hr.prev_spr_flag;
        hr.prev_spr_flag = spr_flag;
        float pp[3]; memcpy(pp, g + co1 + 0x14u, 12);
        uint32_t closest_s = 0u; float closest_d2 = 45.0f * 45.0f;
        for (uint32_t p = 0x01DE6FA0u; GM32(g, p) != 0u; p += 8u) {
            const uint32_t ent = GM32(g, p);
            if (ent < 0x00400000u || ent >= 0x0A000000u) continue;
            const uint32_t ci = GM32(g, ent + 0x2Cu);
            if (ci < 0x00400000u || ci >= 0x0A000000u || gc_rd16(g + ci) != 4u) continue;
            float ep[3]; memcpy(ep, g + ent + 0x14u, 12);
            const float dx = ep[0] - pp[0], dy = ep[1] - pp[1], dz = ep[2] - pp[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (g[ent] == 2u && g[ent + 1u] == 0u && g[ent + 3u] < 4u && d2 < 35.0f * 35.0f) {
                hr.last_spring_ent = ent; hr.last_spring_t = 1.0f;
                closest_s = 0u; break;
            }
            if (spr_rise && d2 < closest_d2) { closest_d2 = d2; closest_s = ent; }
        }
        if (closest_s) { hr.last_spring_ent = closest_s; hr.last_spring_t = 1.0f; }
    } else {
        hr.prev_spr_flag = 0u;
    }
    sa2v_homing_pick pk; uint32_t target = 0;
    if (look && sa2v_homingtp_pick_p1_reticle(g, co1, co2, hr.last_spring_ent, &pk)) target = pk.ent;
    const uint32_t prev_target = hr.trk.target;
    /* Keep reticle visibly locked onto the target while actively homing in (action 13); only mark ignored once homing ends. */
    if (is_homing) {
        if (!hr.was_homing) {
            hr.homing_ent = prev_target;
        }
        if (hr.homing_ent >= 0x00400000u && hr.homing_ent < 0x0A000000u && g[hr.homing_ent + 2] != 0x0A) {
            const uint32_t ci = GM32(g, hr.homing_ent + 0x2Cu);
            const uint32_t arr = (ci >= 0x00400000u && ci < 0x0A000000u) ? GM32(g, ci + 0xCu) : 0u;
            if (arr >= 0x00400000u && arr < 0x0A000000u) {
                float c[3]; memcpy(c, g + arr + 8u, 12);
                if (!(GM32(g, arr + 4u) & 0x20u)) {
                    float ep[3]; memcpy(ep, g + hr.homing_ent + 0x14u, 12);
                    c[0] += ep[0]; c[1] += ep[1]; c[2] += ep[2];
                }
                sa2v_homing_spring_pad_offset(g, hr.homing_ent, c);
                /* audit 1219: the latched entity can be freed and its slot reused while the homing action lasts. A real
                 * homing target is close to the player; anything else (or NaN) drops the latch instead of being drawn. */
                float pp[3]; memcpy(pp, g + co1 + 0x14u, 12);
                const float dx = c[0] - pp[0], dy = c[1] - pp[1], dz = c[2] - pp[2], d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < 1000.0f * 1000.0f) {   /* false for NaN too */
                    memcpy(hr.homing_pos, c, 12);
                    target = hr.homing_ent;
                    memcpy(pk.centre, hr.homing_pos, 12);
                } else {
                    hr.homing_ent = 0;
                }
            } else {
                hr.homing_ent = 0;
            }
        } else {
            hr.homing_ent = 0;
        }
    } else {
        const uint32_t ended_ent = hr.was_homing ? hr.homing_ent : 0u;
        hr.homing_ent = 0;
        target = sa2v_homingret_ignore_step(&hr.ign, ended_ent, ended_ent != 0u, in.have_player && (in.status & 3), target, hr_dt);   /* 13b: not the spring just hit */
    }
    hr.was_homing = is_homing;
    /* Jast 12-07: brief 0.18s delay before locking onto non-enemies (springs/boxes) so hitting/walking up to a spring doesn't spam the reticle/sound */
    if (!is_homing && target && !sa2v_homing_is_enemy(g, target)) {
        if (hr.non_enemy_ent != target) { hr.non_enemy_ent = target; hr.non_enemy_t = 0.0f; }
        hr.non_enemy_t += hr_dt;
        if (hr.non_enemy_t < 0.18f) target = 0;
    } else if (!is_homing) {
        hr.non_enemy_ent = 0; hr.non_enemy_t = 0.0f;
    }
    sa2v_homingret_track_step(&hr.trk, look || (is_homing && target != 0u), target, hr_dt);
    if (hr.trk.target != prev_target) hr.snd = 0;
    /* lock-on sound D3 once per lock, when the zoom-in has nearly landed (SA2V_HR_LOCK_SOUND_S; pt1204: "plays a tad early") */
    if (!is_homing && target && hr.trk.target == target && !hr.snd && hr.trk.t >= SA2V_HR_LOCK_SOUND_S && gs == 16) {
        hr.snd = 1;
        const float v = (float)sa2v_opt.sfx_vol * 0.01f;
        if (sa2v_opt.ret_sound && v > 0.0f && &sa2v_audio_vita_oneshot) sa2v_audio_vita_oneshot(hr_lock_pcm, HR_LOCK_FRAMES, HR_LOCK_RATE, v);
    }
    if (target && hr.trk.target == target && !hidden) {   /* the reticle is HUD: Hide HUD hides it (is_homing no longer does) */
        float sx, sy;
        if (hr_project(state, g, pk.centre, &sx, &sy, NULL)) {
            const float s = sa2v_homingret_lock_scale(hr.trk.t), k = HR_BASE_SCALE * s;
            const int32_t turn = (int32_t)(sa2v_homingret_lock_turn_deg(hr.trk.t) * (65536.0f / 360.0f));
            const int32_t spin = (int32_t)sa2v_homingret_spin_bams(hr.trk.t) + turn;
            float rgb[3];
            sa2v_homingret_colour_rgb(sa2v_homingret_colour_index(in.char_id2, sa2v_opt.ret_col_sonic, sa2v_opt.ret_col_shadow, sa2v_opt.ret_col_amy, sa2v_opt.ret_col_metal), rgb);
            sa2v_menu_color(g, 1.0f, rgb[0], rgb[1], rgb[2]);       /* the character's reticle colour (the art is white) */
            hr_spr(state, g, TEX_SPIN, 128, sx, sy, -3.2f, k, spin & 0xFFFF, flags);
            hr_spr(state, g, TEX_STILL, 128, sx, sy, -3.1f, k, turn & 0xFFFF, flags);
            sa2v_menu_color(g, 1.0f, 1.0f, 1.0f, 1.0f);
#if !defined(__arm__)
            {   static int tr = -1; static unsigned n; if (tr < 0) tr = getenv("SA2V_HR_TRACE") != NULL;   /* host renders: which frames show the reticle */
                if (tr && n++ < 400) printf("HRTRACE reticle frame %u target %08x at %.1f %.1f scale %.3f t %.2f centre %.1f %.1f %.1f\n", GM32(g, 0x0174B03Cu), (unsigned)target, sx, sy, k, hr.trk.t,
                                            pk.centre[0], pk.centre[1], pk.centre[2]); }
#endif
        }
    }
    /* ---- the Chaos Snap afterimage (Jast 12-08 14:28): ONE sprite of his pose-3 shape in the snap colour, fading (was a second skinned body draw:
     * ~13 ms a frame, snapprof1208a). Drawn here, after the whole scene, so scenery never covers it (Jast 12-08 10:44). */
    {   float gp[3], ga; uint32_t gyaw;
        if (sa2v_homingtp_ghost_view(gp, &gyaw, &ga) && !fx_hidden && GM32(g, hr.tl + 4) >= TEX_N2) {
            const uint64_t t0 = hr_now_us();
            float bot[3] = { gp[0], gp[1], gp[2] }, mid[3] = { gp[0], gp[1] + HR_GV_CY, gp[2] }, top[3] = { gp[0], gp[1] + HR_GV_CY + HR_GV_HALF, gp[2] };
            float bx, by, mx, my, tx, ty;
            bot[1] = gp[1] + HR_GV_CY - HR_GV_HALF;
            if (hr_project(state, g, mid, &mx, &my, NULL) && hr_project(state, g, top, &tx, &ty, NULL) && hr_project(state, g, bot, &bx, &by, NULL)) {
                const float hpx = fabsf(by - ty);                                     /* the box height in 640x480 menu units */
                float cp[3]; memcpy(cp, g + 0x01DCFF0Cu, 12);
                const float a = (float)(gyaw & 0xFFFFu) * (6.2831853f / 65536.0f), fx = cosf(a), fz = sinf(a), vx = gp[0] - cp[0], vz = gp[2] - cp[2];
                const float r = atan2f(fx * vz - fz * vx, fx * vx + fz * vz);       /* 0 = the camera looks along his facing: his back */
                const int view = ((int)floorf(r * (8.0f / 6.2831853f) + 0.5f) % 8 + 8) % 8;
                const float sy = hpx / (float)HR_GV_H, sx = sy * HR_MX / HR_MY;       /* square texels on the 960x544 screen */
                if (hpx > 2.0f && hpx < 2000.0f) {
                    float rgb[3]; sa2v_homingret_snap_rgb(sa2v_opt.snap_col, rgb);
                    sa2v_menu_color(g, ga, rgb[0], rgb[1], rgb[2]);
                    const int base = TEX_GHOSTV;
                    const sa2v_texanim an = { HR_GV_W, HR_GV_H, HR_GV_W / 2, HR_GV_H / 2, 0, 0, 255, 255, (int16_t)(base + view), 0 };
                    sa2v_menu_sprite_now(state, g, hr.tl, &an, mx, my, -3.3f, sx, sy, SA2V_SPR_ALPHA | SA2V_SPR_COLOR);
                    sa2v_menu_color(g, 1.0f, 1.0f, 1.0f, 1.0f);
                }
            }
            sa2v_snapprof_add(1, hr_now_us() - t0);
        }
    }
    /* ---- the Chaos Snap cross (Z1): only advances while the game runs (not paused) */
    if (hr_fl_n) {
        const uint64_t sp_t0 = hr_now_us();
        if (!fx_hidden && (sa2v_snap_parts & 1) && GM32(g, hr.tl + 4) >= TEX_N) {
            float rgb[3]; sa2v_homingret_snap_rgb(sa2v_opt.snap_col, rgb);
            for (int i = 0; i < hr_fl_n; i++) {
                float p[3], sx, sy, sc; memcpy(p, hr_fl[i].p, sizeof p);
                const float t = hr_fl[i].t; const int en = hr_fl[i].kind == 1;
                p[1] += 4.0f;                                       /* the body's middle, not the feet */
                if (!hr_project(state, g, p, &sx, &sy, &sc)) continue;
                const float span = (en ? 675.0f : 525.0f) * HR_SNAP_BIG, s2 = (en ? 1.0f : 1.3f) * HR_SNAP_BIG;   /* bodyC.py sizes x HR_SNAP_BIG (Jast 12-08 09:03: "needs to be bigger") */
                if (en && t < 0.45f) {                              /* the enemy's brief glow */
                    sa2v_menu_color(g, 0.6f * (1.0f - t / 0.45f), rgb[0], rgb[1], rgb[2]);
                    hr_spr_px(state, g, TEX_FLARE, 64, 64, sx, sy, 150.0f * HR_SNAP_BIG, 150.0f * HR_SNAP_BIG);
                }
                hr_arm(state, g, sx, sy, t / 0.26f, span, s2, 0, 1, rgb);
                hr_arm(state, g, sx, sy, (t - 0.08f) / 0.26f, span * 0.55f, s2, 1, 0, rgb);
#if !defined(__arm__)
                if (getenv("SA2V_HR_TRACE")) printf("HRTRACE flash frame %u kind %d t %.3f at %.1f %.1f\n", GM32(g, 0x0174B03Cu), hr_fl[i].kind, t, sx, sy);
#endif
            }
            sa2v_menu_color(g, 1.0f, 1.0f, 1.0f, 1.0f);
        }
        sa2v_snapprof_add(0, hr_now_us() - sp_t0);
        if (gs == 16) sa2v_homingret_flash_advance_dt(hr_fixed_dt > 0.0f ? hr_fixed_dt : hr_dt > 0.0f ? hr_dt : 1.0f / 60.0f);
    }
}
#endif

#if !defined(SA2V_HOMINGRET_TEST_PURE)
/* Chaos Snap sound F6 (called by sa2v_homingtp.c after a teleport), at the game's sound-effect volume */
int sa2v_homingret_snap_sound(void) {   /* 1 played, 0 refused / silent (logged by sa2v_homingtp.c) */
    const float v = (float)sa2v_opt.sfx_vol * 0.01f * 0.75f;   /* Jast 12-08 14:01 "only slightly less loud": x0.75 = -2.5 dB */
    if (!(sa2v_snap_parts & 4)) return 0;
    const uint64_t t0 = hr_now_us();
    const int r = v > 0.0f && &sa2v_audio_vita_oneshot ? (sa2v_audio_vita_oneshot(ht_snap_pcm, HT_SNAP_FRAMES, HT_SNAP_RATE, v) ? 1 : 0) : 0;
    sa2v_snapprof_add(2, hr_now_us() - t0);
    return r;
}
#endif
