/* tests/test_gxm_standin.c: gxm/sa2v_gxm_standin.h, every input combination against an independent table (make test-gxm-standin). */
#include <stdio.h>
#include "sa2v_gxm_standin.h"
static int ref(int exists, int is_tex, int usable, int is_rt, int grey, int standin) {
    if (!exists) return standin ? SB_UNBOUND : SB_REFUSE;                  /* unknown id: dropped before 2026-11-16 */
    if (!is_tex) return usable ? SB_REFUSE : (standin ? SB_REFUSE : SB_REFUSE);   /* a buffer bound as a texture: always refused */
    if (usable) return SB_USE;                                             /* the stock image */
    if (is_rt) return standin ? SB_UNBOUND : SB_REFUSE;                    /* failed render target (shadow mask) */
    return grey ? SB_GREY : SB_REFUSE;                                     /* failed memory: TEXFALLBACK grey */
}
int main(void) {
    int bad = 0, n = 0;
    for (int m = 0; m < 64; m++) {
        const int e = m & 1, t = m >> 1 & 1, u = m >> 2 & 1, rt = m >> 3 & 1, g = m >> 4 & 1, s = m >> 5 & 1;
        const int got = sa2v_gxm_standin(e, t, e && u, e && rt, g, s), want = ref(e, t, e && u, e && rt, g, s);
        n++; if (got != want) { bad++; printf("FAIL exists %d tex %d usable %d rt %d grey %d standin %d: got %d want %d\n", e, t, u, rt, g, s, got, want); }
    }
    /* tex_standin=0 keeps the shipped behaviour exactly: only the grey TEXFALLBACK stands in */
    for (int m = 0; m < 32; m++) { const int e = m & 1, t = m >> 1 & 1, u = m >> 2 & 1, rt = m >> 3 & 1, g = m >> 4 & 1;
        const int old = (e && t && u) ? SB_USE : (e && t && !u && !rt && g) ? SB_GREY : SB_REFUSE;
        n++; if (sa2v_gxm_standin(e, t, e && u, e && rt, g, 0) != old) { bad++; printf("FAIL tex_standin=0 differs from the shipped rule (case %d)\n", m); } }
    printf("test_gxm_standin: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
