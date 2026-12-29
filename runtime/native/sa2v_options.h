/* sa2v_options.h: optional settings for SA2B-Vita (Sonic Adventure 2: Battle for PS Vita).
 *
 * Read once at start from ux0:data/sa2v/options.cfg (one key=value per line, '#' comments).
 * Missing file or key = vanilla Sonic Adventure 2: Battle defaults (all optional gameplay
 * and Chao extras off; 16:9 HUD corner alignment, PlayStation button prompts, and trophies on). */
#ifndef SA2V_OPTIONS_H
#define SA2V_OPTIONS_H
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SA2V_MODE_BATTLE = 0, SA2V_MODE_COUNT = 1 };

enum { SA2V_CH_SONIC, SA2V_CH_SHADOW, SA2V_CH_TAILS, SA2V_CH_EGGMAN, SA2V_CH_KNUCKLES, SA2V_CH_ROUGE, SA2V_CH_MECHTAILS,
       SA2V_CH_MECHEGGMAN, SA2V_CH_AMY, SA2V_CH_SUPERSONIC, SA2V_CH_SUPERSHADOW, SA2V_CH_B, SA2V_CH_METALSONIC,
       SA2V_CH_CHAOWALKER, SA2V_CH_DARKCHAOWALKER, SA2V_CH_TIKAL, SA2V_CH_CHAOS, SA2V_CH_COUNT };
extern const char *const sa2v_char_names[SA2V_CH_COUNT];

#define SA2V_OPT_MAX 128
#define SA2V_OPT_CFGVER 3

extern const char *const sa2v_mode_keys[SA2V_MODE_COUNT];
extern const char *const sa2v_mode_names[SA2V_MODE_COUNT];
extern const char *const sa2v_mode_desc[SA2V_MODE_COUNT];

typedef struct {
    int mode;                /* always SA2V_MODE_BATTLE (0) */
    int cfg_version;
    int hud_corners;         /* 1: HUD moved toward 16:9 screen corners */
    int ps_buttons;          /* 1: PlayStation button prompts */
    int trophies;            /* 1: PS Vita trophies when trophy pack is present */
    int shadows;             /* 2: full shadows (derived from gfx_profile) */
    int draw_dist;           /* 0: stock draw distance */
    int gfx_profile;         /* 0 Original, 1 Optimised, 2 Performance */
    int frame_rate;          /* 0 Unlocked (up to 60 FPS), 2 Locked 30 FPS */
    int resolution;          /* 0 Full (960x544), 1 Dynamic, 2 Lower (720x408) */
    int hide_loading;        /* 0 Off, 1 On, 2 Hybrid (default) */
    int cw_menu_btn;         /* 1: show CHAO WORLD shortcut row on the main menu */
    /* Optional Gameplay toggles (all default 0 = vanilla SA2B) */
    int light_dash_tri;      /* 1: Triangle performs Light Speed Dash */
    int modern_grind;        /* 1: No Delayed Rail Grinding */
    int no_low_bounce;       /* 1: Consistent Homing Bounce */
    int grind_input_fix;     /* 1: Analog Stick Calibration Fix */
    int better_rail;         /* 0 Off, 1 Default + Bumper (L/R), 2 Default only, 3 Bumper only */
    int homing_reticle;      /* 1: Homing lock-on reticle */
    int ret_sound;           /* 1: Lock-on reticle beep */
    int ret_col_sonic, ret_col_shadow, ret_col_amy, ret_col_metal;
    int homing_teleport;     /* 1: Shadow Homing Warp */
    int snap_col;            /* 0 Green, 1 Blue, 2 Yellow, 3 Red */
    int som_col_sonic, som_col_shadow, som_col_amy, som_col_metal;   /* 0 Original, 1..6 colours */
    int alc_col_sonic, alc_col_shadow, alc_col_amy, alc_col_metal;   /* 0 Original, 1..7 colours */
    int mech_walker_physics; /* 1: Chao Walker Mech Speed for Tails/Eggman/Dark Chao Walker */
    int metal_less_slide;    /* 1: Metal Sonic Reduced Slide */
    int infinite_lives;      /* 1: Infinite Lives */
    /* Audio levels (default 100 = game's own level) */
    int music_vol, sfx_vol, voice_vol, sfx_vol_cut;
    /* Optional Chao World toggles (all default 0 = vanilla SA2B) */
    int chao_race_prize, chao_karate_prize, chao_lose_prize, chao_prize_preview;
    int chao_drive_power;    /* 0 Normal, 1 x2, 2 x3 */
    int chao_drive_lucky, chao_drive_magnet;
    int chao_immortal;
    int chao_hud;
    /* Hidden Test Cheats (revealed with L+R+SELECT; saves disabled when active) */
    int cheat_unlock_all;
    int cheat_emblems;
    /* Custom overrides from defaults */
    unsigned char custom_set[SA2V_MODE_COUNT][SA2V_OPT_MAX];
    int custom_val[SA2V_MODE_COUNT][SA2V_OPT_MAX];
} sa2v_options_t;

extern sa2v_options_t sa2v_opt;

typedef struct {
    const char *key, *label, *help;
    int min, max;
    int def[SA2V_MODE_COUNT];
    size_t offset;
} sa2v_opt_desc;

extern const sa2v_opt_desc sa2v_opt_table[];
extern const unsigned sa2v_opt_count;

void sa2v_options_defaults(sa2v_options_t *o, int mode);
typedef void (*sa2v_opt_log_fn)(const char *line);
int  sa2v_options_load(const char *path, sa2v_opt_log_fn log);
int  sa2v_options_parse_text(sa2v_options_t *o, const char *text, sa2v_opt_log_fn log);
int  sa2v_options_set(sa2v_options_t *o, const char *key, const char *value);
int  sa2v_options_save(const sa2v_options_t *o, const char *path);
int  sa2v_options_persist(void);
void sa2v_options_derive(sa2v_options_t *o);
int  sa2v_options_format(const sa2v_options_t *o, char *buf, unsigned cap);
int  sa2v_char_from_name(const char *name);
int  sa2v_mode_from_name(const char *name);
int  sa2v_options_is_custom(const sa2v_options_t *o, const char *key);
int  sa2v_options_custom_count(const sa2v_options_t *o, int mode);
void sa2v_options_reset_version(sa2v_options_t *o);
int  sa2v_options_default(const sa2v_options_t *o, const char *key, int *value);
int  sa2v_options_format_customs(const sa2v_options_t *o, char *buf, unsigned cap);

#ifdef __cplusplus
}
#endif
#endif
