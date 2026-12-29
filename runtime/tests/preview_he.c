/* preview_he.c: Mac-side layout preview of the Chao Doctor chart (native/sa2v_chaoext_he.c, the REAL layout code) with every guest call stubbed to a "D" line;
 * tools/chaoext/preview_he.py composites the lines over the chart window (quad table of the exe) = a layout proof, not the game's textures.
 * Usage: preview_he MODE   MODE: chart | held | dna | nolife (lifespan off)   Env PV_ART=0: pack missing (words instead of glyphs). Compile with -DHE_SRC='"path/to/sa2v_chaoext_he.c"'. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_chaoext.h"
#include "sa2v_menu.h"
#include "sa2v_chaoext_art.h"

sa2v_options_t sa2v_opt;
static uint8_t *G;
static int pv_art = 1;
int sa2v_cx_on(int v) { return v != 0; }
void sa2v_menu_sound(void *s, int id) { (void)s; (void)id; }
int sa2v_cxa_ready(void) { return pv_art; }
int sa2v_cxa_draw(void *s, uint8_t *g, int id, float x, float y, float z, float k) { (void)s; (void)g; (void)z; printf("D SPR %d %.2f %.2f %.4f\n", id, x, y, k); return pv_art; }
int sa2v_cxa_draw_screen(void *s, uint8_t *g, int id, int x, int y, int w, int h, float z) { (void)s; (void)g; (void)z; printf("D SCR %d %d %d %d %d\n", id, x, y, w, h); return pv_art; }
static float fl(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned n, const uint32_t *a) {
    const uint32_t eax = gc_rd32((uint8_t *)state + GC_EAX), ecx = gc_rd32((uint8_t *)state + GC_ECX);
    switch (fn) {
    case 0x00583C60u: break;
    case 0x0042D6D0u: printf("D TEX %u\n", eax); break;
    case 0x00583F50u: { int16_t q[8]; memcpy(q, G + eax, 16); printf("D QUAD %d %d %d %d %d %d %d %d %08X\n", q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], ecx); break; }
    case 0x0058D880u: printf("D TEXT %.1f %.1f %.1f %.1f %u %s\n", fl(a[0]), fl(a[1]), fl(a[2]), fl(a[3]), a[4], (char *)G + ecx); break;
    case 0x00536770u: printf("D BAR %u %.1f %.1f %.1f %.1f\n", eax, fl(a[0]), fl(a[1]), fl(a[2]), fl(a[3])); break;
    case 0x005369F0u: printf("D NUM %u %.1f %.1f\n", eax, fl(a[0]), fl(a[1])); break;
    case 0x00536BE0u: { char nm[8] = {0}; memcpy(nm, G + a[0], 7); printf("D NAME %s %.1f %.1f\n", nm, fl(a[1]), fl(a[2])); break; }
    default: printf("D CALL %08X\n", fn);
    }
    (void)n; return 0;
}
void *__real_sub_58db70(void *s, uint32_t pc, void *m) { (void)pc; printf("D REAL\n"); return gc_return(s, m, 0); }
void *__real_sub_58ea40(void *s, uint32_t pc, void *m) { (void)pc; return gc_return(s, m, 0); }
#include HE_SRC

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "chart";
    if (getenv("PV_ART") && !strcmp(getenv("PV_ART"), "0")) pv_art = 0;
    G = calloc(1, 0x02700000u);
    uint8_t *st = calloc(1, 8192);
    gc_wr32(st + GC_ESP, 0x01000000u);
    gc_wr32(G + 0x01000000u + 4u, 0x300000u);                  /* argument: HealthCenter* */
    FILE *f = fopen("build/he_quads.bin", "rb"); if (!f || fread(G + 0x008A1DC0u, 16, 75, f) != 75) { fprintf(stderr, "build/he_quads.bin missing\n"); return 1; }
    fclose(f);
    const uint32_t hc = 0x300000u, task = 0x310000u, twp = 0x320000u, p = 0x019F6EC4u;
    G[hc + 0x14] = 1; G[hc + 0x15] = 0; gc_wr32(G + hc + 8, task); gc_wr32(G + task + 0x34, twp); gc_wr32(G + twp + 0x5C, p);
    memcpy(G + p + 0x12, "Cheese\0", 7);
    const uint8_t gr[5] = { 3, 2, 1, 4, 0 }, lv[5] = { 99, 54, 99, 99, 12 };
    memcpy(G + p + 0x28, gr, 5); memcpy(G + p + 0x30, lv, 5);
    gc_wr16(G + p + 0x8A, 2600); gc_wr16(G + p + 0x8E, 0); G[p + 0x4A4] = 3; G[p + 0x4A5] = 2;
    gc_wr32(G + 0x0174B05Cu, 25000);
    const char *nm[6] = { "Mamma", "Papa", "Gran", "Grandpa", "Nana", "" };
    const uint16_t off[6] = { 0x464, 0x46C, 0x474, 0x47C, 0x484, 0x48C };
    for (int i = 0; i < 6; i++) memcpy(G + p + off[i], nm[i], strlen(nm[i]));
    sa2v_opt.cx_rename = sa2v_opt.cx_doctor = sa2v_opt.cx_dna = 1; sa2v_opt.cx_lifespan = strcmp(mode, "nolife") != 0;
    if (!strcmp(mode, "held")) gc_wr32(G + HE_HELD, 0x200u);
    if (!strcmp(mode, "dna")) gc_wr32(G + HE_HELD, 0x20u);
    if (!strcmp(mode, "none")) { memset(G + p + 0x30, 1, 5); }
    printf("D MODE %s\n", mode);
    __wrap_sub_58db70(st, 0, G);
    return 0;
}
