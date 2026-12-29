/* test_optscreen_gs.c: the restyled GAME SETTINGS (gsui.pak, Jast 2026-12-19): main page controls, scroll rule, fallback, incremental = full redraw
 * on every state. Usage: test_optscreen_gs [gsui.pak [SHOTDIR]]; without the (game-derived) pack only the controls are checked. */
#include "optinc_common.h"
#include "sa2v_optpack.h"
static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); } } while (0)
static uint32_t pa[960 * 544], pb[960 * 544];
static void shot(const char *dir, const char *name, const sa2v_optscreen *s) {
    if (!dir) return;
    sa2v_canvas c = { pb, 960, 544, 960 }; sa2v_optscreen_draw(s, &c);
    char p[512]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name); FILE *f = fopen(p, "wb"); if (!f) { CHECK(!"shot"); return; }
    fprintf(f, "P6 960 544 255\n"); for (int i = 0; i < 960 * 544; i++) { const unsigned char q[3] = { (unsigned char)pb[i], (unsigned char)(pb[i] >> 8), (unsigned char)(pb[i] >> 16) }; fwrite(q, 1, 3, f); } fclose(f);
}
static void press(sa2v_optscreen *s, unsigned b, int n) { while (n-- > 0) sa2v_optscreen_input(s, b); }
static void controls(sa2v_optscreen *s) {
    sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN); sa2v_optscreen_init(s, &o); s->restyle = 1;
    press(s, SA2V_OS_RIGHT, 1); CHECK(s->o.mode == SA2V_MODE_MODERN && !s->in_versions);                          /* Left / Right do nothing here */
    press(s, SA2V_OS_CROSS, 1); CHECK(s->in_versions == 1 && s->ver == SA2V_MODE_MODERN && s->page == SA2V_OS_PAGE_TOP);
    press(s, SA2V_OS_DOWN, 1); CHECK(s->ver == 1 && s->sel == 0 && s->o.mode == SA2V_MODE_MODERN);
    press(s, SA2V_OS_CIRCLE, 1); CHECK(!s->in_versions && s->o.mode == SA2V_MODE_MODERN && !s->result);           /* leaves without a change */
    press(s, SA2V_OS_CROSS, 1); press(s, SA2V_OS_UP, 1); CHECK(s->ver == 2); press(s, SA2V_OS_CROSS, 1); CHECK(s->o.mode == 2 && !s->in_versions);
    press(s, SA2V_OS_CROSS, 1); press(s, SA2V_OS_DOWN, 1); press(s, SA2V_OS_CROSS, 1); CHECK(s->o.mode == SA2V_MODE_MODERN);
    press(s, SA2V_OS_DOWN, 2); press(s, SA2V_OS_CROSS, 1); CHECK(s->page == SA2V_OS_PAGE_GAMEPLAY && s->list_y == 0);
    const int n = s->nrows; int prev = 0;
    for (int i = 0; i < n; i++) { const int top = 8 + s->sel * 41 - s->list_y; CHECK(top >= 0 && top + 36 <= 274 && s->list_y >= prev); prev = s->list_y; press(s, SA2V_OS_DOWN, 1); }
    CHECK(s->sel == 0 && s->list_y == 0); press(s, SA2V_OS_UP, 1); CHECK(s->sel == n - 1 && s->list_y == n * 41 + 8 - 274);
    press(s, SA2V_OS_CIRCLE, 1); CHECK(s->page == SA2V_OS_PAGE_TOP && s->list_y == 0 && s->sel == 2); press(s, SA2V_OS_CIRCLE, 1); CHECK(s->result == SA2V_OS_EXIT);
}
int main(int argc, char **argv) {
    static sa2v_optscreen s; const char *dir = argc > 2 ? argv[2] : NULL;
    CHECK(!sa2v_optscreen_gs_ready()); controls(&s);
    CHECK(!sa2v_optscreen_use_gs("/nonexistent/gsui.pak"));
    if (argc < 2) { printf("drawing skipped (no gsui.pak given)\n"); goto end; }
    CHECK(sa2v_optscreen_use_gs(argv[1]));
    if (!sa2v_optscreen_gs_ready()) goto end;
    sa2v_options_t o; sa2v_options_defaults(&o, SA2V_MODE_MODERN); sa2v_optscreen_init(&s, &o); CHECK(s.restyle == 1);
    press(&s, SA2V_OS_DOWN, 1); shot(dir, "A1", &s); press(&s, SA2V_OS_UP, 1); shot(dir, "A1b", &s); press(&s, SA2V_OS_CROSS, 1); press(&s, SA2V_OS_DOWN, 1); shot(dir, "A1c", &s); press(&s, SA2V_OS_CIRCLE, 1);
    press(&s, SA2V_OS_TRIANGLE, 1); shot(dir, "A5", &s); press(&s, SA2V_OS_CIRCLE, 1); press(&s, SA2V_OS_UP, 1); shot(dir, "restore", &s); press(&s, SA2V_OS_UP, 1); shot(dir, "credits_pane", &s);
    press(&s, SA2V_OS_CROSS, 1); press(&s, SA2V_OS_DOWN, 3); shot(dir, "credits", &s); press(&s, SA2V_OS_CIRCLE, 1);
    for (int cat = 1; cat < s.nrows - 2; cat++) {                                                              /* every row of every category, so every help text is drawn once */
        while (s.sel != cat) press(&s, SA2V_OS_DOWN, 1);
        press(&s, SA2V_OS_CROSS, 1); const int rows = s.nrows;
        for (int i = 0; i < rows; i++) { char n[32]; snprintf(n, sizeof n, "p%d_%02d", s.page, i); shot(dir, n, &s); press(&s, SA2V_OS_DOWN, 1); }
        press(&s, SA2V_OS_RIGHT, 1); shot(dir, cat == 1 ? "changed" : "changed2", &s); press(&s, SA2V_OS_CIRCLE, 1);
    }
    if (dir) CHECK(sa2v_gs_help_cut == 0);
    sa2v_canvas a = { pa, 960, 544, 960 }, b = { pb, 960, 544, 960 }; optinc_stats st; memset(&st, 0, sizeof st);
    sa2v_optscreen_invalidate(); optinc_scripted(&a, &b, &st); optinc_random(&a, &b, &st, 1500, 7, 12); optinc_report("restyle", &st);
    CHECK(st.diff_px == 0 && st.inc_draws > 500);
    sa2v_optscreen_free_pack(); CHECK(!sa2v_optscreen_gs_ready());
end:
    printf("test_optscreen_gs: %d checks, %d failed\n", checks, fails); return fails != 0;
}
