/* test_lightdash.c: decision logic of the Light Dash on Triangle hook (native/sa2v_lightdash.c), on a fake guest
 * memory image. make -C runtime test-lightdash */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_lightdash.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

#define CO2 0x01DE0000u
static uint8_t *g;
static void setup(int pnum, int charid2, const int8_t *items, int count, int sel, uint32_t press, int action_pressed) {
    memset(g + CO2, 0, 0x40);
    memset(g + 0x01DEFB00u, 0, 4);
    memset(g + 0x01DEFC00u, 0, 0x34 * 4);
    g[CO2] = (uint8_t)pnum; g[CO2 + 3] = (uint8_t)charid2; g[CO2 + 0xC] = (uint8_t)count; g[CO2 + 0xD] = (uint8_t)sel;
    for (int i = 0; i < count && i < 8; i++) g[CO2 + 4 + i] = (uint8_t)items[i];
    uint8_t *c = g + 0x01DEFC00u + 0x34u * (uint32_t)pnum + 0x10u;
    c[0] = press & 0xFF; c[1] = (press >> 8) & 0xFF; c[2] = (press >> 16) & 0xFF; c[3] = press >> 24;
    g[0x01DEFB00u + (uint32_t)pnum] = (uint8_t)action_pressed;
}

int main(void) {
    g = calloc(1, 0x01E00000u);
    if (!g) return 2;
    const int8_t ld[1] = { 0x3B }, two[2] = { 0x16, 0x3B }, other[1] = { 0x16 };
    const uint32_t Y = 0x200, B = 0x2, X = 0x400;

    /* option off: always the game's own function, whatever is pressed */
    setup(0, 0, ld, 1, 0x3B, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 0) == SA2V_LD_ORIG);
    setup(0, 0, ld, 1, 0x3B, B, 1); CHECK(sa2v_ld_eval(g, CO2, 0) == SA2V_LD_ORIG);
    /* Sonic / Shadow / Amy / Metal Sonic, Y + Light Dash offered -> perform */
    const int speed[4] = { 0, 1, 8, 12 };
    for (int k = 0; k < 4; k++) { setup(0, speed[k], ld, 1, 0x3B, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_PERFORM); }
    /* other characters (Tails 2, Eggman 3, Knuckles 4, Rouge 5, mechs 6/7, Super 9/10): untouched */
    const int others[8] = { 2, 3, 4, 5, 6, 7, 9, 10 };
    for (int k = 0; k < 8; k++) { setup(0, others[k], ld, 1, 0x3B, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG); }
    /* action button (B or X) near a ring trail: no light dash, falls through to somersault (result 0) */
    setup(0, 0, ld, 1, 0x3B, B, 1); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_SKIP);
    setup(0, 1, ld, 1, 0x3B, X, 1); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_SKIP);
    /* B and Y in the same frame: Y wins */
    setup(0, 0, ld, 1, 0x3B, B | Y, 1); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_PERFORM);
    /* action button with another action offered (e.g. 0x16): the game's function */
    setup(0, 0, other, 1, 0x16, B, 1); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    /* Y with no ring trail (empty window) or another action: the game's function (no light dash) */
    setup(0, 0, ld, 0, 0, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    setup(0, 0, other, 1, 0x16, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    /* nothing pressed: the game's function */
    setup(0, 0, ld, 1, 0x3B, 0, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    /* the game's selection rule: selected in the list wins, else items[0] */
    setup(0, 0, two, 2, 0x3B, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_PERFORM);
    setup(0, 0, two, 2, 0x16, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    setup(0, 0, ld, 1, 0x55, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_PERFORM);   /* stale selection -> items[0] */
    /* player 2 reads its own controller */
    setup(1, 1, ld, 1, 0x3B, Y, 0); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_PERFORM);
    setup(1, 1, ld, 1, 0x3B, 0, 0); memset(g + 0x01DEFC10u, 0xFF, 4); CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    /* bad player number / count: the game's function */
    setup(0, 0, ld, 1, 0x3B, Y, 0); g[CO2] = 7; CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    setup(0, 0, ld, 1, 0x3B, Y, 0); g[CO2 + 0xC] = 9; CHECK(sa2v_ld_eval(g, CO2, 1) == SA2V_LD_ORIG);
    CHECK(sa2v_ld_eval(g, 0, 1) == SA2V_LD_ORIG);
    /* The display must follow the visible window's OWN player and selected action; every other quad keeps Circle. */
    const uint32_t window = 0x00101000u, ctx = 0x00102000u, tl = 0x00103000u, names = 0x00104000u;
    const uint32_t entry = 0x00105000u, tx = 0x00106000u, oldtx = 0x00107000u, wrap = 0x00108000u;
#define W32(a, v) do { uint32_t val_ = (v); memcpy(g + (a), &val_, 4); } while (0)
#define PROMPT(opt) sa2v_ld_prompt_eval(g, window, 0x00794C95u, 0x0096F018u, (opt))
    W32(0x01DE9600u, CO2); g[window] = 0;
    for (int k = 0; k < 4; k++) { setup(0, speed[k], ld, 1, 0x3B, 0, 0); CHECK(PROMPT(1)); }
    CHECK(!PROMPT(0));
    CHECK(!sa2v_ld_prompt_eval(g, window, 0x00794FCCu, 0x0096F018u, 1));
    CHECK(!sa2v_ld_prompt_eval(g, window, 0x00794C95u, 0x0096F078u, 1));
    for (int k = 0; k < 8; k++) { setup(0, others[k], ld, 1, 0x3B, 0, 0); CHECK(!PROMPT(1)); }
    setup(0, 0, two, 2, 0x16, 0, 0); CHECK(!PROMPT(1));
    setup(0, 0, two, 2, 0x3B, 0, 0); CHECK(PROMPT(1));
    setup(0, 0, ld, 1, 0x55, 0, 0); CHECK(PROMPT(1));
    g[window] = 1; CHECK(!PROMPT(1));                     /* never take player0's Light Dash for player1's window */
    W32(0x01DE9604u, CO2); setup(1, 1, ld, 1, 0x3B, 0, 0); CHECK(PROMPT(1));
    g[window] = 7; CHECK(!PROMPT(1));
    /* Live texture chain, not a cached guest pointer: missing/freed/reused descriptors leave Circle untouched. */
    W32(tl, names); W32(tl + 4, 1); W32(names + 8, entry); W32(entry + 0xC, tx);
    W32(tx, 0x005A2D40u); W32(tx + 0x24, 1); W32(tx + 0x20, wrap); W32(wrap + 0xC, 0x12345678u);
    W32(oldtx, 0x13A0u); W32(ctx + 8, oldtx + 4); W32(ctx + 0x14, 0x99887766u);
    uint8_t context_before[0x30]; uint32_t saved[2], got;
    memcpy(context_before, g + ctx, sizeof context_before);
    CHECK(sa2v_ld_prompt_begin(g, ctx, tl, saved));
    memcpy(&got, g + ctx + 8, 4); CHECK(got == tx + 4);
    memcpy(&got, g + ctx + 0x14, 4); CHECK(got == 0x005A2D40u);
    sa2v_ld_prompt_end(g, ctx, saved); CHECK(!memcmp(context_before, g + ctx, sizeof context_before));
    W32(tx + 0x24, 0); CHECK(!sa2v_ld_prompt_begin(g, ctx, tl, saved));
    CHECK(!memcmp(context_before, g + ctx, sizeof context_before));
    W32(tx + 0x24, 1); W32(tx, 0x13A0u); CHECK(!sa2v_ld_prompt_begin(g, ctx, tl, saved));
    CHECK(!memcmp(context_before, g + ctx, sizeof context_before));
    W32(tx, 0x005A2D40u); W32(names + 8, 0); CHECK(!sa2v_ld_prompt_begin(g, ctx, tl, saved));
    CHECK(!memcmp(context_before, g + ctx, sizeof context_before));
    CHECK(!sa2v_ld_prompt_begin(g, ctx, 0, saved));
    CHECK(!sa2v_ld_prompt_begin(g, 0, tl, saved));
    /* the stage-start reload decision (hand test 6d: the game freed the texlist at a stage end, the glyph stayed Circle): ok only for the live chain */
    W32(names + 8, entry); CHECK(sa2v_ld_texlist_ok(g, tl));
    W32(names + 8, 0); CHECK(!sa2v_ld_texlist_ok(g, tl));
    W32(names + 8, entry); W32(tx + 0x24, 0); CHECK(!sa2v_ld_texlist_ok(g, tl));
    W32(tx + 0x24, 1); W32(tl + 4, 0); CHECK(!sa2v_ld_texlist_ok(g, tl));
    W32(tl + 4, 1); CHECK(sa2v_ld_texlist_ok(g, tl)); CHECK(!sa2v_ld_texlist_ok(g, 0));
#undef W32
#undef PROMPT
    free(g);
    printf("test_lightdash: %s (%d failures)\n", fails ? "FAIL" : "ok", fails);
    return fails != 0;
}
