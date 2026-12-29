/* sa2v_bootstage.c: TEST-ONLY start option: boot straight into one action stage (run.cfg boot_stage=N), skipping the
 * intro movie, title, file select and menus. With the option absent (sa2v_bootstage_level < 0, the default) every
 * wrapper below only calls the translated original: the normal game path is unchanged.
 *
 * Mechanism (VERIFIED by disassembly of the Steam sonic2app.exe, 2026-10-23; it is what the SA2 Mod Loader's
 * test spawn "--level/--character" does with code patches; implemented here with wrappers instead):
 *   GameModeHandler 0x434160 (GameMode = [0x174B040], a jump table at 0x434BD4 over modes 0..0x19) is called once
 *   per presented frame from 0x433F7D. Mode 0 (boot) calls ResetSeedAndCharacter 0x4395C0 (CurrentCharacter = 0)
 *   and goes to the logos; mode 0xD (title load, arm 0x434515) on its intro visit stores GameMode = 0x15 (intro
 *   movie, the store at 0x434594 whose immediate the Mod Loader changes to 4) and NextGameMode = 0xD. Mode 4 is
 *   StartLevel (arm 0x4341C1 -> 0x439610: loads stage CurrentLevel = int16 [0x1934B70] with character
 *   CurrentCharacter = [0x1934B80], mission MissionNum = byte [0x174AFE3]).
 *   The wrapper of 0x434160: on the first frame whose handler turned GameMode 0xD into 0x15, it sets CurrentLevel,
 *   CurrentCharacter, MissionNum, ChaoSaveIndexThing [0x173D06C] = 0, loads the two things the skipped menus would
 *   have loaded (LoadTipsTexs 0x427EF0 with ESI = TextLanguage byte [0x174AFD1]: the loading-screen tips; the menu
 *   button sprite sheet MenuButtonImage [0x1A55868] = LoadPNG 0x41D490 (ECX = path) with the path the title arm
 *   0x4345E4..0x434624 builds from format 0x8B767C (pad) / 0x8B76A4 (keyboard, [0x174B5FC] == 0) and the language;
 *   the pause menu draws it), then writes GameMode = 4 (StartLevel). Nothing later in that frame reads the 0x15.
 *   Saves are skipped for the whole run (the stage starts with no save loaded = an empty game; writing it would
 *   overwrite the player's real save): ProbablySavesSaveFile 0x4436A0 and WriteSaveFileThing 0x426760 return at
 *   once (plain `ret`) with their success status in EAX (1 at 0x44414C; 0 at 0x426847), as their callers check it.
 *
 * Limits (as with the Mod Loader's test spawn): no save is loaded (no upgrades); what follows the stage (results,
 * menus) runs on that empty game, unsaved. Only action stages are sensible (bosses, 2P, kart, Chao World need state
 * the menus set). Default character = the stage's own (table below, from the stage-select table 0xC75078).
 *
 * Link: the translated 0x434160, 0x4436A0 and 0x426760 are renamed bst_434160 / bst_4436a0 / bst_426760 (same
 * length: host = Mach-O string-table patch, tools/profile/build_bootstage.sh; Vita = arm-vita-eabi-objcopy
 * --redefine-sym sub_X=bst_X), and this file defines sub_434160 / sub_4436a0 / sub_426760.
 *
 * Settings: the app sets sa2v_bootstage_level (run.cfg boot_stage=N), sa2v_bootstage_character (boot_char=N, -1 =
 * the stage's own), sa2v_bootstage_mission (boot_mission=1..5) before the game starts. Host: SA2V_BOOT_STAGE=N,
 * SA2V_BOOT_CHAR=N, SA2V_BOOT_MISSION=M. sa2v_bootstage_msg holds one line for the app's log once the stage is
 * started (sa2v_bootstage_state: 0 off/waiting, 1 started, 2 refused).
 *
 * More TEST aids (2026-10-24, docs/MODS_RUNTIME.md), each off by default:
 *   boot_char may name a character select pick (sa2v_charsel.c, weak link): amy, metalsonic, tikal, chaos, chaowalker,
 *     darkchaowalker or any base 0-7: the stage loads with its own CurrentCharacter and the pick replaces it in
 *     LoadCharacters (start position fallback etc.). Without sa2v_charsel.c linked only 0,1,4-7 are accepted.
 *   unlock_all=1 (host SA2V_UNLOCK_ALL=1): every frame, in guest memory only: Cheats_GiveAllUpgrades [0x1A55778] = 1
 *     (read by SetPhysicsParamsAndGiveUpgrades 0x459B98: all upgrades), and every stage-select level's mission ranks
 *     GameSaveData.Levels[level].Ranks[0..4] (0x1DEC638 + level * 0xC4, VERIFIED: the stage select's availability
 *     loop 0x677350 marks slot i available when Ranks[0] of StageSelectLevels[i].Level != 0) that are 0 become 1 (E).
 *     The save is NEVER written while it is on (the two save functions return at once, as in a boot_stage run).
 *   boot_menu=stageselect (host SA2V_BOOT_MENU=stageselect): presses the buttons the menus need (pad filter, see
 *     sa2v_bootstage_pad) from the intro to the stage select, by reading GameMode / CurrentMenu [0x1D7BB10] /
 *     CurrentSubMenu [0x1D7BB14]; stops at the stage select (or after 120 s). Use with unlock_all=1.
 *   Host SA2V_MENU_TRACE=1: one line per GameMode / CurrentMenu / CurrentSubMenu change.
 *   boot_custom=<stage id> with boot_stage=N (host SA2V_BOOT_CUSTOM): the custom stage <stages root>/<id> (card
 *     ux0:data/sa2v/mods/stages/<id>/) is installed over level N exactly as the Extra Stages page launches it
 *     (sa2v_extralevels_boot_custom in sa2v_extralevels_game.c: file redirects, pending land blob, chunk lands, the City
 *     Escape logic skip). Emerald Coast 148604, Windmill Isle 148628, Speed Highway 304650, Seaside Hill 48934 (all N = 13).
 *   boot_story=hero (host SA2V_BOOT_STORY=hero): the menu driver below goes intro -> title -> file select -> main menu
 *     1P PLAY -> 1P list item 0 (Story) -> story select (CurrentMenu 2, handler 0x670A90) and confirms Hero, so the story
 *     starts from the beginning with the opening cutscene. VERIFIED by disassembly (llvm-objdump 2026-10-31): in submenu 2
 *     the cursor is byte [[0xC77F0C] + 0x20] (0 Hero, 1 Dark, 2 Last); the confirm 0x0C (0x670BE0) stores it in
 *     [0x1A4A00C] and, when the story's cleared byte [0x1DEFA93 + story] is 0 (set at the end of the story, 0x4460DE),
 *     calls 0x67E710 with EAX = its saved progress byte [0x1DEC60B + story] (written by the save 0x443711), which becomes
 *     the story position [0x1DEB31E], then CurrentMenu = 5 (the story sequence); a cleared story goes to submenu 3
 *     instead. So the driver puts the cursor on Hero and zeroes both bytes for Hero in guest memory only (saves are
 *     skipped for the whole run), presses A once, and stops pressing as soon as the story select is left. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "sa2v_guestcall.h"
#include "sa2v_glue.h"
#include "sa2v_input.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_EBP VITA_EBP
#  define N_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_EBP HOST_EBP
#  define N_ESP HOST_ESP
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }

#define BST_GAME_MODE      0x0174B040u
#define BST_CUR_LEVEL      0x01934B70u   /* int16 */
#define BST_CUR_CHAR       0x01934B80u
#define BST_MISSION        0x0174AFE3u   /* byte, 0..4 */
#define BST_CHAO_INDEX     0x0173D06Cu
#define BST_LANGUAGE       0x0174AFD1u   /* byte, TextLanguage */
#define BST_PAD_OR_KB      0x0174B5FCu   /* 0 = keyboard button images */
#define BST_MENU_BUTTONS   0x01A55868u   /* MenuButtonImage */
#define BST_FMT_PAD        0x008B767Cu   /* "\SOC\menuButton%d\menu_button_%d.png" */
#define BST_FMT_KB         0x008B76A4u   /* "\SOC\menuButtonK%d\menu_button_%d.png" */
#define BST_LOAD_TIPS      0x00427EF0u
#define BST_LOAD_PNG       0x0041D490u
#define MODE_TITLE_LOAD    0x0Du
#define MODE_START_LEVEL   4u
#define MODE_INTRO_MOVIE   0x15u

#define BST_MENU           0x01D7BB10u   /* CurrentMenu */
#define BST_SUBMENU        0x01D7BB14u   /* CurrentSubMenu */
#define BST_GIVE_UPGRADES  0x01A55778u   /* Cheats_GiveAllUpgrades */
#define BST_SS_LEVELS      0x00C75078u   /* StageSelectLevels[33]: Level, Character, Column, Row (int each) */
#define BST_SAVE_LEVELS    0x01DEC638u   /* GameSaveData.Levels[62], 0xC4 bytes, Ranks[6] first */

int sa2v_bootstage_level = -1;       /* < 0: off (the normal game) */
int sa2v_bootstage_unlock_all;       /* 1: unlock_all test aid (no saves) */
int sa2v_bootstage_menu;             /* 1: boot_menu=stageselect test aid */
int sa2v_bootstage_mainmenu;         /* boot_mainmenu=1 (test aid, default off): the same menu driver, stopped on the idle main menu (menu 1 submenu 2): START at the title, A at File Select (the highlighted FILE 01), then nothing */
int sa2v_bootstage_menu_level = -1;  /* boot_menu_level=N: also pick level N in the stage select (test aid) */
int sa2v_bootstage_menu_mission;     /* boot_menu_mission=M (with boot_menu_level): stop in the mission list on mission M (test aid, 2026-11-13) */
int sa2v_bootstage_chao_dest = -1;   /* test-only normal ChangeChaoStage destination after reaching the lobby */
/* boot_chao=neutral|hero|dark|kindergarten|lobby|race|karate|N (TEST ONLY; port of chao-perf's key, 2026-11-04): one switch = boot_menu=stageselect +
 * boot_menu_level=90 (Chao World through the real file select, so the card's own save is loaded) + unlock_all=1 (saves are never written)
 * + test_chao_dest=N once the lobby has settled. Destinations = ChangeChaoStage 0x52B5B0 argument = area id [0x134046C], as seen in
 * Jast's logs: lobby 7, Neutral garden 1, Hero 2, Dark 3, race entrance 5 (race course 4), Kindergarten 6, karate entrance 10 (the fight
 * stays 10). */
