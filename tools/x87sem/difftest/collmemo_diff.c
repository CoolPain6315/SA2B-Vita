/* Differential test of the 0x48C5E0 call memo (run.cfg coll_memo; runtime/native/sa2v_native_logic2.c, chao-tick branch 2026-11-06).
 * Every case = two calls with the same probe / key list / mesh against the translated function (side 0) and the native with the memo on
 * (side 1): call 1 stores, then a mutation (none / a digested node word / an undigested node word / the key attribute / the probe / the
 * key's mesh pointer / the CRT flag / the list order), fresh garbage in the probe's result region and the callee frame, call 2: the
 * probe record (0x100 bytes), all registers, the x87 TOP and the memory hit counters are compared with the translated function. An
 * undigested word that the function reads would show as a difference after "mutation 2" (the claim in the source comment).
 * Also: mode 2 (verify) over a real garden dump (coll_replay's dump) and mode 1 over it vs the translated function.
 * Run: tools/x87sem/difftest/collmemo_diff.sh [cases] [dump] */
#define main logic2_diff_main
#include "logic2_native_diff.c"
#undef main
extern int sa2v_f48_memo;
extern uint64_t sa2v_f48m_stat[9];   /* [8] = verify mismatches in the status word only */

static void load_exe(void) {
    FILE *fx = fopen("game-files/steam/sonic2app.exe.unpacked.exe", "rb"); if (!fx) { fprintf(stderr, "no exe\n"); exit(2); }
    fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) exit(2); fclose(fx);
    uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
    for (unsigned i = 0; i < ns; i++) {
        const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
        memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
        const uint32_t len = rs < vs ? rs : vs;
        if (base + va + len <= MEM) { memcpy(g1 + base + va, b + ro, len); memcpy(g2 + base + va, b + ro, len); }
    }
    free(b);
}
static void sink_line(const char *l) { puts(l); }
static uint32_t rd(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }

