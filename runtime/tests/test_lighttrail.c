/* test_lighttrail.c: native/sa2v_lighttrail.c on a fake guest image (make test-lighttrail): the mini-event-end state machine, the
 * trail reset, the two display wrappers (option off = the original only, on = reset exactly on the frame after the camera-reset frame). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_guestcall.h"

extern int sa2v_lighttrail_fix;
int sa2v_lighttrail_step(int mini, uint32_t fc);
void sa2v_lighttrail_forget(void);
unsigned sa2v_lighttrail_reset(uint8_t *g, uint32_t task);
void sa2v_lighttrail_init(void (*log)(const char *line));
void *__wrap_sub_5b3f00(void *, uint32_t, void *); void *__wrap_sub_5b4090(void *, uint32_t, void *);

static unsigned checks, failed;
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
static uint8_t *G; static uint8_t ST[4096];
static int real_calls[2]; static uint32_t count_seen[2];
static const uint32_t TASK = 0x05000000u, BLK = 0x05000100u, REC0 = 0x05000200u, REC1 = 0x05000300u, ESP0 = 0x00100000u;
/* the originals: record what count the light module would have seen, then append 4 points as the stock draw does */
void *__real_sub_5b3f00(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[0]++; count_seen[0] = gc_rd32(G + REC0 + 0xC); if (!G[0x174AFF9]) gc_wr32(G + REC0 + 0xC, 4); return m; }
void *__real_sub_5b4090(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[1]++; count_seen[1] = gc_rd32(G + REC0 + 0xC); if (!G[0x174AFF9]) gc_wr32(G + REC0 + 0xC, 4); return m; }
static char logs[8][220]; static unsigned nlogs;
static void tlog(const char *l) { if (nlogs < 8) snprintf(logs[nlogs++], sizeof logs[0], "%s", l); }
static void display(int which, uint32_t fc, int mini) {
    gc_wr32(G + 0x174B03C, fc); G[0x174AFF9] = (uint8_t)mini;
    gc_wr32(ST + GC_ESP, ESP0); gc_wr32(G + ESP0 + 4, TASK);
    if (which) __wrap_sub_5b4090(ST, 0, G); else __wrap_sub_5b3f00(ST, 0, G);
}

int main(void) {
    G = calloc(1, 0x0A000000u);
    if (!G) return 1;
    gc_wr32(G + TASK + 0x38, BLK); gc_wr32(G + BLK, REC0); gc_wr32(G + BLK + 4, REC1);
    /* step: mini frames -> 0; the first frame after (camera reset) -> 0; every call of the next frame -> 1; later -> 0 */
    sa2v_lighttrail_forget();
    CHECK(sa2v_lighttrail_step(0, 10) == 0);                       /* never saw a mini-event */
    CHECK(sa2v_lighttrail_step(1, 30) == 0 && sa2v_lighttrail_step(1, 598) == 0);
    CHECK(sa2v_lighttrail_step(0, 599) == 0 && sa2v_lighttrail_step(0, 599) == 0);   /* the camera-reset frame: all its lights */
    CHECK(sa2v_lighttrail_step(0, 600) == 1 && sa2v_lighttrail_step(0, 600) == 1);   /* the next frame: every light */
    CHECK(sa2v_lighttrail_step(0, 601) == 0 && sa2v_lighttrail_step(0, 602) == 0);
    /* Vita frameskip: the next DISPLAYED frame can be several ticks later; a frame displayed twice still counts once */
    sa2v_lighttrail_forget();
    CHECK(sa2v_lighttrail_step(1, 500) == 0 && sa2v_lighttrail_step(0, 599) == 0 && sa2v_lighttrail_step(0, 609) == 1 && sa2v_lighttrail_step(0, 609) == 1 && sa2v_lighttrail_step(0, 610) == 0);
    /* reset: both records, only non-empty ones counted; a bad task / block pointer is ignored */
    gc_wr32(G + REC0 + 0xC, 5); gc_wr32(G + REC1 + 0xC, 0); gc_wr32(G + REC0 + 8, 3);
    CHECK(sa2v_lighttrail_reset(G, TASK) == 1 && gc_rd32(G + REC0 + 0xC) == 0 && gc_rd32(G + REC0 + 8) == 3);
    CHECK(sa2v_lighttrail_reset(G, 0x100) == 0 && sa2v_lighttrail_reset(G, TASK + 0x1000) == 0);

    /* wrappers, option on: mini-event (stock skips the light), camera-reset frame 599 appends 4 points, frame 600 starts empty */
    sa2v_lighttrail_forget(); sa2v_lighttrail_fix = 1; sa2v_lighttrail_init(tlog);
    gc_wr32(G + REC0 + 0xC, 0);
    display(1, 30, 1); display(1, 598, 1);
    CHECK(real_calls[1] == 2 && gc_rd32(G + REC0 + 0xC) == 0);
    display(1, 599, 0); CHECK(count_seen[1] == 0 && gc_rd32(G + REC0 + 0xC) == 4);   /* the reset frame's points */
    display(1, 600, 0); CHECK(count_seen[1] == 0);                                   /* dropped before the original ran */
    display(1, 601, 0); CHECK(count_seen[1] == 4);                                   /* normal again */
    CHECK(real_calls[1] == 5 && nlogs >= 2 && strstr(logs[1], "LIGHTTRAIL fc 600 (mini-event ended at fc 599)") && strstr(logs[1], "0x5B4090"));
    /* the other display (GLIGHT 0x5B3F00) shares the state machine */
    sa2v_lighttrail_forget();
    display(0, 40, 1); display(0, 599, 0); display(0, 600, 0);
    CHECK(real_calls[0] == 3 && count_seen[0] == 0);
    /* option off: stock (the reset frame's points survive into frame 600) */
    sa2v_lighttrail_forget(); sa2v_lighttrail_fix = 0;
    display(1, 30, 1); display(1, 599, 0); display(1, 600, 0);
    CHECK(count_seen[1] == 4 && real_calls[1] == 8);
    printf("test_lighttrail: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
