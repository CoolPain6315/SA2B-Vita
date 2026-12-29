/* sortdisp helper (2026-10-30): difftest of runtime/native/sa2v_sortdisp.c (x86c native of the sorted display 0x470D20)
 * against the translated function (build/x87sem/lift/boot_470d20.sa2v.host.o, renamed tsx_470d20; a second copy
 * vsx_470d20 with its calls renamed to the verify shims). Game executable sections loaded; memset 0x7ACDE0 is the
 * translated CRT; the allocator, free, the display callbacks, 0x46FA10 and njCalcPoint 0x426CC0 are logging fakes
 * (njCalcPoint writes its output from the task's position words, so any key bit pattern can be injected: ties, +-0,
 * quiet / signalling NaNs, infinities, denormals).
 * Per case, from identical inputs (two guest memories): A = tsx_470d20, B = sub_470d20 with sort_disp=1 (the native),
 * and C = sub_470d20 with sort_disp=2 (the verify path) on a third copy. Compared A vs B and A vs C: EAX..ESP, CW, SW,
 * the 20 x87 flag bytes, the stack window [ESP - 200h, ESP + 40h), the heap, the task / position pages, and the log of
 * every faked call (target, return address, registers, 4 stack dwords, SW, flag bytes); C's own SORTDISP mismatch count
 * must stay 0. Label coverage of the generated body is reported.
 * Usage: sd_diff CASES EXE [capture-file]: random cases, then (optional) the captured real calls replayed (tasks rebuilt
 * from the capture, njCalcPoint's captured keys). Env SD_MUTANT=1: a mutant build (expect differences). */
#include <math.h>
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t tsx_470d20, sub_470d20;
extern int sa2v_sort_disp;
void sa2v_sortdisp_dump(void (*)(const char *));
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); exit(4); return m; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "missing block %08x\n", pc); exit(4); return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "remill error %08x\n", pc); exit(4); return m; }
double __sa2v_round24_wide(double v) { return v; }
int sa2_x87_fesetround(int x86) { (void)x86; return 0; }

#define MEM 0x02800000u
enum { NODES = 0x00C00000u, OBJS = 0x00C20000u, HEAP = 0x00C80000u, STK_LO = 0x00D00000u, STK_HI = 0x00D40000u,
       TEB = 0x00D80000u, TBL = 0x00D90000u, MAT = 0x00D90100u, VA_ALLOC = 0x00A00000u, VA_FREE = 0x00A00010u,
       VA_CB = 0x00A10000u };
static uint8_t *G[4], S[4][4096];   /* A translated, B native, C verify path, D merge path (sort_disp=3) */
static int side_of(const void *m) { for (int i = 0; i < 4; i++) if (m == G[i]) return i; return 0; }
static uint32_t rd(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static const unsigned RO[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};

/* fake call log */
typedef struct { uint32_t va, ret, r[8], st[4], sw; uint8_t f[20]; } rec;
static rec LOG[4][2048]; static unsigned NL[4];
static uint32_t heap_next[4], alloc_fail[4];
static uint32_t lg(uint8_t *s, uint32_t va, uint8_t *g) {
    const int k = side_of(g);
    const uint32_t esp = rd(s + HOST_ESP);
    uint32_t h = va * 2654435761u + NL[k];
    if (NL[k] < 2048) {
        rec *c = &LOG[k][NL[k]];
        memset(c, 0, sizeof *c); c->va = va; c->ret = rd(g + esp);
        for (int i = 0; i < 8; i++) c->r[i] = rd(s + RO[i]);
        for (int i = 0; i < 4; i++) c->st[i] = rd(g + esp + 4 + 4 * i);
        uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); c->sw = w; memcpy(c->f, s + HOST_FPU_CW - 32, 20);
    }
    NL[k]++;
    return h;
}
static void clobber(uint8_t *s, uint32_t h) { wr(s + HOST_ECX, h * 3u); wr(s + HOST_EDX, h * 5u); }
void *__remill_function_call(void *s_, uint32_t pc, void *m) {
    uint8_t *s = s_, *g = m; const int k = side_of(g);
    const uint32_t h = lg(s, pc, g), esp = rd(s + HOST_ESP);
    if (pc == VA_ALLOC) {
        const uint32_t size = rd(g + esp + 4);
        uint32_t a = heap_next[k]; heap_next[k] += (size + 15u) & ~7u;
        if (alloc_fail[k] && --alloc_fail[k] == 0) a = 0;   /* (unused: a NULL allocation faults in the guest too) */
        wr(s + HOST_EAX, a);
    } else wr(s + HOST_EAX, h ^ 0x5a5a5a5au);
    clobber(s, h);
    wr(s + HOST_ESP, esp + 4);
    return m;
}
void *sub_46fa10(void *s_, uint32_t pc, void *m) {
    (void)pc; uint8_t *s = s_; const uint32_t h = lg(s, 0x46fa10u, m);
    wr(s + HOST_EAX, h); clobber(s, h); wr(s + HOST_ESP, rd(s + HOST_ESP) + 4); return m;
}
/* njCalcPoint fake: output words = the input words 1, 2, 0 (raw bits; word 2 is the key 0x470D20 stores); registers
 * but ESP unchanged, as the native */