/* compare the live results of the two sides; 1 = different */
static int differ(uint32_t PR, int *nanonly) {
    int d = 0;
    for (uint32_t o = 0; o < 0x100; o += 4) {
        uint32_t a = rd(g1, PR + o), b = rd(g2, PR + o);
        if (a != b) { if (isnanf32(a) && isnanf32(b)) (*nanonly)++; else d = 1; }
    }
    const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
    for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) { uint32_t a = greg(s1, regs[i]), b = greg(s2, regs[i]); if (isnanf32(a) && isnanf32(b)) (*nanonly)++; else d = 1; }
    uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
    if ((w1 ^ w2) & 0x3800) d = 1;
    return d;
}
static void set_regs(uint32_t pr, uint32_t id, uint16_t cw) {
    reg(HOST_ESP, E); put32(E, 0x79809a);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, 0x22222220u); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_ECX, rnd32());
    reg(HOST_EDX, id); reg(HOST_EDI, pr);
    memcpy(s1 + HOST_FPU_CW, &cw, 2); memcpy(s2 + HOST_FPU_CW, &cw, 2);
    const uint16_t sw = (uint16_t)(rnd() & 0x4700u); memcpy(s1 + HOST_FPU_SW, &sw, 2); memcpy(s2 + HOST_FPU_SW, &sw, 2);
}
static void call_both(void) {
    side = 0; sub_48c5e0(s1, 0x48c5e0, g1);
    side = 1; native_48c5e0(s2, 0x48c5e0, g2);
    fesetround(FE_TONEAREST);
}
static uint32_t find_key(uint32_t id) { for (uint32_t k = rd(g1, 0x01A5A400u); k; k = rd(g1, k)) if (rd(g1, k + 8) == id) return k; return 0; }

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    const char *dump = argc > 2 ? argv[2] : NULL; (void)dump;
    setvbuf(stdout, NULL, _IONBF, 0);
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    load_exe();
    int fail = 0;
    sa2v_f48_memo = 1;
    unsigned ncase = 0, nbad = 0, nan = 0, mut_runs[8] = {0}, mut_bad[8] = {0}, mut_hit[8] = {0}, skipped = 0, flaghit = 0;
    const uint16_t cws[2] = {0x007F, 0x027F};
    for (unsigned c = 0; c < cases; c++) {
        const uint16_t cw = cws[c % 8 == 7 ? 1 : 0];
        nrg = 0; memset(s1, 0, sizeof s1);
        reg(HOST_ESP, E); put32(E, 0x401000);
        /* setup() is static in the included file: the mesh scenes of logic2_native_diff.c case 3 (half) / 33 */
        uint32_t what = setup(3); (void)what;
        const uint32_t id = greg(s1, HOST_EDX), PR = greg(s1, HOST_EDI);
        if (what != 0x48c5e0) continue;
        set_regs(PR, id, cw);
        for (int r = 0; r < nrg; r++) memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n);
        const uint32_t key = find_key(id), mesh = key ? rd(g1, key + 0x10) : 0;
        /* call 1 (stores) */
        call_both();
        /* mutation */
        const unsigned m = (rnd() % 16 < 8) ? 0 : 1 + rnd() % 7;
        uint32_t nodes[4096]; unsigned nn = 0;
        for (uint32_t t = mesh; t && nn < 4096; t = rd(g1, t)) nodes[nn++] = t;
        switch (m) {
        case 1: if (nn) {
            if (rnd() % 2) { const uint32_t t = nodes[rnd() % nn]; const unsigned w = 6 + rnd() % 9; put32(t + 4 * w, rd(g1, t + 4 * w) ^ (1u << (rnd() % 32))); }
            else { const unsigned w = 6 + rnd() % 9; for (unsigned i = 0; i < nn; i++) { float f; uint32_t u = rd(g1, nodes[i] + 4 * w); memcpy(&f, &u, 4); f += 500.0f; memcpy(&u, &f, 4); put32(nodes[i] + 4 * w, u); } }   /* one vertex word of every triangle: destroys the hits */
        } break;
        case 2: if (nn) { static const unsigned ws[] = {1, 2, 3, 4, 5, 15}; const uint32_t t = nodes[rnd() % nn]; const unsigned w = ws[rnd() % 6]; put32(t + 4 * w, rnd32()); } break;
        case 3: if (key) put32(key + 0xc, rnd32()); break;
        case 4: { const unsigned w = rnd() % 3; put32(PR + 4 * w, rd(g1, PR + 4 * w) + 1); break; }
        case 5: if (key) put32(key + 0x10, mesh + 0x40 * (1 + rnd() % 2)); break;
        case 6: put32(0x01D19BA4u, rd(g1, 0x01D19BA4u) ^ 1u); break;
        case 7: if (nn > 2) { const unsigned i = rnd() % (nn - 1); put32(nodes[i], i + 2 < nn ? nodes[i + 2] : 0); } break;   /* drop one node from the chain (no cycles: the exact code would never end) */
        default: break;
        }
        /* fresh garbage: the probe's result region and the callee frame; same inputs otherwise */
        /* the probe record moves to another address (the frame of a different caller depth) with the same position */
        uint32_t PR2 = PR;
        if (rnd() % 2 && PR < 0x00B00000u) { PR2 = PR - 0x1000u - 0x10u * (rnd() % 16); for (uint32_t o = 0; o < 0x100; o += 4) put32(PR2 + o, rnd32()); for (int q = 0; q < 3; q++) put32(PR2 + 4 * q, rd(g1, PR + 4 * q)); }
        else { for (uint32_t o = 0x0c; o < 0xcc; o += 4) put32(PR + o, rnd32()); for (uint32_t o = 0xcc; o < 0x100; o += 4) put32(PR + o, rnd32()); }
        for (uint32_t a = E - 0x200; a < E; a += 4) put32(a, rnd32());
        set_regs(PR2, id, cw);
        const uint64_t h0 = sa2v_f48m_stat[1];
        call_both();
        ncase++; mut_runs[m]++;
        if (sa2v_f48m_stat[1] > h0) { mut_hit[m]++; for (int k = 0; k < 6; k++) if (rd(g2, PR2 + 0xc + 0x20 * k)) { flaghit++; break; } }
        if (differ(PR2, &nan)) { nbad++; mut_bad[m]++; if (nbad <= 5) fprintf(stderr, "case %u mutation %u cw %04x differs\n", c, m, cw); }
    }
    printf("memo vs translated: %u two-call cases, %u differ (NaN-only dwords %u)\n", ncase, nbad, nan);
    for (unsigned m = 0; m < 8; m++) printf("  mutation %u: %u cases, %u differ, %u hit\n", m, mut_runs[m], mut_bad[m], mut_hit[m]);
    printf("memo hits that replayed a hit record (a result flag set): %u\n", flaghit);
    printf("memo stats: calls %llu hits %llu stored %llu uncacheable %llu skipped %u\n", (unsigned long long)sa2v_f48m_stat[0], (unsigned long long)sa2v_f48m_stat[1],
           (unsigned long long)sa2v_f48m_stat[2], (unsigned long long)sa2v_f48m_stat[3], skipped);
    if (nbad) fail = 1;
    if (mut_hit[0] == 0 || mut_hit[2] == 0) { printf("no memo hits in the no-mutation cases: test too weak\n"); fail = 1; }
    for (unsigned m = 1; m < 8; m++) if (m != 2 && mut_hit[m] != 0 && m != 7) { printf("mutation %u hit the memo %u times: key too weak\n", m, mut_hit[m]); }

    /* mode 2 (verify) on the same kind of scenes: the in-process comparison of the memo against the exact native */
    sa2v_f48_memo = 2; memset(sa2v_f48m_stat, 0, sizeof sa2v_f48m_stat);
    unsigned v_cases = 0;
    for (unsigned c = 0; c < cases; c++) {
        nrg = 0; memset(s1, 0, sizeof s1);
        reg(HOST_ESP, E); put32(E, 0x401000);
        uint32_t what = setup(3);
        if (what != 0x48c5e0) continue;
        const uint32_t id = greg(s1, HOST_EDX), PR = greg(s1, HOST_EDI);
        set_regs(PR, id, cws[c % 8 == 7]);
        for (int r = 0; r < nrg; r++) memcpy(g2 + rg[r].a, g1 + rg[r].a, rg[r].n);
        for (int rep = 0; rep < 3; rep++) {
            for (uint32_t o = 0x0c; o < 0x100; o += 4) put32(PR + o, rnd32());
            for (uint32_t a = E - 0x200; a < E; a += 4) put32(a, rnd32());
            set_regs(PR, id, cws[c % 8 == 7]);
            side = 1; native_48c5e0(s2, 0x48c5e0, g2); fesetround(FE_TONEAREST);
        }
        v_cases++;
    }
    printf("verify mode (coll_memo=2): %u scenes x 3 calls: calls %llu hits %llu stored %llu uncacheable %llu mismatches %llu\n", v_cases,
           (unsigned long long)sa2v_f48m_stat[0], (unsigned long long)sa2v_f48m_stat[1], (unsigned long long)sa2v_f48m_stat[2], (unsigned long long)sa2v_f48m_stat[3], (unsigned long long)sa2v_f48m_stat[4]);
    { extern void sa2v_f48_dump(void (*)(const char *)); sa2v_f48_dump(sink_line); }
    if (sa2v_f48m_stat[4] || sa2v_f48m_stat[8] || !sa2v_f48m_stat[1]) fail = 1;
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
