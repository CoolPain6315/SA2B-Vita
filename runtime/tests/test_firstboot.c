/* test_firstboot.c: host tests of the first-boot version picker (runtime/native/sa2v_firstboot.c).
 *   make -C runtime test-firstboot            logic tests (+ PNGs when OUTDIR given: build/test_firstboot OUTDIR)
 * The renders need the baked art: SA2V_FB_UI (optscreen.pak) and SA2V_FB_LOGOS (firstboot.pak); without them only the logic runs. */
#include "sa2v_firstboot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ------------------------------------------------------------------ minimal PNG writer (stored deflate, no zlib) */
static uint32_t crc_tab[256];
static uint32_t crc(uint32_t c, const unsigned char *p, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crc_tab[i] = v; }
    c ^= 0xFFFFFFFFu; while (n--) c = crc_tab[(c ^ *p++) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFFu;
}
static void be32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *t, const unsigned char *d, size_t n) {
    unsigned char h[8]; be32(h, (uint32_t)n); memcpy(h + 4, t, 4); fwrite(h, 1, 8, f); if (n) fwrite(d, 1, n, f);
    uint32_t c = crc(0, (const unsigned char *)t, 4); c = crc(c, d, n); be32(h, c); fwrite(h, 1, 4, f);
}
static int write_png(const char *path, const sa2v_canvas *c) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    unsigned char ih[13]; be32(ih, (uint32_t)c->w); be32(ih + 4, (uint32_t)c->h); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    chunk(f, "IHDR", ih, 13);
    const size_t row = (size_t)c->w * 3 + 1, raw_n = row * c->h;
    unsigned char *raw = malloc(raw_n);
    for (int y = 0; y < c->h; y++) {
        unsigned char *r = raw + y * row; r[0] = 0;
        for (int x = 0; x < c->w; x++) { const uint32_t p = c->px[y * c->stride + x]; r[1 + 3 * x] = p & 0xFF; r[2 + 3 * x] = (p >> 8) & 0xFF; r[3 + 3 * x] = (p >> 16) & 0xFF; }
    }
    const size_t nblk = (raw_n + 65534) / 65535, z_n = 2 + raw_n + nblk * 5 + 4;
    unsigned char *z = malloc(z_n), *q = z;
    *q++ = 0x78; *q++ = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    for (size_t o = 0; o < raw_n; o += 65535) {
        const size_t n = raw_n - o < 65535 ? raw_n - o : 65535;
        *q++ = o + n == raw_n; *q++ = n & 0xFF; *q++ = n >> 8; *q++ = ~n & 0xFF; *q++ = (~n >> 8) & 0xFF;
        memcpy(q, raw + o, n); q += n;
    }
    be32(q, (b << 16) | a); q += 4;
    chunk(f, "IDAT", z, (size_t)(q - z));
    chunk(f, "IEND", NULL, 0);
    free(raw); free(z);
    return fclose(f);
}


static void write_file(const char *p, const char *t) { FILE *f = fopen(p, "wb"); fputs(t, f); fclose(f); }
static void fmt(const sa2v_options_t *o, char *b, unsigned n) { sa2v_options_format(o, b, n); }

static void test_names(void) {
    CHECK(!strcmp(sa2v_fb_name(SA2V_FB_BATTLE), "Sonic Adventure 2: Battle"));
    CHECK(!strcmp(sa2v_fb_name(SA2V_FB_SA2), "Sonic Adventure 2"));
    CHECK(!strcmp(sa2v_fb_name(SA2V_FB_DEFINITIVE), "SA2B-Vita"));
    CHECK(!strcmp(sa2v_fb_name(SA2V_FB_SETTINGS), "Game Settings"));
    for (int c = 0; c < 3; c++) CHECK(sa2v_fb_subtitle(c) == sa2v_mode_desc[sa2v_fb_mode(c)]);   /* the Game Settings help text itself */
    CHECK(sa2v_fb_mode(SA2V_FB_BATTLE) == SA2V_MODE_VANILLA && sa2v_fb_mode(SA2V_FB_SA2) == SA2V_MODE_SA2 && sa2v_fb_mode(SA2V_FB_DEFINITIVE) == SA2V_MODE_MODERN);
    CHECK(sa2v_fb_mode(SA2V_FB_SETTINGS) == -1 && sa2v_fb_mode(9) == -1);
    CHECK(strlen(sa2v_fb_subtitle(SA2V_FB_SETTINGS)) > 20);
}

