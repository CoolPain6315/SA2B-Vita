/* r24 helper (2026-10-31): the counters of tools/x87sem/r24/count_patch.py (host harness only) */
#include <stdio.h>
#include <stdlib.h>
unsigned long long sa2v_r24_n[3 * 64];
void sa2v_r24_fn_dump(void);
void sa2v_r24_dump(const char *tag, unsigned frame) {
    printf("R24CNT %s frame %u", tag, frame);
    for (int i = 0; i < 3 * 64; i++) if (sa2v_r24_n[i]) printf(" %d:%llu", i, sa2v_r24_n[i]);
    printf("\n"); fflush(stdout);
    if (tag[1] == 'f') sa2v_r24_fn_dump();
}
/* perfn mode: counts by the sampler's current guest function (sa2v_cur_fn, set at native entry and after each call) */
extern volatile unsigned sa2v_cur_fn;
static unsigned fn_key[4096]; static unsigned long long fn_n[4096][2];
void sa2v_r24_fn(unsigned k) {
    unsigned f = sa2v_cur_fn, h = (f * 2654435761u) >> 20;
    while (fn_key[h] && fn_key[h] != f) h = (h + 1) & 4095;
    fn_key[h] = f; fn_n[h][k != 0]++;
}
void sa2v_r24_fn_dump(void) {   /* from sa2v_r24_dump("off"): the harness exits with _exit */
    FILE *o = getenv("SA2V_R24_FN") ? fopen(getenv("SA2V_R24_FN"), "w") : NULL;
    for (int i = 0; o && i < 4096; i++) if (fn_key[i]) fprintf(o, "%x %llu %llu\n", fn_key[i], fn_n[i][0], fn_n[i][1]);
    if (o) fclose(o);
}
