/* test_shieldhide.c: native/sa2v_shieldhide.c on a fake guest image (G1: item-box shield hidden while Super). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_guestcall.h"
#include "sa2v_shieldhide.h"
#define CHECK(e) do { ++checks; if (!(e)) { ++failed; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)
static unsigned checks, failed;
#define MEMSZ 0x00200000u
static uint8_t *G; static uint8_t ST[4096];
static int super_on[2]; static int real_calls[4];
int sa2v_super_player_active(int p) { return p >= 0 && p < 2 && super_on[p]; }
void *__real_sub_753e30(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[0]++; return m; }
void *__real_sub_753580(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[1]++; return m; }
void *__real_sub_753d40(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[2]++; return m; }
void *__real_sub_7533e0(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls[3]++; return m; }
void *__wrap_sub_753d40(void *, uint32_t, void *);
void *__wrap_sub_7533e0(void *, uint32_t, void *);
void *__wrap_sub_753e30(void *, uint32_t, void *);
void *__wrap_sub_753580(void *, uint32_t, void *);
#define TASK 0x00010000u
#define DATA 0x00011000u
#define STK  0x00100000u
static void setup(int player) {
    memset(G, 0, MEMSZ);
    gc_wr32(G + TASK + 0x34, DATA);
    G[DATA + 1] = (uint8_t)player;
    gc_wr32(ST + GC_ESP, STK);
    gc_wr32(G + STK, 0x00753EB0u);          /* return address */
    gc_wr32(G + STK + 4, TASK);             /* task* */
}
int main(void) {
    G = calloc(1, MEMSZ);
    sa2v_shieldhide_guest_hi = MEMSZ;
    for (int w = 0; w < 4; w++) {
        void *(*fn)(void *, uint32_t, void *) = w == 0 ? __wrap_sub_753e30 : w == 1 ? __wrap_sub_753580 : w == 2 ? __wrap_sub_753d40 : __wrap_sub_7533e0;
        for (int p = 0; p < 2; p++) {
            memset(real_calls, 0, sizeof real_calls); sa2v_shieldhide_skipped = 0;
            super_on[0] = super_on[1] = 0;
            setup(p); CHECK(fn(ST, 0, G) == G);                        /* not Super: the stock display runs */
            CHECK(real_calls[w] == 1 && gc_rd32(ST + GC_ESP) == STK && sa2v_shieldhide_skipped == 0);
            super_on[p] = 1;
            setup(p); CHECK(fn(ST, 0, G) == G);                        /* owner Super: skipped, return address popped */
            CHECK(real_calls[w] == 1 && gc_rd32(ST + GC_ESP) == STK + 4u && sa2v_shieldhide_skipped == 1);
            super_on[p] = 0; super_on[1 - p] = 1;
            setup(p); fn(ST, 0, G);                                     /* the OTHER player is Super: this owner's shield stays */
            CHECK(real_calls[w] == 2 && gc_rd32(ST + GC_ESP) == STK);
        }
    }
    /* defensive: bad task / data pointers and an out-of-window stack run the stock display */
    super_on[0] = super_on[1] = 1; memset(real_calls, 0, sizeof real_calls);
    setup(0); gc_wr32(G + STK + 4, 0);                CHECK(sa2v_shieldhide_decide(G, 0) == 0);
    setup(0); gc_wr32(G + TASK + 0x34, 0);            CHECK(sa2v_shieldhide_decide(G, TASK) == 0);
    setup(0); gc_wr32(G + TASK + 0x34, MEMSZ - 1u);   CHECK(sa2v_shieldhide_decide(G, TASK) == 0);
    setup(0); G[DATA + 1] = 7;                        CHECK(sa2v_shieldhide_decide(G, TASK) == 0);   /* player index out of range */
    setup(0); G[DATA + 1] = 0xFF;                     CHECK(sa2v_shieldhide_decide(G, TASK) == 0);
    setup(0); gc_wr32(ST + GC_ESP, MEMSZ);            CHECK(__wrap_sub_753e30(ST, 0, G) == G && real_calls[0] == 1);
    setup(0); CHECK(sa2v_shieldhide_decide(G, TASK) == 1);
    free(G);
    printf("shieldhide: %u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
