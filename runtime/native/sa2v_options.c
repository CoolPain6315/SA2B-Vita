/* sa2v_options.c: see sa2v_options.h. Plain C, stdio only. */
#include "sa2v_options.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

sa2v_options_t sa2v_opt = {
    .mode = SA2V_MODE_BATTLE,
    .hud_corners = 1,
    .ps_buttons = 1,
    .trophies = 1,
    .shadows = 2,
    .draw_dist = 0,
    .hide_loading = 2,
    .ret_sound = 1,
    .music_vol = 100,
    .sfx_vol = 100,
    .voice_vol = 100,
    .sfx_vol_cut = 100,
};

int sa2v_res_option(void) { return sa2v_opt.resolution; }

const char *const sa2v_char_names[SA2V_CH_COUNT] = {
    "Sonic", "Shadow", "Tails", "Eggman", "Knuckles", "Rouge", "MechTails", "MechEggman", "Amy", "SuperSonic",
    "SuperShadow", "B", "MetalSonic", "ChaoWalker", "DarkChaoWalker", "Tikal", "Chaos",
};

#define OFS(f) offsetof(sa2v_options_t, f)
const sa2v_opt_desc sa2v_opt_table[] = {
    { "hud_corners",        "HUD Corner Alignment",       "HUD aligned toward the 16:9 screen corners.", 0, 1, {1}, OFS(hud_corners) },
    { "ps_buttons",         "PlayStation Buttons",        "Button prompts show Cross / Circle / Square / Triangle.", 0, 1, {1}, OFS(ps_buttons) },
    { "trophies",           "Trophies",                   "PS Vita trophies (requires NoTrpDrm and the trophy pack).", 0, 1, {1}, OFS(trophies) },
    { "shadows",            "Shadows",                    "0 off, 1 reduced, 2 full.", 0, 2, {2}, OFS(shadows) },
    { "draw_dist",          "Draw Distance",              "0 stock, 1 far (2000), 2 near (1500).", 0, 2, {0}, OFS(draw_dist) },
    { "gfx_profile",        "Graphics Profile",           "0 Original, 1 Optimised, 2 Performance.", 0, 2, {0}, OFS(gfx_profile) },
    { "frame_rate",         "Frame Rate",                 "0 Unlocked (up to 60 FPS), 2 Locked 30 FPS.", 0, 2, {0}, OFS(frame_rate) },
    { "resolution",         "Resolution",                 "0 Full (960x544), 1 Dynamic, 2 Lower (720x408).", 0, 2, {0}, OFS(resolution) },
    { "hide_loading",       "Hide Loading Screen",        "0 Off, 1 On, 2 Hybrid (hidden before stage title cards).", 0, 2, {2}, OFS(hide_loading) },
    { "cw_menu_btn",        "Main Menu Chao World Button","Adds a CHAO WORLD shortcut row on the main menu.", 0, 1, {0}, OFS(cw_menu_btn) },
    { "light_dash_tri",     "Light Dash on Triangle",     "Triangle performs Light Speed Dash for Sonic and Shadow.", 0, 1, {0}, OFS(light_dash_tri) },
    { "modern_grind",       "No Delayed Rail Grinding",   "Keeps rails balanced without leaning slowdowns or falling off curves.", 0, 1, {0}, OFS(modern_grind) },
    { "no_low_bounce",      "Consistent Homing Bounce",   "Holding Jump after a homing attack always gives a full-height bounce.", 0, 1, {0}, OFS(no_low_bounce) },
    { "grind_input_fix",    "Analog Stick Calibration Fix","Fixes the over-sensitive analog stick scaling on rails and walking.", 0, 1, {0}, OFS(grind_input_fix) },
    { "better_rail",        "Bumper Rail Switching",      "0 Off, 1 Default + Bumper (L/R), 2 Default only, 3 Bumper only.", 0, 3, {0}, OFS(better_rail) },
    { "homing_reticle",     "Homing Reticle",             "Shows a lock-on reticle on your homing attack target while airborne.", 0, 1, {0}, OFS(homing_reticle) },
    { "ret_sound",          "Lock-on Sound",              "Plays a short lock-on sound when the reticle acquires a target.", 0, 1, {1}, OFS(ret_sound) },
    { "ret_col_sonic",      "Sonic Reticle Colour",       "Reticle colour for Sonic: 0 green 1 red 2 light blue 3 dark blue 4 yellow 5 pink 6 dark purple.", 0, 6, {0}, OFS(ret_col_sonic) },
    { "ret_col_shadow",     "Shadow Reticle Colour",      "Reticle colour for Shadow.", 0, 6, {0}, OFS(ret_col_shadow) },
    { "ret_col_amy",        "Amy Reticle Colour",         "Reticle colour for Amy.", 0, 6, {0}, OFS(ret_col_amy) },
    { "ret_col_metal",      "Metal Sonic Reticle Colour", "Reticle colour for Metal Sonic.", 0, 6, {0}, OFS(ret_col_metal) },
    { "homing_teleport",    "Shadow Homing Warp",         "Shadow vanishes with a flash and afterimage during enemy homing attacks.", 0, 1, {0}, OFS(homing_teleport) },
    { "snap_col",           "Warp Effect Colour",         "Colour of Shadow's warp streaks and afterimage: 0 green 1 blue 2 yellow 3 red.", 0, 3, {0}, OFS(snap_col) },
    { "som_col_sonic",      "Sonic Somersault Colour",    "Flame Ring & somersault colour: 0 Original, 1 Blue, 2 Yellow, 3 Pink, 4 Dark Purple, 5 Green, 6 Light Blue.", 0, 6, {0}, OFS(som_col_sonic) },
    { "som_col_shadow",     "Shadow Somersault Colour",   "Flame Ring & somersault colour for Shadow.", 0, 6, {0}, OFS(som_col_shadow) },
    { "som_col_amy",        "Amy Somersault Colour",      "Flame Ring & somersault colour for Amy.", 0, 6, {0}, OFS(som_col_amy) },
    { "som_col_metal",      "Metal Sonic Somersault Colour", "Flame Ring & somersault colour for Metal Sonic.", 0, 6, {0}, OFS(som_col_metal) },
    { "alc_col_sonic",      "Sonic Ancient Light Colour", "Ancient Light charge glow: 0 Original, 1 Blue, 2 Red, 3 Pink, 4 Purple, 5 Yellow, 6 Green, 7 Orange.", 0, 7, {0}, OFS(alc_col_sonic) },
    { "alc_col_shadow",     "Shadow Ancient Light Colour","Ancient Light charge glow for Shadow.", 0, 7, {0}, OFS(alc_col_shadow) },
    { "alc_col_amy",        "Amy Ancient Light Colour",   "Ancient Light charge glow for Amy.", 0, 7, {0}, OFS(alc_col_amy) },
    { "alc_col_metal",      "Metal Sonic Ancient Light Colour", "Ancient Light charge glow for Metal Sonic.", 0, 7, {0}, OFS(alc_col_metal) },
    { "mech_walker_physics","Chao Walker Mech Speed",     "Tails, Eggman and Dark Chao Walker use Chao Walker's faster mech running speed.", 0, 1, {0}, OFS(mech_walker_physics) },
    { "metal_less_slide",   "Metal Sonic Reduced Slide",  "Cuts Metal Sonic's slippery braking and coasting slide by more than half.", 0, 1, {0}, OFS(metal_less_slide) },
    { "infinite_lives",     "Infinite Lives",             "Lives stay at 99 and the life counter number is hidden.", 0, 1, {0}, OFS(infinite_lives) },
    { "music_vol",          "Music Volume",               "Music volume in percent (100 = original game level).", 0, 100, {100}, OFS(music_vol) },
    { "sfx_vol",            "Sound Effects Volume",       "Sound effects volume in percent (100 = original game level).", 0, 100, {100}, OFS(sfx_vol) },
    { "voice_vol",          "Voice Volume",               "Character voice volume in percent (100 = original game level).", 0, 100, {100}, OFS(voice_vol) },
    { "sfx_vol_cut",        "Cutscene SFX Volume",        "Sound effects volume during cutscenes.", 0, 100, {100}, OFS(sfx_vol_cut) },
    { "chao_race_prize",    "Chao Race Prizes",           "Chao Races award Chaos Drives and Rings.", 0, 1, {0}, OFS(chao_race_prize) },
    { "chao_karate_prize",  "Chao Karate Prizes",         "Chao Karate tournaments award Chaos Drives and Rings.", 0, 1, {0}, OFS(chao_karate_prize) },
    { "chao_lose_prize",    "Prizes When Losing",         "A losing Chao still earns one third of the prize.", 0, 1, {0}, OFS(chao_lose_prize) },
    { "chao_prize_preview", "Prize Preview",              "Shows each race and tournament prize on the select screen.", 0, 1, {0}, OFS(chao_prize_preview) },
    { "chao_drive_power",   "Chaos Drive Power",          "Chaos Drive stat multiplier: 0 Normal, 1 x2, 2 x3.", 0, 2, {0}, OFS(chao_drive_power) },
    { "chao_drive_lucky",   "Lucky Chaos Drives",         "25% chance a Chao leaves its Chaos Drive behind to reuse.", 0, 1, {0}, OFS(chao_drive_lucky) },
    { "chao_drive_magnet",  "Magnetic Chaos Drives",      "Chaos Drives dropped by enemies fly toward the player.", 0, 1, {0}, OFS(chao_drive_magnet) },
    { "chao_immortal",      "Immortal Chao",              "Chao never die of old age and never reincarnate.", 0, 1, {0}, OFS(chao_immortal) },
    { "chao_hud",           "Chao World HUD",             "Shows your Ring total while in Chao World.", 0, 1, {0}, OFS(chao_hud) },
#ifndef SA2V_NO_CHEATS
    { "cheat_unlock_all",   "Unlock Everything (test)",   "TEST ONLY: unlocks all stages and upgrades in memory. Saves are NOT written.", 0, 1, {0}, OFS(cheat_unlock_all) },
    { "cheat_emblems",      "All Emblems (test)",         "TEST ONLY: all 180 emblems in memory. Saves are NOT written.", 0, 1, {0}, OFS(cheat_emblems) },
#endif
};
const unsigned sa2v_opt_count = sizeof sa2v_opt_table / sizeof sa2v_opt_table[0];

