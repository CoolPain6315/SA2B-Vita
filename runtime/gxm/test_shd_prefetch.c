/* Host test of sa2v_shd_prefetch.h (exactness + thread safety):
 *   cc -std=c11 -O2 -Wall -Wextra -pthread -I. test_shd_prefetch.c -o /tmp/t && /tmp/t <shader cache dir> <scratch dir>
 * Every file of the cache dir is listed (plus missing names); a fill thread runs while 4 reader threads look paths up over
 * and over; each served copy must equal the raw read byte for byte (incl. the trailing 0), absent files must stay absent,
 * and an invalidated file is never served after spf_invalidate returns (a rewritten file in the scratch dir). */
#include <stdio.h>
#include <stdlib.h>
static void *a16(size_t n) { void *p = NULL; return posix_memalign(&p, 16, n) ? NULL : p; }
#define SPF_ALLOC16(n) a16(n)
#include "sa2v_shd_prefetch.h"
#include <dirent.h>
#include <pthread.h>
#include <sys/time.h>
#include <unistd.h>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; if (fails < 20) printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static uint8_t *raw(const char *path, unsigned *size) {   /* = read_file_raw: 16-aligned, n + 1 bytes, trailing 0 */
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = a16((size_t)n + 1); size_t got = b ? fread(b, 1, (size_t)n, f) : 0;
    if (b) { b[got] = 0; if (size) *size = (unsigned)got; }
    fclose(f); return b;
}
static uint32_t now(void) { struct timeval tv; gettimeofday(&tv, NULL); return (uint32_t)(tv.tv_sec * 1000000 + tv.tv_usec); }
static uint8_t *slow_raw(const char *path, unsigned *size) { usleep(200); return raw(path, size); }   /* card-like latency: lookups race the fill */
static spf_tab T; static char names[4096][SPF_PATH]; static int nn; static volatile int stop;
static volatile long served, misses, bad;
static void *reader(void *arg) {
    unsigned seed = (unsigned)(uintptr_t)arg;
    while (!stop) {
        seed = seed * 1103515245u + 12345u;
        const char *p = names[(seed >> 8) % (unsigned)nn];
        uint8_t *b = NULL; unsigned sz = 0; int listed;
        if (spf_take(&T, p, &b, &sz, &listed)) {
            unsigned rs = 0; uint8_t *r = raw(p, &rs);
            if (!b != !r || (b && (sz != rs || memcmp(b, r, (size_t)sz + 1)))) __sync_fetch_and_add(&bad, 1);
            free(b); free(r); __sync_fetch_and_add(&served, 1);
        } else __sync_fetch_and_add(&misses, 1);
    }
    return NULL;
}
int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: %s <cache dir> <scratch dir>\n", argv[0]); return 2; }
    const char *dir = argv[1], *scr = argv[2];
    /* the list, as the learning writes it: names relative to the dir, duplicates, CR, a missing file, a path with '/' */
    size_t cap = 1 << 20, len = 0; char *list = malloc(cap); list[0] = 0;
    DIR *d = opendir(dir); struct dirent *e;
    while (d && (e = readdir(d)) && nn < 4000) {
        if (e->d_name[0] == '.') continue;
        len += (size_t)snprintf(list + len, cap - len, "%s\n", e->d_name);
        snprintf(names[nn++], SPF_PATH, "%s/%s", dir, e->d_name);
    }
    if (d) closedir(d);
    CHECK(nn > 10);
    len += (size_t)snprintf(list + len, cap - len, "%s\r\nmissing_file.gxp\nsub/dir.map\n", nn ? strrchr(names[0], '/') + 1 : "x");
    snprintf(names[nn++], SPF_PATH, "%s/missing_file.gxp", dir);
    snprintf(names[nn++], SPF_PATH, "%s/not_listed.map", dir);
    CHECK(spf_init(&T, 4100) == 0);
    char *list0 = strdup(list);                     /* spf_add_list cuts the text: the bundle tables below need it whole */
    const int added = spf_add_list(&T, dir, list);
    CHECK(added == nn - 1);                         /* every file + missing_file; the duplicate and "sub/" are skipped */
    CHECK(spf_find(&T, names[nn - 1]) == NULL);
    /* a file the backend rewrites (a compiled .gxp): listed, then invalidated before it changes */
    char wp[SPF_PATH]; snprintf(wp, sizeof wp, "%s/rewritten.gxp", scr);
    FILE *f = fopen(wp, "wb"); fputs("OLD", f); fclose(f);
    CHECK(spf_add(&T, wp) == 1);
    uint8_t *b = NULL; unsigned sz; int listed;
    CHECK(spf_take(&T, names[0], &b, &sz, &listed) == 0 && T.early == 1);   /* not published: miss */
    spf_publish(&T);
    pthread_t rt[4]; for (int i = 0; i < 4; i++) pthread_create(&rt[i], NULL, reader, (void *)(uintptr_t)(i * 7919 + 1));
    const uint32_t t0 = now();
    spf_fill(&T, slow_raw, now);
    stop = 1; for (int i = 0; i < 4; i++) pthread_join(rt[i], NULL);
    printf("fill: %d listed, %u ready, %u absent, %u KB in %.1f ms; concurrent lookups: %ld served, %ld misses (late %u, unlisted %u), %ld mismatches\n",
           T.n, T.ready, T.absent, T.bytes >> 10, (now() - t0) / 1000.0, served, misses, T.late, T.unlisted, bad);
    CHECK(bad == 0); CHECK(T.done); CHECK(T.absent == 1); CHECK((int)T.ready == T.n - 1); CHECK(served > 0);
    /* after the fill: every listed file is served and equal, the missing one is "absent", the unlisted one misses */
    for (int i = 0; i < nn; i++) {
        uint8_t *r; unsigned rs = 0; b = NULL;
        const int got = spf_take(&T, names[i], &b, &sz, &listed);
        r = raw(names[i], &rs);
        if (i == nn - 1) { CHECK(!got && !listed); free(r); continue; }
        CHECK(got && listed);
        CHECK(!b == !r);
        if (b && r) { CHECK(sz == rs); CHECK(!memcmp(b, r, (size_t)rs + 1)); CHECK(((uintptr_t)b & 15) == 0); }
        free(b); free(r);
    }
    /* invalidate, then rewrite: never the old bytes again (a miss, so the caller reads the new file) */
    b = NULL; CHECK(spf_take(&T, wp, &b, &sz, &listed) == 1 && sz == 3 && !memcmp(b, "OLD", 4)); free(b);
    spf_invalidate(&T, wp);
    f = fopen(wp, "wb"); fputs("NEW!", f); fclose(f);
    b = NULL; CHECK(spf_take(&T, wp, &b, &sz, &listed) == 0 && listed && T.stale == 1);
    /* invalidation of a pending entry: the fill skips it */
    spf_tab U; memset(&U, 0, sizeof U); CHECK(spf_init(&U, 4) == 0); CHECK(spf_add(&U, wp) == 1); spf_publish(&U);
    spf_invalidate(&U, wp); spf_fill(&U, raw, NULL); CHECK(U.ready == 0 && spf_take(&U, wp, &b, &sz, &listed) == 0);
    /* shd_bundle: build from the filled table (the rewritten file is stale: left out), apply to a fresh table of the same list,
     * then every listed file must be served byte for byte from the bundle with no raw read at all, and absent stays absent */
    {
        unsigned blen = 0; uint8_t *bun = spf_bundle_build(&T, dir, &blen);
        CHECK(bun != NULL && blen > 8);
        spf_tab V; memset(&V, 0, sizeof V); CHECK(spf_init(&V, 4100) == 0);
        size_t l2 = strlen(list0); char *list2 = malloc(l2 + 1); memcpy(list2, list0, l2 + 1);
        CHECK(spf_add_list(&V, dir, list2) == nn - 1); free(list2);
        spf_publish(&V);
        const int ap = bun ? spf_bundle_apply(&V, dir, bun, blen) : -9;
        CHECK(ap == nn - 1);                            /* every file + the missing one (absent) */
        CHECK((int)V.ready == nn - 2 && V.absent == 1);
        for (int i = 0; i < nn - 1; i++) {
            uint8_t *r; unsigned rs = 0; b = NULL;
            CHECK(spf_take(&V, names[i], &b, &sz, &listed) == 1);
            r = raw(names[i], &rs);
            CHECK(!b == !r);
            if (b && r) { CHECK(sz == rs); CHECK(!memcmp(b, r, (size_t)rs + 1)); CHECK(((uintptr_t)b & 15) == 0); }
            free(b); free(r);
        }
        /* a pending entry invalidated before the bundle is applied stays a miss; a truncated bundle is refused after the good entries */
        spf_tab W; memset(&W, 0, sizeof W); CHECK(spf_init(&W, 4100) == 0);
        list2 = malloc(l2 + 1); memcpy(list2, list0, l2 + 1); spf_add_list(&W, dir, list2); free(list2); spf_publish(&W);
        spf_invalidate(&W, names[0]);
        CHECK(spf_bundle_apply(&W, dir, bun, blen / 2) == -1);
        b = NULL; CHECK(spf_take(&W, names[0], &b, &sz, &listed) == 0 && listed);
        CHECK(spf_bundle_apply(&W, dir, bun, 4) == -1);
        uint8_t junk[16] = {0}; CHECK(spf_bundle_apply(&W, dir, junk, sizeof junk) == -1);
        printf("bundle: %u KB for %d entries, applied %d\n", blen >> 10, nn - 1, ap);
    }
    /* lookup cost on the reader side (the GXM thread's read_file): hits on the cache dir */
    const int N = 20000; uint32_t t1 = now(); long hit = 0;
    for (int k = 0; k < N; k++) { b = NULL; if (spf_take(&T, names[k % (nn - 2)], &b, &sz, &listed)) hit++; free(b); }
    printf("lookup+copy: %.2f us per call on this Mac (%ld hits)\n", (now() - t1) / (double)N, hit);
    printf("%s: %d checks, %d failures\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
