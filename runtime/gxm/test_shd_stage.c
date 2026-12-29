/* Host test of sa2v_shd_stage.h (the per-level shader list of run.cfg shd_stage=1) and of the per-level RAM table it fills
 * (sa2v_shd_prefetch.h spf_tab, the same calls sa2v_gfx_gxm.c makes):
 *   cc -std=c11 -O1 -Wall -Wextra -fsanitize=address,undefined -I. test_shd_stage.c -o /tmp/t && /tmp/t <scratch dir>
 * Learning dedupes; the flush appends only new names of the level and never twice; the list walk ignores bad lines; one level's
 * names come back for that level only; a table built from them serves the exact raw bytes (and absences), and an invalidated
 * file is never served. */
#include <stdio.h>
#include <stdlib.h>
static void *a16(size_t n) { void *p = NULL; return posix_memalign(&p, 16, n) ? NULL : p; }
#define SPF_ALLOC16(n) a16(n)
#include "sa2v_shd_prefetch.h"
#include "sa2v_shd_stage.h"
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static uint8_t *raw(const char *path, unsigned *size) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = a16((size_t)n + 1); size_t got = b ? fread(b, 1, (size_t)n, f) : 0;
    if (b) { b[got] = 0; if (size) *size = (unsigned)got; }
    fclose(f); return b;
}
static void put(const char *dir, const char *name, const char *data) {
    char p[400]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "wb"); if (f) { fputs(data, f); fclose(f); }
}
static sst_learn L, P;
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "/tmp";
    /* learning */
    sst_learn_reset(&L, -1);
    CHECK(!sst_learn_add(&L, "a.cg"));                                   /* no level: nothing */
    sst_learn_reset(&L, 13);
    CHECK(sst_learn_add(&L, "01e8.ps.kk1.map") && sst_learn_add(&L, "01e8.ps.kk1.cg") && sst_learn_add(&L, "01e8.ps.kk1.90792d0a.gxp"));
    CHECK(!sst_learn_add(&L, "01e8.ps.kk1.cg") && L.n == 3);             /* dedup */
    CHECK(!sst_learn_add(&L, "sub/x.cg") && !sst_learn_add(&L, "a b") && !sst_learn_add(&L, ""));
    /* first flush: all three, list empty */
    char buf[4096], txt[8192] = "";
    unsigned n = sst_flush_lines(&L, NULL, 0, buf, sizeof buf);
    CHECK(n > 0 && !strcmp(buf, "13 01e8.ps.kk1.map\n13 01e8.ps.kk1.cg\n13 01e8.ps.kk1.90792d0a.gxp\n") && L.flushed == 3);
    strcat(txt, buf);
    CHECK(sst_flush_lines(&L, txt, (unsigned)strlen(txt), buf, sizeof buf) == 0);   /* nothing new: nothing written twice */
    /* another level + a name the list already has (an earlier boot learned it) */
    sst_learn_reset(&L, 7);
    sst_learn_add(&L, "x.vs.o0100.map"); sst_learn_add(&L, "y.cg");
    strcat(txt, "7 y.cg\n");
    n = sst_flush_lines(&L, txt, (unsigned)strlen(txt), buf, sizeof buf);
    CHECK(!strcmp(buf, "7 x.vs.o0100.map\n"));
    strcat(txt, buf);
    strcat(txt, "garbage\n13\n 5 bad\n13 sub/dir.cg\nx3 a.cg\n13 01e8.ps.kk1.cg\r\n");   /* bad lines ignored, a duplicate collapses */
    /* small buffer: the rest waits for the next flush */
    sst_learn_reset(&L, 22);
    for (int i = 0; i < 10; i++) { char nm[32]; snprintf(nm, sizeof nm, "n%02d.cg", i); sst_learn_add(&L, nm); }
    n = sst_flush_lines(&L, txt, (unsigned)strlen(txt), buf, 25);
    CHECK(n == 20 && L.flushed == 2 && !strcmp(buf, "22 n00.cg\n22 n01.cg\n"));
    n = sst_flush_lines(&L, txt, (unsigned)strlen(txt), buf, sizeof buf);
    CHECK(L.flushed == 10 && !strncmp(buf, "22 n02.cg\n", 10));
    /* one level's names */
    CHECK(sst_names_for(txt, (unsigned)strlen(txt), 13, &P) == 3 && !strcmp(P.name[0], "01e8.ps.kk1.map") && !strcmp(P.name[2], "01e8.ps.kk1.90792d0a.gxp"));
    CHECK(sst_names_for(txt, (unsigned)strlen(txt), 7, &P) == 2 && !strcmp(P.name[0], "y.cg"));
    CHECK(sst_names_for(txt, (unsigned)strlen(txt), 99, &P) == 0);
    CHECK(sst_names_for("13 a.cg", 7, 13, &P) == 1);                    /* last line without '\n' */
    /* the table those names fill: exact bytes, absences, invalidation (what read_file serves) */
    put(dir, "sst_a.cg", "float4 main() {}\n"); put(dir, "sst_b.gxp", "GXP\x01\x02"); put(dir, "sst_c.map", "");
    const char *t2 = "40 sst_a.cg\n40 sst_b.gxp\n40 sst_c.map\n40 sst_missing.map\n41 sst_other.cg\n";
    sst_names_for(t2, (unsigned)strlen(t2), 40, &P);
    static spf_tab T;
    CHECK(spf_init(&T, P.n) == 0);
    for (int i = 0; i < P.n; i++) { char p[400]; snprintf(p, sizeof p, "%s/%s", dir, P.name[i]); CHECK(spf_add(&T, p) == 1); }
    spf_publish(&T);
    char pa[400]; snprintf(pa, sizeof pa, "%s/sst_a.cg", dir);
    uint8_t *o = NULL; unsigned sz = 0; int listed = 0;
    CHECK(spf_take(&T, pa, &o, &sz, &listed) == 0 && listed);          /* not read yet: a miss (read synchronously) */
    spf_fill(&T, raw, NULL);
    CHECK(T.done && T.ready == 3 && T.absent == 1);
    const char *nm[3] = { "sst_a.cg", "sst_b.gxp", "sst_c.map" };
    for (int i = 0; i < 3; i++) {
        char p[400]; snprintf(p, sizeof p, "%s/%s", dir, nm[i]);
        unsigned rs = 0; uint8_t *r = raw(p, &rs);
        o = NULL; sz = 12345;
        CHECK(spf_take(&T, p, &o, &sz, &listed) == 1 && o && r && sz == rs && !memcmp(o, r, rs + 1));
        free(o); free(r);
    }
    char pm[400]; snprintf(pm, sizeof pm, "%s/sst_missing.map", dir);
    o = (uint8_t *)1; CHECK(spf_take(&T, pm, &o, &sz, &listed) == 1 && o == NULL);   /* absent stays absent */
    char po[400]; snprintf(po, sizeof po, "%s/sst_other.cg", dir);
    CHECK(spf_take(&T, po, &o, &sz, &listed) == 0 && !listed);          /* another level's file: not in this table */
    spf_invalidate(&T, pa);
    CHECK(spf_take(&T, pa, &o, &sz, &listed) == 0 && listed);          /* rewritten: never served again */
    printf("test_shd_stage: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