void *sub_426cc0(void *s_, uint32_t pc, void *m) {
    (void)pc; uint8_t *s = s_, *g = m;   /* (not logged: pure, and the verify sandbox calls it too) */
    const uint32_t in = rd(s + HOST_ECX), out = rd(s + HOST_EDX);
    const uint32_t a = rd(g + in), b = rd(g + in + 4), c = rd(g + in + 8);
    wr(g + out, b); wr(g + out + 4, c); wr(g + out + 8, a);
    wr(s + HOST_ESP, rd(s + HOST_ESP) + 4); return m;
}

static const uint32_t cov_labels[] = {
#include "sd_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x10000];
void math_cov(unsigned a) { cov_map[a & 0xFFFF] = 1; }

static uint32_t rng = 777;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put(uint32_t a, uint32_t v) { for (int i = 0; i < 4; i++) wr(G[i] + a, v); }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint32_t key_bits(int odd, const uint32_t *pool, int npool) {
    const unsigned r = rnd() % 100;
    if (npool && r < 30) return pool[rnd() % npool];   /* ties */
    if (odd && r < 45) {
        static const uint32_t sp[] = {0x00000000u, 0x80000000u, 0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0x7FA00000u, 0xFF800123u,
                                      0x7F800000u, 0xFF800000u, 0x00000001u, 0x807FFFFFu, 0x00400000u, 0x7F7FFFFFu, 0xFF7FFFFFu};
        return sp[rnd() % (sizeof sp / 4)];
    }
    return fbits(frand(-3000.0f, 3000.0f));
}

#define SD_CAPN 2048
typedef struct { uint32_t n, w[SD_CAPN][4], nk, k[SD_CAPN]; } capcall;
static unsigned cases_bad, cases_run, verify_bad_total;
static void setup_common(unsigned nn, int odd, uint32_t esp, const capcall *cc) {
    for (int i = 0; i < 4; i++) {
        memset(G[i] + NODES, 0, 0x20000); memset(G[i] + OBJS, 0, 0x20000); memset(G[i] + HEAP, 0xCD, 0x40000);
        memset(G[i] + STK_LO, 0xEE, STK_HI - STK_LO);
    }
    put(0x01D19CACu, TBL); put(TBL, VA_ALLOC); put(TBL + 4, VA_FREE); put(0x01A557FCu, MAT);
    put(TEB + 8, STK_LO);
    uint32_t pool[6]; const int npool = rnd() % 3 ? (int)(rnd() % 6) : 0;
    for (int i = 0; i < npool; i++) pool[i] = key_bits(odd, NULL, 0);
    unsigned kk = 0;
    for (unsigned i = 0; i < nn; i++) {
        const uint32_t p = NODES + i * 0x40u, nx = NODES + ((i + 1) % nn) * 0x40u, o = OBJS + i * 0x40u;
        put(p, nx);
        if (cc) {
            put(p + 0x20, cc->w[i][1]); put(p + 0x0C, cc->w[i][2]); put(p + 0x34, cc->w[i][3] ? o : 0);
            const uint32_t key = (cc->w[i][1] && cc->w[i][3] && kk < cc->nk) ? cc->k[kk++] : 0x3F800000u;
            put(o + 0x14, key); put(o + 0x18, 0x40000000u); put(o + 0x1C, 0x40400000u);
        } else {
            put(p + 0x20, rnd() % 10 ? VA_CB + (rnd() % 8) * 16u : 0);
            put(p + 0x0C, rnd() % 2 ? rnd32() | 1u : 0);
            put(p + 0x34, rnd() % 10 ? o : 0);
            put(o + 0x14, key_bits(odd, pool, npool)); put(o + 0x18, fbits(frand(-1e4f, 1e4f))); put(o + 0x1C, fbits(frand(-1e4f, 1e4f)));
        }
        put(p + 4, rnd32()); put(p + 8, rnd32());
    }
    const uint32_t hb = HEAP + 8u * (rnd() % 4);
    for (int i = 0; i < 4; i++) { heap_next[i] = hb; alloc_fail[i] = 0; NL[i] = 0; }
    memset(S[0], 0, sizeof S[0]);
    for (int i = 0; i < 8; i++) wr(S[0] + RO[i], rnd32());
    wr(S[0] + HOST_EAX, NODES); wr(S[0] + HOST_ESP, esp);
    put(esp, 0x004700DEu);   /* the return address (0x470010's call) */
    const uint16_t cw = rnd() % 2 ? 0x7F : 0x27F; memcpy(S[0] + HOST_FPU_CW, &cw, 2);
    const uint16_t sw = (uint16_t)((rnd() % 8) << 11 | (rnd() % 2 ? 0x20 : 0)); memcpy(S[0] + HOST_FPU_SW, &sw, 2);
    for (int i = 0; i < 20; i += 2) S[0][HOST_FPU_CW - 32 + i + 1] = (uint8_t)(rnd() % 2);
    wr(S[0] + HOST_DSBASE - 16, TEB);
    memcpy(S[1], S[0], 4096); memcpy(S[2], S[0], 4096); memcpy(S[3], S[0], 4096);
}
static unsigned cmp_sides(int a, int b, uint32_t esp) {
    unsigned bad = 0;
    for (int i = 0; i < 8; i++) if (rd(S[a] + RO[i]) != rd(S[b] + RO[i])) bad |= 1u << i;
    if (memcmp(S[a] + HOST_FPU_CW, S[b] + HOST_FPU_CW, 2)) bad |= 1u << 8;
    if (memcmp(S[a] + HOST_FPU_SW, S[b] + HOST_FPU_SW, 2)) bad |= 1u << 9;
    if (memcmp(S[a] + HOST_FPU_CW - 32, S[b] + HOST_FPU_CW - 32, 20)) bad |= 1u << 10;
    if (memcmp(G[a] + esp - 0x200, G[b] + esp - 0x200, 0x240)) bad |= 1u << 11;
    if (memcmp(G[a] + HEAP, G[b] + HEAP, 0x40000)) {
        bad |= 1u << 12;
        static int shown; if (getenv("SD_DEBUG") && shown++ < 4) { unsigned o = 0, c = 0; for (o = 0; o < 0x40000; o += 4) if (rd(G[a] + HEAP + o) != rd(G[b] + HEAP + o)) { if (c++ < 6) printf("  heap +%x: %08x vs %08x\n", o, rd(G[a] + HEAP + o), rd(G[b] + HEAP + o)); } printf("  %u words differ; heap_next %x\n", c, heap_next[a] - HEAP); }
    }
    if (memcmp(G[a] + NODES, G[b] + NODES, 0x20000) || memcmp(G[a] + OBJS, G[b] + OBJS, 0x20000)) bad |= 1u << 13;
    if (NL[a] != NL[b] || memcmp(LOG[a], LOG[b], sizeof(rec) * (NL[a] < 2048 ? NL[a] : 2048))) bad |= 1u << 14;
    return bad;
}
/* the merge path (D) against A, as the 2026-10-30 ruling allows: every register at the return (callee-saved ones, and the
 * scratch ones are the last free's), CW, the memory at and above the returned ESP, the heap (both arrays), the tasks, every
 * faked call with its target, return address and stack arguments in order; not compared: SW / the x87 flag bytes (the
 * sort's last FCOMPP), the dead frame below the returned ESP, and, in the calls after the sort, EDX / EBP / SW / flags
 * (the sort's leftovers, which the callbacks receive as dead scratch) */
static int post_sort(uint32_t ret) { return ret == 0x47111Au || ret == 0x47112Bu || ret == 0x471159u || ret == 0x471177u; }
static unsigned cmp_merge(int a, int b, uint32_t esp) {
    unsigned bad = 0;
    for (int i = 0; i < 8; i++) if (rd(S[a] + RO[i]) != rd(S[b] + RO[i])) bad |= 1u << i;
    if (memcmp(S[a] + HOST_FPU_CW, S[b] + HOST_FPU_CW, 2)) bad |= 1u << 8;
    if (memcmp(G[a] + esp + 4, G[b] + esp + 4, 0x3C)) bad |= 1u << 11;
    if (memcmp(G[a] + HEAP, G[b] + HEAP, 0x40000)) bad |= 1u << 12;
    if (memcmp(G[a] + NODES, G[b] + NODES, 0x20000) || memcmp(G[a] + OBJS, G[b] + OBJS, 0x20000)) bad |= 1u << 13;
    if (NL[a] != NL[b]) bad |= 1u << 14;
    else for (unsigned i = 0; i < NL[a] && i < 2048; i++) {
        const rec *x = &LOG[a][i], *y = &LOG[b][i]; const int ps = post_sort(x->ret);
        if (x->va != y->va || x->ret != y->ret || memcmp(x->st, y->st, sizeof x->st)) { bad |= 1u << 14; break; }
        for (int r = 0; r < 8; r++) if (!(ps && (r == 2 || r == 4)) && x->r[r] != y->r[r]) { bad |= 1u << 15; break; }
        if (!ps && (x->sw != y->sw || memcmp(x->f, y->f, 20))) bad |= 1u << 16;
    }
    return bad;
}
static unsigned merge_cases, merge_nan_fallback;
static char sd_last_line[400];
static void grab(const char *l) { snprintf(sd_last_line, sizeof sd_last_line, "%s", l); }
static uint32_t ver_mism(void) {   /* the SORTDISP mismatch counter, from its line */
    sd_last_line[0] = 0; sa2v_sortdisp_dump(grab);
    const char *p = strstr(sd_last_line, " mism "); return p ? (uint32_t)atoi(p + 6) : 0;
}
#include <time.h>
static double t_tsx, t_nat, t_mrg;   /* host time of side A (translated) and B (native), all cases (SD_BENCH=1 prints it) */
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void run_case(unsigned nn, int odd, const capcall *cc, unsigned idx) {
    const uint32_t esp = STK_HI - 0x2000u - 16u * (rnd() % 64);
    setup_common(nn, odd, esp, cc);
    const uint32_t vm0 = ver_mism();
    double t0 = now_s();
    sa2v_sort_disp = 0; tsx_470d20(S[0], 0x470d20u, G[0]);
    double t1 = now_s();
    sa2v_sort_disp = 1; sub_470d20(S[1], 0x470d20u, G[1]);
    double t2 = now_s(); t_tsx += t1 - t0; t_nat += t2 - t1;
    sa2v_sort_disp = 2; sub_470d20(S[2], 0x470d20u, G[2]);
    { const double m0 = now_s(); sa2v_sort_disp = 3; sub_470d20(S[3], 0x470d20u, G[3]); t_mrg += now_s() - m0; }
    sa2v_sort_disp = 0;
    const unsigned b1 = cmp_sides(0, 1, esp), b2 = cmp_sides(0, 2, esp), b2w = cmp_merge(0, 3, esp);
    const uint32_t vm = ver_mism() - vm0;
    cases_run++; verify_bad_total += vm;
    if (b1 || b2 || b2w || vm) {
        cases_bad++;
        if (cases_bad <= 6) printf("case %u (n %u%s): native 0x%x, verify path 0x%x, merge path 0x%x, verify mism %u (%s)\n", idx, nn, cc ? " capture" : "", b1, b2, b2w, vm, sd_last_line);
    }
}
static void load_exe(const char *exe) {
    FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); exit(2); }
    fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) exit(2); fclose(fx);
    uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
    for (unsigned i = 0; i < ns; i++) {
        const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
        memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
        const uint32_t len = rs < vs ? rs : vs;
        if (base + va + len <= MEM) for (int k = 0; k < 4; k++) memcpy(G[k] + base + va, b + ro, len);
    }
    free(b);
}
int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 0; i < 4; i++) G[i] = calloc(1, MEM);
    load_exe(argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe");
    for (unsigned c = 0; c < cases; c++) {
        const unsigned r = rnd() % 100;
        const unsigned nn = r < 5 ? 1 + rnd() % 3 : r < 60 ? 1 + rnd() % 40 : r < 95 ? 1 + rnd() % 300 : 500 + rnd() % 40;
        run_case(nn, (c % 3) == 0, NULL, c);
    }
    printf("random: %u cases, %u differ; verify mismatches %u\n", cases_run, cases_bad, verify_bad_total);
    unsigned ncap = 0, cap_bad0 = cases_bad, ncnt = 0;
    t_tsx = t_nat = t_mrg = 0;
    if (argc > 3) {
        for (int f = 3; f < argc; f++) {
            FILE *fc = fopen(argv[f], "rb"); if (!fc) { fprintf(stderr, "cannot open %s\n", argv[f]); return 2; }
            static capcall cc; char mg[4];
            while (fread(mg, 1, 4, fc) == 4 && !memcmp(mg, "SDC1", 4)) {
                if (fread(&cc.n, 4, 1, fc) != 1 || cc.n > SD_CAPN) break;
                if (fread(cc.w, 16, cc.n, fc) != cc.n) break;
                if (fread(&cc.nk, 4, 1, fc) != 1 || cc.nk > SD_CAPN) break;
                if (fread(cc.k, 4, cc.nk, fc) != cc.nk) break;
                run_case(cc.n, 0, &cc, ncap); ncap++; ncnt += cc.nk;
            }
            fclose(fc);
        }
        printf("captured: %u calls (%u keys), %u differ\n", ncap, ncnt, cases_bad - cap_bad0);
        if (getenv("SD_BENCH")) printf("host time (captured calls only): translated %.1f us/call, native %.1f us/call, merge path %.1f us/call\n", t_tsx * 1e6 / ncap, t_nat * 1e6 / ncap, t_mrg * 1e6 / ncap);
    }
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFF]) { if (miss < 12) printf("label %x not reached\n", cov_labels[i]); miss++; }
    printf("coverage: %u of %u labels reached\n", (unsigned)NCOV - miss, (unsigned)NCOV);
    sa2v_sortdisp_dump(grab); printf("%s\n", sd_last_line);
    printf("%s\n", cases_bad ? (getenv("SD_MUTANT") ? "MUTANT CAUGHT" : "FAIL") : (getenv("SD_MUTANT") ? "MUTANT NOT CAUGHT" : "PASS"));
    return cases_bad ? 1 : 0;
}