static const struct { const char *name; int dest; } bst_chao_names[] = {
    {"neutral", 1}, {"hero", 2}, {"dark", 3}, {"race", 5}, {"kindergarten", 6}, {"lobby", 7}, {"karate", 10},
};
/* chao_press=MASKS (TEST ONLY): comma list of pad masks (XInput bits: 0x1000 A, 0x2000 B, 0x4000 X, 0x8000 Y, 0x0001 up, 0x0002 down, 0x0004 left,
 * 0x0008 right, 0x0010 START, 0 = wait), one 6-frame press every 60 frames, starting 300 frames after Chao World has settled (level 90, a Chao
 * area, the player exists, the boot_chao destination reached). Works in ANY Chao area and across area changes (the list just keeps going). */
char sa2v_bootstage_chao_press[640];
/* chao_room=N (TEST ONLY, with boot_chao=kindergarten; port of chao-perf's key): once the Kindergarten (area 6) has settled, call the game's own room
 * change 0x54E7C0 (ECX = room, EDX = entry id); 2 = Black Market 0x58BFC0, 1 = the hall. -1 = off. */
int sa2v_bootstage_chao_room = -1;
static unsigned bst_room_frame;
static volatile uint16_t bst_room_buttons;
int sa2v_glow_reload;                /* TEST ONLY: normal Quit/stage-select/reentry + original Chaos Drive spawn; default off */
unsigned sa2v_glowtest_epoch;        /* initial load = 1; increments only after observing mode 4 and controllable play */
void (*sa2v_glowtest_log)(const char *line);
int sa2v_bootstage_custom;           /* boot_custom=<stage id>: a custom stage over boot_stage's level (test aid) */
int sa2v_bootstage_story_pos;       /* boot_story_pos=N: start the story at sequence entry N (Dark 24 = events 153, 411 (e0411_m.sfd FMV), 120, 154; table 0x173A370, 12-byte entries) */
int sa2v_bootstage_story = -1;       /* boot_story=hero: 0 = start the Hero story from the beginning (test aid; no saves) */
int sa2v_bootstage_story_stop;        /* boot_menu=story (test aid, 2026-11-27): the menu driver stops ON the Story Select (CurrentMenu 2, submenu 2) with story boot_menu_story highlighted instead of confirming it */
int sa2v_bootstage_menu_story;       /* boot_menu_story=N: 0 Hero (default), 1 Dark, 2 Last */
int sa2v_bootstage_boss_stop;         /* boot_menu=boss (test aid, 2026-11-27): the menu driver walks Main menu -> 1P list -> Boss and stops ON the Boss Attack select (CurrentMenu 12, submenu 2) with row boot_menu_boss highlighted, no button pressed */
int sa2v_bootstage_menu_boss;        /* boot_menu_boss=N: 0 Hero (default), 1 Dark, 2 Last / All */
int sa2v_bootstage_boss_done;        /* boot_boss_done=MASK: Boss Attack cleared bytes [0x1DEFA96 + i] forced in guest memory (bit 0 Hero, 1 Dark, 2 Last / All; saves are skipped); the three story-cleared bytes 0x1DEFA93..95 are forced to 1 so all three rows show */
int sa2v_bootstage_story_done;       /* boot_story_done=MASK: story-cleared bytes [0x1DEFA93 + i] forced in guest memory (bit 0 Hero, 1 Dark, 2 Last; saves are skipped): 3 opens the Last card */
static int bst_menu_item = 0;        /* main-menu item that opens the stage select (host: SA2V_BOOT_MENU_ITEM) */
__attribute__((weak)) void sa2v_mods_frame(void *state, void *memory) { (void)state; (void)memory; }
/* boot_story value -> story index (0 Hero), -1 = off / unknown (only the Hero opening is a supported test) */
int sa2v_bootstage_parse_story(const char *s) { return !s ? -1 : !strncmp(s, "hero", 4) ? 0 : !strncmp(s, "dark", 4) ? 1 : !strncmp(s, "last", 4) ? 2 : -1; }   /* last: the Last story (cursor row 2; cleared byte [0x1DEFA95] zeroed like the others) */
/* run.cfg cut_sweep= (sa2v_cutsweep.c, TEST ONLY): weak no-ops when that file is not linked; the sweep starts its first story through boot_story's menu driver */
void (*sa2v_cutsweep_log)(const char *line);   /* the app log for CUTSWEEP lines (sa2v_mods.c sets it); NULL = stderr */
volatile uint16_t sa2v_cutsweep_buttons;   /* pad buttons the sweep presses (START to skip, A on the results); OR-ed in by sa2v_bootstage_pad */
__attribute__((weak)) int sa2v_cutsweep_boot(int *pos) { (void)pos; return -1; }
__attribute__((weak)) void sa2v_cutsweep_frame(void *state, void *memory) { (void)state; (void)memory; }   /* dark: Dark story (its first scene is the e0411_m.sfd FMV) */
static char bst_custom_msg[96];
int sa2v_bootstage_character = -1;   /* < 0: the stage's own character */
/* boot_reseed=1 (TEST ONLY, docs/INPUT_AUDIT.md): on the first GameModeHandler call in GameMode 5 (the stage runs; before
 * its first logic tick) call the CRT srand 0x7A89C6 with the game's own boot seed 0xDEAD0CAB (ResetSeedAndCharacter 0x4395C0),
 * so the rand() stream the stage sees no longer depends on how many frames (logos, loading screen) ran before it.
 * sa2v_bootstage_reseeded = FrameCount + 1 at that moment (0 = not done). */
int sa2v_bootstage_reseed;
uint32_t sa2v_bootstage_reseeded;
int sa2v_bootstage_mission = 1;      /* 1..5 */
int sa2v_bootstage_state;            /* 0 waiting/off, 1 stage started, 2 refused (bad level) */
uint32_t sa2v_bootstage_saves_skipped;
char sa2v_bootstage_msg[288];
/* boot_chao direct start (PT5, 2026-11-23: the menu walk (main menu -> 1P list -> Stage Select -> Chao World tile -> picker) ended on the
 * Stage Select with a black screen after the PT5 menu changes): once the real file select has loaded the card's save and the main menu is
 * idle, apply the game's own Chao World start stores (sa2v_cwe_start_plan, VERIFIED in sa2v_cwentry.c) and set the game mode, no more presses.
 * The weak fallback returns 0 stores: the old menu walk then still runs. */
static int bst_chao_direct;
extern int sa2v_mainmenu_row_is_cw(int row) __attribute__((weak));
__attribute__((weak)) int sa2v_cwe_start_plan(int pick, uint32_t level_now, uint32_t net_flag, void *out) { (void)pick; (void)level_now; (void)net_flag; (void)out; return 0; }
int sa2v_bootstage_set_chao(const char *v) {
    int d = -2;
    for (unsigned i = 0; i < sizeof bst_chao_names / sizeof bst_chao_names[0]; i++)
        if (!strncmp(v, bst_chao_names[i].name, strlen(bst_chao_names[i].name))) d = bst_chao_names[i].dest;
    if (d == -2 && v[0] >= '0' && v[0] <= '9') d = atoi(v);
    if (d < 0) return -1;
    sa2v_bootstage_menu = 1; sa2v_bootstage_menu_level = 90; sa2v_bootstage_unlock_all = 1;
    sa2v_bootstage_chao_dest = d == 7 ? -1 : d;     /* lobby: just stay there */
    bst_chao_direct = 1;
    return d;
}

/* the stage select's action stages (level -> default character): 0 Sonic, 1 Shadow, 4 Knuckles, 5 Rouge,
 * 6 Tails (Cyclone), 7 Eggman (Walker) */
static const uint8_t bst_stages[][2] = {
    {3, 0}, {4, 1}, {5, 4}, {6, 1}, {7, 4}, {8, 5}, {9, 6}, {10, 0}, {11, 7}, {12, 7}, {13, 0}, {14, 1}, {16, 4},
    {17, 6}, {18, 5}, {21, 7}, {22, 0}, {23, 6}, {24, 6}, {25, 4}, {26, 5}, {27, 7}, {28, 0}, {30, 0}, {31, 0},
    {32, 4}, {34, 0}, {40, 1}, {43, 7}, {44, 5},
    {35, 7}, {36, 6}, {37, 5}, {38, 4},   /* Cannon's Core sections Eggman / Tails / Rouge / Knuckles (ce60-cctour 2026-12-05: per-section FPS tour, run.cfg tele_tour) */
    /* Boss stages are not in the regular stage-select range. Big Foot (60)
     * can be booted directly so its result screen can be tested without a save. */
    {60, 0},
    /* Sonic vs Shadow 2 (Sonic side), for the boss-fight FPS / stutter check (2026-11-13; census id 42) */
    {42, 0},
    {66, 0},   /* Final Hazard (the level loads Super Sonic + Super Shadow itself): host Super boost sound trace 11-13, Vita PGO boss training 12-10 */
    /* every Boss Select fight (sa2v_bosssel.c list): host since boss-atk 11-16 (previews, special-attack test), Vita since 12-10 (tools/pgo/retrain_1211.sh
     * boss training); the side played comes from boot_char / SA2V_BOOT_CHAR (set directly, no charsel swap: bst_boss below). 33 keeps Rouge as default (last row) */
    {19, 0}, {20, 6}, {29, 6}, {33, 4}, {61, 1}, {62, 5}, {63, 4}, {64, 0}, {65, 1}, {67, 7},
#if !defined(__arm__)
    {70, 6}, {71, 6},   /* HOST-ONLY (ui-fix2): the two kart races, for the kart HUD capture (tools/hudhide/run_hudhide.sh) */
#endif
    /* the 2P-only speed stages, for the Extra Stages 1P check (Pyramid, Deck, Downtown, Grind Race: Sonic) */
    {47, 0}, {51, 0}, {52, 0}, {54, 0}, {70, 6}, {33, 5}, {71, 0}, {72, 0},
};

