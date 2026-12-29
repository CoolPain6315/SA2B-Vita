/* sa2v_chaoprize.c: see sa2v_chaoprize.h. */
#include "sa2v_chaoprize.h"
#include <string.h>
#include <stdio.h>

static const uint8_t TIE[4] = { 2, 0, 1, 3 };   /* tie order of the consolation rule: Run, Swim, Fly, Power */

int sa2v_chaoprize_lookup(int category, int course, int level, sa2v_prize_t *out) {
    for (int i = 0; i < SA2V_RACE_PRIZE_COUNT; i++) {
        const sa2v_race_prize_t *e = &sa2v_race_prizes[i];
        if (e->category == category && e->course == course && e->level == level) {
            memcpy(out->drives, e->drives, 4); out->rings = e->rings; return 1;
        }
    }
    return 0;
}
int sa2v_chaoprize_karate(int tournament, sa2v_prize_t *out) {
    for (int i = 0; i < SA2V_KARATE_PRIZE_COUNT; i++) {
        if (sa2v_karate_prizes[i].tournament == tournament) {
            memcpy(out->drives, sa2v_karate_prizes[i].drives, 4); out->rings = sa2v_karate_prizes[i].rings; return 1;
        }
    }
    return 0;
}
void sa2v_chaoprize_consolation(const sa2v_prize_t *win, sa2v_prize_t *out) {
    unsigned tot = 0;
    for (int i = 0; i < 4; i++) tot += win->drives[i];
    unsigned keep = tot / 3; if (keep < 1) keep = 1;
    sa2v_prize_t r; memset(&r, 0, sizeof r);
    unsigned used = 0; uint8_t taken[4] = { 0, 0, 0, 0 };
    while (used < keep) {   /* biggest remaining count first, ties by TIE order */
        int best = -1;
        for (int t = 0; t < 4; t++) { const int k = TIE[t]; if (!taken[k] && win->drives[k] && (best < 0 || win->drives[k] > win->drives[best])) best = k; }
        if (best < 0) break;
        taken[best] = 1;
        unsigned n = win->drives[best]; if (n > keep - used) n = keep - used;
        r.drives[best] = (uint8_t)n; used += n;
    }
    r.rings = (win->rings / 3) / 10 * 10;
    *out = r;
}

int32_t sa2v_chaoprize_add_rings(uint8_t *mem, int32_t n) {
    int32_t cur; memcpy(&cur, mem + SA2V_GUEST_TOTAL_RINGS, 4);
    int64_t v = (int64_t)cur + n;
    if (v > SA2V_RINGS_MAX) v = SA2V_RINGS_MAX;
    if (v < 0) v = 0;
    cur = (int32_t)v; memcpy(mem + SA2V_GUEST_TOTAL_RINGS, &cur, 4);
    return cur;
}

/* Bounded 10-slot FIFO pending queue (matching SA2's 10-slot carried list & garden category-2 save limit).
 * When full, newest drives evict the oldest (exact match to SA2's 0x4872F0 stage pickup ring). */
static uint8_t  g_q[SA2V_PRIZE_PENDING_CAP];
static unsigned g_qn;
void sa2v_chaoprize_pending_clear(void) { g_qn = 0; }
void sa2v_chaoprize_pending_add(int c, unsigned n) {
    if (c < 0 || c >= 4 || !n) return;
    if (n > SA2V_PRIZE_PENDING_CAP) n = SA2V_PRIZE_PENDING_CAP;
    while (n--) {
        if (g_qn >= SA2V_PRIZE_PENDING_CAP) {
            memmove(g_q, g_q + 1, SA2V_PRIZE_PENDING_CAP - 1u);
            g_qn = SA2V_PRIZE_PENDING_CAP - 1u;
        }
        g_q[g_qn++] = (uint8_t)c;
    }
}
unsigned sa2v_chaoprize_pending_get(int c) {
    if (c < 0 || c >= 4) return 0;
    unsigned k = 0;
    for (unsigned i = 0; i < g_qn; i++) if (g_q[i] == (uint8_t)c) k++;
    return k;
}
void sa2v_chaoprize_pending_add_prize(const sa2v_prize_t *p) {
    for (int i = 0; i < 4; i++) sa2v_chaoprize_pending_add(i, p->drives[i]);
}
int sa2v_chaoprize_game_colour(int i) { static const int8_t m[4] = { 0, 3, 1, 2 }; return i >= 0 && i < 4 ? m[i] : -1; }
int sa2v_chaoprize_prize_idx(int c)   { static const int8_t m[4] = { 0, 2, 3, 1 }; return c >= 0 && c < 4 ? m[c] : -1; }
unsigned sa2v_chaoprize_pending_total(void) { return g_qn; }
int sa2v_chaoprize_take_one(void) {
    if (!g_qn) return -1;
    const int c = (int)g_q[0];
    g_qn--;
    if (g_qn) memmove(g_q, g_q + 1, g_qn);
    return sa2v_chaoprize_game_colour(c);
}
int sa2v_chaoprize_plan(int area, int game_mode) {
    if (area >= 1 && area <= 3) return SA2V_PRIZE_PLAN_SPAWN;
    return game_mode == 5 ? SA2V_PRIZE_PLAN_NONE : SA2V_PRIZE_PLAN_LIST;
}

