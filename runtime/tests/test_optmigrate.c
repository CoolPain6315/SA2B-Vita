/* test_optmigrate.c: config version migration (cfgver): pinned old defaults are dropped once, later pins stay.   make -C runtime test-optmigrate */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "sa2v_options.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static void wr(const char *p, const char *t) { FILE *f = fopen(p, "wb"); fputs(t, f); fclose(f); }
int main(void) {
    char path[64]; snprintf(path, sizeof path, "/tmp/test_optmigrate_%d.cfg", (int)getpid());
    /* an old file (no cfgver) pinning the old defaults and a value Jast really chose */
    wr(path, "version=2\nmode=modern\nsuper_unlock=1\nemerald_sound=0\n# your changes per game version\nmodern.super_unlock=1\nmodern.emerald_sound=0\nmodern.emerald_draw=63\nmodern.emerald_trace=1\n");
    sa2v_options_load(path, NULL);
    CHECK(sa2v_opt.emerald_sound == 1);                    /* the new default */
    CHECK(sa2v_opt.emerald_draw == 255);                   /* the 3D emerald bit */
    CHECK(sa2v_opt.super_unlock == 3);                     /* the old default pin goes: all 7 emeralds */
    CHECK(sa2v_opt.emerald_trace == 0);
    CHECK(sa2v_opt.cfg_version == SA2V_OPT_CFGVER);
    CHECK(sa2v_options_save(&sa2v_opt, path) == 0);
    /* the saved file carries cfgver and no pinned emerald_sound; reload keeps a LATER deliberate pin */
    char buf[8192]; FILE *f = fopen(path, "rb"); size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    CHECK(strstr(buf, "cfgver=1") && !strstr(buf, "modern.emerald_sound"));
    wr(path, "version=2\ncfgver=1\nmode=modern\n# your changes per game version\nmodern.emerald_sound=0\nmodern.emerald_draw=63\n");
    sa2v_options_load(path, NULL);
    CHECK(sa2v_opt.emerald_sound == 0 && sa2v_opt.emerald_draw == 63);
    /* no file: defaults, current version */
    unlink(path); sa2v_options_load(path, NULL);
    CHECK(sa2v_opt.emerald_sound == 1 && sa2v_opt.emerald_draw == 255);
    printf("test_optmigrate: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