void *bst_434160(void *state, uint32_t pc, void *memory);   /* the translated originals (renamed) */
void *bst_4436a0(void *state, uint32_t pc, void *memory);
void *bst_426760(void *state, uint32_t pc, void *memory);
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args);

static int bst_inited;
static void bst_init(void) {
    bst_inited = 1;
#if !defined(__arm__)
    if (getenv("SA2V_BOOT_STAGE")) sa2v_bootstage_level = atoi(getenv("SA2V_BOOT_STAGE"));
    if (getenv("SA2V_BOOT_CHAR")) sa2v_bootstage_character = atoi(getenv("SA2V_BOOT_CHAR"));
    if (getenv("SA2V_UNLOCK_ALL")) sa2v_bootstage_unlock_all = atoi(getenv("SA2V_UNLOCK_ALL"));
    if (getenv("SA2V_BOOT_MENU_LEVEL")) sa2v_bootstage_menu_level = atoi(getenv("SA2V_BOOT_MENU_LEVEL"));
    if (getenv("SA2V_TEST_CHAO_DEST")) sa2v_bootstage_chao_dest = atoi(getenv("SA2V_TEST_CHAO_DEST"));
    if (getenv("SA2V_BOOT_CHAO")) sa2v_bootstage_set_chao(getenv("SA2V_BOOT_CHAO"));
    if (getenv("SA2V_CHAO_PRESS")) snprintf(sa2v_bootstage_chao_press, sizeof sa2v_bootstage_chao_press, "%s", getenv("SA2V_CHAO_PRESS"));
    if (getenv("SA2V_GLOW_RELOAD")) sa2v_glow_reload = atoi(getenv("SA2V_GLOW_RELOAD"));
    if (getenv("SA2V_BOOT_MENU_ITEM")) bst_menu_item = atoi(getenv("SA2V_BOOT_MENU_ITEM"));
    if (getenv("SA2V_BOOT_MENU")) sa2v_bootstage_menu = !strcmp(getenv("SA2V_BOOT_MENU"), "stageselect");
    if (getenv("SA2V_BOOT_MAINMENU") && atoi(getenv("SA2V_BOOT_MAINMENU"))) { sa2v_bootstage_menu = 1; sa2v_bootstage_mainmenu = 1; }
    if (getenv("SA2V_BOOT_MISSION")) sa2v_bootstage_mission = atoi(getenv("SA2V_BOOT_MISSION"));
    if (getenv("SA2V_BOOT_STORY")) sa2v_bootstage_story = sa2v_bootstage_parse_story(getenv("SA2V_BOOT_STORY"));
    if (getenv("SA2V_BOOT_STORY_POS")) sa2v_bootstage_story_pos = atoi(getenv("SA2V_BOOT_STORY_POS"));
    if (getenv("SA2V_BOOT_MENU") && !strcmp(getenv("SA2V_BOOT_MENU"), "story")) sa2v_bootstage_story_stop = 1;
    if (getenv("SA2V_BOOT_MENU_STORY")) sa2v_bootstage_menu_story = atoi(getenv("SA2V_BOOT_MENU_STORY"));
    if (getenv("SA2V_BOOT_STORY_DONE")) sa2v_bootstage_story_done = atoi(getenv("SA2V_BOOT_STORY_DONE"));
    if (getenv("SA2V_BOOT_MENU") && !strcmp(getenv("SA2V_BOOT_MENU"), "boss")) sa2v_bootstage_boss_stop = 1;
    if (getenv("SA2V_BOOT_MENU_BOSS")) sa2v_bootstage_menu_boss = atoi(getenv("SA2V_BOOT_MENU_BOSS"));
    if (getenv("SA2V_BOOT_BOSS_DONE")) sa2v_bootstage_boss_done = atoi(getenv("SA2V_BOOT_BOSS_DONE"));
#endif
    if (sa2v_bootstage_boss_stop && sa2v_bootstage_story < 0) sa2v_bootstage_story = 0;   /* boot_menu=boss: the story branch's "no saves this run" and menu driver switches; its 1P-list target is overridden below (Boss) */
    if (sa2v_bootstage_story_stop && sa2v_bootstage_story < 0) sa2v_bootstage_story = sa2v_bootstage_menu_story >= 0 && sa2v_bootstage_menu_story <= 2 ? sa2v_bootstage_menu_story : 0;   /* boot_menu=story: the Story path of the driver, stopped on the Story Select (no saves this run) */
    { int cs_pos = 0; const int cs_story = sa2v_cutsweep_boot(&cs_pos);   /* cut_sweep=: the first story, from entry cut_from */
      if (cs_story >= 0) { sa2v_bootstage_story = cs_story; sa2v_bootstage_story_pos = cs_pos; } }
    if (sa2v_bootstage_story >= 0) {
        sa2v_bootstage_menu = 1;                 /* the menu driver takes the Story branch (bst_menu_step) */
        sa2v_bootstage_level = -1;
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_story: story %d from the beginning via the menus "
                 "(saves are skipped this run)", sa2v_bootstage_story);
#if !defined(__arm__)
        fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
    }
    if (sa2v_bootstage_level < 0) return;
    int ok = -1;
    for (unsigned i = 0; i < sizeof bst_stages / sizeof bst_stages[0]; i++)
        if (bst_stages[i][0] == sa2v_bootstage_level) ok = (int)i;
    int c = sa2v_bootstage_character;
    if (ok < 0 || (c >= 0 && !(c == 0 || c == 1 || (c >= 4 && c <= 7))) || sa2v_bootstage_mission < 1 || sa2v_bootstage_mission > 5) {
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_stage=%d boot_char=%d boot_mission=%d refused (supported "
                 "action stages and bosses, characters 0,1,4-7, missions 1-5); normal boot", sa2v_bootstage_level, c,
                 sa2v_bootstage_mission);
        sa2v_bootstage_state = 2; sa2v_bootstage_level = -1;
#if !defined(__arm__)
        fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
        return;
    }
    if (c < 0) sa2v_bootstage_character = bst_stages[ok][1];
}

/* call a guest function with the given ECX/ESI (other GPRs kept), its stack starting at `esp`; returns EAX */
static uint32_t bst_call(u8 *s, uint32_t fn, uint32_t esp, uint32_t ecx, uint32_t esi) {
    static const int regs[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_ESI, N_EDI, N_EBP, N_ESP};
    uint32_t saved[8];
    for (int i = 0; i < 8; i++) saved[i] = rd32(s + regs[i]);
    wr32(s + N_ECX, ecx); wr32(s + N_ESI, esi); wr32(s + N_ESP, esp);
    const uint32_t eax = sa2v_glue_call_on(s, fn, 0, NULL);
    for (int i = 0; i < 8; i++) wr32(s + regs[i], saved[i]);
    return eax;
}

static void bst_start(u8 *s, u8 *g) {
    const uint16_t lv = (uint16_t)sa2v_bootstage_level;
    *(u16u *)(g + BST_CUR_LEVEL) = lv;
    wr32(g + BST_CUR_CHAR, (uint32_t)sa2v_bootstage_character);
    g[BST_MISSION] = (u8)(sa2v_bootstage_mission - 1);
    wr32(g + BST_CHAO_INDEX, 0);
    const uint32_t lang = (uint32_t)(int32_t)(int8_t)g[BST_LANGUAGE];
    const uint32_t esp = rd32(s + N_ESP);
    /* the tips (loading screen): ESI = language */
    bst_call(s, BST_LOAD_TIPS, (esp - 0x40u) & ~0xFu, rd32(s + N_ECX), lang);
    /* the menu button sheet, as the title arm builds it (only if nothing loaded it yet) */
    uint32_t img = rd32(g + BST_MENU_BUTTONS);
    if (!img) {
        const char *fmt = (const char *)g + (rd32(g + BST_PAD_OR_KB) ? BST_FMT_PAD : BST_FMT_KB);
        char path[64];
        snprintf(path, sizeof path, fmt, (int)lang, (int)lang);
        const uint32_t buf = (esp - 0x100u) & ~0xFu;      /* below the dead stack, above the callee's frame */
        memcpy(g + buf, path, strlen(path) + 1);
        img = bst_call(s, BST_LOAD_PNG, buf - 0x10u, buf, rd32(s + N_ESI));
        wr32(g + BST_MENU_BUTTONS, img);
    }
    wr32(g + BST_GAME_MODE, MODE_START_LEVEL);
#if !defined(__arm__)
    /* HOST-ONLY (rw27-boss, tools/bosssel/host_pick.sh): SA2V_BOOT_BOSSRUN=12|13|14 starts the stage through the Boss Attack runner exactly as the Boss menu's confirm leaves it
     * (0x67E6C0: mode byte [0x1DEB320], step/step2 0, [0x1DEB321] = 1 "events allowed", MissionNum 0, record guard 0x12; GameMode 0xC): the parser wrapper of
     * sa2v_bosssel_game.c (SA2V_BOSSSEL_HOST_FIGHT = the fight index) then picks the fight, so the pre-boss mini-event skip and the opponent forcing run their real code */
    if (getenv("SA2V_BOOT_BOSSRUN")) {
        const int m = atoi(getenv("SA2V_BOOT_BOSSRUN"));
        g[0x01DEB320u] = (u8)m; g[0x01DEB31Eu] = 0; g[0x01DEB31Fu] = 0; g[0x01DEB321u] = 1; g[0x0174AFE3u] = 0;
        wr32(g + 0x01DEB530u, 0x12u);
        wr32(g + BST_GAME_MODE, 0xCu);
        fprintf(stderr, "BOOTSTAGE boss run: mode byte %#x, GameMode 0xC (the Boss Attack runner picks the fight)\n", m);
    }
#endif
    sa2v_bootstage_state = 1;
    snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_stage: level %d character %d mission %d started "
             "(intro, title and menus skipped; menu buttons 0x%08x; saves are skipped this run)%s", sa2v_bootstage_level,
             sa2v_bootstage_character, sa2v_bootstage_mission, img, bst_custom_msg);
