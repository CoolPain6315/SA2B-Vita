/* test_homing_ret.c: Homing Reticle + teleport flash (native/sa2v_homingret.c): animation curve, show / hide rule per state and character, lock-on tracking, flash queue
 * lifetime, and the whole display function on a synthetic guest memory image with stubbed sprite calls (counts and values of the sprites drawn).
 * make -C runtime test-homing-ret     (SA2V_HOMING_RET_DUMP=<file> also writes the animation table the preview renderer reads) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
#include "sa2v_homingtp.h"
#include "sa2v_homingret.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define NEAR(a, b, e) (fabsf((float)(a) - (float)(b)) <= (e))

/* ---- stubs of the menu layer: record the sprites */
typedef struct { int tex; float x, y, z, k; int32_t ang; int rot; float alpha; } spr_t;
static spr_t sp[64]; static int n_sp, n_load, n_free, last_tl_freed; static float cur_alpha = 1.0f;
void sa2v_menu_color(uint8_t *g, float a, float r, float gr, float b) { (void)g; (void)r; (void)gr; (void)b; cur_alpha = a; }
void sa2v_menu_sprite_now(void *s, uint8_t *g, uint32_t tl, const sa2v_texanim *a, float x, float y, float z, float sx, float sy, uint32_t f) {
    (void)s; (void)g; (void)tl; (void)f; (void)sy;
    if (n_sp < 64) { sp[n_sp].tex = a->texid; sp[n_sp].x = x; sp[n_sp].y = y; sp[n_sp].z = z; sp[n_sp].k = sx; sp[n_sp].ang = 0; sp[n_sp].rot = 0; sp[n_sp].alpha = cur_alpha; n_sp++; }
}
void sa2v_menu_sprite_now_ang(void *s, uint8_t *g, uint32_t tl, const sa2v_texanim *a, float x, float y, float z, float sx, float sy, uint32_t f, int32_t ang) {
    sa2v_menu_sprite_now(s, g, tl, a, x, y, z, sx, sy, f); sp[n_sp - 1].ang = ang; sp[n_sp - 1].rot = 1;
}
static uint32_t fake_tl; static char pak_seen[256];
uint32_t sa2v_menu_load_texlist(void *s, uint8_t *g, const char *n) { (void)s; (void)g; (void)n; n_load++; return fake_tl; }
void sa2v_menu_free_texlist(void *s, uint8_t *g, uint32_t t) { (void)s; (void)g; n_free++; last_tl_freed = (int)t; }
void sa2v_menu_pak_redirect(const char *n, const char *p) { (void)n; snprintf(pak_seen, sizeof pak_seen, "%s", p); }
int sa2v_hud_hidden, sa2v_skinmenu_open;
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) { (void)state; (void)fn; (void)nargs; (void)args; return 0; }   /* the game's projection: not available on the host, the replica is used */

/* stub: the Vita audio one-shot (weak in the real build; macOS needs a definition to link) */
int sa2v_audio_vita_oneshot(const int16_t *pcm, uint32_t frames, uint32_t rate, float vol) { (void)pcm; (void)frames; (void)rate; (void)vol; return 0; }
#include "../native/sa2v_homingret.c"
sa2v_options_t sa2v_opt;   /* the real one lives in sa2v_options.c (not linked here) */
int sa2v_shop_emerald_bank(sa2v_shop_state *st, int idx, const char *dir) { (void)st; (void)idx; (void)dir; return 0; }   /* sa2v_emerald.c's banking: unused here */

