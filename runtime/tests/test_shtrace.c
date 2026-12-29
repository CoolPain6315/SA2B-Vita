/* test_shtrace.c: the Security Hall piece trace (native/sa2v_shtrace.c): off = silent passthrough; on = one line per event, the "!" alert once per burst, one PIECE line per task.   make -C runtime test-shtrace */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static char lines[64][400]; static int nl; static int real_calls;
static void logf_(const char *m) { if (nl < 64) { snprintf(lines[nl], sizeof lines[0], "%s", m); nl++; } }
void (*sa2v_chaoprize_log)(const char *line) = logf_;
uint32_t sa2v_glue_call_on(void *s, uint32_t fn, unsigned n, const uint32_t *a) { (void)s; (void)fn; (void)n; (void)a; return 0; }
#define REAL(va) void *__real_sub_##va(void *s, uint32_t pc, void *m) { (void)s; (void)pc; real_calls++; return m; }
REAL(73b3e0) REAL(6d0530) REAL(73aec0) REAL(73a450) REAL(6d0650) REAL(6d0760)
extern int sa2v_shtrace;
void *__wrap_sub_73b3e0(void *, uint32_t, void *); void *__wrap_sub_6d0530(void *, uint32_t, void *); void *__wrap_sub_73aec0(void *, uint32_t, void *); void *__wrap_sub_73a450(void *, uint32_t, void *); void *__wrap_sub_6d0650(void *, uint32_t, void *); void *__wrap_sub_6d0760(void *, uint32_t, void *);
void sa2v_shtrace_piece(void *state, uint8_t *g, uint32_t task);
int main(void) {
    uint8_t *g = calloc(1, 0x0A000000u), *st = calloc(1, 4096);
    gc_wr32(st + GC_ESP, 0x00700000u); gc_wr32(g + 0x00700000u + 4u, 0x1008); gc_wr32(g + 0x174B03Cu, 100);
    sa2v_shtrace = 0;
    __wrap_sub_73b3e0(st, 0, g); __wrap_sub_6d0530(st, 0, g); __wrap_sub_73aec0(st, 0, g); __wrap_sub_73a450(st, 0, g);
    CHECK(real_calls == 4 && nl == 0);                       /* off: the originals, no line */
    sa2v_shtrace = 1;
    __wrap_sub_73b3e0(st, 0, g); CHECK(nl == 1 && strstr(lines[0], "COLLECT") && strstr(lines[0], "00001008"));
    __wrap_sub_6d0530(st, 0, g); __wrap_sub_73aec0(st, 0, g); CHECK(nl == 3 && real_calls == 7);
    nl = 0; for (int f = 100; f < 160; f++) { gc_wr32(g + 0x174B03Cu, f); __wrap_sub_73a450(st, 0, g); }   /* the alert drawn every frame for 60 frames: one line */
    CHECK(nl == 1 && strstr(lines[0], "BANG"));
    gc_wr32(g + 0x174B03Cu, 400); __wrap_sub_73a450(st, 0, g); CHECK(nl == 2);                          /* a later alert: a new line */
    /* the PIECE line: once per task, with the model and texture read from the stock tables */
    nl = 0; const uint32_t task = 0x00500000u, work = 0x00500100u, model = 0x00510000u, vl = 0x00520000u, tl = 0x00530000u, ent = 0x00531000u, nm = 0x00532000u;
    gc_wr32(g + task + 0x34u, work); gc_wr32(g + work + 8u, 0x0000u); gc_wr32(g + 0x00B43240u, model); gc_wr32(g + 0x00B43258u, tl);
    gc_wr32(g + model, vl); gc_wr32(g + vl + 4u, 44u << 16); gc_wr32(g + tl, ent); gc_wr32(g + ent, nm); memcpy(g + nm, "miu64_sh013", 12);
    sa2v_shtrace_piece(st, g, task); sa2v_shtrace_piece(st, g, task);
    CHECK(nl == 1 && strstr(lines[0], "PIECE") && strstr(lines[0], "vertices 44") && strstr(lines[0], "miu64_sh013"));
    /* the get-sign trace is always on: one line when a task is first seen, then one per 30 frames */
    sa2v_shtrace = 0; nl = 0; gc_wr32(st + GC_ESP, 0x00700000u); gc_wr32(g + 0x00700000u + 4u, 0x00500000u);
    for (int f = 200; f < 300; f++) { gc_wr32(g + 0x174B03Cu, f); __wrap_sub_6d0650(st, 0, g); }
    CHECK(nl == 4 && strstr(lines[0], "GETSIGN main") && strstr(lines[0], "task 00500000"));
    __wrap_sub_6d0760(st, 0, g); CHECK(nl == 5 && strstr(lines[4], "GETSIGN display"));
    printf("test_shtrace: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
