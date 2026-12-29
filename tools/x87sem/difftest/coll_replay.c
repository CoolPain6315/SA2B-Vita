/* 0x48C5E0 replay of real Chao-garden calls (2026-10-27, triangle skip): a dump written by the host instrumented harness
 * (build/coll-host/logic2_stats.c, SA2V_COLL_DUMP: the probed meshes as the game built them and, per call, EDX, EDI, the
 * 100h-byte probe record) is replayed against the translated function, the current native and the previous native (git
 * HEAD's sa2v_native_logic2.c built as old_*). Every call is compared (probe record, frame, registers, x87 TOP/ST0, faked
 * call log; the NaN-only allowance of logic2_native_diff.c) and timed (host, callees included).
 * The dump is game-derived data: it stays in build/ (git-ignored). Run: tools/x87sem/difftest/coll_replay.sh [DUMP] [REPS] */
#define main logic2_diff_main
#include "logic2_native_diff.c"
#undef main
fn_t old_48c5e0;

typedef struct { uint32_t edx, edi, mesh, ra; uint8_t probe[0x100]; } rcall;
static rcall *rc; static unsigned nrc;
static double now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }

static void load(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
    static uint32_t keymesh[64]; unsigned nk = 0;
    rc = calloc(100000, sizeof *rc);
    int t;
    while ((t = fgetc(f)) != EOF) {
        if (t == 'M') {
            uint32_t m, n; if (fread(&m, 4, 1, f) != 1 || fread(&n, 4, 1, f) != 1) break;
            for (uint32_t k = 0; k < n; k++) {
                uint32_t a; uint8_t d[0x40];
                if (fread(&a, 4, 1, f) != 1 || fread(d, 0x40, 1, f) != 1) exit(3);
                if (a + 0x40 > MEM) { fprintf(stderr, "node %x outside the test memory\n", a); exit(3); }
                memcpy(g1 + a, d, 0x40); memcpy(g2 + a, d, 0x40);
            }
            if (nk < 64) keymesh[nk++] = m;
        } else {
            rcall *c = &rc[nrc];
            if (fread(&c->edx, 4, 4, f) != 4 || fread(c->probe, 0x100, 1, f) != 1) break;
            uint32_t fc; if (fread(&fc, 4, 1, f) != 1) break;
            if (c->edi + 0x100 > MEM) { fprintf(stderr, "probe %x outside the test memory\n", c->edi); exit(3); }
            if (nrc < 99999) nrc++;
        }
    }
    fclose(f);
    /* the key list at [0x1A5A400]: five other ids first (the game walked ~11 keys per call), then one key per mesh with
     * the id its calls used */
    const uint32_t N = 0x00BE1000u; unsigned nkeys = 0;
    uint32_t ids[64] = {0};
    for (unsigned k = 0; k < nk; k++) for (unsigned i = 0; i < nrc; i++) if (rc[i].mesh == keymesh[k]) { ids[k] = rc[i].edx; break; }
    put32(0x01A5A400u, N);
    for (unsigned k = 0; k < 5 + nk; k++, nkeys++) {
        const uint32_t a = N + 0x20 * k;
        put32(a, k + 1 < 5 + nk ? a + 0x20 : 0);
        put32(a + 8, k < 5 ? 0x7000 + k : ids[k - 5]); put32(a + 0xc, 0x1234); put32(a + 0x10, k < 5 ? 0 : keymesh[k - 5]);
    }
    printf("dump %s: %u calls, %u meshes, %u keys\n", path, nrc, nk, nkeys);
}

