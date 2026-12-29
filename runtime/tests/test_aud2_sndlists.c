/* test_aud2_sndlists.c: host test of the AUD2SND diagnostic in runtime/native/sa2v_aud2_shim.c (snd_lists_log, 2026-11-17).
 * Includes the shim itself (translated bodies stubbed) and feeds snd_lists_log a synthetic guest image: SoundInfo at [0x1A55874] with the
 * +0x840..+0x85C id lists, CurrentLevel at 0x1934B70. Checks: first call logs, a changed list logs at once as CHANGE, the Chao World level with
 * the stage's +0x844 list is flagged BAD (the tester bug), the garden's own list is ok, an unchanged state stays quiet between periodic lines.
 *   make -C runtime test-aud2-sndlists */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../native/sa2v_aud2_shim.c"

void *__remill_function_call(void *state, uint32_t pc, void *memory) { (void)state; (void)pc; return memory; }
int sa2v_audio_native;
uint32_t sa2v_snd_mid_drains;
#define STUB(x) void *tsx_##x(void *a, uint32_t b, void *c) { (void)a; (void)b; return c; }
STUB(83b820) STUB(83c190) STUB(83c2b0) STUB(8355b0) STUB(83cc00) STUB(83ca30) STUB(83c880) STUB(831180) STUB(83bfa0) STUB(83c0c0)
STUB(83b9e0) STUB(83bf00) STUB(83ccc0) STUB(83b8e0) STUB(83bc50) STUB(83bc80) STUB(83bcc0) STUB(83bd40) STUB(83bdc0) STUB(83bec0)
STUB(82f6c0) STUB(82f7d0) STUB(82ff50) STUB(82ff80) STUB(830260) STUB(8302c0) STUB(830350)

static int fails;
static void check(int ok, const char *what) { if (!ok) { fails++; fprintf(stderr, "sndlists test FAILED: %s\n", what); } }

static uint8_t *G;
static void w32(uint32_t va, uint32_t v) { memcpy(G + va, &v, 4); }
static void pass16(void) { for (int i = 0; i < 16; i++) snd_lists_log(G); }

int main(void) {
    setenv("SA2V_AUD2_LOG", "1", 1);
    G = calloc(1, 0x02000000);
    const uint32_t si = 0x01000000u;
    w32(0x01A55874u, si);
    w32(si + 0x840u, 0x008AC908u); w32(si + 0x844u, 0x008ACA38u); w32(si + 0x848u, 0x008AC7F8u);
    G[0x01934B70u] = 13;                                   /* City Escape */
    char path[] = "/tmp/sndlists.XXXXXX"; int fd = mkstemp(path); close(fd);
    fflush(stderr); int save = dup(2); freopen(path, "w", stderr);
    pass16();                                              /* first call: CHANGE, list1_ok 1 */
    pass16();                                              /* unchanged, not the 256th pass: silent */
    G[0x01934B70u] = 90; w32(si + 0x844u, 0x008A67C8u);    /* garden entered, its own list */
    pass16();                                              /* CHANGE, ok */
    w32(si + 0x844u, 0x008ACA38u);                         /* what a Chao World costume swap used to leave behind */
    pass16();                                              /* CHANGE, BAD */
    for (int i = 0; i < 20; i++) pass16();                 /* unchanged: only the periodic line (every 256th pass) */
    fflush(stderr); dup2(save, 2);
    FILE *f = fopen(path, "r"); char line[400]; int n = 0, chg = 0, per = 0, bad = 0, okl = 0;
    while (f && fgets(line, sizeof line, f)) {
        n++;
        if (strstr(line, "AUD2SND CHANGE")) chg++;
        if (strstr(line, "AUD2SND periodic")) per++;
        if (strstr(line, "BAD")) bad++;
        if (strstr(line, "list1_ok 1")) okl++;
    }
    if (f) fclose(f);
    unlink(path);
    check(chg == 3, "three CHANGE lines (first sight, garden list, stage list in the garden)");
    check(bad >= 1 && bad == 1 + per, "the stage list in the garden is flagged BAD (and again on each periodic line while it stays)");
    check(okl == 2, "the first and the garden's own lists are list1_ok 1");
    check(per >= 1, "at least one periodic line while unchanged for 256+ passes");
    printf("test_aud2_sndlists: %d lines (%d CHANGE, %d periodic, %d BAD), %d failed\n", n, chg, per, bad, fails);
    return fails != 0;
}