#if !defined(__arm__)
    fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
}

/* unlock_all: in guest memory only (saves are skipped while it is on) */
static void bst_unlock(u8 *g) {
    wr32(g + BST_GIVE_UPGRADES, 1);
    /* Stage-select Chao World uses the per-character garden-visit bytes, not mission
     * ranks (0x6773E1). Keep the real menu/load path available in this unsaved test mode. */
    if (!g[0x01DEF829u]) g[0x01DEF829u] = 1;
    for (unsigned i = 0; i < 33; i++) {
        const uint32_t lv = rd32(g + BST_SS_LEVELS + 16u * i);
        if (lv >= 62) continue;                      /* kart 70, Chao World 90 */
        for (unsigned m = 0; m < 5; m++) if (!g[BST_SAVE_LEVELS + 0xC4u * lv + m]) g[BST_SAVE_LEVELS + 0xC4u * lv + m] = 1;
    }
}

/* boot_menu=stageselect: which button to pulse now (XInput bits), from the menu state seen by the frame hook */
static volatile uint16_t bst_menu_buttons;
static volatile uint16_t glow_buttons;
int sa2v_collector_test;
int sa2v_fileselect_test;
static volatile uint16_t collector_buttons;
static int glow_enabled, glow_done;
static unsigned bst_menu_frames, bst_menu_done, bst_menu_said;
static void bst_menu_step(u8 *g);

/* Explicit test fixture, never a normal-play hook. It uses the original drop constructor (EnemySetDead's
 * 0x47ADC0 call: EBX -> Vector3, no stack args), then ordinary pause Quit and stage-select pad inputs. Pause Restart
 * did NOT unload/reload the stage in the first hardware run; it only reached state13 with the frame count continuing.
 * Require an observed menu visit, then mode4 and a reset frame count. Never directly invoke a stage unload.
 * A passing texture assertion is external: "spawn" or "done" here alone never means the glow rendered correctly. */