static void test_state(void) {
    sa2v_fb s; sa2v_fb_init(&s);
    CHECK(s.sel == SA2V_FB_DEFINITIVE && s.result == 0 && s.slide == 0.f);
    CHECK(SA2V_FB_DEFINITIVE == 0 && SA2V_FB_BATTLE == 1 && SA2V_FB_SA2 == 2 && SA2V_FB_SETTINGS == 3);   /* Jast 2026-12-19 */
    sa2v_fb_input(&s, SA2V_OS_RIGHT);
    CHECK(s.sel == SA2V_FB_BATTLE && s.slide == 1.f && s.sound == SA2V_OS_SND_MOVE);
    int n = 0; while (sa2v_fb_tick(&s) && n < 50) n++;
    CHECK(s.slide == 0.f && n >= 4 && n <= 8);
    sa2v_fb_input(&s, SA2V_OS_RIGHT); CHECK(s.sel == SA2V_FB_SA2);
    sa2v_fb_input(&s, SA2V_OS_RIGHT); CHECK(s.sel == SA2V_FB_SETTINGS && s.slide <= 1.5f);
    sa2v_fb_input(&s, SA2V_OS_RIGHT); CHECK(s.sel == SA2V_FB_DEFINITIVE && s.sound == SA2V_OS_SND_MOVE);   /* goes round */
    sa2v_fb_input(&s, SA2V_OS_LEFT); CHECK(s.sel == SA2V_FB_SETTINGS);
    sa2v_fb_input(&s, SA2V_OS_CIRCLE | SA2V_OS_STARTBTN | SA2V_OS_TRIANGLE); CHECK(s.result == 0);   /* the picker cannot be cancelled */
    CHECK(sa2v_fb_input(&s, SA2V_OS_CROSS) == SA2V_FB_OPEN_SETTINGS && s.sound == SA2V_OS_SND_SELECT);
    sa2v_fb_input(&s, SA2V_OS_LEFT); CHECK(s.sel == SA2V_FB_SETTINGS);   /* frozen after the result */
    sa2v_fb_init(&s);
    CHECK(sa2v_fb_input(&s, SA2V_OS_CROSS) == SA2V_FB_CHOSEN && s.sel == SA2V_FB_DEFINITIVE);   /* X straight away = the default */
}

static void load_file(const char *path, sa2v_options_t *o) { const int r = sa2v_options_load(path, NULL); (void)r; *o = sa2v_opt; }

static void test_persistence(void) {
    char path[] = "/tmp/sa2v_fb_test_XXXXXX"; const int fd = mkstemp(path); close(fd); unlink(path);
    sa2v_options_t o;
    /* 1. no file: new install, the picker shows */
    CHECK(sa2v_options_load(path, NULL) == -1);
    CHECK(sa2v_firstboot_needed(&sa2v_opt, 0) == 1);
    /* 2. a choice is applied and saved; the next boot does not show it */
    CHECK(sa2v_firstboot_apply(&sa2v_opt, SA2V_FB_SA2) == 1 && sa2v_opt.mode == SA2V_MODE_SA2 && sa2v_opt.firstboot_done == 1);
    CHECK(sa2v_options_save(&sa2v_opt, path) == 0);
    load_file(path, &o);
    CHECK(o.mode == SA2V_MODE_SA2 && o.firstboot_done == 1 && !sa2v_firstboot_needed(&o, 0));
    /* 3. reset (run.cfg firstboot_reset=1) shows it again on that boot, even with the flag set */
    CHECK(sa2v_firstboot_needed(&o, 1) == 1);
    /* the flag survives a version switch + save (Game Settings does exactly that) */
    sa2v_options_set(&sa2v_opt, "mode", "modern"); sa2v_options_save(&sa2v_opt, path);
    load_file(path, &o); CHECK(o.mode == SA2V_MODE_MODERN && o.firstboot_done == 1);
    /* the card's Game Settings choice applies nothing */
    CHECK(sa2v_firstboot_apply(&o, SA2V_FB_SETTINGS) == 0);
    /* 4. EXISTING players: a file with settings and no firstboot_done key = done (version 2, version 1, plain, mode only) */
    write_file(path, "# SA2 Vita options\nversion=2\nmode=modern\ncharsel=1\nmodern.charsel=0\n");
    load_file(path, &o); CHECK(o.firstboot_done == 1 && !sa2v_firstboot_needed(&o, 0));
    write_file(path, "mode=vanilla\n"); load_file(path, &o); CHECK(o.firstboot_done == 1 && o.mode == SA2V_MODE_VANILLA);
    write_file(path, "shadows=1\ncharsel=0\n"); load_file(path, &o); CHECK(o.firstboot_done == 1);
    /* ... and an explicit firstboot_done=0 (reset by hand) shows it; the picker's save then writes 1 */
    write_file(path, "version=2\nmode=modern\nfirstboot_done=0\n"); load_file(path, &o); CHECK(o.firstboot_done == 0 && sa2v_firstboot_needed(&o, 0));
    /* an empty / comment-only file is not a player's file */
    write_file(path, "# nothing\n"); load_file(path, &o); CHECK(o.firstboot_done == 0 && sa2v_firstboot_needed(&o, 0));
    write_file(path, ""); load_file(path, &o); CHECK(sa2v_firstboot_needed(&o, 0));
    /* bad value is refused and logged, never fatal */
    write_file(path, "firstboot_done=7\nmode=sa2\n"); load_file(path, &o); CHECK(o.mode == SA2V_MODE_SA2);
    /* 5. the reset round trip: needed -> choose -> not needed */
    write_file(path, "version=2\nmode=sa2\nfirstboot_done=1\n"); load_file(path, &o);
    CHECK(!sa2v_firstboot_needed(&o, 0) && sa2v_firstboot_needed(&o, 1));
    CHECK(sa2v_firstboot_apply(&o, SA2V_FB_DEFINITIVE) && o.mode == SA2V_MODE_MODERN && !sa2v_firstboot_needed(&o, 0));
    unlink(path);
}