/* The drives we wrote into the list and have not seen flown out: if the count later falls below what we left (a stage start
 * reset it, 0x4872CE / 0x5191D1 / 0x689D89), they go back to pending so the next flush writes them again. */
static unsigned g_listed[4], g_expect;
unsigned sa2v_chaoprize_garden_free_slots(const uint8_t *mem) {
    /* Exact match to SA2's sub_52F9E0(ecx=2): persistent Chao World item save table at 0x019F6460 + 0xCA6C*(slot==1) + 0x6B8,
     * 10 slots of stride 0x14 (int16 id at +0 == -1 means empty). */
    uint32_t slot_id = 0; memcpy(&slot_id, mem + 0x0173D06Cu, 4);
    const uint32_t base = 0x019F6460u + (slot_id == 1u ? 0xCA6Cu : 0u) + 0x6B8u;
    unsigned free_n = 0;
    for (unsigned i = 0; i < SA2V_CARRY_CAP; i++) {
        int16_t id = 0; memcpy(&id, mem + base + 0x14u * i, 2);
        if (id == -1) free_n++;
    }
    return free_n;
}
unsigned sa2v_chaoprize_flush_to_max(uint8_t *mem, uint32_t block, unsigned max_n) {
    uint8_t *base = mem + block;
    int32_t count; memcpy(&count, base + SA2V_CARRY_COUNT, 4);
    unsigned listed = g_listed[0] + g_listed[1] + g_listed[2] + g_listed[3];
    if (listed && (count < 0 || (unsigned)count < g_expect)) {
        for (int i = 0; i < 4; i++) { sa2v_chaoprize_pending_add(i, g_listed[i]); g_listed[i] = 0; }
    }
    if (count < 0 || count > SA2V_CARRY_CAP || !max_n) return 0;   /* not a sane list or no room: leave it */
    unsigned moved = 0;
    while (g_qn && count < SA2V_CARRY_CAP && moved < max_n) {
        const int c = (int)g_q[0];
        g_qn--;
        if (g_qn) memmove(g_q, g_q + 1, g_qn);
        int32_t e[2] = { SA2V_DRIVE_ID0 + sa2v_chaoprize_game_colour(c), SA2V_DRIVE_TIMER };
        memcpy(base + SA2V_CARRY_LIST + 8u * (unsigned)count, e, 8);
        memset(base + 0xACu, 0, 4);   /* the stock appender 0x4862F0 also stores the float constant [0x8AF004] (0.0) at +0xAC on every append */
        count++; g_listed[c]++; moved++;
    }
    memcpy(base + SA2V_CARRY_COUNT, &count, 4);
    g_expect = (unsigned)count;
    return moved;
}
unsigned sa2v_chaoprize_flush_to(uint8_t *mem, uint32_t block) { return sa2v_chaoprize_flush_to_max(mem, block, SA2V_CARRY_CAP); }
unsigned sa2v_chaoprize_flush_pending_to_inventory(uint8_t *mem) { return sa2v_chaoprize_flush_to(mem, SA2V_CARRY_BASE0); }
/* drives carried right now: the list entries of `block` with ids 0x15..0x18 plus the pending ones, by PRIZE index */
void sa2v_chaoprize_carried(const uint8_t *mem, uint32_t block, unsigned out[4]) {
    for (int i = 0; i < 4; i++) out[i] = sa2v_chaoprize_pending_get(i);
    int32_t count; memcpy(&count, mem + block + SA2V_CARRY_COUNT, 4);
    if (count < 0 || count > SA2V_CARRY_CAP) return;
    for (int n = 0; n < count; n++) {
        int32_t id; memcpy(&id, mem + block + SA2V_CARRY_LIST + 8u * (unsigned)n, 4);
        if (id >= SA2V_DRIVE_ID0 && id < SA2V_DRIVE_ID0 + 4) out[sa2v_chaoprize_prize_idx(id - SA2V_DRIVE_ID0)]++;
    }
}
unsigned sa2v_chaoprize_listed_total(void) { return g_listed[0] + g_listed[1] + g_listed[2] + g_listed[3]; }
/* the garden took the list (or we spawn directly): forget what we listed */
void sa2v_chaoprize_listed_clear(void) { memset(g_listed, 0, sizeof g_listed); g_expect = 0; }