enum { GT_READY, GT_DRAW, GT_PAUSE, GT_SELECT, GT_CONFIRM, GT_EXIT, GT_MENU, GT_RELOAD, GT_FINISHED };
static struct { unsigned phase, ticks, ready, total, spawns, reloads, saw_load, saw_menu, saw_select; uint32_t previous_fc; } glow;
static uint32_t glow_read(const u8 *g, uint32_t addr) {
    const sa2v_rt *rt = sa2v_rt_current();
    return rt && addr >= rt->lo && (uint64_t)addr + 4u <= rt->hi ? rd32(g + addr) : 0;
}
static void glow_log(const char *event, const u8 *g) {
    char b[512];
    const uint32_t names = glow_read(g, 0x01717DACu), entry = names ? glow_read(g, names + 5u * 12u + 8u) : 0;
    const uint32_t tx = entry ? glow_read(g, entry + 0x0Cu) : 0, wrap = tx ? glow_read(g, tx + 0x20u) : 0;
    snprintf(b, sizeof b, "GLOWTEST %s epoch=%u spawns=%u reloads=%u/%d mode=%u state=%u fc=%u mode4=%u menu=%u stage_select=%u coverage=quit-stage-select-reenter tl=01717dac idx=5 names=%08x texaddr=%08x tx=%08x com=%08x lifecycle=sample-only",
             event, sa2v_glowtest_epoch, glow.spawns, glow.reloads, sa2v_glow_reload, rd32(g + BST_GAME_MODE),
             (unsigned)gc_rd16(g + 0x01934BE0u), rd32(g + 0x0174B03Cu), glow.saw_load, glow.saw_menu, glow.saw_select,
             names, entry, tx, wrap ? glow_read(g, wrap + 0x0Cu) : 0);
    if (sa2v_glowtest_log) sa2v_glowtest_log(b);
#if !defined(__arm__)
    else fprintf(stderr, "%s\n", b);
#endif
}
static void glow_fail(const char *why, const u8 *g) {
    glow_buttons = 0; glow.phase = GT_FINISHED; glow_done = 1;
    glow_log(why, g);
}
static void glow_spawn(u8 *s, u8 *g, uint32_t player) {
    /* Keep the fixture's CPU registers (including x87 status/control/stack) out of the surrounding handler.
     * gc_call's stack begins below ESP-0x140; xyz at ESP-0x100 survives it, as gc_put_string does. */
    static u8 saved_state[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    const uint32_t xyz = (rd32(s + N_ESP) - 0x100u) & ~0xFu;
    u8 saved_xyz[12]; float p[3];
    memcpy(saved_xyz, g + xyz, sizeof saved_xyz);
    memcpy(p, g + player + 0x14u, sizeof p);
    /* Put the drop on the ground ahead of Sonic, away from the camera, rather than over his pickup radius. */
    float camera[3]; memcpy(camera, g + 0x01DCFF0Cu, sizeof camera);
    float dx = p[0] - camera[0], dz = p[2] - camera[2], len = sqrtf(dx * dx + dz * dz);
    if (!(len > 0.001f)) { dx = 0; dz = 1; len = 1; }
    p[0] += 35.0f * dx / len; p[2] += 35.0f * dz / len; p[1] += 2.0f;
    memcpy(g + xyz, p, sizeof p);
    memcpy(saved_state, s, sizeof saved_state);
    const gc_regs r = { .set = GC_SET_EBX, .ebx = xyz };
    gc_call(s, 0x0048F8E0u, &r, 0, NULL);
    memcpy(s, saved_state, sizeof saved_state);
    memcpy(g + xyz, saved_xyz, sizeof saved_xyz);
    glow.spawns++;
    glow_log("spawn-original-48f8e0", g);
}
static void glow_step(u8 *s, u8 *g) {
    if (!sa2v_glow_reload || glow_done) return;
    if (!glow_enabled) {
        if (sa2v_glow_reload < 1 || sa2v_glow_reload > 8 || sa2v_bootstage_level != 22 ||
            sa2v_bootstage_mission != 1 || sa2v_bootstage_character != 0 || sa2v_bootstage_menu || sa2v_bootstage_story >= 0) {
            glow_fail("FAIL-config-needs-boot_stage22-char0-mission1-no-menu-reloads1to8", g); return;
        }
        glow_enabled = 1; sa2v_glowtest_epoch = 1;
        glow_log("begin-save-writes-skipped", g);
    }
    glow_buttons = 0;
    if (++glow.total > 18000u) { glow_fail("FAIL-total-frame-timeout", g); return; }
    const uint32_t mode = rd32(g + BST_GAME_MODE), fc = rd32(g + 0x0174B03Cu), player = rd32(g + 0x01DEA6C0u);
    const unsigned gs = gc_rd16(g + 0x01934BE0u);
    const int ready = mode == 5u && gs == 16u && gc_rd16(g + BST_CUR_LEVEL) == (unsigned)sa2v_bootstage_level &&
                      rd32(g + BST_CUR_CHAR) == 0u && player && g[0x0174AFFFu] && !g[0x0174AFDAu] &&
                      (gc_rd16(g + player + 4u) & 1u);
    const unsigned t = glow.ticks++;
    if (t > 900u) { glow_fail("FAIL-phase-frame-timeout", g); return; }
    switch (glow.phase) {
    case GT_READY:
        if (ready) glow.ready++; else glow.ready = 0;
        if (glow.ready >= 30u) {
            glow_spawn(s, g, player);
            glow.phase = GT_DRAW; glow.ticks = 0;
        }
        break;
    case GT_DRAW:
        if (t >= 180u && ready) {
            if (glow.reloads >= (unsigned)sa2v_glow_reload) {
                glow_fail("done-fixture-only-check-QUADDIAG-per-epoch", g); return;
            }
            glow_log("request-pause", g); glow.phase = GT_PAUSE; glow.ticks = 0;
        }
        break;
    case GT_PAUSE:
        if (gs == 17u) {
            glow.phase = GT_SELECT; glow.ticks = 0;
        } else if (gs == 16u && t % 24u < 4u) glow_buttons = 0x0010u;  /* XInput Start */
        break;
    case GT_SELECT:
        if (rd32(g + 0x01A558BCu) == 1u) { glow.phase = GT_CONFIRM; glow.ticks = 0; break; }
        /* Quit is last in both lists. Observe the original selection index; do not assume compact row count. */
        if (t >= 12u && t % 24u < 4u)
            glow_buttons = g[0x01933EB1u] == (g[0x01933EB2u] == 6u ? 5u : 4u) ? 0x1000u : 0x0001u;
        break;
    case GT_CONFIRM:
        if (t >= 12u && t < 16u) glow_buttons = 0x0004u;              /* Left selects Yes (original 0x43D457) */
        else if (t >= 28u && t < 32u && rd32(g + 0x01A558C0u) == 1u) glow_buttons = 0x1000u;
        if (t >= 32u && rd32(g + 0x01A558BCu) == 0u && (mode != 5u || gs != 17u)) {
            glow.previous_fc = fc; glow.saw_load = glow.saw_menu = glow.saw_select = 0; glow.phase = GT_EXIT; glow.ticks = 0;
            bst_menu_frames = bst_menu_done = bst_menu_said = 0; bst_menu_buttons = 0;
            sa2v_bootstage_menu_level = sa2v_bootstage_level;
            if (!g[BST_SAVE_LEVELS + (uint32_t)sa2v_bootstage_level * 0xC4u])
                g[BST_SAVE_LEVELS + (uint32_t)sa2v_bootstage_level * 0xC4u] = 1;
            glow_log("quit-confirmed", g);
        }
        break;
    case GT_EXIT:
        if (mode != 5u && mode != MODE_START_LEVEL && (rd32(g + BST_MENU) == 1u || rd32(g + BST_MENU) == 3u)) {
            glow.saw_menu = 1; bst_menu_frames = bst_menu_done = bst_menu_said = 0; bst_menu_buttons = 0;
            sa2v_bootstage_menu_level = sa2v_bootstage_level;
            /* The direct boot has no save loaded. Enable only this stage's first mission in RAM; saves stay blocked. */
            if (!g[BST_SAVE_LEVELS + (uint32_t)sa2v_bootstage_level * 0xC4u])
                g[BST_SAVE_LEVELS + (uint32_t)sa2v_bootstage_level * 0xC4u] = 1;
            glow.phase = GT_MENU; glow.ticks = 0; glow_log("quit-observed-menu", g);
        } else { bst_menu_step(g); glow_buttons = bst_menu_buttons; } /* direct boot exits to title: drive START/file select too */
        break;
    case GT_MENU:
        if (!glow.saw_select && mode != 5u && mode != MODE_START_LEVEL && rd32(g + BST_MENU) == 3u) {
            glow.saw_select = 1; glow_log("reentry-observed-stage-select", g);
        }
        if (mode == MODE_START_LEVEL) {
            if (!glow.saw_select) { glow_fail("FAIL-no-stage-select-before-reentry", g); return; }
            glow.saw_load = 1; glow.phase = GT_RELOAD; glow.ticks = 0; glow_log("reentry-observed-mode4", g);
        } else { bst_menu_step(g); glow_buttons = bst_menu_buttons; }
        break;
    case GT_RELOAD:
        if (mode == MODE_START_LEVEL) glow.saw_load = 1;
        if (glow.saw_menu && glow.saw_select && glow.saw_load && ready && fc < glow.previous_fc) {
            glow.reloads++; sa2v_glowtest_epoch++; glow.ready = 0; glow.phase = GT_READY; glow.ticks = 0;
            glow_log("reload-observed-mode4-and-frame-reset", g);
        }
        break;
    default: break;
    }
}

static void bst_menu_step(u8 *g) {
    const uint32_t mode = rd32(g + BST_GAME_MODE), menu = rd32(g + BST_MENU), sub = rd32(g + BST_SUBMENU);
    bst_menu_frames++;
    if (bst_menu_frames % 300u == 1u && !bst_menu_done && !sa2v_bootstage_msg[0])   /* test aid log: where the menu driver is (it stalled silently before) */
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_menu: frame %u GameMode %u menu %u submenu %u", bst_menu_frames, mode, menu, sub);
    /* Save-protected visual fixture: stop on original File Select with an
     * unsupported last-stage ID in the UI's RAM record. Mode2 recreates the
     * original zero label mapping; mode1 retains the corrected absent label. */
    if (sa2v_fileselect_test && sa2v_bootstage_unlock_all && mode == 14u && menu == 9u) {
        static unsigned file_ticks;
        g[0x01D1BD5Cu] = 52u;
        if (sa2v_fileselect_test == 2) wr32(g + 0x008A0470u + 52u * 4u, 0u);
        bst_menu_buttons = 0;
        if (++file_ticks == 60u) {
            char msg[128];
            snprintf(msg, sizeof msg, "FILESELECT_TEST ready stage=%u label=%08x mode=%d",
                     g[0x01D1BD5Cu], rd32(g + 0x008A0470u + 52u * 4u), sa2v_fileselect_test);
            if (sa2v_glowtest_log) sa2v_glowtest_log(msg);
        }
        return;
    }
    if (sa2v_bootstage_mainmenu && !(mode == MODE_START_LEVEL || mode == 5u)) bst_menu_done = 0;   /* boot_mainmenu: the driver never gives up; it stays silent on the main menu and answers a later title / file select too */
    if (bst_menu_done || (!sa2v_bootstage_mainmenu && bst_menu_frames > 120u * 60u) || mode == MODE_START_LEVEL || mode == 5u) {
        if (!bst_menu_done && sa2v_bootstage_story >= 0) {
            snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_story: menu driver stopped after %u frames (GameMode %u, "
                     "CurrentMenu %u)", bst_menu_frames, mode, menu);
            sa2v_bootstage_state = 1;
        }
        bst_menu_done = 1; bst_menu_buttons = 0; return;
    }
    if (sa2v_bootstage_story_stop && mode == 14u && (menu == 1u || menu == 2u))     /* boot_menu=story: the cleared bytes the screen should show, in guest memory only, from the main menu on (the Last card needs both before the screen's constructor runs) */
        for (unsigned i = 0; i < 3u; i++) g[0x01DEFA93u + i] = (u8)((sa2v_bootstage_story_done >> i) & 1);
#if !defined(__arm__)
    if (sa2v_bootstage_boss_stop) {                     /* boot_menu=boss walk log (host): every change of the menu state */
        static uint32_t lm = ~0u, ls = ~0u, lmo = ~0u;
        if (mode != lmo || menu != lm || sub != ls) { fprintf(stderr, "BOOTSTAGE boss walk: frame %u GameMode %u CurrentMenu %u submenu %u\n", bst_menu_frames, mode, menu, sub); lmo = mode; lm = menu; ls = sub; }
    }
#endif
    if (sa2v_bootstage_boss_stop && mode == 14u && (menu == 1u || menu == 12u))      /* boot_menu=boss: the bytes the screen should show, in guest memory only (all three rows open, the chosen Boss Attacks cleared) */
        for (unsigned i = 0; i < 3u; i++) { g[0x01DEFA93u + i] = 1; g[0x01DEFA96u + i] = (u8)((sa2v_bootstage_boss_done >> i) & 1); }
    if (sa2v_bootstage_boss_stop && mode == 14u && menu == 1u && sub >= 2u && sub <= 4u) {   /* the 1P row's own selector (byte [[0xC77F14] + 0x40]: 0 Story, 1 Stage Select, 2 Kart Race, 3 Boss; VERIFIED jump table 0x666180 / 0x666190 -> menus 2 / 3 / 10 / 12): set to Boss in guest memory, the next A takes it (the host walk showed the 1P list confirms its first item within 2 frames of the A on row 0, so LEFT / RIGHT cannot be used) */
        const uint32_t md = rd32(g + 0x00C77F14u);
        if (md >= 0x00400000u && md < 0x09F00000u) {
            g[md + 0x40u] = 3;
            if (sub == 2u) for (unsigned i = 0; i < 4u; i++) g[md + 0x41u + i] = 0;   /* the four "not available" flag bytes (0x66506B..0x665093 counts the zero ones; fewer than 2 = the A on row 0 goes straight to Story): all four available, so the list opens */
        }
    }
    if (sa2v_bootstage_boss_stop && mode == 14u && menu == 12u) {   /* the Boss Attack select: stop here with the row highlighted, press nothing */
        bst_menu_buttons = 0;
        const uint32_t sp = rd32(g + 0x00C77F3Cu);              /* the Boss menu's state struct; row = int [struct + 0x10] */
        if (sub == 2 && sp >= 0x00400000u && sp < 0x09F00000u) {
            wr32(g + sp + 0x10u, (uint32_t)(sa2v_bootstage_menu_boss >= 0 && sa2v_bootstage_menu_boss <= 2 ? sa2v_bootstage_menu_boss : 0));
            bst_menu_done = 1; sa2v_bootstage_state = 1;
            snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_menu: Boss Attack select reached after %u frames, row %d highlighted, cleared mask %d",
                     bst_menu_frames, sa2v_bootstage_menu_boss, sa2v_bootstage_boss_done);
#if !defined(__arm__)
            fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
        }
        return;
    }
    if (sa2v_bootstage_story >= 0) {                    /* boot_story: Story -> Hero (header) */
        static int in_story;
        if (in_story && menu != 2) {                    /* the story select was left: the story sequence runs on its own */
            bst_menu_done = 1; bst_menu_buttons = 0; sa2v_bootstage_state = 1;
            snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_story: story %d confirmed after %u frames (CurrentMenu %u, "
                     "story position %u)", sa2v_bootstage_story, bst_menu_frames, menu, g[0x01DEB31Eu]);
#if !defined(__arm__)
            fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
            return;
        }
        if (menu == 2 && mode != MODE_INTRO_MOVIE) {
            in_story = 1;
            const uint32_t md = rd32(g + 0x00C77F0Cu);
            if (sa2v_bootstage_story_stop) {                   /* boot_menu=story: stop here with the card highlighted, press nothing */
                bst_menu_buttons = 0;
                if (sub == 2 && md) {
                    g[md + 0x20] = (u8)sa2v_bootstage_story;
                    if ((sa2v_bootstage_story_done & 3) == 3) wr32(g + md + 0x6C, 1u);   /* the Last card (the game sets it at submenu 0 from the same two bytes) */
                    bst_menu_done = 1; sa2v_bootstage_state = 1;
                    snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_menu: Story Select reached after %u frames, story %d highlighted, cleared mask %d",
                             bst_menu_frames, sa2v_bootstage_story, sa2v_bootstage_story_done);
#if !defined(__arm__)
                    fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
                }
                return;
            }
            if (sub == 2 && md) {
                g[md + 0x20] = (u8)sa2v_bootstage_story;           /* the cursor on the story */
                g[0x01DEFA93u + (uint32_t)sa2v_bootstage_story] = 0;   /* not cleared: no submenu 3 */
                g[0x01DEC60Bu + (uint32_t)sa2v_bootstage_story] = (u8)sa2v_bootstage_story_pos;   /* progress: 0 = from the beginning, else boot_story_pos */
            }
            bst_menu_buttons = (bst_menu_frames % 24u) < 6u && sub == 2 && md ? 0x1000 : 0;
            return;
        }
    }
    if (menu == 3 && mode != MODE_INTRO_MOVIE && sa2v_bootstage_menu_level >= 0) {
        /* boot_menu_level=N: put the stage-select cursor (StageSelectLevelSelection, byte [0x1D1BF08] = index into
         * StageSelectLevels) on level N and press A (stage, then mission 1) until the stage starts */
        if (!bst_menu_said) {
            bst_menu_said = 1;
            snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_menu: stage select reached after %u frames, choosing level %d",
                     bst_menu_frames, sa2v_bootstage_menu_level);
#if !defined(__arm__)
            fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
            sa2v_bootstage_state = 1;
        }
        int idx = -1;
        for (unsigned i = 0; i < 33; i++) if ((int)rd32(g + BST_SS_LEVELS + 16u * i) == sa2v_bootstage_menu_level) idx = (int)i;
        if (idx >= 0 && sub == 2) g[0x01D1BF08u] = (u8)idx;
        if (sa2v_bootstage_menu_mission > 0 && sub == 3) {   /* mission list: cursor byte [[0xC77F08] + 0x65] (sa2v_rewardui_game.c), no more presses */
            const uint32_t fl = rd32(g + 0x00C77F08u);
            if (fl) g[fl + 0x65u] = (u8)(sa2v_bootstage_menu_mission - 1);
            bst_menu_buttons = 0;
            return;
        }
        bst_menu_buttons = (bst_menu_frames % 24u) < 6u && idx >= 0 && sub >= 2 ? 0x1000 : 0;
        return;
    }
    if (menu == 3 && mode != MODE_INTRO_MOVIE) {        /* Menus_StageSelect reached */
        bst_menu_done = 1; bst_menu_buttons = 0;
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_menu: stage select reached after %u frames", bst_menu_frames);
#if !defined(__arm__)
        fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
        sa2v_bootstage_state = 1;
        return;
    }
    /* one press = 6 frames down, 18 up. Path (host MENUTRACE 2026-10-24): intro (GameMode 0x15/0x16) and title
     * (menu 0) START; file select (menu 9) A; main menu (menu 1, handler 0x664EC0, cursor byte [[0xC77F14]+0x24]
     * 0..6 moved by UP/DOWN, A/START select): once idle (submenu 2) item 0 (1P PLAY) A -> submenu 4 = the 1P list
     * (Story, Stage Select, Kart, Boss; LEFT/RIGHT, selected item byte [[0xC77F14]+0x40]): RIGHT until item 1, A ->
     * menu 3 (stage select). (Item 1 of the main menu opens menu 16, Battle; Story opens menu 2, Hero/Dark/Last.) */
    if (sa2v_bootstage_mainmenu && menu == 1 && mode == 14u) {   /* the main menu (any submenu): no presses from the driver (the padscript walk drives it) */
        static int said;
        bst_menu_buttons = 0;
        if (sub == 2 && !said) {
            said = 1;
            snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "boot_mainmenu: idle main menu reached after %u frames", bst_menu_frames);
            sa2v_bootstage_state = 1;
        }
        return;
    }
    /* boot_mainmenu: once the idle main menu was reached the pad script owns every other screen too (Settings, Sound Test, Story ...);
     * the driver only answers a later title / file select. Before 2026-11-12 it pressed A every 24 frames there (walk4 / walk5: the
     * Vibration item opened by itself, the Sound Test started a track) and B on the story select. */
    if (sa2v_bootstage_mainmenu && sa2v_bootstage_state == 1 && mode == 14u && menu != 0 && menu != 9) { bst_menu_buttons = 0; return; }
    const int phase = (bst_menu_frames % 24u) < 6u;
    uint16_t b;
    if (mode == MODE_INTRO_MOVIE || mode == 0x16u || menu == 0) b = 0x0010;
    else if (menu == 1 && sub == 2) {                 /* main menu (0x664EC0): UP/DOWN move [[0xC77F14]+0x24] (0..6) */
        const uint32_t md = rd32(g + 0x00C77F14u);
        const int cur = md ? (int8_t)g[md + 0x24] : -1;
        b = cur == bst_menu_item ? 0x1000 : cur < bst_menu_item ? 0x0002 : 0x0001;
#if !defined(__arm__)
        static int lc = -9; if (cur != lc) { fprintf(stderr, "BOOTSTAGE boot_menu: main menu cursor %d\n", cur); lc = cur; }
#endif
    }
    else if (menu == 1 && sub == 4) {                 /* the 1P list (Story, Stage Select, Kart, Boss): LEFT/RIGHT, item byte +0x40 */
        const uint32_t md = rd32(g + 0x00C77F14u);
        const int it = md ? (int8_t)g[md + 0x40] : -1;
        const int want = sa2v_bootstage_boss_stop ? 3 : sa2v_bootstage_story >= 0 ? 0 : 1;   /* Boss (boot_menu=boss), Story (boot_story) or Stage Select */
        b = it == want ? 0x1000 : it > want ? 0x0004 : 0x0008;
#if !defined(__arm__)
        static int li = -9; if (it != li) { fprintf(stderr, "BOOTSTAGE boot_menu: 1P list item %d (flags +41..44: %u %u %u %u)\n", it,
                                                    md ? g[md + 0x41] : 0, md ? g[md + 0x42] : 0, md ? g[md + 0x43] : 0, md ? g[md + 0x44] : 0); li = it; }
#endif
    }
    else if (menu == 9 && sub == 5) {
        /* file select with a save on the card: A on the slot opens a confirm (submenu 5) whose cursor starts on the cancel side (A goes back to
         * submenu 3); LEFT then A loads the file (submenu 13, then the main menu). Ported from chao-perf 9caf43ee (VERIFIED there on the host
         * and the Vita); without it this driver pressed A forever on the confirm of a card that has saves (Vita run 2026-11-04 17:25). */
        static unsigned fs5_presses, fs5_last;
        if (bst_menu_frames - fs5_last > 48u) fs5_presses = 0;            /* a new visit of the confirm */
        if (phase && (bst_menu_frames % 24u) == 0u) { fs5_presses++; fs5_last = bst_menu_frames; }
        b = (fs5_presses % 2u) == 1u ? 0x0004 : 0x1000;
    }
    else if (menu == 1) b = 0;                        /* opening animation: wait for the idle submenu 2 */
    else if (menu == 2) b = sub == 2 ? 0x2000 : 0;    /* story select reached by mistake: B back */
    else b = 0x1000;
    (void)sub;
    bst_menu_buttons = phase ? b : 0;
    if (sa2v_bootstage_boss_stop && menu == 1 && (bst_menu_frames % 24u) != 0u) bst_menu_buttons = 0;   /* boot_menu=boss: ONE frame per press on the main menu / 1P list (a 6-frame A fell through the 1P list's first frame and confirmed Story on the host, 2026-11-27) */
