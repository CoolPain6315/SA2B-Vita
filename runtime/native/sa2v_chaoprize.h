/* sa2v_chaoprize.h: Chao Race / Karate prizes and Chaos Drive Power (docs/features/CHAO_PRIZES.md).
 * Core logic only, plain C99, no game hooks (those come later in sa2v_chaoprize_game.c). `mem` is the guest address
 * space (VA v = mem + v), as in the other native modules. Numbers come from sa2v_chaoprize_table.h, generated from
 * tools/chao_rewards/rewards.py. Two colour numberings: the PRIZE index (drives[] and the pending counters) is
 * 0 yellow/Swim, 1 purple/Fly, 2 green/Run, 3 red/Power; the GAME colour (item id - 0x15, VERIFIED from the stat rows
 * 21-24 at 0x8A6240, docs/features/CHAO_PRIZES_RE.md) is 0 yellow/Swim, 1 green/Run, 2 red/Power, 3 purple/Fly. */
#ifndef SA2V_CHAOPRIZE_H
#define SA2V_CHAOPRIZE_H
#include <stdint.h>
#include "sa2v_chaoprize_table.h"

#define SA2V_GUEST_TOTAL_RINGS 0x0174B05Cu   /* int32 TotalRings (the Black Market's rings) */
#define SA2V_RINGS_MAX 9999999

typedef struct { uint8_t drives[4]; uint32_t rings; } sa2v_prize_t;

/* Prize for a race (category SA2V_PRIZE_CAT_*, course index in rewards.py order, level 1..n or 0): 1 found, 0 unknown. */
int  sa2v_chaoprize_lookup(int category, int course, int level, sa2v_prize_t *out);
/* Prize for a karate tournament 0..3 (Beginner, Standard, Expert, Super). */
int  sa2v_chaoprize_karate(int tournament, sa2v_prize_t *out);
/* Consolation prize: a third of the drives (at least 1; the biggest counts first, ties Run, Swim, Fly, Power) and a third
 * of the rings rounded down to a multiple of 10. */
void sa2v_chaoprize_consolation(const sa2v_prize_t *win, sa2v_prize_t *out);

/* Add rings to TotalRings, clamped to 0..SA2V_RINGS_MAX. Returns the new total. */
int32_t sa2v_chaoprize_add_rings(uint8_t *mem, int32_t n);

/* Drives waiting to be given to the player (capped at SA2V_PRIZE_PENDING_CAP = 10, FIFO drop-oldest like SA2's stage carry list):
 * they are flushed into the game's carried-items inventory later. */
#define SA2V_PRIZE_PENDING_CAP 10u
void     sa2v_chaoprize_pending_add(int colour, unsigned n);
unsigned sa2v_chaoprize_pending_get(int colour);
void     sa2v_chaoprize_pending_add_prize(const sa2v_prize_t *p);
void     sa2v_chaoprize_pending_clear(void);
/* Move pending drives into the carried-items list (block k=0, constants below), up to its capacity of 10; overflow stays pending.
 * Returns how many it wrote. Pending drives written earlier that a reset wiped come back to pending first. */
unsigned sa2v_chaoprize_flush_pending_to_inventory(uint8_t *mem);
/* the same into an explicit carried block (the guest address 0x487260(ecx = 0) returns: the player's group), up to max_n drives */
unsigned sa2v_chaoprize_flush_to_max(uint8_t *mem, uint32_t block, unsigned max_n);
unsigned sa2v_chaoprize_flush_to(uint8_t *mem, uint32_t block);
/* Free category-2 (animal + Chaos Drive) persistent save slots in the active Chao Garden (0..10, exact match to sub_52F9E0(2)). */
unsigned sa2v_chaoprize_garden_free_slots(const uint8_t *mem);
void     sa2v_chaoprize_carried(const uint8_t *mem, uint32_t block, unsigned out[4]);   /* pending + listed drives by PRIZE index */
unsigned sa2v_chaoprize_listed_total(void);   /* drives we wrote into the list and have not seen flown out */
void     sa2v_chaoprize_listed_clear(void);   /* the garden took the list, or the drives were spawned directly */

/* Chaos Drive Power: the four Chaos Drive rows (rows 21-24 of the stat table at 0x8A6240) scaled by 1 (normal), 2 or 3.
 * Always computed from the original bytes, so Normal restores them. Returns 1 applied/restored, 0 nothing to do (already
 * in that state), -1 the rows are not the expected bytes (left alone). */
