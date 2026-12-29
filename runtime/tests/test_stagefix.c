/* Host test of the stage pack registration (runtime/native/sa2v_stagefix.c). No game data: builds a tiny fake pack under the
 * folder given as argv[1] (default $TMPDIR) and leaves it there (project rule: tests never delete files).
 * Build/run: make -C runtime test-stagefix   (or: clang -O1 -Iruntime/native runtime/tests/test_stagefix.c runtime/native/sa2v_stagefix.c) */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../native/sa2v_stagefix.h"

int (*sa2v_vfs_redirect)(const char *, char *, size_t);

static int stage_on;   /* stands in for sa2v_skins.c's stage pack (hunt reskin / Extra Stages) */
int sa2v_skins_stage_owns(const char *rel) { return stage_on && strstr(rel, "landtx13") != NULL; }
static int fails;
static void check(int ok, const char *what) { if (!ok) { fprintf(stderr, "stagefix test FAILED: %s\n", what); fails++; } }
static void touch(const char *p) { FILE *f = fopen(p, "wb"); if (f) { fputs("x", f); fclose(f); } }

static int prev_calls;
static int prev_redirect(const char *rel, char *host, size_t cap) {      /* stands in for the skins / cutscene redirects */
    prev_calls++;
    if (!strcmp(rel, "resource/gd_PC/PRS/sonictex.pak")) { snprintf(host, cap, "skin"); return 1; }
    return 0;
}

