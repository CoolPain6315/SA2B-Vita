/* Exercise the REAL narrow wrapper with mocked original draw/material calls. The real original functions remain
 * hardware/recording validation: these checks catch scope errors, stale texlist handles and failure to restore state. */
#include "sa2v_lightdash.h"
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_glue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

sa2v_options_t sa2v_opt;
static uint8_t *g, state[SA2V_GLUE_STATE_BYTES], after_original[SA2V_GLUE_STATE_BYTES];
static unsigned failures, draws, restores, triangle_draws;
static int expect_triangle;
enum { CTX = 0x100000, TL = 0x101000, NAMES = 0x102000, ENTRY = 0x103000, TX = 0x104000,
       OLD = 0x105000, WRAP = 0x106000, WINDOW = 0x107000, CO2 = 0x108000, ESP = 0x180000 };
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); failures++; } } while (0)

void *__real_sub_77f6b0(void *s, uint32_t pc, void *memory) {
    (void)pc; draws++;
    const uint32_t current = GM32(memory, CTX + 8u);
    CHECK(current == (uint32_t)(expect_triangle ? TX + 4 : OLD + 4));
    triangle_draws += current == TX + 4;
    gc_wr32((uint8_t *)s + GC_ESP, gc_rd32((uint8_t *)s + GC_ESP) + 4u);
    ((uint8_t *)s)[3000] ^= 0xA5;             /* post-draw FP/SIMD/status and return registers must survive restore call */
    gc_wr32((uint8_t *)s + GC_EAX, 0x76543210u);
    memcpy(after_original, s, sizeof after_original);
    return memory;
}
void *lds_7230e0(void *s, uint32_t pc, void *memory) { (void)s; (void)pc; return memory; }
uint32_t sa2v_glue_call_on(void *s, uint32_t fn, unsigned nargs, const uint32_t *args) {
    (void)nargs; (void)args; restores++;
    CHECK(fn == 0x004291B0u);
    CHECK(GM32(g, CTX + 8u) == OLD + 4u && GM32(g, CTX + 0x14u) == 0x13A0u);
    memset(s, 0xA6, SA2V_GLUE_STATE_BYTES);     /* the wrapper must restore its exact post-draw CPU snapshot */
    return 0;
}
void sa2v_menu_pak_redirect(const char *name, const char *path) { CHECK(!strcmp(name, "sa2v_lightdash")); (void)path; }
uint32_t sa2v_menu_load_texlist(void *s, uint8_t *memory, const char *name) {
    (void)memory; CHECK(!strcmp(name, "sa2v_lightdash")); memset(s, 0xB7, SA2V_GLUE_STATE_BYTES); return TL;
}
void *__wrap_sub_77f6b0(void *, uint32_t, void *);
static void prepare(void) {
    memset(state, 0x23, sizeof state);
    gc_wr32(state + GC_ESP, ESP); gc_wr32(state + GC_EAX, 0x0096F018u);
    gc_wr32(g + ESP, 0x00794C95u); gc_wr32(g + ESP + 0xCu, WINDOW);
    gc_wr32(g + CTX + 8u, OLD + 4u); gc_wr32(g + CTX + 0x14u, 0x13A0u);
}
static void run_draw(void) {
    const unsigned before = restores;
    void *r = __wrap_sub_77f6b0(state, 0x0077F6B0u, g);
    CHECK(r == g && !memcmp(state, after_original, sizeof state));
    CHECK(GM32(g, CTX + 8u) == OLD + 4u && GM32(g, CTX + 0x14u) == 0x13A0u);
    CHECK(restores == before + (unsigned)expect_triangle);
}
int main(void) {
    g = calloc(1, 0x02A00000u); if (!g) return 2;
    sa2v_opt.light_dash_tri = sa2v_opt.ps_buttons = 1;
    gc_wr32(g + 0x02670544u, CTX); gc_wr32(g + 0x01DE9600u, CO2);
    g[CO2] = 0; g[CO2 + 3u] = 0; g[CO2 + 4u] = 0x3B; g[CO2 + 0xCu] = 1; g[CO2 + 0xDu] = 0x3B;
    gc_wr32(g + TL, NAMES); gc_wr32(g + TL + 4u, 1); gc_wr32(g + NAMES + 8u, ENTRY);
    gc_wr32(g + ENTRY + 0xCu, TX); gc_wr32(g + TX, 0x005A2D40u); gc_wr32(g + TX + 0x24u, 1);
    gc_wr32(g + TX + 0x20u, WRAP); gc_wr32(g + WRAP + 0xCu, 0x1234); gc_wr32(g + OLD, 0x13A0u);
    prepare(); expect_triangle = 0; run_draw();           /* asset not loaded: exact original fallback */
    FILE *asset = fopen("build/sa2v_lightdash.pak", "rb");
    CHECK(asset != NULL); if (!asset) return 2; fclose(asset);
    prepare(); uint8_t before_load[sizeof state]; memcpy(before_load, state, sizeof state);
    gc_wr32(g + 0x0174B040u, 4); sa2v_lightdash_frame(state, g);
    CHECK(!memcmp(state, before_load, sizeof state));
    prepare(); expect_triangle = 1; run_draw();
    prepare(); g[CO2 + 4u] = g[CO2 + 0xDu] = 0x16; expect_triangle = 0; run_draw();
    g[CO2 + 4u] = g[CO2 + 0xDu] = 0x3B;
    prepare(); gc_wr32(g + ESP, 0x00794FCCu); run_draw();   /* background/second prompt is never swapped */
    prepare(); gc_wr32(state + GC_EAX, 0x0096F078u); run_draw();
    prepare(); sa2v_opt.ps_buttons = 0; run_draw(); sa2v_opt.ps_buttons = 1;
    prepare(); sa2v_opt.light_dash_tri = 0; run_draw(); sa2v_opt.light_dash_tri = 1;
    prepare(); gc_wr32(g + TX + 0x24u, 0); run_draw();     /* freed/reused descriptor: no stale handle */
    CHECK(draws == 8u && triangle_draws == 1u && restores == 1u);
    free(g); printf("test_lightdash_prompt: %u failures, %u draws, %u Triangle, %u restored bindings\n", failures, draws, triangle_draws, restores);
    return failures != 0;
}
