/* host test of sa2v_engsub.c: a fake pack with some of the six files, lookups (case, slashes, other folders, missing files), chaining, option off */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "sa2v_engsub.h"
int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static int prev_hits;
static int prev(const char *rel, char *host, size_t cap) { (void)rel; prev_hits++; snprintf(host, cap, "prev"); return 1; }
static void touch(const char *p) { FILE *f = fopen(p, "w"); if (f) { fputs("x", f); fclose(f); } }
int main(void) {
    const char *R = "build/engsub_pack"; char p[300], host[400];
    mkdir("build", 0755); mkdir(R, 0755);
    snprintf(p, sizeof p, "%s/gd_PC", R); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/gd_PC/event", R); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/gd_PC/event/evmesH1.prs", R); touch(p);
    snprintf(p, sizeof p, "%s/gd_PC/event/evmesL2.prs", R); touch(p);
    snprintf(p, sizeof p, "%s/gd_PC/event/e0002_1.prs", R); touch(p);   /* not one of the six: never served */
    sa2v_vfs_redirect = prev;
    sa2v_eng_subfix = 0;
    CHECK(sa2v_engsub_init(R, NULL) == -1 && sa2v_vfs_redirect == prev);                       /* option off: nothing installed */
    sa2v_eng_subfix = 1;
    CHECK(sa2v_engsub_init(NULL, NULL) == -1);
    CHECK(sa2v_engsub_init("build/engsub_none", NULL) == 0 && sa2v_vfs_redirect == prev);      /* no files: nothing installed */
    CHECK(sa2v_engsub_init(R, NULL) == 2 && sa2v_vfs_redirect != prev);
    CHECK(sa2v_vfs_redirect("Resource\\gd_PC\\event\\evmesH1.prs", host, sizeof host) == 1 && strstr(host, "engsub_pack/gd_PC/event/evmesH1.prs"));
    CHECK(sa2v_vfs_redirect("resource/gd_pc/event/EVMESL2.PRS", host, sizeof host) == 1 && strstr(host, "evmesL2.prs") && sa2v_engsub_served == 2);
    prev_hits = 0;
    CHECK(sa2v_vfs_redirect("resource/gd_pc/event/evmesD1.prs", host, sizeof host) == 1 && !strcmp(host, "prev") && prev_hits == 1);   /* in the six, not in the pack */
    CHECK(sa2v_vfs_redirect("resource/gd_pc/event/e0002_1.prs", host, sizeof host) == 1 && !strcmp(host, "prev") && prev_hits == 2);
    CHECK(sa2v_vfs_redirect("resource/gd_pc/message/evmesH1.prs", host, sizeof host) == 1 && !strcmp(host, "prev") && prev_hits == 3);
    CHECK(sa2v_vfs_redirect("resource/gd_pc/event/evmesH10.prs", host, sizeof host) == 1 && !strcmp(host, "prev") && prev_hits == 4);   /* exact name only */
    CHECK(sa2v_engsub_lookup(NULL, host, sizeof host) == 0);
    CHECK(sa2v_engsub_lookup("resource/gd_pc/event/evmesH1.prs", host, 10) == 0);              /* buffer too small */
    printf("test_engsub: %s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
