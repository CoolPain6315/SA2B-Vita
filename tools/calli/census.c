/* tools/calli/census.c (p1-calli, docs/P1_CALLI_GLUE_20261210.md): reads the dispatch census of a -DSA2V_CALLI_CENSUS host harness
 * (tools/x87sem/glue/sa2v_glue.c: header u64 &__remill_function_call, then {u64 return address, u32 target, u32 frame | thread << 24 | kind << 30})
 * and prints, for frames [F0, F1) and thread T (-1 = all):
 *   CEN   totals (calls / jumps, per frame), distinct sites, targets, (site, target) pairs, distinct targets per frame
 *   MONO  sites by number of targets and their dynamic share; per-site inline cache hit rates (1 entry = last target, 2 entries LRU)
 *   TAB   lookup-table simulations (direct mapped / 2-way LRU, sizes), on all calls and on the inline-cache misses only,
 *         with the table bytes touched per frame (32-byte lines: the Cortex-A9 L1D line)
 *   SITE  the top sites (return address minus the slide = the binary's nm address): count, targets, IC1/IC2 hit %, top targets
 * Build: clang -O2 -o build/calli/census tools/calli/census.c   Run: build/calli/census FILE BINARY_ADDR_OF___remill_function_call [F0 F1 T NTOP] */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t ra; uint32_t pc, f; } rec_t;