#define SA2V_DRIVE_TABLE_ROW21 (0x008A6240u + 21u * 20u)
extern int sa2v_chaoprize_drive_strong;   /* 1: base values of the Chao World Extended "Stronger Chaos Drives" code (set by the game hook) */
int  sa2v_chaoprize_drive_power(uint8_t *mem, int power);   /* power: 0 normal, 1 x2, 2 x3 */

/* prize index <-> game colour (item id 0x15 + colour) */
int sa2v_chaoprize_game_colour(int prize_idx);   /* 0->0, 1->3, 2->1, 3->2; -1 if out of range */
int sa2v_chaoprize_prize_idx(int game_colour);

/* ---- carried items (stage -> garden): block k=0 at 0x1946EC8, entries {int32 id, int32 timer} at +0x50, count at +0xA0, capacity 10 */
#define SA2V_CARRY_BASE0   0x01946EC8u
#define SA2V_CARRY_LIST    0x50u
#define SA2V_CARRY_COUNT   0xA0u
#define SA2V_CARRY_CAP     10
#define SA2V_DRIVE_ID0     0x15
#define SA2V_DRIVE_TIMER   0x1E
#define SA2V_GUEST_AREA    0x0134046Cu   /* current area id: 1, 2, 3 = the Chao gardens */
enum { SA2V_PRIZE_PLAN_NONE = 0, SA2V_PRIZE_PLAN_LIST, SA2V_PRIZE_PLAN_SPAWN };
/* What to do with pending drives this frame: in a garden spawn them one by one; in a stage (game mode 5) wait; anywhere
 * else top up the carried list, which the garden entry (0x52B3B0) then flies out. */
int  sa2v_chaoprize_plan(int area, int game_mode);
/* After a frame hook found the carried list short (a stage start reset it): the drives we put there come back to pending. */
unsigned sa2v_chaoprize_pending_total(void);
/* Take one pending drive for a direct spawn: returns its GAME colour, or -1 when none are pending. */
int  sa2v_chaoprize_take_one(void);

/* ---- Lucky Chaos Drives: 25% roll (native xorshift) */
void sa2v_chaoprize_seed(uint32_t seed);
int  sa2v_chaoprize_lucky_roll(void);

/* ---- Magnetic Chaos Drives: move pos (x,y,z floats) toward target by 10% of the distance when within the radius (150), snapping
 * when close (< 8). Returns 1 if it moved. */
#define SA2V_MAGNET_RADIUS 150.0f
int  sa2v_chaoprize_magnet_step(float pos[3], const float target[3]);
/* the player's position for the magnet: MainCharObj1[0] (0x1DEA6C0) is the CharObj1 itself, position at +0x14 (never through +0x34); 0 = no player / bad pointer */
int  sa2v_chaoprize_player_pos(const uint8_t *g, float out[3]);

/* ---- awards (host-testable; the game side reads the guest globals and passes them in) ----
 * flags: bit0 prizes on for this event, bit1 prizes when losing. A prize is added to the pending drives and TotalRings. */
#define SA2V_PRIZE_F_ON   1
#define SA2V_PRIZE_F_LOSE 2
/* the last prize given by an award (race, karate champion / lost round, karate round), for the results popup */
typedef struct { sa2v_prize_t prize; int won; unsigned serial; } sa2v_chaoprize_last_t;
extern sa2v_chaoprize_last_t sa2v_chaoprize_last;
extern void (*sa2v_chaoprize_log)(const char *line);   /* one line per award; set by sa2v_mods_init */
/* Race globals (0x1A0FBD3 / 4 / 5 bytes) -> table entry: category 0 Beginner (course 0..3, level 0..2), 1 Jewel (course 4..9, level 0..4),
 * 2 Challenge (level = race 0..11), 3 Hero, 4 Dark (level = race 0..3), 5 party = no prize. Returns 1 and fills the table key. */
int  sa2v_chaoprize_map_race(int cat, int course, int level, int *tcat, int *tcourse, int *tlevel);
/* A race ended: place 0 = the player's Chao won. Returns 1 when something was awarded (win prize, or the consolation prize
 * when flags has LOSE). The log line (also passed to sa2v_chaoprize_log) is copied to `line` if non-NULL. */
int  sa2v_chaoprize_award_race(uint8_t *mem, int flags, int cat, int course, int level, int place, char *line, unsigned cap);
/* Karate: a round won pays SA2V_KARATE_ROUND_RINGS; a tournament won (state 14) pays the tournament prize; a round lost
 * pays the consolation prize once (the game side latches). kind: 0 round won, 1 tournament won, 2 round lost. */
int  sa2v_chaoprize_award_karate(uint8_t *mem, int flags, int kind, int tournament, char *line, unsigned cap);

#endif
