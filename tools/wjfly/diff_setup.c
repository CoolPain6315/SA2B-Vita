/* wjfly helper: one random call of 0x630550(task) as the task list makes it (x87 depth 0). task +34h data1 (byte 0 flag,
 * byte 3 player index, +14h.. last position), +38h cloud (points +0, count +4); the player slot [0x1DEA6C0 + 4 * index]
 * (0 sometimes: the delete path, 0x46F720 a logged fake), the player position [P + 14h..], the camera offset slot
 * [0x1DD92B0 + 4 * index] (0 or a vector), [0x174AFF7] 0/1; a delta mostly under the 100.0 gate [0x904E30], points
 * around the radius sqrt([0x905940]) = 200, count 0..300 (negative sometimes). 0x5EDFA0, 0x77FC30 and _CIsqrt (+ CRT
 * helpers) are the translated functions on both sides (real x87 effects through the state). Odd floats (NaN, +-inf, +-0,
 * denormals, huge) in some cases. The WHOLE state block is filled with random bytes (except the segment / TEB fields)
 * and compared byte for byte after the call (FULL_STATE=0: the template's compare only). */
#include <signal.h>
#include <unistd.h>
static void segv(int sig, siginfo_t *si, void *u) {
    (void)u; const uint8_t *a = si->si_addr;
    fprintf(stderr, "SIGNAL %d side %d addr %p (guest g1+%lx / g2+%lx) cur_fn %x\n", sig, side, si->si_addr, (long)(a - g1), (long)(a - g2), sa2v_cur_fn);
    _exit(5);
}
__attribute__((constructor)) static void segv_on(void) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = segv; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); }
#undef FAKE
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake_common(s, 0x##va, m); return m; }
FAKE(46f720)
static int ref_slots; static unsigned finite_odd;
static const uint32_t TASK = 0x00B10000u, D1 = 0x00B10100u, CL = 0x00B10200u, PLY = 0x00B10300u, VEC = 0x00B10400u, PTS = 0x00B20000u;
static uint32_t setup(int f) {
    (void)f;
    nrg = 0; oddcase = rnd() % 6 == 0 && !getenv("NO_ODD");
    if (getenv("FULL_STATE") && !atoi(getenv("FULL_STATE"))) memset(s1, 0, sizeof s1);
    else for (unsigned i = 0; i < sizeof s1; i++) s1[i] = (uint8_t)rnd();
    memset(s1 + HOST_DSBASE - 64, 0, 128);   /* segment selectors / bases (FS base set below) */
    for (int i = 0; i < 8; i++) memset(s1 + HOST_ST0 + HOST_ST_STRIDE * i, 0, HOST_ST_STRIDE);
    fill_random(TASK, 0x100); fill_random(D1, 0x40); fill_random(CL, 0x40); fill_random(PLY, 0x40); fill_random(VEC, 0x10);
    put32(TASK + 0x34, D1); put32(TASK + 0x38, CL);
    const unsigned idx = rnd() % 8 == 0 ? rnd() % 4 : rnd() % 2;
    put8(D1, (uint8_t)(rnd() % 6 == 0)); put8(D1 + 3, (uint8_t)idx);
    for (unsigned i = 0; i < 4; i++) put32(0x01DEA6C0u + 4 * i, rnd() % 12 == 0 ? 0 : PLY);
    for (unsigned i = 0; i < 4; i++) put32(0x01DD92B0u + 4 * i, rnd() % 3 == 0 ? VEC : 0);
    put8(0x0174AFF7u, (uint8_t)(rnd() % 3 == 0));
    const float sc = rnd() % 4 == 0 ? 400.0f : rnd() % 2 ? 40.0f : 2.0f;   /* the delta: mostly under the 100.0 gate */
    for (int k = 0; k < 3; k++) { const float p = rf(-3000.0f, 3000.0f); putf(PLY + 0x14 + 4 * k, p); putf(D1 + 0x14 + 4 * k, p + rf(-sc, sc)); }
    for (int k = 0; k < 3; k++) putf(VEC + 4 * k, rf(-10.0f, 10.0f));
    if (rnd() % 10 == 0) for (int k = 0; k < 3; k++) put32(D1 + 0x14 + 4 * k, rnd32());   /* any bits */
    int32_t cnt; switch (rnd() % 10) { case 0: cnt = 0; break; case 1: cnt = rnd() % 4; break; case 2: cnt = -(int32_t)(rnd() % 5) - 1; break;
        case 3: cnt = 100 + rnd() % 200; break; default: cnt = rnd() % 40; }
    put32(CL, PTS); put32(CL + 4, (uint32_t)cnt);
    fill_floats(PTS, 0x4000, -260.0f, 260.0f);
    if (rnd() % 8 == 0) for (int i = 0; i < 16; i++) putf(PTS + 4 * (rnd() % 0x1000), 0.0f * (rnd() % 2 ? 1.0f : -1.0f));
    /* half of the odd cases are FINITE odd (denormals, +-0, huge; NaN / infinities replaced by a denormal of the same sign):
     * these run the native (the NaN gate of sa2v_wjfly.c sends a call with a non-finite input to the translated code) */
    if (oddcase && rnd() % 2) {
        static const struct { uint32_t a, n; } fz[] = {{D1 + 0x14, 12}, {PLY + 0x14, 12}, {VEC, 12}, {PTS, 0x10000}};
        for (unsigned r = 0; r < 4; r++) for (uint32_t o = 0; o < fz[r].n; o += 4) {
            uint32_t u; memcpy(&u, g1 + fz[r].a + o, 4);
            if ((u & 0x7F800000u) == 0x7F800000u) put32(fz[r].a + o, (u & 0x80000000u) | (1u + rnd() % 0x7FFFFFu));
        }
        finite_odd++;
    }
    reg(HOST_ESP, E);
    fill_random(E - 0x800, 0x800); fill_random(E + 4, 0x40);
    put32(E, 0x470000u); put32(E + 4, TASK);
    reg(HOST_EAX, rnd32()); reg(HOST_ECX, rnd32()); reg(HOST_EDX, rnd32()); reg(HOST_EBX, rnd32());
    reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_DSBASE - 16, 0x00B00000u);
    {
        const unsigned top = rnd() % 8; ref_slots = 0;   /* 0x630550 needs all 8 slots: depth 0 at entry, nothing kept below */
        uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);
        if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;
        s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);
        for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    }
    region(E - 0x800, 0x800); region(E, 0x40);
    region(TASK, 0x100); region(D1, 0x40); region(CL, 0x40); region(PLY, 0x40); region(VEC, 0x10);
    region(PTS, 0x4000); region(PTS + 0x4000, 0x4000); region(PTS + 0x8000, 0x4000); region(PTS + 0xC000, 0x4000);
    region(0x01DEA6C0u, 0x10); region(0x01DD92B0u, 0x10); region(0x0174AFF7u, 1);
    return 0x630550;
}
extern int sa2v_wj_fly;
#define DIFF_INIT() (sa2v_wj_fly = getenv("WJ_FLY") ? atoi(getenv("WJ_FLY")) : 1)
#define DIFF_STATS() printf("  finite-odd cases (denormals / +-0 / huge on the native path): %u\n", finite_odd)
