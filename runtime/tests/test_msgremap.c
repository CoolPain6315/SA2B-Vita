/* test_msgremap.c: native/sa2v_msgremap.c rule engine (make -C runtime test-msgremap). The strings are made up in the game's
 * layout (0x0C codes, 0x07 pages); the real files are checked by tools/ui/check_msgremap.py through the --apply mode:
 *   test_msgremap --apply <lang> <base> <file>   file = the messages back to back, NUL-separated, in table order;
 *   prints "index<TAB>swaps<TAB>text" for every message a rule of <base> changes ("index<TAB>0<TAB>-" when a rule matched nothing). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_msgremap.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const sa2v_mr_rule *rule(const char *file, int index) {
    for (unsigned i = 0; i < sa2v_mr_nrules; i++) if (!strcmp(sa2v_mr_rules[i].file, file) && sa2v_mr_rules[i].index == index) return &sa2v_mr_rules[i];
    return NULL;
}
static const sa2v_mr_rule LDR = { "t", 1, SA2V_MR_LIGHTDASH, 'Y', SA2V_MR_SWAP, "test" };
static const sa2v_mr_rule NTR = { "t", 2, SA2V_MR_NEWTRICKS, 'X', SA2V_MR_SWAP, "test" };
static const sa2v_mr_rule NOTE = { "t", 3, SA2V_MR_NEWTRICKS, 'X', SA2V_MR_SAMENOTE, "test" };

static void expect(const sa2v_mr_rule *r, char lang, const char *in, const char *want, int want_sw) {
    char out[512]; int sw = -9;
    const int n = sa2v_mr_edit(r, lang, in, out, sizeof out, &sw);
    if (!want) { CHECK(n == 0 && sw == 0, "'%s' (%c) should stay, got n=%d sw=%d '%s'", in, lang, n, sw, n > 0 ? out : ""); return; }
    CHECK(n == (int)strlen(want) && !strcmp(out, want) && sw == want_sw, "'%s' (%c): got n=%d sw=%d '%s', want '%s' sw=%d", in, lang, n, sw,
          n > 0 ? out : "", want, want_sw);
}

static int apply_mode(char lang, const char *base, const char *file) {
    FILE *f = fopen(file, "rb");
    if (!f) { perror(file); return 2; }
    static char buf[1 << 20];
    const size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    const char *msg[4096]; unsigned cnt = 0;
    for (size_t p = 0; p < n && cnt < 4096; p += strlen(buf + p) + 1) msg[cnt++] = buf + p;
    for (unsigned i = 0; i < sa2v_mr_nrules; i++) {
        const sa2v_mr_rule *r = &sa2v_mr_rules[i];
        if (strcmp(r->file, base) || (unsigned)r->index >= cnt) continue;
        char out[2048]; int sw;
        const int k = sa2v_mr_edit(r, lang, msg[r->index], out, sizeof out, &sw);
        if (k < 0) { printf("%d\t-1\tOVERFLOW\n", r->index); continue; }
        if (!k) { printf("%d\t0\t-\n", r->index); continue; }
        printf("%d\t%d\t", r->index, sw);
        for (int j = 0; j < k; j++) {
            const unsigned char c = (unsigned char)out[j];
            if (c == '\n') printf("\\n"); else if (c == 0x07) printf("\\a"); else if (c == 0x0C) printf("\\f"); else putchar(c);
        }
        printf("\n");
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "--apply")) return apply_mode(argv[2][0], argv[3], argv[4]);

    /* path parsing */
    char b[40], l = 0;
    CHECK(sa2v_mr_parse_path("Message/mhsyse.prs", b, sizeof b, &l) && !strcmp(b, "mhsys") && l == 'e', "mhsyse -> %s %c", b, l);
    CHECK(sa2v_mr_parse_path("resource\\gd_PC\\MESSAGE\\MH0010F.PRS", b, sizeof b, &l) && !strcmp(b, "mh0010") && l == 'f', "upper -> %s %c", b, l);
    CHECK(sa2v_mr_parse_path("MessageK/mh0058j.prs", b, sizeof b, &l) && !strcmp(b, "mh0058") && l == 'j', "K -> %s %c", b, l);
    CHECK(!sa2v_mr_parse_path("Message/mh0010x.prs", b, sizeof b, &l), "unknown language letter");
    CHECK(!sa2v_mr_parse_path("Message/mh0010e.pak", b, sizeof b, &l), "not .prs");
    CHECK(!sa2v_mr_parse_path("e.prs", b, sizeof b, &l), "too short");
    CHECK(!sa2v_mr_parse_path("Message/averyveryverylongname0001e.prs", b, 8, &l), "base too long for cap");

    /* English, PlayStation names (the PS text pack) */
    expect(&LDR, 'e', "\fs12w150 \aPress the Circle button to \nuse them.\fw150 \aAgain!",
           "\fs12w150 \aPress the Triangle button to \nuse them.\fw150 \aAgain!", 1);
    expect(&NTR, 'e', "\aKeep the Circle button down a bit,\fw250 \athen let the Circle button go!",
           "\aKeep the Square button down a bit,\fw250 \athen let the Square button go!", 2);
    expect(&NTR, 'e', "\apress Circle Button\nand bounce", "\apress Square Button\nand bounce", 1);
    expect(&LDR, 'e', "\aPress the Circle-button.", "\aPress the Triangle-button.", 1);
    /* English, the game's letters (no PS pack) */
    expect(&LDR, 'e', "\aTap the B button for those.", "\aTap the Y button for those.", 1);
    expect(&NTR, 'e', "\aHold B Button to charge up", "\aHold X Button to charge up", 1);
    /* English: no button name -> unchanged */
    expect(&LDR, 'e', "\aA Circle of rings.\nBounce, B side, Bob's button", NULL, 0);
    expect(&LDR, 'e', "\aPress the A button to jump.", NULL, 0);
    expect(&LDR, 'e', "\aXCircle button, ACircle button", NULL, 0);     /* not at a word start */
    expect(&LDR, 'e', "\fB12 \atext", NULL, 0);                        /* inside a control code */
    /* other Latin languages: the standalone letter */
    expect(&LDR, 'f', "\aEssaie la touche B ici.", "\aEssaie la touche Y ici.", 1);
    expect(&LDR, 'g', "\aJetzt die B-Taste probieren.", "\aJetzt die Y-Taste probieren.", 1);
    expect(&NTR, 'g', "\aHalte Taste B gedr\xfc" "ckt.\aLass Taste B los", "\aHalte Taste X gedr\xfc" "ckt.\aLass Taste X los", 2);
    expect(&NTR, 's', "\aPulsa B en un salto. \xbf" "B?", "\aPulsa X en un salto. \xbf" "B?", 1);   /* 0xBF before B counts as a letter: kept */
    expect(&LDR, 'i', "\aProva il pulsante B qui.", "\aProva il pulsante Y qui.", 1);
    /* Spanish: "Y" opening a sentence would read as "and" */
    expect(&LDR, 's', "\aAqui. B para probar.", "\aAqui. El bot\xf3n Y para probar.", 1);
    expect(&LDR, 's', "\aPulsa B para probar.", "\aPulsa Y para probar.", 1);
    expect(&NTR, 's', "\aB para saltar.", "\aX para saltar.", 1);
    expect(&LDR, 'i', "\aBounce Attack e BB", NULL, 0);
    /* Japanese (Shift-JIS): full-width B -> Y / X; a 0x82 trail byte followed by 0x61 is not a full-width B */
    expect(&LDR, 'j', "\a\x82\x61 \x83\x7b\x83\x5e\x83\x93", "\a\x82\x78 \x83\x7b\x83\x5e\x83\x93", 1);
    expect(&NTR, 'j', "\a\x82\x61\x82\x61", "\a\x82\x77\x82\x77", 2);
    expect(&LDR, 'j', "\a\x83\x82\x61", NULL, 0);
    /* the Omochao note (English only) */
    expect(&NOTE, 'e', "\fs843w120 \aOne more thing...\fw300 \athe Square and Circle buttons are the same.\nPick one! \n",
           "\fs843w120 \aOne more thing...\fw300 \athe Square and Circle buttons are the same,\nbut not for Sonic and Shadow:\fw300 \a"
           "Circle button: Somersault.\nSquare button: Spin Dash and Bounce!", 1);
    expect(&NOTE, 'e', "\aOne more thing...\aX and B Buttons are the same.\nPick one!",
           "\aOne more thing...\aX and B Buttons are the same,\nbut not for Sonic and Shadow:\fw300 \a"
           "B button: Somersault.\nX button: Spin Dash and Bounce!", 1);
    expect(&NOTE, 'f', "\aX et B font pareil.", NULL, 0);
    expect(&NOTE, 'e', "\aNothing to see here.", NULL, 0);
    /* out buffer too small */
    { char o[8]; int sw; CHECK(sa2v_mr_edit(&LDR, 'e', "\aPress the Circle button to get them.", o, sizeof o, &sw) == -1, "small out -> -1"); }

    /* the rule table */
    CHECK(sa2v_mr_nrules >= 20, "rules %u", sa2v_mr_nrules);
    for (unsigned i = 0; i < sa2v_mr_nrules; i++) {
        const sa2v_mr_rule *r = &sa2v_mr_rules[i];
        CHECK(r->feature == SA2V_MR_LIGHTDASH || r->feature == SA2V_MR_NEWTRICKS, "rule %u feature", i);
        CHECK((r->feature == SA2V_MR_LIGHTDASH) == (r->target == 'Y'), "rule %u: Light Dash = Triangle, New Tricks = Square", i);
        CHECK(r->kind == SA2V_MR_SWAP || r->kind == SA2V_MR_SAMENOTE, "rule %u kind", i);
        for (unsigned j = 0; j < i; j++) CHECK(strcmp(sa2v_mr_rules[j].file, r->file) || sa2v_mr_rules[j].index != r->index, "rule %u duplicates %u", i, j);
        for (const char *c = r->file; *c; c++) CHECK(!(*c >= 'A' && *c <= 'Z'), "rule %u file not lower case", i);
    }
    CHECK(rule("mhsys", 51) && rule("mhsys", 51)->target == 'Y', "Light Shoes pickup is a Light Dash rule");
    CHECK(rule("mhsys", 50) && rule("mhsys", 50)->target == 'X', "Bounce Bracelet pickup is a New Tricks rule");
    CHECK(!rule("mh0058", 41), "the somersault stays on Circle (no rule)");
    CHECK(sa2v_mr_features(1, 0) == SA2V_MR_LIGHTDASH && sa2v_mr_features(0, 1) == SA2V_MR_NEWTRICKS && !sa2v_mr_features(0, 0), "features");
    printf("test_msgremap: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