int main(int argc, char **argv) {
    char root[400], d[460], f[520], host[600];
    const char *base = argc > 1 ? argv[1] : (getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    snprintf(root, sizeof root, "%s/sa2v-stagefix-test-%ld", base, (long)getpid());
    mkdir(root, 0700);
    snprintf(d, sizeof d, "%s/gd_PC", root); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/gd_PC/PRS", root); mkdir(d, 0700);
    snprintf(d, sizeof d, "%s/gd_PC/PRS/sub", root); mkdir(d, 0700);
    const char *files[] = { "PRS/landtx13.pak", "PRS/objtex_stg13.pak", "PRS/bgtex13.pak", "stg26_light.bin",
                            "PRS/notes.txt", "PRS/landtx13.prs", "landtx13.pak", "stg13.prs", "PRS/sub/x.pak" };
    for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) { snprintf(f, sizeof f, "%s/gd_PC/%s", root, files[i]); touch(f); }

    /* 1. option off: nothing installed, -1 */
    sa2v_vfs_redirect = prev_redirect;
    sa2v_stage_fix = 0;
    check(sa2v_stagefix_init(root, NULL) == -1, "off returns -1");
    check(sa2v_vfs_redirect == prev_redirect, "off leaves the VFS redirect untouched");
    check(!sa2v_stagefix_lookup("resource/gd_PC/PRS/landtx13.pak", host, sizeof host), "off: no lookup hit");

    /* 2. option on: 3 PAKs + 1 light file registered (txt, prs, root-level pak, sub-folder filtered) */
    sa2v_stage_fix = 1;
    check(sa2v_stagefix_init(root, NULL) == 4, "on registers exactly the 3 PRS/*.pak + 1 *_light.bin files");
    check(sa2v_vfs_redirect != prev_redirect && sa2v_vfs_redirect, "on installs the chained redirect");
    snprintf(f, sizeof f, "%s/gd_PC/PRS/landtx13.pak", root);
    check(sa2v_vfs_redirect("resource/gd_PC/PRS/landtx13.pak", host, sizeof host) && !strcmp(host, f), "land texture PAK");
    check(sa2v_vfs_redirect("resource\\GD_PC\\prs\\LANDTX13.PAK", host, sizeof host) && !strcmp(host, f), "case + backslash");
    {   /* a stage mod pack owns the file: the request goes on to the earlier redirect (the skins' table), other files stay ours */
        const int before = prev_calls;
        stage_on = 1;
        check(!sa2v_vfs_redirect("resource/gd_PC/PRS/landtx13.pak", host, sizeof host) && prev_calls == before + 1, "stage pack file not hidden by stagefix");
        check(sa2v_vfs_redirect("resource/gd_PC/PRS/bgtex13.pak", host, sizeof host), "a file the stage pack lacks is still served");
        stage_on = 0;
        check(sa2v_vfs_redirect("resource/gd_PC/PRS/landtx13.pak", host, sizeof host) && !strcmp(host, f), "pack off: stagefix again");
    }
    check(sa2v_vfs_redirect("./resource/gd_PC/PRS/landtx13.pak", host, sizeof host) && !strcmp(host, f), "leading ./");
    snprintf(f, sizeof f, "%s/gd_PC/stg26_light.bin", root);
    check(sa2v_vfs_redirect("resource/gd_PC/stg26_light.bin", host, sizeof host) && !strcmp(host, f), "light file");
    check(!sa2v_vfs_redirect("resource/gd_PC/landtx13.prs", host, sizeof host), "GVM .prs not served (the game takes the PAK first)");
    check(!sa2v_vfs_redirect("resource/gd_PC/PRS/landtx13.prs", host, sizeof host), "prs in PRS/ not served");
    check(!sa2v_vfs_redirect("resource/gd_PC/landtx13.pak", host, sizeof host), "pak outside PRS/ not served");
    check(!sa2v_vfs_redirect("resource/gd_PC/PRS/notes.txt", host, sizeof host), "txt not served");
    check(!sa2v_vfs_redirect("resource/gd_PC/PRS/sub/x.pak", host, sizeof host), "sub-folder not served");
    check(!sa2v_vfs_redirect("resource/gd_PC/EVENT/PRS/landtx13.pak", host, sizeof host), "EVENT path not served");
    check(!sa2v_vfs_redirect("resource/gd_PC/PRS/landtx10.pak", host, sizeof host), "file not in pack falls through");
    check(!sa2v_vfs_redirect("resource/gd_PC/stg13_light.bin", host, sizeof host), "light file not in pack falls through");
    prev_calls = 0;
    check(sa2v_vfs_redirect("resource/gd_PC/PRS/sonictex.pak", host, sizeof host) && !strcmp(host, "skin"), "chain reaches previous redirect");
    check(prev_calls == 1, "previous redirect asked once");
    unsigned served = sa2v_stagefix_served;
    sa2v_vfs_redirect("resource/gd_PC/PRS/bgtex13.pak", host, sizeof host);
    check(sa2v_stagefix_served == served + 1, "served counter");
    char tiny[8];
    check(!sa2v_stagefix_lookup("resource/gd_PC/PRS/landtx13.pak", tiny, sizeof tiny), "too small host buffer refused");

    /* 3. re-init: no self-chain (previous redirect asked once, not twice) */
    int (*mine)(const char *, char *, size_t) = sa2v_vfs_redirect;
    check(sa2v_stagefix_init(root, NULL) == 4, "re-init registers the same files");
    check(sa2v_vfs_redirect == mine, "re-init keeps one redirect");
    prev_calls = 0;
    sa2v_vfs_redirect("resource/gd_PC/PRS/nothing.pak", host, sizeof host);
    check(prev_calls == 1, "re-init: previous redirect asked once (no loop)");

    /* 4. empty pack: nothing installed */
    char empty[460]; snprintf(empty, sizeof empty, "%s/empty", root); mkdir(empty, 0700);
    sa2v_vfs_redirect = prev_redirect;
    check(sa2v_stagefix_init(empty, NULL) == 0, "empty pack registers 0");
    check(sa2v_vfs_redirect == prev_redirect, "empty pack installs nothing");
    check(!sa2v_stagefix_lookup("resource/gd_PC/PRS/landtx13.pak", host, sizeof host), "empty pack: no hit");

    if (fails) { fprintf(stderr, "stagefix test: %d FAILED\n", fails); return 1; }
    printf("stagefix test PASS (fixture %s)\n", root);
    return 0;
}