static uint32_t g_rng = 0x2545F491u;
void sa2v_chaoprize_seed(uint32_t seed) { g_rng = seed ? seed : 0x2545F491u; }
int  sa2v_chaoprize_lucky_roll(void) {
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5;
    return (g_rng >> 8) % 100u < 25u;
}

int sa2v_chaoprize_player_pos(const uint8_t *g, float out[3]) {
    uint32_t obj; memcpy(&obj, g + 0x01DEA6C0u, 4);
    if (!obj || obj >= 0x10000000u - 0x20u) return 0;
    memcpy(out, g + obj + 0x14, 12);
    return 1;
}
int sa2v_chaoprize_magnet_step(float pos[3], const float target[3]) {
    const float dx = target[0] - pos[0], dy = target[1] - pos[1], dz = target[2] - pos[2];
    const float d2 = dx * dx + dy * dy + dz * dz;
    if (d2 > SA2V_MAGNET_RADIUS * SA2V_MAGNET_RADIUS || d2 == 0.0f) return 0;
    if (d2 < 64.0f) { pos[0] = target[0]; pos[1] = target[1]; pos[2] = target[2]; return 1; }
    pos[0] += dx * 0.1f; pos[1] += dy * 0.1f; pos[2] += dz * 0.1f;
    return 1;
}

/* Chaos Drive Power. Original bytes of rows 21-24 of the stat table (sha256 of the whole 1000 bytes is
 * 76814b32...1725 in the unpacked exe; these four rows were read from it). Values at int16 index 2..9 of each row scale. */
static const int16_t DRIVE_ROWS[4][10] = {
    { 1, 0, 24, 0, 0, 0, 0, 40, 20, 0 }, { 1, 0, 0, 0, 24, 0, 0, 40, 20, 0 },
    { 1, 0, 0, 0, 0, 24, 0, 40, 20, 0 }, { 1, 0, 0, 24, 0, 0, 0, 40, 20, 0 } };
#define DRIVE_CAP 100   /* a call adds the value whole to a byte of at most 99; one level-up brings 199 back (chao-stat-x5.c) */
/* Stronger Chaos Drives (CWE cwe_patch.cpp "EasyStrongerChaosDrive"): the stat value 72, and 20 at int16 index 7 */
static const int16_t DRIVE_ROWS_STRONG[4][10] = {
    { 1, 0, 72, 0, 0, 0, 0, 20, 20, 0 }, { 1, 0, 0, 0, 72, 0, 0, 20, 20, 0 },
    { 1, 0, 0, 0, 0, 72, 0, 20, 20, 0 }, { 1, 0, 0, 72, 0, 0, 0, 20, 20, 0 } };
int sa2v_chaoprize_drive_strong;
static int g_power_applied, g_strong_applied;   /* last state we wrote; the original bytes are the constants above */
static int g_touched;

static void rows_bytes(int strong, int factor, uint8_t out[80]) {
    for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) {
        int32_t x = strong ? DRIVE_ROWS_STRONG[r][c] : DRIVE_ROWS[r][c];
        if (c >= 2) { x *= factor; if (x > DRIVE_CAP) x = DRIVE_CAP; }
        out[r * 20 + c * 2] = (uint8_t)x; out[r * 20 + c * 2 + 1] = (uint8_t)((uint32_t)x >> 8);
    }
}
int sa2v_chaoprize_drive_power(uint8_t *mem, int power) {
    if (power < 0) power = 0; if (power > 2) power = 2;
    const int strong = sa2v_chaoprize_drive_strong != 0;
    uint8_t orig[80], cur[80], want[80];
    rows_bytes(0, 1, orig);
    memcpy(cur, mem + SA2V_DRIVE_TABLE_ROW21, 80);
    if (!g_touched && power == 0 && !strong) return 0;   /* off = untouched */
    if (memcmp(cur, orig, 80) != 0) {
        uint8_t last[80]; rows_bytes(g_strong_applied, g_power_applied + 1, last);
        if (!g_touched || memcmp(cur, last, 80) != 0) return -1;   /* someone else's bytes: leave alone */
    }
    if (g_touched && power == g_power_applied && strong == g_strong_applied) return 0;
    rows_bytes(strong, power + 1, want);
    memcpy(mem + SA2V_DRIVE_TABLE_ROW21, want, 80);
    g_touched = 1; g_power_applied = power; g_strong_applied = strong;
    return 1;
}

