/* collresp2 helper: one random call of an item-response handler (HVA, set by tools/collresp2/diff.sh) as 0x485620 makes it,
 * on the item / task world of tools/coll5/resp_setup.c: tasks (task + 34h -> a block: angles +8 / +0Ch / +10h, position
 * +14h, +2Ch -> a record), items of 40h bytes (type +1, flags word +2 / dword +4: 20h own vector, 8000h block + vector,
 * 200h, neither: the matrix path; vector +8, radii / extents +14h..+24h, angle +28h), the matrix stack [0x1A557FC] in a
 * 200h pool (its limit [0x2670588] sometimes at or below the top: the no-push path), distances near (hit paths, whose
 * callees are recording fakes on both sides) or far (the misses), odd floats in some cases. The pure helpers the natives
 * call as nh_* (0x47F1C0 ...) are the translated ones on the reference side; memcpy 0x7A62F0, memset 0x7ACDE0 and _CIsqrt
 * 0x8290A0 (+ its CRT callees) are the real translated CRT on both sides' guest calls (the natives' direct paths are thus
 * compared against them); the matrix natives and every hit-path callee are fakes. */
#include <signal.h>
#include <unistd.h>
static void segv(int sig, siginfo_t *si, void *u) {
    (void)u; const uint8_t *a = si->si_addr;
    fprintf(stderr, "SIGNAL %d side %d addr %p (guest g1+%lx / g2+%lx) cur_fn %x\n", sig, side, si->si_addr, (long)(a - g1), (long)(a - g2), sa2v_cur_fn);
    _exit(5);
}
__attribute__((constructor)) static void segv_on(void) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = segv; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); }
static int ref_slots;
static const uint32_t TASK = 0x00BD0000u, CB = 0x00BD2000u, ITEMS = 0x00BD6000u, RECS = 0x00BD8000u, MS = 0x00BE0000u;
static float getf(uint32_t a) { float v; memcpy(&v, g1 + a, 4); return v; }
static uint32_t getu(uint32_t a) { uint32_t v; memcpy(&v, g1 + a, 4); return v; }
/* A call made with no live x87 value (TOP = the handler's entry TOP): the slot at TOP is dead (empty), and the translated
 * code may hold a stale value there (a push 8 deep wraps onto it) that the natives (x[] model, live values only) do not
 * write; the fakes log ST0, so zero that dead slot on both sides first (a live ST0 is logged and compared as it is). */
static unsigned entry_top;
static void dead_st0(void *s) { uint8_t *st = s; if (x87_top(st) == entry_top) memset(st + HOST_ST0 + HOST_ST_STRIDE * entry_top, 0, 8); }
#undef FAKE
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); fake_common(s, 0x##va, m); return m; }
/* FAKE1: the callee leaves one x87 value (ST0 out) */
#define FAKE1(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); const uint32_t h_ = fake_common(s, 0x##va, m); \
        uint8_t *st_ = s; uint16_t w_; memcpy(&w_, st_ + HOST_FPU_SW, 2); const unsigned t_ = ((w_ >> 11) - 1u) & 7u; \
        w_ = (uint16_t)((w_ & ~0x3800u) | t_ << 11); memcpy(st_ + HOST_FPU_SW, &w_, 2); \
        const double d_ = (double)(h_ % 20000u) * 0.01 - 100.0; memcpy(st_ + HOST_ST0 + HOST_ST_STRIDE * t_, &d_, 8); return m; }