#if !defined(__arm__)
    if (sa2v_bootstage_boss_stop && bst_menu_buttons && menu != 0 && menu != 9 && (bst_menu_frames % 24u) == 0u) fprintf(stderr, "BOOTSTAGE boss walk: frame %u press 0x%04x (menu %u sub %u)\n", bst_menu_frames, (unsigned)bst_menu_buttons, menu, sub);
#endif
}
void sa2v_bootstage_pad(unsigned index, void *pad) {
    if (!index && sa2v_cutsweep_buttons) *(uint16_t *)pad |= sa2v_cutsweep_buttons;   /* cut_sweep: START to skip an event, A on the results */
    if (!index && sa2v_collector_test && sa2v_bootstage_level >= 0) {
        *(uint16_t *)pad |= collector_buttons; return;
    }
    if (!index && glow_enabled) {
        sa2v_pad *p = pad; const uint8_t quit = p->quit;
        memset(p, 0, sizeof *p); p->buttons = glow_buttons; p->connected = 1; p->quit = quit; return;
    }
    if (!index && bst_room_buttons) *(uint16_t *)pad |= bst_room_buttons;   /* chao_press */
    if (index || !sa2v_bootstage_menu || bst_menu_done) return;
    *(uint16_t *)pad |= bst_menu_buttons;                /* sa2v_pad.buttons is the first field */
}

/* Opt-in collector fixture: only direct stage boots (which block saves), Sonic,
 * and a settled playable frame. Use the original collection routine/IDs from
 * 48F075..48F094 rather than altering save data or guessing the inventory ABI. */
/* TEST ONLY (run.cfg hud_test, HUD margins check 2026-11-06, direct stage boots only, which block saves): 1 = the player falls
 * (y = -24000) after 400 playing ticks, GameState 9 after 520 if still playing, again after every restart; 2 = RingCount 100 after 300 playing ticks, which
 * clears mission 2 of City Escape and runs the results screen. Same routes as the host aids in tools/profile/prof_glue.c. */
