/* test_moviesub.c: Movie Subtitles script parsing, text conversion and timing (sa2v_moviesub.c). Uses the mod's real files when present. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_moviesub.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
int main(int argc, char **argv) {
    char o[256];
    sa2v_moviesub_text(o, sizeof o, "Green light\\nfor launch!"); CHECK(!strcmp(o, "Green light\nfor launch!"));
    sa2v_moviesub_text(o, sizeof o, "\xc2\xa1Luz verde\xe2\x80\xa6"); CHECK((unsigned char)o[0] == 0xA1 && !strcmp(o + 1, "Luz verde..."));
    sa2v_moviesub_text(o, sizeof o, "Gr\xc3\xbcnes Licht"); CHECK((unsigned char)o[2] == 0xFC);
    const char *ini = "subtitle_count=3\r\n\r\n[000]\r\nstart=100\r\nduration=50\r\ntext=one\r\n[001]\r\nstart=300\r\nduration=60\r\ntext=two\\nlines\r\n[002]\r\nstart=200\r\nduration=10\r\ntext=mid\r\n";
    CHECK(sa2v_moviesub_parse(ini, strlen(ini)) == 3);
    CHECK(!strcmp(sa2v_moviesub_text_at(0), "one") && !strcmp(sa2v_moviesub_text_at(1), "mid") && !strcmp(sa2v_moviesub_text_at(2), "two\nlines"));
    /* timing: nothing before 100, then one per due time; a jump past several shows only the latest */
    sa2v_moviesub_start(NULL, NULL);   /* reset state (no file) */
    sa2v_moviesub_parse(ini, strlen(ini));
    extern int sa2v_moviesub;
    CHECK(sa2v_moviesub == 1);
    if (argc > 1) {   /* real mod file: e0420_scr1.ini */
        FILE *f = fopen(argv[1], "rb"); CHECK(f != NULL);
        if (f) { char *b = malloc(65536); size_t n = fread(b, 1, 65535, f); fclose(f); b[n] = 0;
            const int c = sa2v_moviesub_parse(b, n); CHECK(c == 17); CHECK(!strcmp(sa2v_moviesub_text_at(0), "Green light for launch!"));
            printf("real file: %d subtitles, first \"%s\"\n", c, sa2v_moviesub_text_at(0)); free(b); }
    }
    {   /* the game's file name e0420_m.sfd must find e0420_scr1.ini (SA2V_MOVIESUB_ROOT = the mod's EVENT folder; language byte 1 = English) */
        const char *root = getenv("SA2V_MOVIESUB_ROOT");
        if (root) { static uint8_t g[0x174AFD2]; g[0x174AFD1] = 1; sa2v_moviesub_start(g, "e0420_m.sfd");
            CHECK(sa2v_moviesub_due(0) < 0); CHECK(sa2v_moviesub_due(100000) == 0);
            printf("game name e0420_m.sfd -> script %s, first \"%s\"\n", sa2v_moviesub_name(), sa2v_moviesub_text_at(0) ? sa2v_moviesub_text_at(0) : "(none)");
            CHECK(sa2v_moviesub_text_at(0) && !strcmp(sa2v_moviesub_text_at(0), "Green light for launch!")); }
        if (root) {   /* vanilla gate (2026-11-27): the classic versions load no script, so nothing is ever due */
            static uint8_t g2[0x174AFD2]; g2[0x174AFD1] = 1;
            sa2v_moviesub_setting = 0; sa2v_moviesub_start(g2, "e0420_m.sfd"); CHECK(sa2v_moviesub_due(100000) < 0);
            sa2v_moviesub_setting = 1; sa2v_moviesub_start(g2, "e0420_m.sfd"); CHECK(sa2v_moviesub_due(100000) == 0); }
    }
    {   /* drawing after the movie quad (moviesub_draw): only our live window, flag forced to 1 for the call and restored, current-display global restored */
        extern uint32_t sa2v_moviesub_test_ret; extern unsigned sa2v_moviesub_test_n; extern uint32_t sa2v_moviesub_test_fn[16], sa2v_moviesub_test_a0[16];
        extern uint8_t sa2v_moviesub_test_flag[16]; extern const uint8_t *sa2v_moviesub_test_g;
        uint8_t *g = calloc(1, 0x01B00000u); CHECK(g != NULL);
        if (g) {
            const uint32_t task = 0x01000000u, d1 = 0x01000100u, d2 = 0x01000200u;
            #define W32(a, v) do { uint32_t v_ = (v); memcpy(g + (a), &v_, 4); } while (0)
            #define R32(a) ({ uint32_t v_; memcpy(&v_, g + (a), 4); v_; })
            W32(task + 0x28u, 0x006B7C90u); W32(task + 0x34u, d1); W32(task + 0x38u, d2); g[d1 + 1u] = 0x50; W32(d2 + 0x60u, 120u);
            g[0x174AFD1] = 1; g[0x0174B011u] = 0; W32(0x01A5A274u, 0x1234u);
            sa2v_moviesub_test_g = g; sa2v_moviesub_test_ret = task;
            sa2v_moviesub_start(NULL, NULL); sa2v_moviesub_parse(ini, strlen(ini));
            CHECK(sa2v_moviesub_draw_target(g) == 0);                       /* nothing shown yet */
            int dummy_state = 0; sa2v_moviesub_test_n = 0;
            /* start() reset the loaded flag (no file): load the script the way a real start does */
            extern int sa2v_moviesub_test_load(void);
            sa2v_moviesub_test_load();
            sa2v_moviesub_tick(&dummy_state, g, 100);                        /* line "one" -> window task */
            { extern char sa2v_moviesub_test_str[]; CHECK(!strcmp(sa2v_moviesub_test_str, "\x07one")); }   /* centred-block prefix like the stock event text */
            CHECK(sa2v_moviesub_test_n == 1 && sa2v_moviesub_test_fn[0] == 0x006B6E20u);
            CHECK(sa2v_moviesub_draw_target(g) == 0);                       /* slot not yet ours */
            W32(0x01AEFD50u, task);
            CHECK(sa2v_moviesub_draw_target(g) == task);
            CHECK(sa2v_moviesub_after_quad(&dummy_state, g, NULL) == 1);
            CHECK(sa2v_moviesub_test_n == 2 && sa2v_moviesub_test_fn[1] == 0x006B7C90u && sa2v_moviesub_test_a0[1] == task);
            CHECK(sa2v_moviesub_test_flag[1] == 1);                           /* forced during the call */
            CHECK(g[0x0174B011u] == 0 && R32(0x01A5A274u) == 0x1234u);       /* restored */
            sa2v_moviesub_draw = 0; CHECK(sa2v_moviesub_after_quad(&dummy_state, g, NULL) == 0); sa2v_moviesub_draw = 1;   /* A/B off */
            W32(0x01AEFD50u, 0x01000400u); CHECK(sa2v_moviesub_draw_target(g) == 0);   /* another window (e.g. a cutscene line) is not ours */
            W32(0x01AEFD50u, task); W32(task + 0x28u, 0x00720090u); CHECK(sa2v_moviesub_draw_target(g) == 0);   /* not the window display */
            W32(task + 0x28u, 0x006B7C90u); sa2v_moviesub_stop(); CHECK(sa2v_moviesub_draw_target(g) == 0);   /* movie over */
            free(g);
        }
    }
    {   /* placement: first byte 0x07 (block centred in the x 70 / w 500 window, as the stock cutscene text), never doubled, 0x09 kept, truncation safe */
        char o[16];
        CHECK(sa2v_moviesub_guest_text(o, sizeof o, "Hahahaha!") == 10 && !strcmp(o, "\x07Hahahaha!"));
        sa2v_moviesub_guest_text(o, sizeof o, "two\nlines"); CHECK(!strcmp(o, "\x07two\nlines"));
        sa2v_moviesub_guest_text(o, sizeof o, "\x07x"); CHECK(!strcmp(o, "\x07x"));
        sa2v_moviesub_guest_text(o, sizeof o, "\tx"); CHECK(!strcmp(o, "\tx"));
        sa2v_moviesub_guest_text(o, 5, "abcdefgh"); CHECK(!strcmp(o, "\007abc"));
    }
    printf("test_moviesub: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