const char *const sa2v_mode_keys[SA2V_MODE_COUNT] = { "battle" };
const char *const sa2v_mode_names[SA2V_MODE_COUNT] = { "Sonic Adventure 2: Battle" };
const char *const sa2v_mode_desc[SA2V_MODE_COUNT] = {
    "Sonic Adventure 2: Battle for PlayStation Vita with optional gameplay and Chao toggles.",
};

static int ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

int sa2v_char_from_name(const char *name) {
    for (int i = 0; i < SA2V_CH_COUNT; i++) if (ieq(name, sa2v_char_names[i])) return i;
    if (ieq(name, "miles")) return SA2V_CH_TAILS;
    if (ieq(name, "metal")) return SA2V_CH_METALSONIC;
    return -1;
}

int sa2v_mode_from_name(const char *name) {
    if (ieq(name, "battle") || ieq(name, "vanilla")) return SA2V_MODE_BATTLE;
    return -1;
}

#define FIELD(o, i) (*(int *)((char *)(o) + sa2v_opt_table[i].offset))
static int table_index(const char *key) {
    for (unsigned i = 0; i < sa2v_opt_count; i++) if (ieq(key, sa2v_opt_table[i].key)) return (int)i;
    return -1;
}

static void apply_defaults(sa2v_options_t *o) {
    for (unsigned i = 0; i < sa2v_opt_count; i++)
        FIELD(o, i) = o->custom_set[0][i] ? o->custom_val[0][i] : sa2v_opt_table[i].def[0];
}

