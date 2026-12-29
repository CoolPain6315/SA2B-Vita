/* sa2v_homingtp.h: Shadow Teleport Homing = "Chaos Snap" (SA2B-Vita, option homing_teleport). When Shadow starts a homing
 * attack on an enemy he vanishes (green flash + snap sound), the game's own homing attack runs unseen, and he reappears with a flash
 * (pt1204: the earlier warp to a point short of the enemy is gone).
 * Facts and plan: docs/HOMING_TELEPORT_RETICLE_PLAN.md. The decision code works on a guest memory image g (VA v = g + v). */
#ifndef SA2V_HOMINGTP_H
#define SA2V_HOMINGTP_H
#include <stdint.h>

extern int sa2v_homing_teleport;                      /* option value && SA2B-Vita (set by sa2v_mods_init) */
extern volatile uint32_t sa2v_homingtp_count;         /* teleports done */
extern void (*sa2v_homingtp_log)(const char *line);   /* first 20 teleports logged when set */

/* enemy rule (verified on all 353 object-table entries): ci = [ent+0x2C]; ci id (u16 at ci+0) != 4, arr = [ci+0xC],
 * arr[0] damage byte (+3) & 0x20 and arr[0] attribute dword (+4) & 0x400. 1 = "E ..." enemy. */
int sa2v_homing_is_enemy(const uint8_t *g, uint32_t ent);

typedef struct {
    int32_t rot_y;        /* player's rot.y when the game's selection ran (BAMS) */
    int     any_angle;    /* co2 +0x24 & 0x8000: no angle limit */
    int     relax;        /* 1 when the level word 0x1934B70 == 0x40: failing the angle limit does not skip the entry */
    float   max_dist;     /* [0x905664]: only entries nearer than this are kept */
    int     flip;         /* [0x8AF004] < [0x1DE94A4]: angle = 0x8000 - angle */
} sa2v_homing_sel_in;

typedef struct { uint32_t ent; float dist; float centre[3]; int32_t angle; } sa2v_homing_pick;

/* replica of the game's target scan 0x721050..0x721158 over the near list at `list` ({u32 ent, float dist} pairs,
 * ent 0 ends it): returns the chosen entity (0 = none) and fills *out. */
uint32_t sa2v_homing_select(const uint8_t *g, uint32_t list, uint32_t data1, const sa2v_homing_sel_in *in, sa2v_homing_pick *out);

/* teleport point: centre - 8 units along the horizontal player->target direction, y = centre.y + 2.
 * 0 when the player is already within 8 units horizontally (no move needed). */
int sa2v_homing_tp_point(const float player[3], const float centre[3], float out[3]);

/* everything after the game's own function ran, for Shadow (CharID2 +3 == 1) of player 1 only. data1 = EntityData1 (rot.y
 * int +0xC, pos floats +0x14/+0x18/+0x1C), co2 = CharObj2Base, sco2 = SonicCharObj2. rot_entry / state364_entry: rot.y and
 * sco2 +0x364 as they were on entry; prelock = result of 0x46DE60 (-1 = none). 1 = Chaos Snap: the vanish starts (flash queued at his
 * position; NOTHING is moved since pt1204: the game's own homing attack runs while he is hidden). */
int sa2v_homingtp_run(uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int32_t rot_entry, int16_t state364_entry, int prelock);

/* ---- vanish (pt1204 item 8): hidden while the homing attack runs, flash where he comes back */
#define SA2V_HT_HOMING_ACTION 0x0D       /* the homing attack action (0x71AF32 writes it after 0x720E00) */
#define SA2V_HT_START_FRAMES  8          /* displayed frames allowed before 0x0D is seen (the vanish starts inside the start function) */
#define SA2V_HT_MAX_FRAMES    90         /* safety: back after this many played frames whatever happens */
#define SA2V_HT_OBJLIST3      0x01A5A260u   /* object list 3 head (lists at 0x1A5A254 + 4 n; 0x755EA0 loads with ESI = 3) */
#define SA2V_HT_FX_DISPLAY    0x00756C90u   /* DisplaySub_Delayed1 of the homing light effect (set by 0x756E20) */
typedef struct { uint32_t data1; int frames; int left_action; } sa2v_homingtp_vanish;
void sa2v_homingtp_vanish_begin(sa2v_homingtp_vanish *v, uint32_t data1);
/* one displayed frame of data1's character: 1 = do not draw him. Ends (flash at pos, 0) when the action left 0x0D, when 0x0D never came
 * within SA2V_HT_START_FRAMES, after SA2V_HT_MAX_FRAMES played frames; ends quietly (no flash) when the game is neither playing (16) nor paused (17). */
int sa2v_homingtp_hide_step(sa2v_homingtp_vanish *v, uint32_t data1, int action, int game_state, const float pos[3]);
int sa2v_homingtp_hide(const uint8_t *g, uint32_t data1);
int sa2v_homingtp_hidden(const uint8_t *g, uint32_t data1);     /* vanish running for this character (no step): the glow pass of Sonic_Display */
/* the same decision sa2v_homingtp_run makes, without side effects (fills *pk) */
int sa2v_homingtp_would_snap(const uint8_t *g, uint32_t data1, uint32_t co2, uint32_t sco2, int32_t rot_entry, int16_t state364_entry, int prelock, sa2v_homing_pick *pk);
/* 0x437260 wrapper asks at the game's homing start sound (ret 0x720E63): 1 = skip it, the snap sound replaces it (not in the host unit build) */
int sa2v_homingtp_stock_sound_skip(void *state, void *memory, uint32_t ret);      /* the module's own state; called from Sonic_Display (sa2v_super.c sub_720090) */
void sa2v_homingtp_vanish_clear(void);
int sa2v_homingtp_after_step(int grace, int *left6, int action, int status);   /* the jump ball stays hidden for the rest of the airtime after a hit */
int sa2v_homingtp_hide_effect(uint8_t *g, int player);          /* clears the display slot of player's homing light effect tasks; returns how many */

/* the target the game's own selection would pick for player 1 right now (rot.y as it is this frame; used by the reticle, sa2v_homingret.c): 1 + *out, 0 = none */
int sa2v_homingtp_pick_p1(const uint8_t *g, uint32_t data1, uint32_t co2, sa2v_homing_pick *out);
/* reticle picker: skips skip_ent (e.g. spring just bounced off), rejects unreachable overhead targets (SA2 0x721274 zeroes dy), and offsets spring centre to red bounce pad */
int sa2v_homingtp_pick_p1_reticle(const uint8_t *g, uint32_t data1, uint32_t co2, uint32_t skip_ent, sa2v_homing_pick *out);
void sa2v_homing_spring_pad_offset(const uint8_t *g, uint32_t ent, float c[3]);

/* flash effect at a teleport point (start and end): forwards to sa2v_homingret_flash (sa2v_homingret.c, drawn in the display hook; a no-op without it) */
void sa2v_homingtp_flash(float x, float y, float z);
#endif
