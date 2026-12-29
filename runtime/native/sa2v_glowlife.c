/* Bounded diagnostics for the confirmed post-load replacement of the glow TX.
 * Original allocation, reset and reference-count operations run unchanged. */
#include <stdint.h>
#include <stdio.h>
#include "sa2v_guestcall.h"
#include "sa2v_mainmenu.h"

extern void (*sa2v_d3d9_diag_log)(const char *);
typedef struct { uint32_t entry, tx, gbix, er, tr, wrap; } GlowLife;
static int valid(uint32_t p, unsigned n) { return p >= 0x400000u && p <= 0xA000000u - n; }
static GlowLife snapshot(const uint8_t *g, uint32_t entry) {
    GlowLife x = {0};
    if (!entry) {
        const uint32_t names = gc_rd32(g + 0x1717DACu);
        if (valid(names, 72)) entry = gc_rd32(g + names + 68u);
    }
    x.entry = entry;
    if (!valid(entry, 24)) return x;
    x.tx = gc_rd32(g + entry + 12); x.er = gc_rd32(g + entry + 16);
    if (!valid(x.tx, 40)) return x;
    x.gbix = gc_rd32(g + x.tx); x.tr = gc_rd32(g + x.tx + 36); x.wrap = gc_rd32(g + x.tx + 32);
    return x;
}
static void record(const char *kind, uint32_t caller, uint32_t arg, GlowLife a, GlowLife b) {
    static unsigned n;
    if (!sa2v_d3d9_diag_log || n >= 64 || !a.entry ||
        (a.tx == b.tx && a.gbix == b.gbix && a.er == b.er && a.tr == b.tr && a.wrap == b.wrap)) return;
    char line[400];
    snprintf(line, sizeof line, "GLOWLIFE %s caller %08x arg %08x entry %08x tx %08x->%08x gbix %08x->%08x entryrefs %u->%u txrefs %u->%u wrap %08x->%08x",
             kind, caller, arg, a.entry, a.tx, b.tx, a.gbix, b.gbix, a.er, b.er, a.tr, b.tr, a.wrap, b.wrap);
    sa2v_d3d9_diag_log(line); ++n;
}
#define WATCH(fn, label, hasarg) \
void *__real_sub_##fn(void *, uint32_t, void *); \
void *__wrap_sub_##fn(void *state, uint32_t pc, void *memory) { \
    const uint32_t sp = gc_rd32((uint8_t *)state + GC_ESP); \
    const uint32_t caller = valid(sp, 8) ? gc_rd32((uint8_t *)memory + sp) : 0; \
    const uint32_t arg = (hasarg) && valid(sp, 8) ? gc_rd32((uint8_t *)memory + sp + 4) : 0; \
    const GlowLife a = snapshot(memory, 0); \
    void *result = __real_sub_##fn(state, pc, memory); \
    record(label, caller, arg, a, snapshot(memory, a.entry)); \
    return result; \
}
void *__real_sub_42f990(void *, uint32_t, void *);
void *__wrap_sub_42f990(void *state, uint32_t pc, void *memory) {
    sa2v_mainmenu_before_bank_reset(state, memory);
    const uint32_t sp = gc_rd32((uint8_t *)state + GC_ESP);
    const uint32_t caller = valid(sp, 8) ? gc_rd32((uint8_t *)memory + sp) : 0;
    const GlowLife a = snapshot(memory, 0);
    void *result = __real_sub_42f990(state, pc, memory);
    record("reset", caller, 0, a, snapshot(memory, a.entry));
    return result;
}
/* the list free 0x77F9F0 (cdecl (NJS_TEXLIST *), EAX = 1): the frontend texture-list cache (sa2v_mainmenu.c, menu_resident) may park it */
int sa2v_texcache_free_park(const void *memory, uint32_t list) __attribute__((weak));
void *__real_sub_77f9f0(void *, uint32_t, void *);
void *__wrap_sub_77f9f0(void *state, uint32_t pc, void *memory) {
    const uint32_t sp = gc_rd32((uint8_t *)state + GC_ESP);
    const uint32_t caller = valid(sp, 8) ? gc_rd32((uint8_t *)memory + sp) : 0;
    const uint32_t arg = valid(sp, 8) ? gc_rd32((uint8_t *)memory + sp + 4) : 0;
    if (arg && sa2v_texcache_free_park && sa2v_texcache_free_park(memory, arg)) return gc_return(state, memory, 1);
    const GlowLife a = snapshot(memory, 0);
    void *result = __real_sub_77f9f0(state, pc, memory);
    record("free-list", caller, arg, a, snapshot(memory, a.entry));
    return result;
}
WATCH(430a20, "allocate", 0)
