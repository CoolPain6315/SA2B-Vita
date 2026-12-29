/* sa2v_texslot.c: a global index hit becomes a miss unless switched off or the slot table is nearly full. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "../native/sa2v_guestcall.h"
#include "../native/sa2v_texslot.h"
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
void *__wrap_sub_42fad0(void *state, uint32_t pc, void *memory);
void (*sa2v_d3d9_diag_log)(const char *);
static uint32_t next_eax;
void *__real_sub_42fad0(void *s, uint32_t pc, void *m) { (void)pc; gc_wr32((uint8_t *)s + GC_EAX, next_eax); return m; }
int main(void) {
    static uint8_t state[4096]; uint8_t *g = calloc(1, 0x2700000);
    CHECK(g && !sa2v_texslot_keep_hit(1, 0) && !sa2v_texslot_keep_hit(1, 1919) && sa2v_texslot_keep_hit(1, 1920) && sa2v_texslot_keep_hit(0, 0));
    next_eax = 0xFFFFFFFFu; __wrap_sub_42fad0(state, 0, g);            /* a real miss stays a miss, nothing counted */
    CHECK(gc_rd32(state + GC_EAX) == 0xFFFFFFFFu && !sa2v_texslot_hits_private && !sa2v_texslot_hits_stock);
    next_eax = 7; gc_wr32(g + 0x025F0260u, 100); __wrap_sub_42fad0(state, 0, g);      /* a hit: miss */
    CHECK(gc_rd32(state + GC_EAX) == 0xFFFFFFFFu && sa2v_texslot_hits_private == 1);
    gc_wr32(g + 0x025F0260u, 1990); __wrap_sub_42fad0(state, 0, g);    /* nearly full: the game's reuse */
    CHECK(gc_rd32(state + GC_EAX) == 7u && sa2v_texslot_hits_stock == 1);
    sa2v_texslot_private = 0; gc_wr32(g + 0x025F0260u, 100); __wrap_sub_42fad0(state, 0, g);   /* run.cfg tex_private=0 */
    CHECK(gc_rd32(state + GC_EAX) == 7u && sa2v_texslot_hits_stock == 2);
    free(g); puts("test_texslot: all passed"); return 0;
}
