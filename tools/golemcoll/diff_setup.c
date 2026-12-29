/* golemcoll helper: one random call of the dynamic-collision rebuild walk 0x48B9F0(object, flags, entry) as 0x48BE80 makes
 * it (x87 depth 0; return address 0x48C1F8): a random object tree (njObject 34h: model +4, position +8, angles +14h, scale
 * +20h, child +2Ch, sibling +30h; up to 7 nodes, depth <= 4; a null model sometimes), models (vertices +0, mesh sets +0Ch,
 * materials +10h (or 0), mesh-set count word +14h), mesh sets of 18h bytes of all four kinds (word +0 kind C000h | material,
 * +2 count, +4 index data: triangles, quads, strips with a header word (bit 15 = flipped start, count clamped to 400h),
 * occasionally a huge strip), vertex indices mostly in range (sometimes any int16), the polygon pool [0x1A5A3F8] (0..700
 * records of 40h, linked in order or shuffled; short pools exhaust it: 0x4974F0's null path), the bucket table 0x19EDC00
 * zero (as 0x48BE80 leaves it) or with old heads, [0x1DDE264] / [0x1DDE260], the matrix stack [0x1A557FC] (its limit
 * [0x2670588] sometimes at the top: the no-push path; base [0x267053C]). Odd floats (NaN, +-inf, +-0, denormals, huge) in
 * some cases. Reference: the translated 0x48B9F0 / 0x48B610 / 0x48B510 / 0x4974F0; on both sides the matrix natives,
 * njCalcPoint 0x426CC0 (writes a deterministic function of its source vector to its destination), _chkstk 0x7BDEE0 (moves
 * ESP down by EAX) and _ftol 0x8287C0 (pops ST0, returns its truncation) are logged fakes. */
#include <signal.h>
#include <unistd.h>
static void segv(int sig, siginfo_t *si, void *u) {
    (void)u; const uint8_t *a = si->si_addr;
    fprintf(stderr, "SIGNAL %d side %d addr %p (guest g1+%lx / g2+%lx) cur_fn %x\n", sig, side, si->si_addr, (long)(a - g1), (long)(a - g2), sa2v_cur_fn);
    _exit(5);
}
__attribute__((constructor)) static void segv_on(void) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = segv; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); }
static int ref_slots;
static const uint32_t OBJ = 0x00B10000u, MODEL = 0x00B12000u, MESH = 0x00B14000u, MAT = 0x00B16000u, IDX = 0x00B70000u,
                      VTX = 0x00C00000u, POOLR = 0x00D00000u, OLDR = 0x00D30000u, MS = 0x00D40000u;