static void set_custom(sa2v_options_t *o, int i, int v) {
    o->custom_set[0][i] = v != sa2v_opt_table[i].def[0];
    o->custom_val[0][i] = o->custom_set[0][i] ? v : 0;
}

void sa2v_options_defaults(sa2v_options_t *o, int mode) {
    (void)mode;
    memset(o, 0, sizeof *o);
    o->mode = SA2V_MODE_BATTLE;
    apply_defaults(o);
}

int sa2v_options_is_custom(const sa2v_options_t *o, const char *key) {
    const int i = table_index(key);
    return i >= 0 && o->custom_set[0][i];
}

int sa2v_options_custom_count(const sa2v_options_t *o, int mode) {
    (void)mode;
    int n = 0;
    for (unsigned i = 0; i < sa2v_opt_count; i++) n += o->custom_set[0][i];
    return n;
}

void sa2v_options_reset_version(sa2v_options_t *o) {
    memset(o->custom_set[0], 0, sizeof o->custom_set[0]);
    memset(o->custom_val[0], 0, sizeof o->custom_val[0]);
    apply_defaults(o);
}

int sa2v_options_default(const sa2v_options_t *o, const char *key, int *value) {
    (void)o;
    const int i = table_index(key);
    if (i < 0) return 0;
    *value = sa2v_opt_table[i].def[0];
    return 1;
}

int sa2v_options_format_customs(const sa2v_options_t *o, char *buf, unsigned cap) {
    int count = 0; unsigned n = 0; int cut = 0;
    if (!buf || !cap) return 0;
    buf[0] = 0;
    for (unsigned i = 0; i < sa2v_opt_count; i++) {
        if (!o->custom_set[0][i]) continue;
        count++;
        if (cut) continue;
        char item[96];
        const int w = snprintf(item, sizeof item, "%s%s=%d (default %d)", n ? " " : "",
                               sa2v_opt_table[i].key, o->custom_val[0][i], sa2v_opt_table[i].def[0]);
        if (w > 0 && n + (unsigned)w + 4u < cap) { memcpy(buf + n, item, (size_t)w + 1u); n += (unsigned)w; }
        else { cut = 1; if (n + 4u <= cap) memcpy(buf + n, "...", 4); else if (cap >= 4u) memcpy(buf + cap - 4u, "...", 4); }
    }
    return count;
}

