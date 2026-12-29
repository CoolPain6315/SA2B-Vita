/* Model test of the GXM backend's constant versioning (runtime/gxm/sa2v_gfx_gxm.c: refresh_consts, refresh_dirty,
 * sync_consts, vsf_gen, be_clear, reset_tracking) against the front end's dirty rules (runtime/d3d9/sa2v_d3d9.c:
 * sa2v_d3d9_set_const_f marks a register dirty only when its value changes; clear_dirty after every draw/clear, also
 * after a refused one). The real backend only compiles for the Vita (host stub), so the algorithm is copied here line
 * for line and fuzzed: several programs ("cores") with their own register maps, draws, refusals before the sync, point
 * draws skipped after the generation bump, Clears with dirty bits, scene opens (force_consts). After every draw that
 * reaches the upload, every register the program reads must be staged with the register file's current value.
 * Written for the City Escape poster investigation (27 Oct 2026): a stale c0-c2 would be a failure here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define NREG 256
#define NCORE 5
typedef struct { int nrange; int rng[8][3]; int nconst; float stage[NREG][4]; int16_t slot_of[NREG]; int incr_ok; uint32_t gen, synced; } Core;
static float regs[NREG][4]; static uint32_t dirty[NREG / 32]; static int dirty_cat;
static uint32_t vsf_gen = 1; static int force_consts = 1;
static unsigned fails, checks;

static uint32_t rnd_state = 12345u;
static uint32_t rnd(void) { rnd_state = rnd_state * 1664525u + 1013904223u; return rnd_state >> 8; }

static void core_init(Core *c, int seed) {
    memset(c, 0, sizeof *c);
    int at = 0; int first = seed % 4;
    for (int i = 0; i < 6 && first < NREG; i++) { int cnt = 1 + (int)(rnd() % 6); if (first + cnt > NREG) break; c->rng[c->nrange][0] = first; c->rng[c->nrange][1] = cnt; c->rng[c->nrange][2] = at; c->nrange++; at += cnt; first += cnt + (int)(rnd() % 30); }
    c->nconst = at;
    c->gen = 1; c->synced = 0xFFFFFFFFu;
    memset(c->slot_of, 0xFF, sizeof c->slot_of); c->incr_ok = 1;
    for (int i = 0; i < c->nrange; i++) for (int k = 0; k < c->rng[i][1]; k++) c->slot_of[c->rng[i][0] + k] = (int16_t)(c->rng[i][2] + k);
}
/* --- copies of the backend (sa2v_gfx_gxm.c 1756-1797) --- */
static int refresh_consts(Core *c) {
    int changed = 0;
    for (int i = 0; i < c->nrange; i++) {
        int first = c->rng[i][0], cnt = c->rng[i][1], at = c->rng[i][2];
        if (memcmp(c->stage[at], regs[first], (size_t)cnt * 16)) { memcpy(c->stage[at], regs[first], (size_t)cnt * 16); changed = 1; }
    }
    if (changed) c->gen++;
    return changed;
}
static int refresh_dirty(Core *c) {
    int changed = 0;
    for (int w = 0; w < NREG / 32; w++) {
        uint32_t bits = dirty[w];
        while (bits) {
            int b = __builtin_ctz(bits); bits &= bits - 1u;
            int reg = w * 32 + b, at = c->slot_of[reg];
            if (at < 0) continue;
            if (memcmp(c->stage[at], regs[reg], 16)) { memcpy(c->stage[at], regs[reg], 16); changed = 1; }
        }
    }
    if (changed) c->gen++;
    return changed;
}
static unsigned n_incr, n_full;
static void sync_consts(Core *c, int dirty_now, uint32_t gen) {
    if (c->synced == gen && !force_consts) return;
    if (!force_consts && dirty_now && c->incr_ok && c->synced + 1u == gen) { refresh_dirty(c); n_incr++; }
    else { refresh_consts(c); n_full++; }
    c->synced = gen;
}
/* --- front end rules --- */
static void set_const(uint32_t start, uint32_t count) {
    for (uint32_t i = 0; i < count && start + i < NREG; i++) {
        float v[4]; for (int k = 0; k < 4; k++) v[k] = (float)(rnd() % 7);   /* small alphabet: unchanged writes are common */
        if (memcmp(regs[start + i], v, 16)) { memcpy(regs[start + i], v, 16); dirty[(start + i) >> 5] |= 1u << ((start + i) & 31u); dirty_cat = 1; }
    }
}
static void clear_dirty(void) { if (dirty_cat) { dirty_cat = 0; memset(dirty, 0, sizeof dirty); } }

static void check_core(const Core *c, const char *what, int step) {
    for (int i = 0; i < c->nrange; i++) {
        int first = c->rng[i][0], cnt = c->rng[i][1], at = c->rng[i][2];
        checks++;
        if (memcmp(c->stage[at], regs[first], (size_t)cnt * 16)) { fails++; if (fails < 10) printf("FAIL step %d (%s): registers c%d..c%d staged stale\n", step, what, first, first + cnt - 1); }
    }
}

int main(void) {
    Core cores[NCORE];
    for (int i = 0; i < NCORE; i++) core_init(&cores[i], i);
    for (int step = 0; step < 200000; step++) {
        unsigned ev = rnd() % 100;
        if (ev < 55) { set_const(rnd() % 200, 1u + rnd() % 4); continue; }     /* partial uploads: 1-4 registers (posters: 3 at c0) */
        if (ev < 90) {                                                          /* a draw with one of the programs */
            Core *c = &cores[rnd() % NCORE];
            if (dirty_cat) vsf_gen++;                                           /* draw_common's first statement */
            unsigned fate = rnd() % 10;
            if (fate == 0) { clear_dirty(); continue; }                          /* refused (or point list skipped) before the sync */
            sync_consts(c, dirty_cat != 0, vsf_gen);
            force_consts = 0;
            check_core(c, "draw", step);
            clear_dirty();
            continue;
        }
        if (ev < 96) { if (dirty_cat) vsf_gen++; clear_dirty(); continue; }     /* be_clear: generation bumped, front end clears the bits */
        force_consts = 1;                                                       /* ensure_scene -> reset_tracking / BeginScene */
    }
    printf("gxm constant versioning model: %u checks, %u failed (incremental %u, full %u refreshes)\n", checks, fails, n_incr, n_full);
    return fails ? 1 : 0;
}