static unsigned entry_top;
static float getf(uint32_t a) { float v; memcpy(&v, g1 + a, 4); return v; }
static uint32_t getu(uint32_t a) { uint32_t v; memcpy(&v, g1 + a, 4); return v; }
static void dead_st0(void *s) { uint8_t *st = s; if (x87_top(st) == entry_top) memset(st + HOST_ST0 + HOST_ST_STRIDE * entry_top, 0, 8); }
#undef FAKE
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; dead_st0(s); fake_common(s, 0x##va, m); return m; }
FAKE(427470) FAKE(4274e0) FAKE(4275b0) FAKE(427680) FAKE(427750)
/* njCalcPoint (EAX = matrix, ECX = source vector, EDX = destination; registers kept): dst = f(src), bit-exact copies mostly,
 * a scaled sum sometimes */
void *sub_426cc0(void *s, uint32_t pc, void *m) {
    (void)pc; dead_st0(s); uint8_t *st = s, *g = m;
    const uint32_t src = greg(st, HOST_ECX), dst = greg(st, HOST_EDX), ea = greg(st, HOST_EAX), h = fake_common(s, 0x426cc0, m);
    sreg(st, HOST_EAX, ea); sreg(st, HOST_ECX, src); sreg(st, HOST_EDX, dst);   /* a leaf: 0x48B510 keeps EAX (the matrix) and EDX (the destination) across it */
    for (int k = 0; k < 3; k++) {
        float v; memcpy(&v, g + src + 4 * k, 4);
        if ((h >> (3 * k)) % 8 == 0) v = v * 0.5f + (float)((h >> 9) % 64) - 32.0f;
        uint32_t u; memcpy(&u, &v, 4); if (isnanf32(u)) u |= 0x00400000u;   /* an arithmetic result: never a signalling NaN */
        memcpy(g + dst + 4 * k, &u, 4);
    }
    return m;
}
/* _chkstk: ESP moves down by EAX (the frame size) on return */
void *sub_7bdee0(void *s, uint32_t pc, void *m) {
    (void)pc; dead_st0(s); uint8_t *st = s; const uint32_t n = greg(st, HOST_EAX);
    fake_common(s, 0x7bdee0, m); sreg(st, HOST_ESP, greg(st, HOST_ESP) - n); return m;
}
/* _ftol: pops ST0; EAX = its truncation (80000000h when out of range or NaN) */
void *sub_8287c0(void *s, uint32_t pc, void *m) {
    (void)pc; uint8_t *st = s; const unsigned t = x87_top(st); double d; memcpy(&d, st + HOST_ST0 + HOST_ST_STRIDE * t, 8);
    fake_common(s, 0x8287c0, m);
    sreg(st, HOST_EAX, d > -2147483648.0 && d < 2147483648.0 ? (uint32_t)(int32_t)d : 0x80000000u);
    uint16_t w; memcpy(&w, st + HOST_FPU_SW, 2); w = (uint16_t)((w & ~0x3800u) | ((t + 1u) & 7u) << 11); memcpy(st + HOST_FPU_SW, &w, 2);
    return m;
}
static unsigned nidx;   /* index words written so far */
static void put_meshsets(uint32_t ms, unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        const uint32_t q = ms + 0x18 * i; const unsigned kind = rnd() % 4;
        const unsigned mat = rnd() % 4 ? rnd() % 8 : rnd() % 0x4000;
        put16(q, (uint16_t)(kind << 14 | mat));
        const unsigned cnt = rnd() % 10 == 0 ? 0 : 1 + rnd() % 5;
        put16(q + 2, (uint16_t)cnt);
        const uint32_t ip = IDX + 2 * nidx; put32(q + 4, ip);
        for (uint32_t o = 8; o < 0x18; o += 4) put32(q + o, rnd32());
        for (unsigned c = 0; c < cnt && nidx < 0x7000; c++) {
            unsigned nv = kind == 0 ? 3 : kind == 1 ? 4 : 0;
            if (kind >= 2) {   /* strip header */
                const unsigned r = rnd() % 40;
                nv = r == 0 ? 0x7FFF : r < 3 ? rnd() % 3 : 3 + rnd() % 10;
                put16(IDX + 2 * nidx++, (uint16_t)(nv | (rnd() % 2 ? 0x8000u : 0)));
                if (nv > 0x400) nv = 0x400;
            }
            for (unsigned k = 0; k < nv; k++) put16(IDX + 2 * nidx++, (uint16_t)(rnd() % 16 || !oddcase ? rnd() % 64 : rnd()));   /* wild indices (garbage vertices) only in odd cases */
        }
    }
}
static uint32_t setup(int f) {
    (void)f;
    nrg = 0; oddcase = rnd() % 6 == 0 && !getenv("NO_ODD"); nidx = 0;
    memset(s1, 0, sizeof s1);
    /* the object tree: node 0 the root, each later node the child or the sibling of an earlier one (no cycles) */
    const unsigned nn = 1 + rnd() % 7; unsigned depth[8] = {0};
    fill_random(OBJ, 0x40 * 8); fill_random(MODEL, 0x40 * 8); fill_random(MESH, 0x18 * 4 * 8);
    for (unsigned i = 0; i < nn; i++) {
        const uint32_t o = OBJ + 0x40 * i, md = MODEL + 0x40 * i;
        put32(o + 0x2C, 0); put32(o + 0x30, 0);
        put32(o + 4, rnd() % 10 ? md : 0);
        for (int k = 0; k < 3; k++) putf(o + 8 + 4 * k, rf(-200.0f, 200.0f));
        for (int k = 0; k < 3; k++) put32(o + 0x14 + 4 * k, angle());
        for (int k = 0; k < 3; k++) putf(o + 0x20 + 4 * k, rnd() % 3 ? 1.0f : rf(0.1f, 3.0f));
        const unsigned nm = rnd() % 8 == 0 ? 0 : 1 + rnd() % 3;
        put32(md, VTX); put32(md + 0xC, MESH + 0x18 * 4 * i); put32(md + 0x10, rnd() % 4 ? MAT : 0); put16(md + 0x14, (uint16_t)nm);
        put_meshsets(MESH + 0x18 * 4 * i, nm);
        if (i) {   /* attach: the first free child slot of a parent at depth < 4, else the end of a sibling chain */
            for (int tries = 0; ; tries++) {
                const unsigned p = rnd() % i; const uint32_t po = OBJ + 0x40 * p;
                if (rnd() % 2 && depth[p] < 4 && !getu(po + 0x2C)) { put32(po + 0x2C, o); depth[i] = depth[p] + 1; break; }
                if (!getu(po + 0x30) && (p || tries > 20)) { put32(po + 0x30, o); depth[i] = depth[p]; break; }
            }
        }
    }
    fill_floats(VTX - 0x10000, 0x20000, -100.0f, 100.0f);
    fill_random(MAT, 0x200);
    /* the polygon pool: n records, linked in order or shuffled; the last one's link 0 */
    fill_random(POOLR, 0xC000);
    {
        const unsigned np = rnd() % 4 == 0 ? rnd() % 24 : 100 + rnd() % 600; static uint32_t ord[768];
        for (unsigned i = 0; i < np; i++) ord[i] = POOLR + 0x40 * i;
        if (rnd() % 2) for (unsigned i = np; i > 1; i--) { const unsigned j = rnd() % i; const uint32_t t = ord[i - 1]; ord[i - 1] = ord[j]; ord[j] = t; }
        for (unsigned i = 0; i < np; i++) put32(ord[i], i + 1 < np ? ord[i + 1] : 0);
        put32(0x01A5A3F8u, np ? ord[0] : 0);
    }
    /* the bucket table: zero (as 0x48BE80 leaves it) or a few old heads */
    for (uint32_t o = 0; o < 0x400; o += 4) put32(0x019EDC00u + o, 0);
    fill_random(OLDR, 0x400);
    if (rnd() % 4 == 0) for (unsigned i = 0; i < 8; i++) { const unsigned b = rnd() % 128; put32(0x019EDC00u + 8 * b, OLDR + 0x40 * i); put32(0x019EDC04u + 8 * b, OLDR + 0x40 * i); }
    putf(0x01DDE264u, rf(-100.0f, 100.0f)); putf(0x01DDE260u, rnd() % 2 ? 0.0f : rf(0.0f, 100.0f));
    /* the matrix stack: top at slot k, limit sometimes at the top (no push), base MS */
    fill_random(MS, 0xC00);
    for (uint32_t k = 0; k < 0xC00; k += 0x30) rand_matrix(MS + k);
    { const unsigned k = rnd() % 4; put32(0x01A557FCu, MS + 0x30 * k); put32(0x02670588u, MS + 0x30 * (rnd() % 8 == 0 ? k + rnd() % 3 : 40)); put32(0x0267053Cu, MS); }
    /* registers, the guest stack and the call frame */
    reg(HOST_ESP, E);
    fill_random(E - 0x8000, 0x8000); fill_random(E + 4, 0x40);
    put32(E, 0x48C1F8u); put32(E + 4, OBJ); put32(E + 8, rnd32()); put32(E + 12, rnd32());
    reg(HOST_EAX, rnd32()); reg(HOST_ECX, rnd32()); reg(HOST_EDX, rnd32()); reg(HOST_EBX, rnd32());
    reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_DSBASE - 16, 0x00B00000u);
    {
        const unsigned top = rnd() % 8; ref_slots = 0; entry_top = top;
        uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);
        if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;
        s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);
        for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    }
    region(E - 0x8000, 0x4000); region(E - 0x4000, 0x4000); region(E, 0x40);
    region(POOLR, 0x4000); region(POOLR + 0x4000, 0x4000); region(POOLR + 0x8000, 0x4000);
    region(OLDR, 0x400); region(0x019EDC00u, 0x400); region(MS, 0xC00);
    region(0x01A557FCu, 4); region(0x01A5A3F8u, 4); region(0x01DDE260u, 4);
    region(OBJ, 0x40 * 8); region(MODEL, 0x40 * 8); region(MESH, 0x18 * 4 * 8); region(IDX, 0x4000);
    return 0x48b9f0;
}
extern int sa2v_golem_coll;
#define DIFF_INIT() (sa2v_golem_coll = getenv("GOLEM_COLL") ? atoi(getenv("GOLEM_COLL")) : 1)
#define DIFF_STATS() do { } while (0)