#define MEMSZ 0x02000000u
static uint8_t *g;
static void w32(uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static void w16(uint32_t a, uint16_t v) { memcpy(g + a, &v, 2); }
static void wf(uint32_t a, float f) { memcpy(g + a, &f, 4); }
#define LIST 0x01DE6FA0u
#define CO1  0x01C00000u
#define CO2  0x01C01000u
#define ENT  0x01C10000u
static void mk_enemy(uint32_t e, float x, float y, float z) {
    const uint32_t ci = e + 0x100, arr = e + 0x200;
    memset(g + e, 0, 0x300);
    w32(e + 0x2C, ci); w16(ci, 2); w32(ci + 0xC, arr);
    g[arr + 3] = 0x20; w32(arr + 4, 0x420u);
    wf(arr + 8, x); wf(arr + 0xC, y); wf(arr + 0x10, z);
}
static void player(int cid, int action, int status) {
    w32(0x01DEA6C0u, CO1); w32(0x01DE9600u, CO2); g[CO2 + 3] = (uint8_t)cid; g[CO1] = (uint8_t)action; w16(CO1 + 4, (uint16_t)status);
}
static void scene(void) {      /* player at the origin facing +z (rot.y 0x4000), one enemy 30 units ahead, camera 45 units behind looking forward */
    memset(g, 0, MEMSZ);
    fake_tl = 0x00500000u; const uint32_t arr = 0x00500100u;
    w32(0x00500000u, arr); w32(0x00500004u, 24); w32(arr + 8, 1);
    w32(0x0174B040u, 5); w16(0x01934BE0u, 16);
    wf(0x00905664u, 10000.0f);
    w32(CO1 + 0xC, 0x4000u); wf(CO1 + 0x14, 0); wf(CO1 + 0x18, 0); wf(CO1 + 0x1C, 0);
    wf(CO2 + 0x1B4, -20.0f);                                                  /* the jump started 20 below: the game's homing gate is open */
    player(0, 6, 0);
    mk_enemy(ENT, 0.0f, 5.0f, 30.0f);
    w32(LIST, ENT); wf(LIST + 4, 30.0f); w32(LIST + 8, 0);
    float cp[3] = { 0, 10, -45 }, ct[3] = { 0, 10, 0 };
    memcpy(g + 0x01DCFF0Cu, cp, 12); memcpy(g + 0x01DCFF30u, ct, 12);
}
static int draw(void) { n_sp = 0; sa2v_homingret_display(NULL, g); return n_sp; }

int main(void) {
    g = calloc(1, MEMSZ); if (!g) { puts("no memory"); return 2; }

    /* ---- lock-on curve */
    CHECK(NEAR(sa2v_homingret_lock_scale(0.0f), 2.6f, 1e-4f));
    CHECK(NEAR(sa2v_homingret_lock_scale(-1.0f), 2.6f, 1e-4f));
    CHECK(NEAR(sa2v_homingret_lock_scale(0.30f), 1.12f, 1e-3f));          /* overshoot peak when the move ends */
    CHECK(NEAR(sa2v_homingret_lock_scale(0.45f), 1.0f, 1e-4f));            /* settled */
    CHECK(NEAR(sa2v_homingret_lock_scale(0.44f), 1.0f, 0.01f));
    CHECK(NEAR(sa2v_homingret_lock_scale(5.0f), 1.0f, 1e-6f));
    { float prev = 99.0f; int mono = 1, over = 0, under = 0; for (float t = 0; t <= 0.45f; t += 0.005f) { const float s = sa2v_homingret_lock_scale(t); if (s > prev + 1e-5f) mono = 0; prev = s; if (s > 1.0f) over = 1; if (s < 1.0f - 1e-4f) under = 1; }
      CHECK(mono && over && !under); }                                      /* never below 1.0, never growing, passes 1.12 -> 1.0 */
    CHECK(NEAR(sa2v_homingret_lock_scale(0.15f), 1.12f + (2.6f - 1.12f) * 0.125f, 0.01f));    /* ease-out cubic: 87.5 % of the way at half time */
    CHECK(NEAR(sa2v_homingret_lock_turn_deg(0.0f), 90.0f, 1e-4f));
    CHECK(NEAR(sa2v_homingret_lock_turn_deg(0.15f), 90.0f * 0.125f, 0.01f));
    CHECK(NEAR(sa2v_homingret_lock_turn_deg(0.30f), 0.0f, 1e-4f));
    CHECK(sa2v_homingret_lock_turn_deg(0.31f) == 0.0f && sa2v_homingret_lock_turn_deg(2.0f) == 0.0f);
    /* ---- spin: one turn per 3 s */
    CHECK(sa2v_homingret_spin_bams(0.0f) == 0);
    CHECK(sa2v_homingret_spin_bams(0.75f) == 0x4000u);
    CHECK(sa2v_homingret_spin_bams(1.5f) == 0x8000u);
    CHECK(sa2v_homingret_spin_bams(3.0f) == 0);
    CHECK(sa2v_homingret_spin_bams(3.75f) == 0x4000u);
    /* ---- characters + show rule */
    CHECK(sa2v_homingret_char_ok(0) && sa2v_homingret_char_ok(1) && sa2v_homingret_char_ok(8) && sa2v_homingret_char_ok(0xC));
    CHECK(!sa2v_homingret_char_ok(2) && !sa2v_homingret_char_ok(3) && !sa2v_homingret_char_ok(4) && !sa2v_homingret_char_ok(5) && !sa2v_homingret_char_ok(6) && !sa2v_homingret_char_ok(7) && !sa2v_homingret_char_ok(9) && !sa2v_homingret_char_ok(10));
    { sa2v_homingret_in in = { 1, 1, 0, 0, 16, 0, 0, 1, 0, 6, 0, 1 };
      CHECK(sa2v_homingret_should_look(&in));
      /* pt1204 item 7: the game's own homing gate, not just "in the air" */
      in.home_ok = 0; CHECK(!sa2v_homingret_should_look(&in)); in.home_ok = 1;
      in.status = 0x4000; CHECK(!sa2v_homingret_should_look(&in)); in.status = 0;
      CHECK(!sa2v_homingret_home_ok(0.0f, 10.0f, 12.0f, 13));            /* risen 2 units: too early */
      CHECK(!sa2v_homingret_home_ok(1.0f, 10.0f, 18.0f, 13));            /* exactly 8 and exactly 1: not more */
      CHECK(sa2v_homingret_home_ok(0.0f, 10.0f, 18.5f, 13));             /* risen more than 8 */
      CHECK(sa2v_homingret_home_ok(0.0f, 10.0f, 1.0f, 13));              /* 9 below the start (falling past it) */
      CHECK(sa2v_homingret_home_ok(-1.5f, 10.0f, 10.0f, 13));            /* |[0x1DE94A4]| > 1 */
      CHECK(sa2v_homingret_home_ok(0.0f, 10.0f, 10.0f, 0x40));           /* level word 0x40 */
      for (int c = 0; c < 16; c++) { in.char_id2 = c; CHECK(sa2v_homingret_should_look(&in) == (c == 0 || c == 1 || c == 8 || c == 0xC)); }
      in.char_id2 = 1;
      in.action = 5; CHECK(!sa2v_homingret_should_look(&in)); in.action = 0xD; CHECK(!sa2v_homingret_should_look(&in)); in.action = 6;
      in.action = 0x46; CHECK(sa2v_homingret_should_look(&in)); in.home_ok = 0; CHECK(!sa2v_homingret_should_look(&in)); in.home_ok = 1; in.action = 0x45; CHECK(sa2v_homingret_should_look(&in)); in.action = 6;   /* bounce rebound / dive (Jast 12-19) */
      in.status = 1; CHECK(!sa2v_homingret_should_look(&in)); in.status = 2; CHECK(!sa2v_homingret_should_look(&in)); in.status = 0x100; CHECK(sa2v_homingret_should_look(&in)); in.status = 0;
      in.enabled = 0; CHECK(!sa2v_homingret_should_look(&in)); in.enabled = 1;
      in.stage = 0; CHECK(!sa2v_homingret_should_look(&in)); in.stage = 1;
      in.two_player = 1; CHECK(!sa2v_homingret_should_look(&in)); in.two_player = 0;
      in.hud_hidden = 1; CHECK(!sa2v_homingret_should_look(&in)); in.hud_hidden = 0;
      in.game_state = 17; CHECK(!sa2v_homingret_should_look(&in)); in.game_state = 9; CHECK(!sa2v_homingret_should_look(&in)); in.game_state = 2; CHECK(!sa2v_homingret_should_look(&in)); in.game_state = 16;
      in.card = 1; CHECK(!sa2v_homingret_should_look(&in)); in.card = 0;
      in.panel_open = 1; CHECK(!sa2v_homingret_should_look(&in)); in.panel_open = 0;
      in.have_player = 0; CHECK(!sa2v_homingret_should_look(&in)); in.have_player = 1;
      CHECK(sa2v_homingret_should_look(&in)); }
    /* ---- tracking: restart on a new target, hide at once without one */
    { sa2v_homingret_track s = { 0, 0 };
      sa2v_homingret_track_step(&s, 1, 0, 0.016f); CHECK(s.target == 0 && s.t == 0.0f);
      sa2v_homingret_track_step(&s, 1, 0x100, 0.016f); CHECK(s.target == 0x100 && s.t == 0.0f);      /* the lock frame is t = 0 */
      sa2v_homingret_track_step(&s, 1, 0x100, 0.1f); sa2v_homingret_track_step(&s, 1, 0x100, 0.1f); CHECK(NEAR(s.t, 0.2f, 1e-5f));
      sa2v_homingret_track_step(&s, 1, 0x200, 0.1f); CHECK(s.target == 0x200 && s.t == 0.0f);        /* a different target restarts the animation */
      sa2v_homingret_track_step(&s, 1, 0x200, 0.1f); CHECK(s.t > 0.0f);
      sa2v_homingret_track_step(&s, 1, 0, 0.1f); CHECK(s.target == 0 && s.t == 0.0f);                 /* no target: hidden immediately */
      sa2v_homingret_track_step(&s, 1, 0x200, 0.1f); CHECK(s.t == 0.0f);                              /* the same one coming back locks again from the start */
      sa2v_homingret_track_step(&s, 1, 0x200, 0.1f); sa2v_homingret_track_step(&s, 0, 0x200, 0.1f); CHECK(s.target == 0 && s.t == 0.0f); }  /* not in a homing state: hidden */
    /* ---- flash queue */
    sa2v_homing_reticle = 0; sa2v_homingret_flash_clear();
    sa2v_homingtp_flash(1, 2, 3); CHECK(sa2v_homingret_flash_count() == 0);                              /* option off: nothing queued (zero cost) */
    sa2v_homing_reticle = 1;
    sa2v_homingtp_flash(1, 2, 3); sa2v_homingtp_flash(4, 5, 6); CHECK(sa2v_homingret_flash_count() == 2);
    { float p[3]; int age; CHECK(sa2v_homingret_flash_get(1, p, &age) && p[0] == 4 && p[2] == 6 && age == 0); CHECK(!sa2v_homingret_flash_get(2, p, &age)); }
    for (int i = 0; i < SA2V_HR_FLASH_FRAMES - 1; i++) { sa2v_homingret_flash_advance(); CHECK(sa2v_homingret_flash_count() == 2); }   /* alive for ages 0..5 */
    sa2v_homingret_flash_advance(); CHECK(sa2v_homingret_flash_count() == 0);                                                          /* gone after 6 frames */
    sa2v_homingret_flash_advance(); CHECK(sa2v_homingret_flash_count() == 0);
    sa2v_homingret_flash(NAN, 0, 0); sa2v_homingret_flash(0, INFINITY, 0); CHECK(sa2v_homingret_flash_count() == 0);
    for (int i = 0; i < 20; i++) sa2v_homingret_flash((float)i, 0, 0); CHECK(sa2v_homingret_flash_count() == SA2V_HR_FLASH_MAX);          /* bounded, newest kept */
    { float p[3]; int age; sa2v_homingret_flash_get(SA2V_HR_FLASH_MAX - 1, p, &age); CHECK(p[0] == 19.0f); } sa2v_homingret_flash_clear();
    { float s0, a0, s5, a5, sp_ = 0, ap = 2; int up = 1, down = 1;
      for (int a = 0; a < SA2V_HR_FLASH_FRAMES; a++) { float s, al; sa2v_homingret_flash_look(a, &s, &al); if (a && s <= sp_) up = 0; if (a && al >= ap) down = 0; sp_ = s; ap = al; }
      sa2v_homingret_flash_look(0, &s0, &a0); sa2v_homingret_flash_look(5, &s5, &a5);
      CHECK(up && down && s0 < s5 && a0 > a5 && a0 <= 1.0f && a5 >= 0.0f && s0 >= 0.5f && s5 <= 3.0f); }                                  /* scale grows, alpha fades */

    /* ---- the display: sprites per situation */
    scene(); sa2v_homing_reticle = 0; hr.tl = fake_tl; hr.tried = 1;
    CHECK(draw() == 0);                                                                                  /* option off: nothing */
    sa2v_homing_reticle = 1; memset(&hr.trk, 0, sizeof hr.trk);
    CHECK(draw() == 2);                                                                                  /* Sonic jumping, an enemy ahead in range */
    CHECK(sp[0].tex == 0 && sp[1].tex == 1 && sp[0].rot && sp[1].rot);                                   /* the spinning part, then the still part on top; both rotated sprites */
    CHECK(sp[0].z < sp[1].z);
    CHECK(sp[0].x > 280.0f && sp[0].x < 360.0f && sp[0].y > 150.0f && sp[0].y < 330.0f);                 /* the target is near the middle of the view */
    CHECK(NEAR(sp[0].k, HR_BASE_SCALE * 2.6f, 0.01f) && NEAR(sp[0].k, sp[1].k, 1e-6f));                  /* the lock frame: scale 2.6 */
    CHECK(NEAR(sp[0].alpha, 1.0f, 1e-4f));
    CHECK(NEAR(HR_BASE_SCALE * 128.0f * (544.0f / 480.0f), 51.2f, 0.01f));                               /* locked: 128 px of texture = 51.2 px on the 960x544 screen */
    CHECK(((sp[0].ang & 0xFFFF) == 0x4000) && ((sp[1].ang & 0xFFFF) == 0x4000));                         /* +90 degrees turn at t = 0 (spin 0) */
    hr.trk.t = 1.0f; draw();
    CHECK(NEAR(sp[0].k, HR_BASE_SCALE, 1e-5f) && NEAR(sp[1].k, HR_BASE_SCALE, 1e-5f));                   /* settled */
    CHECK(sp[1].ang == 0 && !sp[1].rot);                                                                 /* no turn left: still part drawn plain */
    { const int ang = sp[0].ang & 0xFFFF; CHECK(ang == (int)sa2v_homingret_spin_bams(hr.trk.t)); }
    CHECK(draw() == 2 && hr.trk.target == ENT);
    /* hides at once without a target, and re-locks from the start */
    w32(LIST, 0); CHECK(draw() == 0 && hr.trk.target == 0); w32(LIST, ENT);
    CHECK(draw() == 2 && hr.trk.t == 0.0f);
    /* another enemy nearer: the lock moves, the animation restarts */
    hr.trk.t = 1.0f; mk_enemy(ENT + 0x1000, 3.0f, 5.0f, 20.0f); w32(LIST, ENT + 0x1000); wf(LIST + 4, 20.0f); w32(LIST + 8, ENT); wf(LIST + 12, 30.0f); w32(LIST + 16, 0);
    CHECK(draw() == 2 && hr.trk.target == ENT + 0x1000 && hr.trk.t == 0.0f);
    w32(LIST, ENT); wf(LIST + 4, 30.0f); w32(LIST + 8, 0);
    /* every character / state that must NOT show */
    for (int c = 0; c < 16; c++) { player(c, 6, 0); const int want = (c == 0 || c == 1 || c == 8 || c == 0xC); CHECK(draw() == (want ? 2 : 0)); }
    player(0, 6, 0);
    player(0, 6, 1); CHECK(draw() == 0); player(0, 6, 0);                                                 /* on the ground */
    player(0, 0xD, 0); CHECK(draw() == 0); player(0, 6, 1); draw(); player(0, 5, 0);   /* 0xD = the attack went at ENT (13b ignore); the landing clears it */ CHECK(draw() == 0); player(1, 6, 0); CHECK(draw() == 2); player(0, 6, 0);
    g[0x0174AFDEu] = 1; CHECK(draw() == 0); g[0x0174AFDEu] = 0;                                         /* 2P */
    sa2v_hud_hidden = 1; CHECK(draw() == 0); sa2v_hud_hidden = 0;
    sa2v_skinmenu_open = 1; CHECK(draw() == 0); sa2v_skinmenu_open = 0;
    w32(0x01A5A284u, 1); CHECK(draw() == 0); w32(0x01A5A284u, 0);                                        /* the stage title card */
    w16(0x01934BE0u, 17); CHECK(draw() == 0); w16(0x01934BE0u, 9); CHECK(draw() == 0); w16(0x01934BE0u, 16);   /* paused / dying */
    w32(0x0174B040u, 14); CHECK(draw() == 0); w32(0x0174B040u, 5);                                       /* not in a stage */
    CHECK(draw() == 2);
    wf(LIST + 4, 20000.0f); CHECK(draw() == 0); wf(LIST + 4, 30.0f);                                     /* out of range ([0x905664]) */
    w32(CO1 + 0xC, 0xC000u); CHECK(draw() == 0); w32(CO1 + 0xC, 0x4000u);                                /* the target is behind the player: the game would not pick it */
    { float cp[3] = { 0, 10, 60 }, ct[3] = { 0, 10, 100 }; memcpy(g + 0x01DCFF0Cu, cp, 12); memcpy(g + 0x01DCFF30u, ct, 12); CHECK(draw() == 0);   /* camera in front of the target looking away: behind it, no sprite */
      float cp2[3] = { 0, 10, -45 }, ct2[3] = { 0, 10, 0 }; memcpy(g + 0x01DCFF0Cu, cp2, 12); memcpy(g + 0x01DCFF30u, ct2, 12); }
    wf(CO2 + 0x1B4, -3.0f); CHECK(draw() == 0); wf(CO2 + 0x1B4, -20.0f);                                /* only 3 units into the jump: the game could not home yet */
    w16(CO1 + 4, 0x4000); CHECK(draw() == 0); w16(CO1 + 4, 0);                                            /* status 0x4000 (no homing, e.g. a launch) */
    CHECK(draw() == 2);
    /* pt1204: a LOCAL-space collision centre (attr 0x20 clear) is drawn at the entity's world height, not near world y 0 */
    {   float ys[2]; int ok = 1;
        for (int k = 0; k < 2; k++) {
            mk_enemy(ENT, 0.0f, 5.0f, 0.0f); w32(ENT + 0x200 + 4, 0x400u);                                /* offset (0, 5, 0) from the entity */
            wf(ENT + 0x14, 0.0f); wf(ENT + 0x18, k ? 300.0f : 0.0f); wf(ENT + 0x1C, 30.0f);
            wf(CO1 + 0x18, k ? 290.0f : 0.0f); wf(CO2 + 0x1B4, k ? 270.0f : -20.0f);
            float cp[3] = { 0, k ? 310.0f : 10.0f, -45 }, ct[3] = { 0, k ? 310.0f : 10.0f, 0 }; memcpy(g + 0x01DCFF0Cu, cp, 12); memcpy(g + 0x01DCFF30u, ct, 12);
            hr.trk.t = 1.0f; if (draw() != 2) ok = 0; ys[k] = sp[0].y; }
        CHECK(ok && NEAR(ys[0], ys[1], 0.5f));                                                           /* same view of the same scene 300 units higher: same screen point */
        mk_enemy(ENT, 0.0f, 5.0f, 30.0f); wf(CO1 + 0x18, 0); wf(CO2 + 0x1B4, -20.0f);
        float cp[3] = { 0, 10, -45 }, ct[3] = { 0, 10, 0 }; memcpy(g + 0x01DCFF0Cu, cp, 12); memcpy(g + 0x01DCFF30u, ct, 12); }
    hr.tl = 0; CHECK(draw() == 0);                                                                       /* the pak is not loaded: nothing */
    hr.tl = fake_tl;
    /* ---- Chaos Snap Z1 cross through the display: SA2V_HR_FLASH_FRAMES frames while playing (fixed 1/60 s steps), held while paused, kept when the HUD is hidden */
    scene(); player(2, 0, 1); hr.tl = fake_tl; hr.tried = 1; sa2v_homing_reticle = 1; sa2v_homingret_flash_clear(); hr_fixed_dt = 1.0f / 60.0f;
    sa2v_homingtp_flash(0.0f, 0.0f, 30.0f);
    { int frames_seen = 0, texok = 1, vert = 0;
      for (int f = 0; f < SA2V_HR_FLASH_FRAMES + 3; f++) { const int n = draw(); if (n > 0) frames_seen++;
        for (int i = 0; i < n; i++) { if (sp[i].tex < 3 || sp[i].tex > 7) texok = 0; if (sp[i].tex == 5 || sp[i].tex == 6) vert = 1; } }
      CHECK(frames_seen >= 15 && frames_seen <= SA2V_HR_FLASH_FRAMES && texok && vert); }
    sa2v_homingtp_flash(0.0f, 0.0f, 30.0f); w16(0x01934BE0u, 17);
    for (int f = 0; f < 10; f++) CHECK(draw() > 0);                                                      /* paused: shown, not ageing */
    sa2v_hud_hidden = 1; CHECK(draw() > 0); sa2v_hud_hidden = 0;   /* Jast 12-22: Hide HUD keeps the Chaos Snap effects (only the reticle is HUD) */
    w16(0x01934BE0u, 16); for (int f = 0; f < SA2V_HR_FLASH_FRAMES + 2; f++) draw(); CHECK(draw() == 0 && sa2v_homingret_flash_count() == 0);
    sa2v_homingret_flash_k(0.0f, 0.0f, 30.0f, 1); CHECK(draw() > 0); sa2v_homingret_flash_clear();       /* the enemy cross */
    sa2v_homingtp_flash(0.0f, 0.0f, -80.0f); CHECK(draw() == 0);                                         /* behind the camera: not drawn (and gone after its frames) */
    sa2v_homingret_flash_clear();
    w32(0x0174B040u, 14); sa2v_homingtp_flash(0.0f, 0.0f, 30.0f); CHECK(draw() == 0 && sa2v_homingret_flash_count() == 0); w32(0x0174B040u, 5);   /* leaving the stage drops the queue */
    sa2v_homing_reticle = 0; sa2v_homingtp_flash(0.0f, 0.0f, 30.0f); CHECK(sa2v_homingret_flash_count() == 0);

    /* ---- pak load / free (loader-safe window) */
    {   const char *root = "build/homing/test_root"; char cmd[200]; snprintf(cmd, sizeof cmd, "mkdir -p %s", root); if (system(cmd)) return 2;
        setenv("SA2V_HOMING_ROOT", root, 1);
        char p[260]; snprintf(p, sizeof p, "%s/sa2v_homing.pak", root); FILE *f = fopen(p, "wb"); if (!f) return 2; fputc(0, f); fclose(f);
        scene(); sa2v_homing_reticle = 1; hr.tl = 0; hr.tried = 0; n_load = n_free = 0;
        w32(0x01A5A284u, 1); w16(0x01934BE0u, 5); sa2v_homingret_frame(NULL, g); CHECK(n_load == 0 && hr.tl == 0);          /* the title card owns the loader */
        w16(0x01934BE0u, 2); sa2v_homingret_frame(NULL, g); CHECK(n_load == 1 && hr.tl == fake_tl && !strcmp(pak_seen, "build/homing/test_root/sa2v_homing.pak"));   /* its safe window */
        sa2v_homingret_frame(NULL, g); sa2v_homingret_frame(NULL, g); CHECK(n_load == 1);                                    /* once */
        w32(0x01A5A284u, 0); w16(0x01934BE0u, 16); sa2v_homingret_frame(NULL, g); CHECK(n_load == 1 && n_free == 0);
        w32(0x0174B040u, 14); sa2v_homingret_frame(NULL, g); CHECK(n_free == 1 && hr.tl == 0);                               /* left the stage: freed */
        w32(0x0174B040u, 5); sa2v_homingret_frame(NULL, g); CHECK(n_load == 2);                                              /* next stage: loaded again */
        sa2v_homingret_before_bank_reset(NULL, g); CHECK(n_free == 2 && hr.tl == 0);                                         /* the bank reset frees it */
        sa2v_homingret_frame(NULL, g); CHECK(n_load == 3);
        sa2v_homing_reticle = 0; sa2v_homingret_frame(NULL, g); CHECK(n_free == 3 && hr.tl == 0); n_load = 0;                /* option off: freed, nothing loaded */
        sa2v_homingret_frame(NULL, g); CHECK(n_load == 0);
        sa2v_homing_reticle = 1; remove(p); hr.tl = 0; hr.tried = 0; sa2v_homingret_frame(NULL, g); CHECK(n_load == 0 && hr.tl == 0);   /* no pak: quiet, nothing drawn */
        CHECK(draw() == 0); }

    if (getenv("SA2V_HOMING_RET_DUMP")) {   /* the animation table for tools/homing/render_reticle_preview.py: t scale turn_deg spin_deg */
        FILE *f = fopen(getenv("SA2V_HOMING_RET_DUMP"), "w");
        if (f) { for (float t = 0.0f; t <= 3.0001f; t += 0.025f) fprintf(f, "%.3f %.5f %.4f %.4f\n", t, sa2v_homingret_lock_scale(t), sa2v_homingret_lock_turn_deg(t), (float)sa2v_homingret_spin_bams(t) * (360.0f / 65536.0f)); fclose(f); }
    }
    /* per-character colour (Jast 2026-12-04): defaults green; Shadow 1, Amy 8, Metal 0xC, else Sonic's */
    CHECK(sa2v_homingret_colour_index(0, 0, 0, 0, 0) == 0);
    CHECK(sa2v_homingret_colour_index(0, 3, 1, 5, 6) == 3);
    CHECK(sa2v_homingret_colour_index(1, 3, 1, 5, 6) == 1);
    CHECK(sa2v_homingret_colour_index(8, 3, 1, 5, 6) == 5);
    CHECK(sa2v_homingret_colour_index(0xC, 3, 1, 5, 6) == 6);
    CHECK(sa2v_homingret_colour_index(1, 0, 9, 0, 0) == 0);    /* out of range -> green */
    { float c[3]; sa2v_homingret_colour_rgb(0, c); CHECK(c[0] < 0.5f && c[1] > 0.99f && c[2] < 0.3f);
      sa2v_homingret_colour_rgb(1, c); CHECK(c[0] > 0.99f && c[1] < 0.2f);
      sa2v_homingret_colour_rgb(-1, c); CHECK(c[1] > 0.99f); }
    printf("test_homing_ret: %d checks, %d failed\n", checks, fails);
    free(g);
    {   /* pt1205j 13b: the spring a homing attack just went at is skipped on the way up, until 2.5 s pass or the player lands */
        sa2v_homingret_ignore ig = { 0, 0.0f };
        CHECK(sa2v_homingret_ignore_step(&ig, 0, 1, 0, 0x200, 0.016f) == 0x200);           /* nothing ignored yet */
        CHECK(sa2v_homingret_ignore_step(&ig, 0x200, 1, 0, 0, 0.016f) == 0 && ig.ent == 0x200); /* the attack went at it */
        CHECK(sa2v_homingret_ignore_step(&ig, 0, 1, 0, 0x200, 0.5f) == 0);                 /* bounced up: same spring, hidden */
        CHECK(sa2v_homingret_ignore_step(&ig, 0, 1, 0, 0x300, 0.016f) == 0x300);           /* another target still shows */
        for (int k = 0; k < 30; k++) sa2v_homingret_ignore_step(&ig, 0, 1, 0, 0, 0.1f);
        CHECK(ig.ent == 0 && sa2v_homingret_ignore_step(&ig, 0, 1, 0, 0x200, 0.016f) == 0x200);   /* after 2.5 s it counts again */
        sa2v_homingret_ignore_step(&ig, 0x200, 1, 0, 0, 0.016f);
        CHECK(sa2v_homingret_ignore_step(&ig, 0, 0, 1, 0, 0.016f) == 0 && ig.ent == 0);    /* landing clears it */
        CHECK(sa2v_homingret_ignore_step(&ig, 0x200, 0, 0, 0, 0.016f) == 0 && ig.ent == 0); /* a lock lost any other way (pause, HUD off, landing) ignores nothing */
    }
    return fails ? 1 : 0;
}