int sa2v_hud_test;
static void hud_test_step(u8 *g) {
    static unsigned ticks;
    if (!sa2v_hud_test || sa2v_bootstage_level < 0 || rd32(g + BST_GAME_MODE) != 5u) return;
    if (gc_rd16(g + 0x01934BE0u) != 16u) { ticks = 0; return; }
    ticks++;
    if (sa2v_hud_test == 1 && ticks == 400u) { const uint32_t co1 = rd32(g + 0x01DEA6C0u); if (co1) { const float y = -24000.0f; memcpy(g + co1 + 0x18u, &y, 4); } }
    if (sa2v_hud_test == 1 && ticks == 520u) { g[0x01934BE0u] = 9; g[0x01934BE1u] = 0; }   /* the fall did not kill: RestartLevel directly */
    if (sa2v_hud_test == 2 && ticks == 300u) { g[0x0174B028u] = 100; g[0x0174B029u] = 0; }
}
static void collector_test_step(u8 *s, u8 *g) {
    static unsigned ready_ticks, done;
    collector_buttons = 0;
    if (!sa2v_collector_test || sa2v_bootstage_level < 0 || done == 2u ||
        rd32(g + BST_GAME_MODE) != 5u || rd32(g + BST_CUR_CHAR) != 0u ||
        !rd32(g + 0x01DE9600u)) return;
    if (gc_rd16(g + 0x01934BE0u) == 17u && done == 1u) {
        done = 2;
        if (sa2v_glowtest_log) sa2v_glowtest_log("COLLECTOR_TEST pause-observed state=17 count=10");
        return;
    }
    if (gc_rd16(g + 0x01934BE0u) != 16u) return;
    ++ready_ticks;
    if (done == 1u) {
        if (ready_ticks >= 300u && ready_ticks % 24u < 4u) collector_buttons = 0x0010u;
        return;
    }
    if (ready_ticks < 120u) return;
    static u8 saved[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    memcpy(saved, s, sizeof saved);
    const uint32_t player = 0;
    for (unsigned i = 0; i < 10u; ++i) {
        gc_regs r = { .set = GC_SET_EBX, .ebx = 21u + i % 4u };
        gc_call(s, 0x004872F0u, &r, 1, &player);
        memcpy(s, saved, sizeof saved);
    }
    done = 1;
    char message[128];
    snprintf(message, sizeof message, "COLLECTOR_TEST original-add count=%u level=%u ready=%u",
             rd32(g + 0x01946F68u), (unsigned)gc_rd16(g + BST_CUR_LEVEL), ready_ticks);
    if (sa2v_glowtest_log) sa2v_glowtest_log(message);
}

/* Auto 30 lock, menu catch-up (sa2v_fpsauto.c, 2026-11-27): in the MENU class a presented frame is 33 ms, so the handler owes 2 logic calls
 * (sa2v_fpsauto_calls()). The guest function is re-entered with ESP back on its return address (the translated `ret` left the address
 * in memory); calls 2..k get no new pad edges (raw +0x10 / +0x14 zeroed around them, as the stage frameskip does for ticks 2..N: one
 * press = one menu step), and the back buffer is cleared again first so only the last call's picture is shown. A call that left the MENU
 * class (a menu started a stage / movie) ends the loop. FrameCountIngame (+= [0x1DEB50C] after the handler) gets the number of calls run. */
__attribute__((weak)) int sa2v_fpsauto_calls(void) { return 1; }
__attribute__((weak)) int sa2v_fpsauto_in_menu(void) { return 0; }
__attribute__((weak)) int sa2v_fps_class(uint32_t gm, int gs, int mini) { (void)gm; (void)gs; (void)mini; return 0; }
__attribute__((weak)) int sa2v_d3d9_replay_clear(void) { return 0; }
static uint64_t bst_now_us(void) {
#if defined(__arm__)
    extern uint64_t sa2v_plat_mono_us(void);
    return sa2v_plat_mono_us();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
#endif
}
/* cost of one menu-mode handler call (us, last frame's mean), read by sa2v_fpsauto_menu_ticks: a menu whose one call already costs
 * more than a vblank (the 2P BATTLE character select ~35 ms on the Vita) runs one call per frame in the 30 FPS lock instead of 2-3
 * (2-3 full draws per frame spiralled it down to ~9.6 fps; Jast 2026-12-03 "the 2p mode menu ... fps there is so bad") */
uint32_t sa2v_menucatch_call_us;
uint32_t sa2v_menucatch_frames, sa2v_menucatch_calls, sa2v_menucatch_cut;   /* frames with 2+ calls / menu-mode handler calls run (FRAMETRACE ticks) / loops ended early */
static void *bst_run_handler(void *state, uint32_t pc, void *memory) {
    const int k = pc == 0x00434160u ? sa2v_fpsauto_calls() : 1;
    if (k < 2) {
        if (pc == 0x00434160u && sa2v_fpsauto_in_menu() && sa2v_fps_class(rd32((u8 *)memory + BST_GAME_MODE), 0, 0) == 0) {
            sa2v_menucatch_calls++;   /* FRAMETRACE: menu logic calls */
            const uint64_t t0 = bst_now_us();
            void *r1 = bst_434160(state, pc, memory);
            sa2v_menucatch_call_us = (uint32_t)(bst_now_us() - t0);
            return r1;
        }
        return bst_434160(state, pc, memory);
    }
    const uint64_t tk0 = bst_now_us();
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t esp0 = rd32(s + N_ESP);
    uint32_t keep[4][2] = {{0}};
    void *r = NULL;
    int ran = 0;
    for (int i = 0; i < k; i++) {
        if (i > 0) {
            wr32(s + N_ESP, esp0);
            sa2v_d3d9_replay_clear();
            if (i == 1) {
                for (int p = 0; p < 4; p++) {
                    u8 *e = g + 0x01A52918u + (uint32_t)p * 0x34u + 0x10u;
                    keep[p][0] = rd32(e); keep[p][1] = rd32(e + 4); wr32(e, 0); wr32(e + 4, 0);
                }
            }
        }
        r = bst_434160(state, pc, memory);
        ran++;
        if (i + 1 < k) {   /* still a menu? (the handler may have started a stage, a movie or a cutscene) */
            int16_t gs; memcpy(&gs, g + 0x01934BE0u, 2);
            if (sa2v_fps_class(rd32(g + BST_GAME_MODE), gs, g[0x0174AFF9u] != 0) != 0) { sa2v_menucatch_cut++; break; }
        }
    }
    if (ran > 1)
        for (int p = 0; p < 4; p++) {
            u8 *e = g + 0x01A52918u + (uint32_t)p * 0x34u + 0x10u;
            wr32(e, keep[p][0]); wr32(e + 4, keep[p][1]);
        }
    const int plain_menu = sa2v_fps_class(rd32(g + BST_GAME_MODE), 0, 0) == 0;   /* a menu mode, not a stage (the pause menu runs inside the stage mode) */
    if (ran > 1 && plain_menu) wr32(g + 0x01DEB50Cu, (uint32_t)ran);   /* FrameCountIngame += ran */
    sa2v_menucatch_frames += ran > 1; if (plain_menu) sa2v_menucatch_calls += (uint32_t)ran;
    if (ran > 0) sa2v_menucatch_call_us = (uint32_t)((bst_now_us() - tk0) / (uint64_t)ran);
    return r;
}

/* guest 0x00434160 GameModeHandler (once per presented frame) */
__attribute__((weak)) void sa2v_lightdash_frame(void *state, void *memory) { (void)state; (void)memory; }
/* Chao World round shadows (Jast 2026-12-07 item 13: "shadows reappear and disappear as you move around the garden"). The game draws the round shadows
 * of Chao, fruit, seeds and toys into ONE shared mask (task [0x1A5D144], display 0x541370): the mask covers a square of 60 x 60 units whose centre is 30
 * units in front of the camera (work +4 = 30.0 receiver radius, +8 = 1.5 = half size at the near plane 500 with the eye 10000 above, +0x10 = 30.0 ahead), so
 * a shadow comes and goes when that square moves over it. This makes the square N percent as wide and moves its centre ahead by the same factor.
 * Same mask texture, same number of draws. run.cfg chao_shadow_area=N; 100 = the game's own, 0 = do not touch. */
__attribute__((weak)) volatile int sa2v_gxm_chao_full_mask = 0;
/* Jast 2026-12-22 item 13 (Chao ground shadows turning into spinning polygonal blobs): 250% area + 256x256 mask collapsed
 * each Chao's 3-unit shadow disc from 25.6 texels down to 5.1 texels (25x fewer texels!). Now Chao World keeps full 512x512
 * masks (sa2v_gxm_chao_full_mask), Karate/Race/Lobby/Kindergarten use stock 100% (25.6 texels), and Gardens default to 150%
 * (90x90 units, 17.1 texels = 11.1x more texels than before while still preventing garden pop-in). */
int sa2v_chao_shadow_area = 150;
void *sub_434160(void *state, uint32_t pc, void *memory) {
    if (!bst_inited) bst_init();
    if (pc == 0x00434160u) {
        collector_test_step(state, memory); hud_test_step(memory);
        sa2v_gxm_chao_full_mask = (*(const int16_t *)((const u8 *)memory + BST_CUR_LEVEL) == 90);
    }
    if (sa2v_glow_reload && pc == 0x00434160u) glow_step((u8 *)state, (u8 *)memory);
    sa2v_mods_frame(state, memory);
    if (pc == 0x00434160u) sa2v_cutsweep_frame(state, memory);   /* run.cfg cut_sweep (default off: returns at once); after mods_frame: the app log is set up */
    sa2v_lightdash_frame(state, memory);
    if (pc == 0x00434160u && sa2v_chao_shadow_area > 0) {
        u8 *const g = (u8 *)memory; uint32_t t, w, fn;
        memcpy(&t, g + 0x01A5D144u, 4);
        if (t && t < 0x10000000u) {
            memcpy(&w, g + t + 0x38u, 4); memcpy(&fn, g + t + 0x2Cu, 4);
            if (fn == 0x00541370u && w && w < 0x10000000u) {
                const uint32_t area = rd32(g + 0x0134046Cu);
                const int eff_pct = (area >= 1u && area <= 3u) ? sa2v_chao_shadow_area : 100;
                const float k = (float)eff_pct * 0.01f, r = 30.0f * k, h = 1.5f * k;
                memcpy(g + w + 4u, &r, 4); memcpy(g + w + 8u, &h, 4); memcpy(g + w + 0x10u, &r, 4);
            }
        }
    }
    if (sa2v_bootstage_unlock_all) bst_unlock((u8 *)memory);
    if (sa2v_bootstage_menu) bst_menu_step((u8 *)memory);
    /* Test route: enter a Chao destination through the game's normal fade/cleanup path after the lobby settles.
     * 10 is the Karate entrance chosen by AL_CaveMenuMaster. Disabled unless explicitly requested. */
    static unsigned chao_ready;
    if (sa2v_bootstage_chao_dest >= 0 && rd32((u8 *)memory + BST_GAME_MODE) == 5 &&
        *(u16u *)((u8 *)memory + BST_CUR_LEVEL) == 90 && rd32((u8 *)memory + 0x0134046Cu) == 7 &&
        rd32((u8 *)memory + 0x01DEA6C0u) && ++chao_ready == 180) {
        const uint32_t args[1] = { (uint32_t)sa2v_bootstage_chao_dest };
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "Chao destination %d via ChangeChaoStage", sa2v_bootstage_chao_dest);
#if !defined(__arm__)
        fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
        sa2v_bootstage_chao_dest = -1;
#if !defined(__arm__)
        if (getenv("SA2V_CHAO_RESEED")) {   /* HOST TEST (chao-fps P0): make the garden run repeatable: the CRT seed and the frame counters */
            gc_call1(state, 0x007A89C6u, 0xDEAD0CABu);
            wr32((u8 *)memory + 0x0174B03Cu, 0); wr32((u8 *)memory + 0x0174B038u, 0);
            fprintf(stderr, "BOOTSTAGE chao reseed: srand(0xDEAD0CAB), FrameCount 0\n");
        }
#endif
        gc_call(state, 0x0052B5B0u, NULL, 1, args);
    }
    static unsigned room_ready, room_tries;
    if (sa2v_bootstage_chao_room >= 0 && sa2v_bootstage_chao_dest < 0 && rd32((u8 *)memory + BST_GAME_MODE) == 5 &&
        rd32((u8 *)memory + 0x0134046Cu) == 6 && rd32((u8 *)memory + 0x01DEA6C0u) && ++room_ready % 360u == 240u) {   /* outside, the first change only goes to the hall (Vita run bm1): ask again until the room is reached */
        const uint32_t now = rd32((u8 *)memory + 0x01AED230u);
        snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "chao_room %d: room now %u, flags %x%s", sa2v_bootstage_chao_room, now, rd32((u8 *)memory + 0x01AED22Cu),
                 room_tries && now == (uint32_t)sa2v_bootstage_chao_room ? " REACHED" : "");
        if (sa2v_glowtest_log) sa2v_glowtest_log(sa2v_bootstage_msg);
        if ((room_tries && now == (uint32_t)sa2v_bootstage_chao_room) || room_tries >= 5u) sa2v_bootstage_chao_room = -1;
        else {
            const gc_regs rr = { GC_SET_ECX | GC_SET_EDX, 0, (uint32_t)sa2v_bootstage_chao_room, 0, 0, 0, 0 };
            gc_call(state, 0x0054E7C0u, &rr, 0, NULL); room_tries++;
        }
    }
    {   /* chao_press: arm once Chao World has settled (no pending destination, level 90, a Chao area, the player, the area unchanged for 240 frames) */
        static int pa = -1; static unsigned stable;
        const uint32_t area = rd32((u8 *)memory + 0x0134046Cu);
        if (sa2v_bootstage_chao_press[0] && !bst_room_frame && sa2v_bootstage_chao_dest < 0 && rd32((u8 *)memory + BST_GAME_MODE) == 5 &&
            *(u16u *)((u8 *)memory + BST_CUR_LEVEL) == 90 && area >= 1 && area <= 10 && rd32((u8 *)memory + 0x01DEA6C0u)) {
            if ((int)area != pa) { pa = (int)area; stable = 0; }
            if (++stable == 240u) {
                bst_room_frame = 1;
                snprintf(sa2v_bootstage_msg, sizeof sa2v_bootstage_msg, "chao_press armed in area %u: first press in 300 frames", area);
#if !defined(__arm__)
                fprintf(stderr, "BOOTSTAGE %s\n", sa2v_bootstage_msg);
#endif
            }
        }
        if (bst_room_frame && sa2v_bootstage_chao_press[0]) {
            const unsigned f = bst_room_frame++;
            bst_room_buttons = 0;
            if (f >= 300u && (f - 300u) % 60u < 6u) {
                unsigned k = (f - 300u) / 60u; const char *q = sa2v_bootstage_chao_press;
                while (k && q) { q = strchr(q, ','); if (q) q++; k--; }
                if (q) bst_room_buttons = (uint16_t)strtoul(q, NULL, 0);
                else { sa2v_bootstage_chao_press[0] = 0; bst_room_buttons = 0; }
            }
        } else bst_room_buttons = 0;
    }
