/* sa2v_landcull.h: snapshot twin of the land table display's per-entry visibility decision (CE60 step 5, day 1 prototype, 2026-12-04;
 * docs/CE60_BRIEF.md). NOT linked into the game yet: only the host difftest tools/landcull/ builds it.
 *
 * The game's loop is body_492970 in sa2v_native_ninja2.c (guest 0x492970 with its tails 0x493E80 = "kind 0", the 0x20-byte COL entries of
 * the land table, and 0x4941C0 = "kind 1", the 0x54-byte entries at [0x1A5A3E4]). Per entry it does: flag bit 31, the block mask, the
 * frustum cull 0x4926D0 (njCalcPoint 0x426CC0 of the centre with the matrix-stack top, then the sphere against the view volume), and,
 * unless flag 0x800000 is set, the depth test against the table's draw distance [table + 0xC].
 *
 * sa2v_lc_classify / sa2v_lc_visible repeat that decision from a SNAPSHOT (sa2v_lc_snap) and a plain entry record (sa2v_lc_entry): they
 * never touch guest memory, so they may run on another thread. Same float operations, order and precision as the native the Vita runs
 * today (lfd_426cc0 of sa2v_leafdirect.h, cull_4926d0 at p24 = 1 / 0, the R() roundings of the depth test); the x87w lean twin of the
 * cull is exact by redo, so it equals the p24 = 1 body transcribed here. Compile with -ffp-contract=off like the other natives. */
#ifndef SA2V_LANDCULL_H
#define SA2V_LANDCULL_H
#include <stdint.h>

enum {   /* sa2v_lc_classify results, in the order the game tests them */
    SA2V_LC_SKIP_FLAG = 0,   /* flags bit 31 clear: the entry is not drawn */
    SA2V_LC_SKIP_MASK = 1,   /* the entry's block mask is non-zero and shares no bit with the pass mask */
    SA2V_LC_CULL_FRUSTUM = 2,/* 0x4926D0 returned non-zero */
    SA2V_LC_CULL_DEPTH = 3,  /* beyond the table's draw distance (entries without flag 0x800000 only) */
    SA2V_LC_VISIBLE = 4
};

typedef struct sa2v_lc_snap {
    float m[12];          /* matrix-stack top (3x4, [[0x1A557FC]]) when the loop starts */
    float sx, sy;         /* [0x2670300], [0x2670304]: the side-plane scales */
    float c560, c564;     /* [0x2670560], [0x2670564]: the two depth limits of the cull */
    float c568, c56c, c570, c574;   /* [0x2670568..0x2670574]: the four side-plane slopes */
    float dist;           /* [table + 0xC]: the table's draw distance */
    uint32_t mask;        /* the pass's block mask: [0x1DD92A0] ? [0x174B06C] : [0x174B068] */
    uint32_t mode;        /* [0x1AF1960], the land shader mode word (not a visibility input; carried for the draw side) */
    uint32_t table;       /* guest address of the land table */
    uint32_t base;        /* kind 0: [table + 0x10] (first COL entry); kind 1: [0x1A5A3E4] */
    int32_t count;        /* (int16)[table] */
    uint8_t kind;         /* 0 = 0x493E80 path (0x20-byte COL entries), 1 = 0x4941C0 path (0x54-byte entries) */
    uint8_t p24;          /* 1 = x87 PC24 (the game's normal mode), 0 = PC53 */
    uint8_t active;       /* 0 = the game leaves before the loop ([0x174AFFD] against [0x1DD92A0]): no entry is drawn */
    uint8_t pad;
} sa2v_lc_snap;

typedef struct sa2v_lc_entry {
    float c[3];           /* centre (world) */
    float r;              /* radius */
    uint32_t flags;       /* kind 0 [+0x1C], kind 1 [+0x48] */
    uint32_t mask;        /* kind 0 [+0x18], kind 1 [+0x44] */
    uint32_t addr;        /* the address the game's loop holds for the entry (kind 0: the entry; kind 1: entry + 0x40) = defer_fast's `col` */
    uint32_t obj, model;  /* kind 0 [+0x10], kind 1 [+0x30]; model = [obj + 4] */
    uint8_t bake_shape;   /* the caller-side gate of sa2v_lbk_lt_defer_fast: !(flags & 0x400000), model, [model + 0xC] == 0, [model + 8] != 0 */
    uint8_t pad[3];
} sa2v_lc_entry;

/* fills *o from guest memory; call where the game's loop starts (after the loop's own matrix push; body_492970's sa2v_lbk_lt_begin sites).
 * table = the land table the loop walks (the display argument after its [object + 0x4C] replacement), p24 = pc24(state). */
void sa2v_lc_snapshot(sa2v_lc_snap *o, const uint8_t *g, uint32_t table, int p24);
/* entry i (0 <= i < s->count) of the snapshot's table, from guest memory (static stage data) */
void sa2v_lc_entry_get(sa2v_lc_entry *e, const uint8_t *g, const sa2v_lc_snap *s, uint32_t i);
/* the decision; pure (no guest memory, no globals) */
int sa2v_lc_classify(const sa2v_lc_snap *s, const sa2v_lc_entry *e);
static inline int sa2v_lc_visible(const sa2v_lc_snap *s, const sa2v_lc_entry *e) { return sa2v_lc_classify(s, e) == SA2V_LC_VISIBLE; }
/* batch form: out[i] = sa2v_lc_classify for n entries; returns the number of visible ones */
uint32_t sa2v_lc_classify_n(const sa2v_lc_snap *s, const sa2v_lc_entry *e, uint32_t n, uint8_t *out);
#endif