static void prep(unsigned i, uint16_t cw) {
    const rcall *c = &rc[i];
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x79809a);
    reg(HOST_EAX, 0x11111111u); reg(HOST_EBX, 0x22222222u); reg(HOST_EBP, 0x33333333u); reg(HOST_ESI, 0x44444444u);
    reg(HOST_ECX, 0); reg(HOST_EDX, c->edx); reg(HOST_EDI, c->edi);
    memcpy(g1 + c->edi, c->probe, 0x100); memcpy(g2 + c->edi, c->probe, 0x100);
    for (uint32_t a = E - 0x200; a < E; a += 4) put32(a, 0x5A5A5A5Au ^ a);
    memcpy(s1 + HOST_FPU_CW, &cw, 2);
    memcpy(s2, s1, sizeof s1);
    nlog[0] = nlog[1] = 0;
}
static int same(unsigned i, unsigned *nan) {
    const rcall *c = &rc[i]; int d = 0;
    const uint32_t ra[2] = {c->edi, E - 0x60}, rn[2] = {0x100, 0x68};
    for (int r = 0; r < 2; r++) for (uint32_t o = 0; o < rn[r]; o += 4) {
        uint32_t a, b; memcpy(&a, g1 + ra[r] + o, 4); memcpy(&b, g2 + ra[r] + o, 4);
        if (a != b) { if (isnanf32(a) && isnanf32(b)) (*nan)++; else d = 1; }
    }
    const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
    for (int k = 0; k < 8; k++) if (memcmp(s1 + regs[k], s2 + regs[k], 4)) d = 1;
    uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
    if ((w1 ^ w2) & 0x3800) d = 1;
    const unsigned t1 = (w1 >> 11) & 7;
    if (memcmp(s1 + HOST_ST0 + HOST_ST_STRIDE * t1, s2 + HOST_ST0 + HOST_ST_STRIDE * t1, 8)) d = 1;
    if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) d = 1;
    return d;
}

int main(int argc, char **argv) {
    const char *dump = argc > 1 ? argv[1] : "build/coll-host/dump1.bin";
    const unsigned reps = argc > 2 ? (unsigned)atoi(argv[2]) : 5;
    setvbuf(stdout, NULL, _IONBF, 0);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    { extern int sa2v_f48_mode; const char *e48 = getenv("F48_MODE"); if (e48) { sa2v_f48_mode = atoi(e48); fprintf(stderr, "F48_MODE %d\n", sa2v_f48_mode); } }
    {   /* the game executable's sections, as logic2_native_diff.c */
        FILE *fx = fopen("game-files/steam/sonic2app.exe.unpacked.exe", "rb"); if (!fx) return 2;
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
            const uint32_t len = rs < vs ? rs : vs;
            if (base + va + len <= MEM) { memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len); }
        }
        free(b);
    }
    load(dump);
    int fail = 0;
    const uint16_t cws[2] = {0x007F, 0x027F};
    fn_t *nat[2] = {native_48c5e0, old_48c5e0}; const char *nn[2] = {"native (triangle skip)", "previous native (HEAD)"};
    for (int ci = 0; ci < 2; ci++) for (int k = 0; k < 2; k++) {   /* correctness: every call, translated vs each native */
        unsigned bad = 0, nan = 0;
        for (unsigned i = 0; i < nrc; i++) {
            prep(i, cws[ci]);
            side = 0; sub_48c5e0(s1, 0x48c5e0, g1);
            side = 1; nat[k](s2, 0x48c5e0, g2);
            if (same(i, &nan)) { if (bad++ < 3) fprintf(stderr, "call %u differs (cw %04x, %s)\n", i, cws[ci], nn[k]); }
        }
        printf("cw %04x %s vs translated: %u calls, %u differ (NaN-only dwords %u)\n", cws[ci], nn[k], nrc, bad, nan);
        if (bad && k == 0) fail = 1;
    }
    memset(f48_st, 0, sizeof f48_st);
    for (int ci = 0; ci < 2; ci++) {   /* timing (each call prepared the same way; the prep is outside the clock) */
        double t[3] = {0, 0, 0};
        fn_t *fx[3] = {sub_48c5e0, old_48c5e0, native_48c5e0};
        for (unsigned r = 0; r < reps; r++) for (int k = 0; k < 3; k++) for (unsigned i = 0; i < nrc; i++) {
            prep(i, cws[ci]); side = 0;
            const double a = now_ns(); fx[k](s1, 0x48c5e0, g1); t[k] += now_ns() - a;
        }
        printf("cw %04x host ns per call (callees included, %u calls x %u): translated %.0f, previous native %.0f, native (skip) %.0f (%.2fx the previous)\n",
               cws[ci], nrc, reps, t[0] / (nrc * reps), t[1] / (nrc * reps), t[2] / (nrc * reps), t[1] / t[2]);
    }
    printf("skip statistics (timing runs): classified level 1 %lu, 2 %lu, 3 %lu, not classified %lu; runs: none %lu, replay from the first %lu, later %lu\n",
           f48_st[1], f48_st[2], f48_st[3], f48_st[0], f48_st[4], f48_st[5], f48_st[6]);
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
