/* test_clockprobe.c: host checks for runtime/native/sa2v_clockprobe.c (run.cfg clock_probe=, read-only probe).
 * 1) the latency chain is ONE cycle through every 64-byte cell (Sattolo), for several block sizes;
 * 2) mode 0 prints nothing; mode 1 prints the clocks line, the 4 cached sizes, the 2 uncached types and "done". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
uint32_t sa2v_clockprobe_chain_len(void *p, uint32_t n);
void sa2v_clockprobe_boot(int mode, int late_at_s, void (*sink)(const char *));
static int lines, cached, unc, done, clocks, fail;
static void sink(const char *l) {
    lines++;
    if (strncmp(l, "CLKPROBE ", 9)) fail++;
    if (strstr(l, "clocks boot")) clocks++;
    if (strstr(l, " user_rw ") && strstr(l, "dependent load")) cached++;
    if (strstr(l, "user_rw_uncache") || strstr(l, "cdram_rw")) unc++;
    if (strstr(l, ": done in")) done++;
    printf("  %s\n", l);
}
int main(void) {
    int bad = 0, checks = 0;
    static const uint32_t sz[] = { 128, 4096, 16u << 10, 1u << 20 };
    for (unsigned i = 0; i < sizeof sz / sizeof sz[0]; i++) {
        void *p = malloc(sz[i]);
        uint32_t len = sa2v_clockprobe_chain_len(p, sz[i]);
        checks++; if (len != sz[i] / 64u) { printf("FAIL chain %u bytes: cycle %u of %u cells\n", sz[i], len, sz[i] / 64u); bad++; }
        free(p);
    }
    sa2v_clockprobe_boot(0, 0, sink);
    checks++; if (lines) { printf("FAIL mode 0 printed %d lines\n", lines); bad++; }
    sa2v_clockprobe_boot(1, 0, sink);
    checks++; if (clocks != 1 || cached != 4 || unc != 2 || done != 1 || fail) {
        printf("FAIL mode 1: clocks %d cached %d uncached %d done %d bad prefix %d\n", clocks, cached, unc, done, fail); bad++; }
    printf("test_clockprobe: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