FAKE1(77fc30) FAKE1(77f3a0) FAKE1(77fba0)
FAKE(427470) FAKE(4274e0) FAKE(4275b0) FAKE(427680) FAKE(4273b0) FAKE(426cc0)
FAKE(47ebb0) FAKE(47ec50) FAKE(47ed60) FAKE(429000) FAKE(47ff50) FAKE(77fe10) FAKE(7ae5ec) FAKE(7ba902) FAKE(7ae565)
/* 0x47EB30 returns 0 / 1 (both continuations), 0x46DCC0 a negative index, 0x4866C0 0 / 1 */
void *sub_47eb30(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); const uint32_t h = fake_common(s, 0x47eb30, m); sreg(s, HOST_EAX, h & 1); return m; }
void *sub_46dcc0(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); fake_common(s, 0x46dcc0, m); sreg(s, HOST_EAX, 0xFFFFFFFFu); return m; }
void *sub_4866c0(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); const uint32_t h = fake_common(s, 0x4866c0, m); sreg(s, HOST_EAX, (h >> 3) & 1); return m; }
/* 0x47FDB0 returns a jump-table index 0..3 (or out of range) */
void *sub_47fdb0(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); const uint32_t h = fake_common(s, 0x47fdb0, m); sreg(s, HOST_EAX, (h >> 4) % 5); return m; }
/* the handlers not under test this build (their wrappers' fallbacks; never called) */
#define TSXSTUB(va) void *tsx_##va(void *s, uint32_t pc, void *m) { (void)s; (void)pc; fprintf(stderr, "unexpected tsx_" #va "\n"); exit(3); return m; }
TSXSTUBS
static void put_item(uint32_t q, int a_side) {
    put8(q + 1, (uint8_t)(a_side ? 7 : rnd() % 7));
    put8(q, (uint8_t)rnd()); put16(q + 2, (uint16_t)rnd());
    const unsigned fr_ = rnd() % 10;
    uint32_t fl = fr_ < 4 ? (0x20u | (rnd() % 3 ? 0 : rnd32() & ~0x20u)) : fr_ < 6 ? ((rnd32() | 0x8000u) & ~0x20u) : (rnd32() & ~0x8020u);
    if (rnd() % 2) fl &= 0xFFFFu;
    put32(q + 4, fl);
    for (int j = 0; j < 3; j++) putf(q + 8 + 4 * j, rf(-50.0f, 50.0f));
    putf(q + 0x14, rnd() % 8 ? fr(0.0f, 25.0f) : rf(-10.0f, 60.0f));
    for (uint32_t o = 0x18; o < 0x28; o += 4) putf(q + o, rnd() % 6 ? fr(0.0f, 30.0f) : rf(-30.0f, 60.0f));
    put32(q + 0x28, rnd() % 3 ? (rnd() % 0x10000) : rnd32());
    for (uint32_t o = 0x2C; o < 0x40; o += 4) putf(q + o, fr(-10.0f, 10.0f));
}
static uint32_t setup(int f) {
    (void)f;
    nrg = 0; oddcase = rnd() % 6 == 0 && !getenv("NO_ODD");
    memset(s1, 0, sizeof s1);
    const uint32_t ta = TASK + 0x40 * (rnd() % 4), tb = TASK + 0x40 * (4 + rnd() % 4);
    const uint32_t ia = ITEMS + 0x40 * (rnd() % 4), ib = ITEMS + 0x40 * (4 + rnd() % 4);
    reg(HOST_ESP, E);
    fill_random(E - 0x800, 0x800); fill_random(E + 4, 0x40);
    reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ECX, rnd() % 10);
    reg(HOST_EAX, ia); reg(HOST_EDX, tb); reg(HOST_ESI, ib); reg(HOST_EDI, ta);
    switch (HVA) {
    case 0x480c50: put32(E, 0x4856B9u); put32(E + 4, ta); put32(E + 8, ia); put32(E + 12, tb); put32(E + 16, ib); break;
    case 0x47ffc0: case 0x47f920: put32(E, HVA == 0x47ffc0 ? 0x4856A7u : 0x485683u); put32(E + 4, ta); put32(E + 8, ia); put32(E + 12, tb); reg(HOST_EAX, ib); break;
    case 0x483450: put32(E, 0x485694u); put32(E + 4, ta); put32(E + 8, tb); put32(E + 12, ib); break;
    case 0x484460: put32(E, 0x485748u); put32(E + 4, ta); put32(E + 8, ia); put32(E + 12, tb); reg(HOST_EBX, ib); break;
    }
    region(E - 0x800, 0x840);
    reg(HOST_DSBASE - 16, 0x00B00000u);
    {
        const unsigned top = rnd() % 8; ref_slots = 0; entry_top = top;   /* the handlers reach depth 7: no caller value fits (none in the game) */
        uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);
        if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;
        s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);
        for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    }
    /* the matrix stack: top at one of 4 slots, the limit sometimes at / below the top (no push), the base below */
    fill_random(MS, 0x200);
    for (uint32_t k = 0; k < 0x200; k += 0x30) rand_matrix(MS + k);
    put32(0x01A557FCu, MS + 0x30 * (rnd() % 4)); put32(0x02670588u, MS + 0x30 * (rnd() % 8 == 0 ? rnd() % 4 : 4 + rnd() % 2)); put32(0x0267053Cu, MS);
    region(MS, 0x200); region(0x01A557FCu, 4);
    fill_random(TASK, 0x40 * 8); fill_random(CB, 0x40 * 8); fill_random(ITEMS, 0x40 * 8); fill_random(RECS, 0x100 * 8);
    for (unsigned i = 0; i < 8; i++) {
        const uint32_t t = TASK + 0x40 * i, c = CB + 0x40 * i;
        put32(t + 0x34, c); put32(c + 0x2C, RECS + 0x100 * i);
        put32(c, rnd() % 2 ? 0 : rnd32()); put32(c + 4, rnd32());
        put8(c + 1, (uint8_t)(rnd() % 4)); put8(c + 2, (uint8_t)(rnd() % 7));   /* 0x47FEA0: player index / kind bytes */
        put32(t + 0x8, rnd() % 2 ? 0 : TASK + 0x40 * (rnd() % 8));             /* parent task */
        put32(t + 0x40, RECS + 0x800 + 0x10 * i); put8(RECS + 0x800 + 0x10 * i, (uint8_t)(rnd() % 4));
        for (int k = 0; k < 3; k++) put32(c + 8 + 4 * k, rnd() % 3 ? 0 : rnd() % 2 ? rnd() % 0x10000 : rnd32());
        for (int k = 0; k < 3; k++) putf(c + 0x14 + 4 * k, rf(-60.0f, 60.0f));
        for (uint32_t o = 0x20; o < 0x2C; o += 4) putf(c + o, fr(-5.0f, 5.0f));
        for (uint32_t o = 0x30; o < 0x40; o += 4) putf(c + o, fr(-5.0f, 5.0f));
        put_item(ITEMS + 0x40 * i, i < 4);
        for (uint32_t o = 0; o < 0x100; o += 2) put16(RECS + 0x100 * i + o, rnd() % 3 ? 0 : (uint16_t)rnd());
    }
    /* the scale: mostly a near cluster (hits and boundary cases), sometimes far apart */
    const unsigned mode = rnd() % 4;
    if (mode < 3) {
        const uint32_t ca = getu(ta + 0x34), cb = getu(tb + 0x34);
        const float sc = mode == 0 ? 2.0f : mode == 1 ? 15.0f : 60.0f;
        for (int k = 0; k < 3; k++) {
            putf(cb + 0x14 + 4 * k, getf(ca + 0x14 + 4 * k) + fr(-sc, sc));
            putf(ib + 8 + 4 * k, getf(ia + 8 + 4 * k) + fr(-sc, sc));
        }
    }
    if (oddcase) for (int q = 0; q < 3; q++) putf((rnd() % 2 ? ia : ib) + 8 + 4 * (rnd() % 7), odd_float());
    put32(0x01A5A234u, 0x00BC4000u); fill_floats(0x00BC0000u, 0x8000, -50.0f, 50.0f);   /* 0x47FEA0's player-position table */
    region(TASK, 0x40 * 8); region(CB, 0x40 * 8); region(ITEMS, 0x40 * 8); region(RECS, 0x100 * 8 + 0x100);
    return HVA;
}
extern int sa2v_coll_resp2;
#define DIFF_INIT() (sa2v_coll_resp2 = getenv("COLL_RESP2") ? atoi(getenv("COLL_RESP2")) : 1)
#define DIFF_STATS() do { } while (0)