#if !defined(__arm__)
    {   /* HOST TEST (2026-11-16, tester: "silent exit when I reload the save after a Game Over"): SA2V_GAMEOVER_AT=N loses the last life N stage frames after the player exists:
         * lives = 1 and the player dropped far below the stage: the game's own death -> Game Over flow */
        static int go_at = -2; static unsigned go_frames; static int go_done;
        if (go_at == -2) { const char *e = getenv("SA2V_GAMEOVER_AT"); go_at = e ? atoi(e) : -1; }
        u8 *g = (u8 *)memory; const uint32_t co2 = rd32(g + 0x01DE9600u), co1 = rd32(g + 0x01DEA6C0u);
        if (go_at >= 0 && go_done && go_frames == (unsigned)go_at + 600u && co2 && co1) {   /* the restarted life (0 left): drop again = the Game Over */
            const float below = -30000.0f; memcpy(g + co1 + 0x18, &below, 4);
            fprintf(stderr, "BOOTSTAGE gameover test: second drop with lives %u\n", (unsigned)gc_rd16(g + 0x0174B024u));
        }
        if (go_at >= 0 && go_done && ++go_frames % 60u == 0u && go_frames < (unsigned)go_at + 1500u)
            fprintf(stderr, "BOOTSTAGE gameover trace +%u: mode %u gamestate %d lives %u co2 %08x level %d\n", go_frames - (unsigned)go_at, rd32(g + BST_GAME_MODE),
                    (int)(int16_t)gc_rd16(g + 0x01934BE0u), (unsigned)gc_rd16(g + 0x0174B024u), co2, (int)(int16_t)gc_rd16(g + BST_CUR_LEVEL));
        if (go_at >= 0 && !go_done && rd32(g + BST_GAME_MODE) == 5 && co2 && co1 && ++go_frames == (unsigned)go_at) {
            go_done = 1;
            gc_wr16(g + 0x0174B024u, 1); gc_wr16(g + 0x0174B026u, 1);
            { const float below = -30000.0f; memcpy(g + co1 + 0x18, &below, 4); }   /* CharObj1 +0x14 position x,y,z: y far below the stage = the death plane */
            fprintf(stderr, "BOOTSTAGE gameover test: last life: player dropped at stage frame %u (lives %u)\n", go_frames, (unsigned)gc_rd16(g + 0x0174B024u));
        }
    }
#endif
#if !defined(__arm__)
    static int mtrace = -1; if (mtrace < 0) mtrace = getenv("SA2V_MENU_TRACE") != NULL;
    if (mtrace) {
        static uint32_t lm = ~0u, lme = ~0u, ls = ~0u; static unsigned fr; fr++;
        const u8 *g = (const u8 *)memory;
        const uint32_t m = rd32(g + BST_GAME_MODE), me = rd32(g + BST_MENU), su = rd32(g + BST_SUBMENU);
        if (m != lm || me != lme || su != ls) fprintf(stderr, "MENUTRACE frame %u GameMode %u menu %u submenu %u\n", fr, m, me, su);
        lm = m; lme = me; ls = su;
    }
#endif
#if !defined(__arm__)
    static int trace = -1; if (trace < 0) trace = getenv("SA2V_BOOT_TRACE") != NULL;
    if (trace && pc == 0x00434160u) {   /* host research: every GameMode change made by the handler */
        u8 *g = (u8 *)memory; const uint32_t b = rd32(g + BST_GAME_MODE);
        void *r = sa2v_bootstage_level >= 0 && sa2v_bootstage_state == 0 ? NULL : bst_434160(state, pc, memory);
        if (!r) {
            r = bst_434160(state, pc, memory);
            if (b == MODE_TITLE_LOAD && rd32(g + BST_GAME_MODE) == MODE_INTRO_MOVIE) bst_start((u8 *)state, g);
        }
        const uint32_t a = rd32(g + BST_GAME_MODE);
        static unsigned n; n++;
        if (a != b) fprintf(stderr, "BOOTSTAGE trace call %u: GameMode %u -> %u (level %u char %u mission %u)\n", n, b, a,
                            *(u16u *)(g + BST_CUR_LEVEL), rd32(g + BST_CUR_CHAR), g[BST_MISSION]);
        return r;
    }
#endif
    if (sa2v_bootstage_reseed && sa2v_bootstage_level >= 0 && sa2v_bootstage_state == 1 && !sa2v_bootstage_reseeded &&
        rd32((u8 *)memory + BST_GAME_MODE) == 5u) {
        sa2v_bootstage_reseeded = rd32((u8 *)memory + 0x0174B03Cu) + 1u;
        gc_call1(state, 0x007A89C6u, 0xDEAD0CABu);
#if !defined(__arm__)
        fprintf(stderr, "BOOTSTAGE boot_reseed: srand(0xDEAD0CAB) at FrameCount %u\n", sa2v_bootstage_reseeded - 1u);
#endif
    }
    if (sa2v_bootstage_level < 0 || sa2v_bootstage_state != 0 || pc != 0x00434160u) return bst_run_handler(state, pc, memory);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t before = rd32(g + BST_GAME_MODE);
    void *r = bst_434160(state, pc, memory);
    if (before == MODE_TITLE_LOAD && rd32(g + BST_GAME_MODE) == MODE_INTRO_MOVIE) bst_start(s, g);
    return r;
}

/* `ret` with the success status in EAX */
static void *bst_skip(void *state, void *memory, uint32_t eax) {
    u8 *s = (u8 *)state;
    wr32(s + N_EAX, eax);
    wr32(s + N_ESP, rd32(s + N_ESP) + 4u);
    sa2v_bootstage_saves_skipped++;
    return memory;
}

/* guest 0x004436A0 ProbablySavesSaveFile: skipped (EAX = 1, saved) in a boot_stage run */
void *sub_4436a0(void *state, uint32_t pc, void *memory) {
    if (!bst_inited) bst_init();
    if (sa2v_bootstage_level < 0 && !sa2v_bootstage_unlock_all && sa2v_bootstage_story < 0) {
        return bst_4436a0(state, pc, memory);
    }
    return bst_skip(state, memory, 1u);
}

/* guest 0x00426760 WriteSaveFileThing: skipped (EAX = 0, written) in a boot_stage run */
void *sub_426760(void *state, uint32_t pc, void *memory) {
    if (!bst_inited) bst_init();
    if (sa2v_bootstage_level < 0 && !sa2v_bootstage_unlock_all && sa2v_bootstage_story < 0) return bst_426760(state, pc, memory);
    return bst_skip(state, memory, 0u);
}
