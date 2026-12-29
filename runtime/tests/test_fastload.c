/* test_fastload.c: host unit test of runtime/native/sa2v_fastload.c (the "Fast Stage Loading Times" byte as a wrapper
 * of the title-card creator 0x4728B0). The translated original and the guest-call entry are stubs here. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"

extern int sa2v_fast_load;
extern void (*sa2v_fastload_card_hook)(void *state, void *memory);
void *sub_4728b0(void *state, uint32_t pc, void *memory);
void *sub_43a780(void *state, uint32_t pc, void *memory);

static uint32_t stub_eax;             /* what the stub original "returns" */
static unsigned calls_4785a0, calls_other;
void *fld_4728b0(void *state, uint32_t pc, void *memory) { (void)pc; gc_wr32((uint8_t *)state + GC_EAX, stub_eax); return memory; }
void *fld_43a780(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args) {
    (void)state; (void)args;
    if (fn == 0x004785A0u && nargs == 0) calls_4785a0++; else calls_other++;
    return 0;
}

static unsigned hook_calls; static uint32_t hook_eax; static uint16_t hook_gs;
static void hook_probe(void *st, void *mem) { hook_calls++; hook_eax = gc_rd32((uint8_t *)st + GC_EAX); hook_gs = gc_rd16((uint8_t *)mem + 0x01934BE0u); }

static int failed, checks;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define GUEST_SIZE 0x01DB2000u
static uint8_t *g;
static uint8_t state[4096];

static void reset(uint16_t gamestate, int16_t level, uint32_t eax) {
    memset(g, 0, GUEST_SIZE); memset(state, 0, sizeof state);
    gc_wr16(g + 0x01934BE0u, gamestate); gc_wr16(g + 0x01934B70u, (uint16_t)level);
    gc_wr32(g + 0x0171CDA0u, 0x12345678u); gc_wr32(g + 0x0174B058u, 77u); gc_wr32(g + 0x01DB0FCCu, 5u);
    gc_wr32(state + GC_ESP, 0x00100000u); gc_wr32(state + GC_ECX, 0xC0FFEEu);
    stub_eax = eax; calls_4785a0 = calls_other = 0;
}

int main(void) {
    g = calloc(GUEST_SIZE, 1); if (!g) return 2;

    /* off: the original's result passes through untouched */
    sa2v_fast_load = 0; reset(0, 13, 1);
    CHECK(sub_4728b0(state, 0x4728B0u, g) == g);
    CHECK(gc_rd32(state + GC_EAX) == 1 && gc_rd16(g + 0x01934BE0u) == 0 && gc_rd32(g + 0x0171CDA0u) == 0x12345678u && calls_4785a0 == 0);

    /* on, card made, GameState 0 (the patched call site): the mod's branch, then EAX = 0 for the caller */
    sa2v_fast_load = 1; reset(0, 13, 1);
    sub_4728b0(state, 0x4728B0u, g);
    CHECK(gc_rd32(state + GC_EAX) == 0);
    CHECK(gc_rd16(g + 0x01934BE0u) == 2);
    CHECK(gc_rd32(g + 0x0171CDA0u) == 0xFF000000u && gc_rd32(g + 0x0174B058u) == 0);
    CHECK(calls_4785a0 == 1 && calls_other == 0);
    CHECK(gc_rd32(g + 0x01DB0FCCu) == 5u);                  /* not Chao World: flag untouched */
    CHECK(gc_rd32(state + GC_ESP) == 0x00100000u && gc_rd32(state + GC_ECX) == 0xC0FFEEu);   /* registers restored */

    /* Chao World (0x5A): the flag is set as in the game's own branch */
    reset(0, 0x5A, 1); sub_4728b0(state, 0x4728B0u, g);
    CHECK(gc_rd16(g + 0x01934BE0u) == 2 && gc_rd32(g + 0x01DB0FCCu) == 0xFFFFFFFFu);

    /* no card (EAX = 0): nothing done, the game takes its own GameState = 2 path */
    reset(0, 13, 0); sub_4728b0(state, 0x4728B0u, g);
    CHECK(gc_rd32(state + GC_EAX) == 0 && gc_rd16(g + 0x01934BE0u) == 0 && calls_4785a0 == 0 && gc_rd32(g + 0x0171CDA0u) == 0x12345678u);

    /* not GameState 0: untouched */
    reset(5, 13, 1); sub_4728b0(state, 0x4728B0u, g);
    CHECK(gc_rd32(state + GC_EAX) == 1 && gc_rd16(g + 0x01934BE0u) == 5 && calls_4785a0 == 0);

    /* Show A-Rank hook: called after every 0x4728B0 (card or not), before the fast_load branch, seeing the original EAX */
    sa2v_fastload_card_hook = hook_probe;
    sa2v_fast_load = 1; reset(0, 13, 1); hook_calls = 0; sub_4728b0(state, 0x4728B0u, g);
    CHECK(hook_calls == 1 && hook_eax == 1 && hook_gs == 0 && gc_rd32(state + GC_EAX) == 0 && gc_rd16(g + 0x01934BE0u) == 2);
    reset(0, 13, 0); hook_calls = 0; sub_4728b0(state, 0x4728B0u, g);
    CHECK(hook_calls == 1 && hook_eax == 0);
    sa2v_fast_load = 0; reset(0, 13, 1); hook_calls = 0; sub_4728b0(state, 0x4728B0u, g);
    CHECK(hook_calls == 1 && hook_eax == 1 && gc_rd32(state + GC_EAX) == 1);
    sa2v_fastload_card_hook = NULL;

    /* the host trace wrapper is a pass-through when SA2V_FASTLOAD_TRACE is unset */
    CHECK(sub_43a780(state, 0x43A780u, g) == g);

    printf("test_fastload: %d checks, %d failed\n", checks, failed);
    free(g);
    return failed ? 1 : 0;
}
