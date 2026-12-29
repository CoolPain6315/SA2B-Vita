/* collresp2 copy of tools/census5/census_probe.c (+ hit/miss split per type combo via 0x47EC50). Phase 5 collision census, host-only probe (NEVER in the Vita build). Linked by tools/census5/build_probe.sh into a
 * private copy of the collision harness (build/coll-host objects, read-only). It wraps the translated collision callees
 * that the harness already renames to tsx_* (0x485620 pair response, 0x483170, 0x47F020, 0x48BE80 dynamic-collision
 * rebuild, 0x48B9F0, 0x497560) and prints per-window deltas (every 256 game ticks = 0x48BE80 calls):
 *   CENSUS win  : responses per tick, host us per response, 0x48BE80 us per tick, objects per call, 0x48B9F0 calls
 *   CENSUSTYPE  : response item-type combos in the window
 *   CENSUSTASK  : top (task A main, task B main) pairs that reached a response in the window
 * Same method as work/fps-helpers-20261028/collision/stats_probe.c (cumulative there). Game state is only read. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_47ec50, tsx_485620, tsx_48be80, tsx_48b9f0, tsx_497560, tsx_483170, tsx_47f020;
static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static uint64_t n620, t620, n170, t170, n020, t020, nb, tb, objs, n9f0, t9f0, n560, t560;
static uint64_t hitc[16][16], thit[16][16]; static int hit_flag;
static uint64_t combo[16][16], c170[16][16], m170[16][16], tcombo[16][16]; static int cur_a = -1, cur_b = -1;
#define NT 64
static struct { uint32_t a, b; uint64_t n; } tp[NT]; static uint64_t tp_lost;
static uint64_t total_ticks, c_n, c_live, c_flag, c_hits, c_items, c_itemon, c_land2003, c_first;
void *sub_485620(void *s, uint32_t pc, void *m) {
    const u8 *g = m; const u8 *st = s;
    const uint32_t ia = rd32(st + HOST_EAX), ib = rd32(st + HOST_ECX), ta = rd32(st + HOST_EDI), tb_ = rd32(st + HOST_EDX);
    combo[g[ia + 1] & 15][g[ib + 1] & 15]++;
    const uint32_t ma = ta ? rd32(g + ta + 0x10) : 0, mb = tb_ ? rd32(g + tb_ + 0x10) : 0;
    int i = 0; while (i < NT && tp[i].n && !(tp[i].a == ma && tp[i].b == mb)) i++;
    if (i < NT) { tp[i].a = ma; tp[i].b = mb; tp[i].n++; } else tp_lost++;
    cur_a = g[ia + 1] & 15; cur_b = g[ib + 1] & 15;
    hit_flag = 0;
    const uint64_t t0 = ns(); void *r = tsx_485620(s, pc, m); const uint64_t dt = ns() - t0; t620 += dt; n620++;
    tcombo[cur_a][cur_b] += dt; if (hit_flag) { hitc[cur_a][cur_b]++; thit[cur_a][cur_b] += dt; } cur_a = cur_b = -1;
    return r;
}
void *sub_483170(void *s, uint32_t pc, void *m) {
    const u8 *g = m; const uint32_t F = rd32((u8 *)s + HOST_ESP) - 0x48;
    const uint64_t t0 = ns(); void *r = tsx_483170(s, pc, m); t170 += ns() - t0; n170++;
    if (cur_a >= 0) {   /* the early-exit test as in collision/stats_probe.c: |cA - cB|^2 (float at F+50h) >= (rA + rB)^2 (double at F+20h) */
        float D; double S; memcpy(&D, g + F + 0x50, 4); memcpy(&S, g + F + 0x20, 8);
        c170[cur_a][cur_b]++; if (!(D < S * S)) m170[cur_a][cur_b]++;
    }
    return r;
}
/* collresp2 split: inclusive host ns per callee inside responses, per type combo */
#define NCAL 15
static const char *cname[NCAL] = {"480c50","47ffc0","47f920","483450","4813c0","484460","47eec0","47f430","47f1c0","780720","47ee10","47fea0","7a62f0","44b210","47fd60"};
static uint64_t ct[NCAL][16][16], cn[NCAL][16][16];
gfn tsx_480c50; void *sub_480c50(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_480c50(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_480c50(s, pc, m); ct[0][a_][b_] += ns() - t0; cn[0][a_][b_]++; return r; }
gfn tsx_47ffc0; void *sub_47ffc0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47ffc0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47ffc0(s, pc, m); ct[1][a_][b_] += ns() - t0; cn[1][a_][b_]++; return r; }
gfn tsx_47f920; void *sub_47f920(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47f920(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47f920(s, pc, m); ct[2][a_][b_] += ns() - t0; cn[2][a_][b_]++; return r; }
gfn tsx_483450; void *sub_483450(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_483450(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_483450(s, pc, m); ct[3][a_][b_] += ns() - t0; cn[3][a_][b_]++; return r; }
gfn tsx_4813c0; void *sub_4813c0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_4813c0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_4813c0(s, pc, m); ct[4][a_][b_] += ns() - t0; cn[4][a_][b_]++; return r; }
gfn tsx_484460; void *sub_484460(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_484460(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_484460(s, pc, m); ct[5][a_][b_] += ns() - t0; cn[5][a_][b_]++; return r; }
gfn tsx_47eec0; void *sub_47eec0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47eec0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47eec0(s, pc, m); ct[6][a_][b_] += ns() - t0; cn[6][a_][b_]++; return r; }
gfn tsx_47f430; void *sub_47f430(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47f430(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47f430(s, pc, m); ct[7][a_][b_] += ns() - t0; cn[7][a_][b_]++; return r; }
gfn tsx_47f1c0; void *sub_47f1c0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47f1c0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47f1c0(s, pc, m); ct[8][a_][b_] += ns() - t0; cn[8][a_][b_]++; return r; }
gfn tsx_780720; void *sub_780720(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_780720(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_780720(s, pc, m); ct[9][a_][b_] += ns() - t0; cn[9][a_][b_]++; return r; }
gfn tsx_47ee10; void *sub_47ee10(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47ee10(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47ee10(s, pc, m); ct[10][a_][b_] += ns() - t0; cn[10][a_][b_]++; return r; }
gfn tsx_47fea0; void *sub_47fea0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47fea0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47fea0(s, pc, m); ct[11][a_][b_] += ns() - t0; cn[11][a_][b_]++; return r; }
gfn tsx_7a62f0; void *sub_7a62f0(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_7a62f0(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_7a62f0(s, pc, m); ct[12][a_][b_] += ns() - t0; cn[12][a_][b_]++; return r; }
gfn tsx_44b210; void *sub_44b210(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_44b210(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_44b210(s, pc, m); ct[13][a_][b_] += ns() - t0; cn[13][a_][b_]++; return r; }
gfn tsx_47fd60; void *sub_47fd60(void *s, uint32_t pc, void *m) { if (cur_a < 0) return tsx_47fd60(s, pc, m); const int a_ = cur_a, b_ = cur_b; const uint64_t t0 = ns(); void *r = tsx_47fd60(s, pc, m); ct[14][a_][b_] += ns() - t0; cn[14][a_][b_]++; return r; }
/* collresp2: a response that reaches 0x47EC50 (the first call of every handler's hit path) is a hit */
void *sub_47ec50(void *s, uint32_t pc, void *m) { hit_flag = 1; return tsx_47ec50(s, pc, m); }
void *sub_47f020(void *s, uint32_t pc, void *m) { const uint64_t t0 = ns(); void *r = tsx_47f020(s, pc, m); t020 += ns() - t0; n020++; return r; }
void *sub_48b9f0(void *s, uint32_t pc, void *m) { const uint64_t t0 = ns(); void *r = tsx_48b9f0(s, pc, m); t9f0 += ns() - t0; n9f0++; return r; }
void *sub_497560(void *s, uint32_t pc, void *m) { const uint64_t t0 = ns(); void *r = tsx_497560(s, pc, m); t560 += ns() - t0; n560++; return r; }
void *sub_48be80(void *s, uint32_t pc, void *m) {
    const u8 *g = m; int16_t n; memcpy(&n, g + 0x1de9484, 2); objs += n > 0xc0 ? 0xc0 : n > 0 ? n : 0;
    {   /* 0x47D160's input (it runs at 0x48BE80's entry): the 12-byte task list [0x1A5A2E0], count word [0x19459D4],
         * walked from the end; an entry counts when its task's main is not 0x46F720 and [[task+34h]+4] & 100h */
        int16_t cnt; memcpy(&cnt, g + 0x19459d4, 2); const uint32_t b = rd32(g + 0x1a5a2e0);
        for (int i = 0; i < cnt && i < 4096; i++) {
            const uint32_t t = rd32(g + b + 12u * i + 8); c_n++;
            if (!t || rd32(g + t + 0x10) == 0x46f720u) continue;
            c_live++; const uint32_t d1 = rd32(g + t + 0x34);
            if (d1) { uint16_t f; memcpy(&f, g + d1 + 4, 2); if (f & 0x100) c_flag++; }
        }
        /* land mode ([0x171CAAC] == 1): the land table [0x19459DC] (word count +0, word first +2 (< 0: 0), COL list +10h,
         * 20h-byte entries, flags +1Ch tested with 2003h); 0x47D160 scans entries first..count-1 per player */
        if (rd32(g + 0x171caac) == 1) { c_itemon++; const uint32_t lt = rd32(g + 0x19459dc); if (lt) {
            int16_t c0, c2; memcpy(&c0, g + lt, 2); memcpy(&c2, g + lt + 2, 2); const int first = c2 < 0 ? 0 : c2;
            const uint32_t col = rd32(g + lt + 0x10);
            for (int i = first; i < c0 && i < 65536; i++) { c_items++; if (rd32(g + col + 32u * i + 0x1c) & 0x2003u) c_land2003++; }
            c_first += first; } }
    }
    const uint64_t t0 = ns(); void *r = tsx_48be80(s, pc, m); tb += ns() - t0; nb++; total_ticks++;
    c_hits += rd32(g + 0x1a5a2c8);
    if (nb == 256) {
        const double k = 1.0 / nb;
        printf("CENSUS win ticks %llu-%llu | responses/tick %.1f host us/resp %.2f (0x483170 %.1f/tick %.2f us, 0x47F020 %.1f/tick %.2f us) | "
               "48be80 host us/tick %.1f objs/call %.1f, 48b9f0 %llu calls %.1f us, 497560 %llu calls\n",
               (unsigned long long)(total_ticks - nb), (unsigned long long)total_ticks, n620 * k, n620 ? t620 / 1e3 / n620 : 0,
               n170 * k, n170 ? t170 / 1e3 / n170 : 0, n020 * k, n020 ? t020 / 1e3 / n020 : 0,
               tb / 1e3 * k, objs * k, (unsigned long long)n9f0, n9f0 ? t9f0 / 1e3 / n9f0 : 0, (unsigned long long)n560);
        printf("CENSUS47D tasks in list/tick %.1f live %.1f flag100h %.1f | hits kept [0x1A5A2C8] %.1f | land mode ticks %llu, land COL entries scanned/tick %.1f (flags 2003h: %.1f), first index %.1f\n",
               c_n * k, c_live * k, c_flag * k, c_hits * k, (unsigned long long)c_itemon, c_items * k, c_land2003 * k, c_first * k);
        c_n = c_live = c_flag = c_hits = c_items = c_itemon = c_land2003 = c_first = 0;
        printf("CENSUSTYPE");
        for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) if (combo[i][j])
            printf(" %d,%d:%.1f[hit %.1f, miss %.1f%%, %.2f us, miss %.2f us hit %.2f us]", i, j, combo[i][j] * k, hitc[i][j] * k, 100.0 * (combo[i][j] - hitc[i][j]) / combo[i][j],
                   tcombo[i][j] / 1e3 / combo[i][j], combo[i][j] > hitc[i][j] ? (tcombo[i][j] - thit[i][j]) / 1e3 / (combo[i][j] - hitc[i][j]) : 0, hitc[i][j] ? thit[i][j] / 1e3 / hitc[i][j] : 0);
        printf(" (per tick)\n");
        for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) if (combo[i][j] && i == 7) {
            printf("CENSUSSPLIT %d,%d n %.1f/tick resp %.0f ns:", i, j, combo[i][j] * k, (double)tcombo[i][j] / combo[i][j]);
            for (int c = 0; c < NCAL; c++) if (cn[c][i][j]) printf(" %s %.2fx %.0f ns", cname[c], (double)cn[c][i][j] / combo[i][j], (double)ct[c][i][j] / combo[i][j]);
            printf("\n");
        }
        memset(ct, 0, sizeof ct); memset(cn, 0, sizeof cn);
        printf("CENSUSTASK");
        for (int pass = 0; pass < 8; pass++) {   /* top 8 by count */
            int best = -1; for (int i = 0; i < NT; i++) if (tp[i].n && (best < 0 || tp[i].n > tp[best].n)) best = i;
            if (best < 0) break;
            printf(" %06x-%06x:%.1f", tp[best].a, tp[best].b, tp[best].n * k); tp[best].n = 0;
        }
        printf(" lost %llu (per tick)\n", (unsigned long long)tp_lost); fflush(stdout);
        memset(tp, 0, sizeof tp); memset(combo, 0, sizeof combo); memset(c170, 0, sizeof c170); memset(m170, 0, sizeof m170); memset(tcombo, 0, sizeof tcombo); memset(hitc, 0, sizeof hitc); memset(thit, 0, sizeof thit); tp_lost = 0;
        n620 = t620 = n170 = t170 = n020 = t020 = nb = tb = objs = n9f0 = t9f0 = n560 = t560 = 0;
    }
    return r;
}