/* ---- awards ---- */
void (*sa2v_chaoprize_log)(const char *line);
int sa2v_chaoprize_map_race(int cat, int course, int level, int *tc, int *tco, int *tl) {
    switch (cat) {
    case 0: if (course < 0 || course > 3 || level < 0 || level > 2) return 0; *tc = SA2V_PRIZE_CAT_BEGINNER; *tco = course; *tl = level + 1; return 1;
    case 1: if (course < 4 || course > 9 || level < 0 || level > 4) return 0; *tc = SA2V_PRIZE_CAT_JEWEL; *tco = course - 4; *tl = level + 1; return 1;
    case 2: if (level < 0 || level > 11) return 0; *tc = SA2V_PRIZE_CAT_CHALLENGE; *tco = level; *tl = 0; return 1;
    case 3: if (level < 0 || level > 3) return 0; *tc = SA2V_PRIZE_CAT_HERO; *tco = level; *tl = 0; return 1;
    case 4: if (level < 0 || level > 3) return 0; *tc = SA2V_PRIZE_CAT_DARK; *tco = level; *tl = 0; return 1;
    }
    return 0;
}
sa2v_chaoprize_last_t sa2v_chaoprize_last;
static void give(uint8_t *mem, const sa2v_prize_t *p) {
    sa2v_chaoprize_last.prize = *p; sa2v_chaoprize_last.serial++;
    sa2v_chaoprize_pending_add_prize(p);
    if (p->rings) sa2v_chaoprize_add_rings(mem, (int32_t)p->rings);
}
static void fmt(char *line, unsigned cap, const char *what, const sa2v_prize_t *p) {
    char buf[200];
    snprintf(buf, sizeof buf, "CHAOPRIZE %s -> Y%u P%u G%u R%u +%u", what, p->drives[0], p->drives[1], p->drives[2], p->drives[3], p->rings);
    if (line && cap) snprintf(line, cap, "%s", buf);
    if (sa2v_chaoprize_log) sa2v_chaoprize_log(buf);
}
int sa2v_chaoprize_award_race(uint8_t *mem, int flags, int cat, int course, int level, int place, char *line, unsigned cap) {
    char what[100];
    if (!(flags & SA2V_PRIZE_F_ON)) return 0;
    int tc, tco, tl; sa2v_prize_t w, p;
    if (!sa2v_chaoprize_map_race(cat, course, level, &tc, &tco, &tl) || !sa2v_chaoprize_lookup(tc, tco, tl, &w)) return 0;
    if (place == 0) p = w;
    else if (flags & SA2V_PRIZE_F_LOSE) sa2v_chaoprize_consolation(&w, &p);
    else return 0;
    give(mem, &p); sa2v_chaoprize_last.won = place == 0;
    snprintf(what, sizeof what, "race cat=%d course=%d level=%d place=%d", cat, course, level, place);
    fmt(line, cap, what, &p);
    return 1;
}
int sa2v_chaoprize_award_karate(uint8_t *mem, int flags, int kind, int tournament, char *line, unsigned cap) {
    char what[100]; sa2v_prize_t w, p; memset(&p, 0, sizeof p);
    if (!(flags & SA2V_PRIZE_F_ON)) return 0;
    if (kind == 0) { p.rings = SA2V_KARATE_ROUND_RINGS; }
    else if (!sa2v_chaoprize_karate(tournament, &w)) return 0;
    else if (kind == 1) p = w;
    else if (kind == 2 && (flags & SA2V_PRIZE_F_LOSE)) sa2v_chaoprize_consolation(&w, &p);
    else return 0;
    give(mem, &p); sa2v_chaoprize_last.won = kind != 2;
    snprintf(what, sizeof what, "karate %s tour=%d", kind == 0 ? "round" : kind == 1 ? "champion" : "lost", tournament);
    fmt(line, cap, what, &p);
    return 1;
}