static int parse_value(int i, const char *value, int *out) {
    char *end; long v = strtol(value, &end, 0);
    if (end == value || *end || v < sa2v_opt_table[i].min || v > sa2v_opt_table[i].max) return -1;
    *out = (int)v;
    return 1;
}

int sa2v_options_set(sa2v_options_t *o, const char *key, const char *value) {
    if (ieq(key, "mode")) { o->mode = SA2V_MODE_BATTLE; return 1; }
    const char *dot = strchr(key, '.');
    if (dot) {
        char mk[16]; const size_t n = (size_t)(dot - key);
        if (n >= sizeof mk) return 0;
        memcpy(mk, key, n); mk[n] = 0;
        if (sa2v_mode_from_name(mk) < 0) return 0;
        key = dot + 1;
    }
    const int i = table_index(key);
    if (i < 0) return 0;
    int v; if (parse_value(i, value, &v) < 0) return -1;
    FIELD(o, i) = v;
    set_custom(o, i, v);
    return 1;
}

static void trim(char **s) {
    while (**s == ' ' || **s == '\t') (*s)++;
    char *e = *s + strlen(*s);
    while (e > *s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
}

int sa2v_options_parse_text(sa2v_options_t *o, const char *text, sa2v_opt_log_fn log) {
    int applied = 0, file_ver = 0;
    char line[256], msg[320];
    while (*text) {
        size_t n = strcspn(text, "\n");
        size_t m = n < sizeof line - 1 ? n : sizeof line - 1;
        memcpy(line, text, m); line[m] = 0;
        text += n + (text[n] == '\n');
        char *p = line, *h = strchr(p, '#');
        if (h) *h = 0;
        trim(&p);
        if (!*p) continue;
        char *eq = strchr(p, '=');
        if (!eq) { if (log) { snprintf(msg, sizeof msg, "options: line without '=' ignored: %s", p); log(msg); } continue; }
        *eq = 0; char *k = p, *v = eq + 1; trim(&k); trim(&v);
        if (ieq(k, "version")) { file_ver = atoi(v); continue; }
        if (ieq(k, "cfgver")) { o->cfg_version = atoi(v); continue; }
        if (file_ver == 2 && !strchr(k, '.') && table_index(k) >= 0) continue; /* legacy v2 mirror line */
        const int r = sa2v_options_set(o, k, v);
        if (r > 0) applied++;
        else if (log && r < 0) { snprintf(msg, sizeof msg, "options: bad value ignored: %s=%s", k, v); log(msg); }
    }
    return applied;
}

void sa2v_options_derive(sa2v_options_t *o) {
    o->mode = SA2V_MODE_BATTLE;
    o->hud_corners = 1;
    o->ps_buttons = 1;
    o->trophies = 1;
    o->shadows = 2;
    o->draw_dist = 0;
}

static char opt_path[300];
int sa2v_options_persist(void) { return opt_path[0] ? sa2v_options_save(&sa2v_opt, opt_path) : -1; }

int sa2v_options_load(const char *path, sa2v_opt_log_fn log) {
    sa2v_options_defaults(&sa2v_opt, SA2V_MODE_BATTLE);
    snprintf(opt_path, sizeof opt_path, "%s", path ? path : "");
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) { sa2v_options_derive(&sa2v_opt); return -1; }
    char buf[8192]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    const int r = sa2v_options_parse_text(&sa2v_opt, buf, log);
    sa2v_opt.cfg_version = SA2V_OPT_CFGVER;
    sa2v_options_derive(&sa2v_opt);
    return r;
}

int sa2v_options_format(const sa2v_options_t *o, char *buf, unsigned cap) {
    int n = snprintf(buf, cap, "# SA2B-Vita options\nversion=3\ncfgver=%d\n", SA2V_OPT_CFGVER);
    for (unsigned i = 0; i < sa2v_opt_count && n < (int)cap; i++)
        if (o->custom_set[0][i])
            n += snprintf(buf + n, cap - n, "%s=%d\n", sa2v_opt_table[i].key, o->custom_val[0][i]);
    return n < (int)cap ? n : (int)cap - 1;
}

int sa2v_options_save(const sa2v_options_t *o, const char *path) {
    char buf[8192]; const int n = sa2v_options_format(o, buf, sizeof buf);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    const int ok = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
    return fclose(f) == 0 && ok ? 0 : -1;
}
