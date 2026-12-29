/* sa2v_homingret.h: Homing Reticle + Shadow teleport flash (SA2B-Vita, option homing_reticle). Plan: docs/HOMING_TELEPORT_RETICLE_PLAN.md.
 * The pure part (animation curves, show / hide rule, lock-on tracking, flash queue) has no game dependency and is host-tested (tests/test_homing_ret.c). */
#ifndef SA2V_HOMINGRET_H
#define SA2V_HOMINGRET_H
#include <stdint.h>

extern int sa2v_homing_reticle;                        /* option value && SA2B-Vita (set by sa2v_mods_init); 0 = everything below is skipped */
extern void (*sa2v_homingret_log)(const char *line);

/* ---- lock-on animation (t = seconds since the target was locked) */
#define SA2V_HR_LOCK_SCALE0   2.6f    /* starting scale */
#define SA2V_HR_LOCK_PEAK     1.12f   /* overshoot, reached when the move ends */
#define SA2V_HR_LOCK_MOVE_S   0.30f   /* scale 2.6 -> 1.12 and turn +90 -> 0 degrees, ease-out */
#define SA2V_HR_LOCK_SETTLE_S 0.45f   /* back to exactly 1.0 */
#define SA2V_HR_LOCK_TURN_DEG 90.0f
#define SA2V_HR_SPIN_PERIOD_S 3.0f    /* the outer part turns once per 3 s */
#define SA2V_HR_LOCK_SOUND_S  0.12f   /* the lock-on sound plays this long after a new lock (the zoom-in is ~80 % done) */
#define SA2V_HR_SIZE_PX       48.0f   /* locked size on the 960x544 screen: the 120 unit art box (128 px of texture = 51.2 px) */
float    sa2v_homingret_lock_scale(float t);
float    sa2v_homingret_lock_turn_deg(float t);
uint32_t sa2v_homingret_spin_bams(float t);           /* 0..0xFFFF, one turn per SA2V_HR_SPIN_PERIOD_S */

/* ---- show / hide */
typedef struct {
    int enabled;        /* sa2v_homing_reticle */
    int stage;          /* GameMode == 5 */
    int two_player;
    int hud_hidden;     /* pause-list "Hide HUD" */
    int game_state;     /* [0x1934BE0]: 16 = playing (17 pause, load / title card / restart / death are other values) */
    int card;           /* the stage title card is alive */
    int panel_open;     /* the costume panel */
    int have_player;
    int char_id2;       /* CharObj2Base +3 */
    int action;         /* EntityData1 +0 */
    int status;         /* EntityData1 +4 (bits 0-1 = on the ground / on an object, 0x4000 = no homing) */
    int home_ok;        /* sa2v_homingret_home_ok: the game's own "a homing attack may start now" height / flag test */
} sa2v_homingret_in;
int sa2v_homingret_home_ok(float g_1de94a4, float co2_1b4, float pos_y, int level_word);
int sa2v_homingret_char_ok(int char_id2);             /* Sonic 0, Shadow 1, Amy 8, Metal Sonic 0xC */
int sa2v_homingret_should_look(const sa2v_homingret_in *in);   /* 1 = ask the game's selection for a target this frame (the game would allow a homing attack now) */

/* ---- lock-on tracking: restarts the animation when the target changes, hides at once when there is none */
typedef struct { uint32_t target; float t; } sa2v_homingret_track;
/* per-character colour: index from CharID2 + the four ret_col_* options; rgb 0..1 */
int sa2v_homingret_colour_index(int char_id2, int sonic, int shadow, int amy, int metal);
void sa2v_homingret_colour_rgb(int idx, float rgb[3]);
void sa2v_homingret_track_step(sa2v_homingret_track *s, int look, uint32_t target, float dt);   /* returns nothing; s->target == 0 = hidden */
/* ---- the target just homed into (pt1205j 13b, Jast: "it should ignore the spring you have just hit for a few seconds"): when the homing attack (action 0x0D) starts
 * while the reticle is on a target, that target is skipped for SA2V_HR_IGNORE_S or until the player is on the ground, so a spring hit by a homing attack does
 * not get the reticle again on the way up. Returns the target to show (0 = none). */
#define SA2V_HR_IGNORE_S 2.5f
typedef struct { uint32_t ent; float t; } sa2v_homingret_ignore;
uint32_t sa2v_homingret_ignore_step(sa2v_homingret_ignore *ig, uint32_t shown_prev, int homing, int on_ground, uint32_t target, float dt);

/* ---- Chaos Snap flash: SA2V_HR_FLASH_FRAMES frames, scale up + fade, a queue of a few */
#define SA2V_HR_FLASH_FRAMES 27   /* Z1 (12-08): the whole cross + enemy glow = 0.45 s at 60 fps (time based since Z1) */
#define SA2V_HR_FLASH_MAX    8
void  sa2v_homingret_flash(float x, float y, float z); /* queue one (only while the option is on); also what sa2v_homingtp_flash forwards to */
int   sa2v_homingret_flash_count(void);
void  sa2v_homingret_flash_look(int age, float *scale, float *alpha);   /* scale (world radius factor 0.5 .. 3.0) and alpha at a frame age 0 .. 5 */
int   sa2v_homingret_flash_get(int i, float pos[3], int *age);
void  sa2v_homingret_flash_advance(void);              /* one frame older; the ones past the last frame leave */
void  sa2v_homingret_flash_clear(void);
void  sa2v_homingret_flash_k(float x, float y, float z, int kind);   /* kind 0 vanish (player cross), 1 reappear (enemy cross + glow) */
void  sa2v_homingret_flash_advance_dt(float dt);
void  sa2v_homingret_snap_rgb(int idx, float rgb[3]);           /* option snap_col -> colour */

void sa2v_homingret_display(void *state, void *memory);              /* called from sub_44e9c0 (sa2v_skinmenu.c) after the task display pass */
void sa2v_homingret_frame(void *state, void *memory);                /* once per frame (chaoprize frame hook): pak load / free in the loader-safe window */
void sa2v_homingret_before_bank_reset(void *state, void *memory);    /* frees the pak at the hard texture boundary (sa2v_mainmenu.c) */
#endif
