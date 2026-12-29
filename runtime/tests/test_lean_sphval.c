/* Host test of the lean sph_val (runtime/native/sa2v_setnat.c, fastr24 group LEAN_G_SET): sph_val_sel with the key on must return exactly what the
 * exact sph_val returns for every input, with the OFC/UFC redo catching the out-of-range cases. The test includes the native's source so the
 * static functions are the shipped ones.
 *   clang -O1 -w -Ibuild/x87sem -Iruntime/native -Iruntime/platform -include build/x87sem/offsets_host.h \
 *     runtime/tests/test_lean_sphval.c -Wl,-undefined,dynamic_lookup -o build/test_lean_sphval && build/test_lean_sphval [N]
 * Mutants: SA2V_LEAN_MUT=1 swaps the lean answer (t > r2 inverted at the last test): the comparison must report differences. */
#include <stdint.h>
volatile uint32_t sa2v_cur_fn;   /* the profiler marker the native extern-declares */
#include "../native/sa2v_setnat.c"
#include <stdio.h>
#include <stdlib.h>
static uint64_t rs = 0x243F6A8885A308D3ull;
static uint64_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static float rfl(int lo, int hi) {   /* random float, unbiased exponent in [lo, hi] */
    const uint32_t m = (uint32_t)rnd() & 0x7FFFFFu; const int e = lo + (int)(rnd() % (uint64_t)(hi - lo + 1)) + 127;
    uint32_t u = ((uint32_t)(rnd() & 1) << 31) | ((uint32_t)(e < 0 ? 0 : e > 254 ? 254 : e) << 23) | m; float f; memcpy(&f, &u, 4); return f;
}
int main(int argc, char **argv) {
    const long N = argc > 1 ? atol(argv[1]) : 5000000;
    static u8 g[0x1000];
    long same = 0, diff = 0, redo0 = 0, diff_noflag = 0, hits = 0;
    const int win[][2] = {{-10, 10}, {-40, 40}, {-70, 70}, {-120, 120}, {-126, 127}, {-149, -100}, {40, 127}};
    sa2v_fastr24 = 1;
    for (long i = 0; i < N; i++) {
        const int *w = win[i % 7];
        float p[3]; for (int k = 0; k < 3; k++) p[k] = rfl(w[0], w[1]);
        if ((rnd() & 31) == 0) p[rnd() % 3] = 0;
        memcpy(g + 0x100, p, 12);
        const float fx = rfl(w[0], w[1]), fy = rfl(w[0], w[1]), fz = rfl(w[0], w[1]);
        float r2 = rfl(w[0], w[1]); if (r2 < 0) r2 = -r2;
        const uint32_t ex = sph_val(g, 0x100, fx, fy, fz, r2, 1);
        sa2v_lean_redo[LEAN_GI(LEAN_G_SET)] = 0;
        lean_setcsr(lean_csr() & ~LEAN_FM);
        const uint32_t ln = sph_val_sel(g, 0x100, fx, fy, fz, r2, 1);
        const int redo = sa2v_lean_redo[LEAN_GI(LEAN_G_SET)] != 0;
        redo0 += redo; hits += ex;
        if (ex == ln) same++; else { diff++; if (diff < 5) printf("DIFF p=%g %g %g f=%g %g %g r2=%g exact=%u lean=%u redo=%d\n", p[0], p[1], p[2], fx, fy, fz, r2, ex, ln, redo); }
    }
    printf("sph_val_sel(lean on) vs sph_val(exact): %ld calls, %ld hits (answer 1), %ld differ (must be 0); exact redo taken %ld times\n", N, hits, diff, redo0);
    const int ok = diff == 0 && redo0 > 0 && hits > 0;
    printf("%s\n", ok ? "PASS" : "FAIL");
    (void)same; (void)diff_noflag;
    return ok ? 0 : 1;
}