/* the preset of a version card = what the Game Settings "Game Version" row does: the whole options file must be identical */
static void test_same_as_game_settings(void) {
    for (int card = 0; card < 3; card++) {
        const int m = sa2v_fb_mode(card);
        sa2v_options_t base; sa2v_options_defaults(&base, SA2V_MODE_MODERN);
        sa2v_optscreen gs; sa2v_optscreen_init(&gs, &base);
        int guard = 0;
        while (gs.o.mode != m && guard++ < 6) sa2v_optscreen_input(&gs, SA2V_OS_RIGHT);   /* row 0 = Game Version (selected on open) */
        CHECK(gs.o.mode == m);
        sa2v_options_t a = base;
        CHECK(sa2v_firstboot_apply(&a, card));
        sa2v_options_derive(&gs.o); gs.o.firstboot_done = 1;
        char ta[8192], tb[8192]; fmt(&a, ta, sizeof ta); fmt(&gs.o, tb, sizeof tb);
        CHECK(!strcmp(ta, tb));
    }
}

#ifndef FB_DEFAULT_UI
#define FB_DEFAULT_UI "/Users/jamal/sa2v-de/evidence/de-window2/optscreen.pak"
#endif
static void render(const char *dir, const sa2v_fb_art *art, const char *name, const sa2v_fb *s) {
    static uint32_t px[960 * 544]; sa2v_canvas c = { px, 960, 544, 960 };
    sa2v_fb_draw(s, &c, art);
    char p[512]; snprintf(p, sizeof p, "%s/firstboot_%s.png", dir, name);
    CHECK(write_png(p, &c) == 0);
}
static void test_render(const char *dir) {
    const char *ui = getenv("SA2V_FB_UI"), *lg = getenv("SA2V_FB_LOGOS");
    const char *why = NULL;
    sa2v_optpack *pu = sa2v_optpack_load(ui ? ui : FB_DEFAULT_UI, &why), *pl = lg ? sa2v_optpack_load(lg, &why) : NULL;
    if (!pu || !pl) { printf("render skipped (art packs not found: set SA2V_FB_UI / SA2V_FB_LOGOS)\n"); sa2v_optpack_free(pu); sa2v_optpack_free(pl); return; }
    sa2v_optpack *pg = sa2v_optpack_load(getenv("SA2V_FB_GS") ? getenv("SA2V_FB_GS") : "", &why), *ps = sa2v_optpack_load(getenv("SA2V_FB_SV") ? getenv("SA2V_FB_SV") : "", &why);
    sa2v_fb_art art = { pu, pl, pg, ps };
    printf("restyled look: %s\n", pg && ps ? "on" : "off (set SA2V_FB_GS / SA2V_FB_SV)");
    sa2v_fb s; sa2v_fb_init(&s);
    render(dir, &art, "1_default", &s);
    s.sel = SA2V_FB_BATTLE; render(dir, &art, "2_battle", &s);
    s.sel = SA2V_FB_SA2; render(dir, &art, "3_sa2", &s);
    s.sel = SA2V_FB_SETTINGS; render(dir, &art, "4_settings", &s);
    sa2v_fb_init(&s); sa2v_fb_input(&s, SA2V_OS_LEFT); sa2v_fb_tick(&s); sa2v_fb_tick(&s); sa2v_fb_tick(&s); render(dir, &art, "5_sliding", &s);
    sa2v_fb_art blank = { NULL, NULL, NULL, NULL }; sa2v_fb_init(&s); render(dir, &blank, "6_noart", &s);   /* must not crash without the packs */
    sa2v_fb_release(); sa2v_optpack_free(pu); sa2v_optpack_free(pl); sa2v_optpack_free(pg); sa2v_optpack_free(ps);
}

int main(int argc, char **argv) {
    test_names(); test_state(); test_persistence(); test_same_as_game_settings();
    if (argc > 1) test_render(argv[1]);
    printf("test_firstboot: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