#define MAXT 16
typedef struct { uint64_t ra; uint64_t n, ic1, ic2, fo1, fo2, nlift; uint32_t fill[2]; unsigned nfill; uint32_t last[2]; unsigned nt; uint32_t tv[MAXT]; uint64_t tn[MAXT]; unsigned kind; } site_t;
#define SH (1u << 20)
static site_t *S; static unsigned ns;
static site_t *site(uint64_t ra) {
    unsigned h = (unsigned)((ra * 0x9E3779B97F4A7C15ull) >> 44) & (SH - 1);
    while (S[h].ra && S[h].ra != ra) h = (h + 1) & (SH - 1);
    if (!S[h].ra) { S[h].ra = ra; ns++; }
    return &S[h];
}
/* distinct targets (and per frame) */
#define TH (1u << 20)
static uint32_t *TV; static uint32_t *TF; static unsigned nt;
static int target_seen(uint32_t pc, uint32_t f, int *new_in_frame) {
    unsigned h = (pc * 2654435761u) >> 12 & (TH - 1);
    while (TV[h] && TV[h] != pc) h = (h + 1) & (TH - 1);
    int isnew = !TV[h];
    if (isnew) { TV[h] = pc; nt++; }
    *new_in_frame = TF[h] != f + 1; TF[h] = f + 1;
    return isnew;
}
/* table simulation: ways 1 or 2, sets = 2^bits, index = (pc * 2654435761) >> (32 - bits) (the dispatcher's Fibonacci hash) */
typedef struct { const char *name; unsigned bits, ways; uint32_t *va; uint8_t *lru; uint64_t look, miss, way1; uint8_t *line_f; uint32_t *line_fr; uint64_t lines_touched; } tab_t;
static void tab_init(tab_t *t, const char *name, unsigned bits, unsigned ways) {
    t->name = name; t->bits = bits; t->ways = ways; t->va = calloc((size_t)(ways >= 3 ? 2 : ways) << bits, 4); t->lru = calloc(1u << bits, 1);
    t->look = t->miss = 0; t->line_fr = calloc(((size_t)(ways >= 3 ? 2 : ways) << bits) * 8 / 32 + 1, 4); t->lines_touched = 0;
}
static void tab_look(tab_t *t, uint32_t pc, uint32_t f) {
    const unsigned s = (pc * 2654435761u) >> (32 - t->bits);
    t->look++;
    /* the bytes a lookup reads: set s (ways x 8 B; 2-way = one 16-byte set) */
    const unsigned line = (unsigned)(((size_t)s * (t->ways >= 3 ? 2 : t->ways) * 8u) / 32u);
    if (t->line_fr[line] != f + 1) { t->line_fr[line] = f + 1; t->lines_touched++; }
    uint32_t *w = t->va + (size_t)s * (t->ways >= 3 ? 2 : t->ways);
    if (t->ways == 1) { if (w[0] != pc) { t->miss++; w[0] = pc; } return; }
    if (t->ways == 4) {   /* 2-way, swap on a way-1 hit (way 0 = most recent), miss: way 0 -> way 1, new -> way 0 */
        if (w[0] == pc) return;
        if (w[1] == pc) { t->way1++; w[1] = w[0]; w[0] = pc; return; }
        t->miss++; w[1] = w[0]; w[0] = pc; return;
    }
    if (t->ways == 3) {   /* "2-way MRU insert": no update on a hit; a miss moves way 0 to way 1 and inserts at way 0 (the glue's policy) */
        if (w[0] == pc) return;
        if (w[1] == pc) { t->way1++; return; }
        t->miss++; w[1] = w[0]; w[0] = pc; return;
    }
    if (w[0] == pc) { t->lru[s] = 1; return; }    /* lru[s] = way to evict next */
    if (w[1] == pc) { t->lru[s] = 0; return; }
    t->miss++; w[t->lru[s]] = pc; t->lru[s] ^= 1u;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: census FILE NMADDR [F0 F1 T NTOP]\n"); return 2; }
    FILE *fp = fopen(argv[1], "rb"); if (!fp) { perror(argv[1]); return 1; }
    const uint64_t nmaddr = strtoull(argv[2], 0, 16);
    const unsigned F0 = argc > 3 ? (unsigned)atoi(argv[3]) : 400, F1 = argc > 4 ? (unsigned)atoi(argv[4]) : 5600;
    const int T = argc > 5 ? atoi(argv[5]) : 0; const unsigned NTOP = argc > 6 ? (unsigned)atoi(argv[6]) : 40;
    uint64_t hdr; if (fread(&hdr, 8, 1, fp) != 1) return 1;
    const int64_t slide = (int64_t)(hdr - nmaddr);
    S = calloc(SH, sizeof *S); TV = calloc(TH, 4); TF = calloc(TH, 4);
    static tab_t tabs[2][8]; const char *tn[] = {"dm4096(now)", "dm2048", "dm1024", "2w1024mru", "2w2048x2", "2w1024x2", "2w1024swap", "2w512mru"};
    const unsigned tb[] = {12, 11, 10, 10, 11, 10, 10, 9}, tw[] = {1, 1, 1, 3, 2, 2, 4, 3};
    for (int k = 0; k < 2; k++) for (int i = 0; i < 8; i++) tab_init(&tabs[k][i], tn[i], tb[i], tw[i]);
    uint64_t nmiss = 0, ncls[4] = {0}, tab_ic1 = 0, tab_n = 0, n = 0, nk[2] = {0, 0}, nthr[64] = {0}, dist_frame = 0, pairs = 0, ic1 = 0, ic2 = 0; unsigned fmin = ~0u, fmax = 0;
    static rec_t buf[1 << 16]; size_t got;
    while ((got = fread(buf, sizeof(rec_t), 1 << 16, fp)) > 0) {
        for (size_t i = 0; i < got; i++) {
            const rec_t *r = &buf[i]; const unsigned f = r->f & 0xFFFFFFu, t = (r->f >> 24) & 63u, kind = r->f >> 30;
            if (f < F0 || f >= F1) continue;
            nthr[t]++;
            if (T >= 0 && (int)t != T) continue;
            const unsigned cls = r->pc - 0x210000u < 0x10000u ? 2 : r->pc - 0x200000u < 0x1400u ? 1 : r->pc == 0x08101000u ? 3 : 0;
            ncls[cls]++;
            n++; nk[kind & 1]++; nmiss += kind >= 2; if (f < fmin) fmin = f; if (f > fmax) fmax = f;
            site_t *s = site(r->ra); s->n++; s->kind |= 1u << kind;
            unsigned j; for (j = 0; j < s->nt && s->tv[j] != r->pc; j++) {}
            if (j == s->nt && s->nt < MAXT) { s->tv[s->nt] = r->pc; s->tn[s->nt++] = 0; pairs++; }
            if (j < s->nt) s->tn[j]++;
            int hit1 = s->n > 1 && s->last[0] == r->pc, hit2 = hit1 || (s->n > 2 && s->last[1] == r->pc);
            if (hit1) { s->ic1++; ic1++; }
            if (hit2) { s->ic2++; ic2++; }
            if (!hit1) { s->last[1] = s->last[0]; s->last[0] = r->pc; }
            {   /* fill-once cells (the glue's sa2v_calli): the first 1 / 2 distinct targets stay; hits count lifted targets only */
                const int lift = cls == 0; s->nlift += lift;
                int k = s->nfill > 0 && s->fill[0] == r->pc ? 1 : s->nfill > 1 && s->fill[1] == r->pc ? 2 : 0;
                if (!k && s->nfill < 2) { s->fill[s->nfill++] = r->pc; }
                else if (lift) { if (k == 1) s->fo1++; if (k) s->fo2++; }
            }
            int nf; target_seen(r->pc, f, &nf); if (nf) dist_frame++;
            if (cls == 0) {   /* only lifted targets reach the table (thunks / COM / 0x08101000 go to dispatch_slow) */
                tab_n++; tab_ic1 += hit1;
                for (int k = 0; k < 8; k++) tab_look(&tabs[0][k], r->pc, f);
                if (!hit1) for (int k = 0; k < 8; k++) tab_look(&tabs[1][k], r->pc, f);   /* table behind a 1-entry IC */
            }
        }
    }
    const double nf = fmax >= fmin ? (double)(fmax - fmin + 1) : 1;
    printf("CEN frames %u..%u (%.0f) thread %d: dispatches %llu (calls %llu jumps %llu) = %.0f/frame | sites %u targets %u (site,target) pairs %llu | distinct targets/frame %.0f\n",
           fmin, fmax, nf, T, (unsigned long long)n, (unsigned long long)nk[0], (unsigned long long)nk[1], n / nf, ns, nt, (unsigned long long)pairs, dist_frame / nf);
    printf("CEN inline-cache misses (kind 2/3 records, census of an IC build) %.1f/frame\n", nmiss / nf);
    printf("CEN target classes: lifted %.0f/frame (%.1f %%), imports %.0f/frame, COM %.0f/frame (%.1f %%), dll-ret %.0f/frame | lifted-target 1-entry IC hit %.2f %%\n",
           ncls[0] / nf, 100.0 * ncls[0] / (n ? n : 1), ncls[1] / nf, ncls[2] / nf, 100.0 * ncls[2] / (n ? n : 1), ncls[3] / nf, 100.0 * tab_ic1 / (tab_n ? tab_n : 1));
    printf("CEN threads:"); for (int t = 0; t < 64; t++) if (nthr[t]) printf(" t%d=%.0f/frame", t, nthr[t] / nf); printf("\n");
    /* monomorphism */
    uint64_t byk[5] = {0}, cnt[5] = {0};
    site_t **v = malloc(sizeof *v * ns); unsigned m = 0;
    for (unsigned h = 0; h < SH; h++) if (S[h].ra) { site_t *s = &S[h]; v[m++] = s; int b = s->nt >= 5 ? 4 : (int)s->nt - 1; if (s->nt >= MAXT) b = 4; byk[b] += s->n; cnt[b]++; }
    const char *bn[] = {"1", "2", "3", "4", ">=5"};
    for (int b = 0; b < 5; b++) printf("MONO targets %-3s sites %5llu dispatches %5.1f %%\n", bn[b], (unsigned long long)cnt[b], 100.0 * byk[b] / (n ? n : 1));
    printf("MONO inline cache hit rate: 1-entry %.2f %%  2-entry LRU %.2f %% (cold first calls count as misses)\n", 100.0 * ic1 / (n ? n : 1), 100.0 * ic2 / (n ? n : 1));
    for (int k = 0; k < 2; k++) for (int i = 0; i < 8; i++) {
        tab_t *t = &tabs[k][i];
        printf("TAB %-6s %-12s %6u B: way-1 hits %.2f %% lookups %.0f/frame miss %.3f %% (%.1f/frame) lines touched %.0f/frame = %.1f KB/frame\n", k ? "behind" : "all", t->name,
               ((t->ways >= 3 ? 2 : t->ways) << t->bits) * 8u, 100.0 * t->way1 / (t->look ? t->look : 1), t->look / nf, 100.0 * t->miss / (t->look ? t->look : 1), t->miss / nf, t->lines_touched / nf, t->lines_touched / nf * 32 / 1024);
    }
    /* top sites */
    for (unsigned a = 0; a < m; a++) for (unsigned b = a + 1; b < m; b++) if (v[b]->n > v[a]->n) { site_t *x = v[a]; v[a] = v[b]; v[b] = x; }   /* m is a few thousand */
    uint64_t cum = 0;
    for (unsigned a = 0; a < m && a < NTOP; a++) {
        site_t *s = v[a]; cum += s->n;
        printf("SITE %llx n %.1f/frame (%.2f %%, cum %.1f %%) kind %u targets %u%s ic1 %.1f %% ic2 %.1f %% :", (unsigned long long)(s->ra - (uint64_t)slide), s->n / nf, 100.0 * s->n / n, 100.0 * cum / n,
               s->kind, s->nt, s->nt >= MAXT ? "+" : "", 100.0 * s->ic1 / s->n, 100.0 * s->ic2 / s->n);
        for (unsigned j = 0; j < s->nt && j < 4; j++) printf(" %x:%.0f%%", s->tv[j], 100.0 * s->tn[j] / s->n);
        printf("\n");
    }
    if (getenv("CEN_ALLSITES")) {   /* every site: nm address, count, targets (for symbolisation by tools/calli/sites.py) */
        FILE *o = fopen(getenv("CEN_ALLSITES"), "w");
        for (unsigned a = 0; a < m; a++) fprintf(o, "%llx %llu %u %llu %llu %llu %llu %llu %x %u\n", (unsigned long long)(v[a]->ra - (uint64_t)slide), (unsigned long long)v[a]->n, v[a]->nt, (unsigned long long)v[a]->ic1, (unsigned long long)v[a]->ic2,
                                     (unsigned long long)v[a]->nlift, (unsigned long long)v[a]->fo1, (unsigned long long)v[a]->fo2, v[a]->tv[0], v[a]->kind);
        fclose(o);
    }
    return 0;
}
