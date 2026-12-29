/* Differential test: the natives of runtime/native/sa2v_crinat.c (0x845250, 0x845650, 0x83AA10; built as native_*) against the
 * translated guest functions (build/x87sem/lift/boot_<va>.sa2v.host.o) on random inputs, with the game executable's sections
 * loaded, at the control words the game uses (0x7F PC24, 0x27F PC53; 0x37F informational). Compared: the guest memory regions
 * each case names, all eight registers, CW, the x87 TOP and ST0 when the stack is not empty, the host rounding mode, and a log
 * of every faked call (target, registers, 8 stack dwords, x87 TOP).
 * Callees: the vtable calls go through __remill_function_call = a recording fake that pops the site's arguments (table by return
 * address), returns a deterministic EAX (sometimes 0), pushes a float at the two float-returning sites of 0x83AA10 and WRITES
 * deterministic values into the fields the caller reads after the call (this+0xD4 / +0x3A4, the AISAC count and slots), so a native
 * that caches a load across a call differs. 0x8301E0 is a recording fake (returns 0 or a control object); 0x839FC0 is the real
 * translated ramp on both sides.
 * Run: tools/crinat/crinat_diff.sh [cases per function and control word] */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t trn_845250, trn_845650, trn_83aa10, native_845250, native_845650, native_83aa10;
extern int sa2v_cri_nat;
int sa2v_crinat_line(char *, int);
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
static unsigned jumps;
void *__remill_jump(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "unexpected jump to %08x\n", pc); jumps++; return m; }
void *__remill_missing_block(void *s, uint32_t pc, void *m) { (void)s; fprintf(stderr, "missing block %08x\n", pc); jumps++; return m; }
double __sa2v_round24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
int sa2_x87_fesetround(int x86) {
    switch (x86) {
    case 0x000: return fesetround(FE_TONEAREST);
    case 0x400: return fesetround(FE_DOWNWARD);
    case 0x800: return fesetround(FE_UPWARD);
    case 0xC00: return fesetround(FE_TOWARDZERO);
    default: return -1;
    }
}

#define MEM (1ull << 32)   /* the whole 32-bit guest space (lazily mapped): random pointers read from the random objects stay inside */
static const uint32_t OBJ = 0x00860000u, PRM = 0x00870000u, GRP = 0x00880000u, SLOTS = 0x00880100u, AIS = 0x00881000u,
                      CTL = 0x00884000u, PL = 0x00885000u, VT = 0x00890000u, E = 0x00F00000u;

typedef struct { uint32_t va, r[8], st[8], top; } call_rec;
static call_rec logv[2][512]; static unsigned nlog[2]; static int side;
static uint8_t *G1, *G2;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static unsigned x87_top(uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static void x87_settop(uint8_t *s, unsigned t) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); w = (uint16_t)((w & ~0x3800u) | ((t & 7) << 11)); memcpy(s + HOST_FPU_SW, &w, 2); }
static void gw32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t gr32(uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static int mutate_calls, cn_trace;   /* CN_TRACE=1: every case and faked call on stderr */   /* fake writes on (default) */
static uint32_t fake_common(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c); c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, o[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { c.st[i] = gr32(g, c.r[7] + 4 * i); h = h * 17 + c.st[i]; }
    c.top = x87_top(s); h = h * 7 + c.top;
    if (nlog[side] < 512) logv[side][nlog[side]++] = c;
    return h;
}
/* the call sites (return address): stack bytes the callee pops besides the return address, float pushed in ST0 */
static void site(uint32_t ret, uint32_t *pop, int *fl) {
    *pop = 0; *fl = 0;
    switch (ret) {
    case 0x845273u: *pop = 4; break;          /* [this+0x774]->+0x10 (0x83AA10)(this+0x28) */
    case 0x84527cu: break;                    /* this->+0x4C (0x845650)() */
    case 0x845297u: *pop = 4; break;          /* player->+4(&local) */
    case 0x83aa47u: break;                    /* aisac->+0xC() -> control id */
    case 0x83aa75u: *pop = 4; *fl = 1; break; /* aisac->+0x10(byte) -> float */
    case 0x83aa7fu: *pop = 4; *fl = 1; break; /* control->[+0x3C](float) -> float */
    case 0x83aa8cu: break;                    /* control->+0x18() */
    case 0x83aab1u: *pop = 12; break;         /* aisac->+4(player, float, eax) */
    default: break;
    }
}
void *__remill_function_call(void *st, uint32_t pc, void *m) {
    uint8_t *s = st, *g = m;
    const uint32_t ret = gr32(g, greg(s, HOST_ESP));
    if (cn_trace) fprintf(stderr, "   call %08x ret %08x esp %08x\n", pc, ret, greg(s, HOST_ESP));
    const uint32_t h = fake_common(st, pc, g);
    uint32_t pop; int fl; site(ret, &pop, &fl);
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4 + pop);
    sreg(s, HOST_EAX, h % 5 == 0 ? 0 : h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    if (fl) {
        const unsigned t = (x87_top(s) + 7) & 7;
        const double r = h % 11 == 0 ? NAN : (double)(int32_t)(h % 20001 - 10000) / 64.0;
        memcpy(s + HOST_ST0 + HOST_ST_STRIDE * t, &r, 8); x87_settop(s, t);
    }
    if (mutate_calls) {   /* state the caller reads after the call changes (the same on both sides when the natives are right) */
        switch (h % 7) {
        case 0: gw32(g, OBJ + 0xd4, h & 8 ? 1 : 2); break;
        case 1: gw32(g, OBJ + 0x3a4, h & 8 ? 0 : h & 16 ? 0x80000000u : 0x3F800000u); break;
        case 2: if (gr32(g, GRP + 0xc) < 6) gw32(g, GRP + 0xc, gr32(g, GRP + 0xc) + 1); break;
        case 3: gw32(g, SLOTS + 4 * ((h >> 4) % 6), h & 32 ? 0 : AIS + 0x40 * ((h >> 8) % 6)); break;
        default: break;
        }
    }
    return m;
}
void *sub_8301e0(void *st, uint32_t pc, void *m) {   /* player control lookup (thiscall, 1 arg): 0 or a control object */
    (void)pc; uint8_t *s = st;
    const uint32_t h = fake_common(st, 0x8301e0u, m);
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 8);
    sreg(s, HOST_EAX, h % 3 == 0 ? 0 : CTL + 0x40 * (h % 4)); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return m;
}

static const uint32_t cov_labels[] = {
#include "crinat_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void crinat_cov(uint32_t a) { cov_map[a & 0xFFFFFF] = 1; }

static uint8_t s1[4096], s2[4096];
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static float fr(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFF) / 1048575.0f; }
static void put32(uint32_t a, uint32_t v) { gw32(G1, a, v); gw32(G2, a, v); }
static void put8(uint32_t a, uint8_t v) { G1[a] = G2[a] = v; }
static void putf(uint32_t a, float v) { uint32_t u; memcpy(&u, &v, 4); put32(a, u); }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static struct { uint32_t a, n; } rg[16]; static int nrg;
static void region(uint32_t a, uint32_t n) { rg[nrg].a = a; rg[nrg].n = n; nrg++; }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }
static float odd_float(void) {
    uint32_t u;
    switch (rnd() % 6) {
    case 0: u = 0x7F800001u | (rnd() & 0x3FFFFF); break;
    case 1: u = 0xFFC00000u | rnd(); break;
    case 2: u = rnd() & 1 ? 0x7F800000u : 0xFF800000u; break;
    case 3: u = rnd() % 0x00800000u | (rnd() & 1) << 31; break;
    case 4: u = (rnd() & 1) << 31; break;
    default: u = rnd() & 1 ? 0x7E000000u + rnd() % 0x01000000u : 0x01000000u + rnd() % 0x00800000u; break;
    }
    float f; memcpy(&f, &u, 4); return f;
}
static void fill_floats(uint32_t a, uint32_t n, float lo, float hi) {
    const int odd = rnd() % 6 == 0;
    for (uint32_t i = 0; i < n; i += 4) putf(a + i, odd && rnd() % 6 == 0 ? odd_float() : fr(lo, hi));
}
static void vtables(void) {   /* random method targets (the fake only logs them) */
    for (uint32_t i = 0; i < 0x100; i += 4) put32(VT + i, 0x00800000u + (rnd() % 0x40000u) * 4);
}
static void aisac_world(uint32_t Pp) {   /* the AISAC group, its slots, AISAC and control objects, the player */
    fill_random(GRP, 0x40);
    put32(GRP, VT + 4 * (rnd() % 16)); put32(GRP + 8, SLOTS); put32(GRP + 0xc, rnd() % 5 ? rnd() % 7 : 0);
    for (int i = 0; i < 8; i++) put32(SLOTS + 4 * i, rnd() % 3 ? AIS + 0x40 * (rnd() % 6) : 0);
    for (int i = 0; i < 6; i++) { fill_random(AIS + 0x40 * i, 0x40); put32(AIS + 0x40 * i, VT + 4 * (rnd() % 16)); }
    for (int i = 0; i < 4; i++) { fill_random(CTL + 0x40 * i, 0x40); put32(CTL + 0x40 * i, VT + 4 * (rnd() % 16)); }
    fill_random(PL, 0x40); put32(PL, VT + 4 * (rnd() % 16));
    put32(Pp + 0x394, rnd() % 8 ? PL : rnd32()); put8(Pp + 0x362, (uint8_t)rnd());
}
static uint32_t setup(int f) {
    nrg = 0;
    memset(s1, 0, sizeof s1);
    fill_random(E - 0x200, 0x220);
    put32(E, 0x00466000u + 4 * (rnd() % 64));   /* the return address */
    reg(HOST_ESP, E);
    for (unsigned o = 0; o < 8; o++) { const unsigned r[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP}; if (r[o] != HOST_ESP) reg(r[o], rnd32()); }
    { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); memcpy(s2 + HOST_FPU_SW, &sw, 2); }
    vtables();
    if (f == 0) {   /* 0x845250(this = OBJ, param*): copy 944 B to this+0x28, three vtable calls, EAX 0 / 1 / 2 */
        fill_floats(OBJ, 0x800, -4.0f, 4.0f);
        put32(OBJ, VT + 4 * (rnd() % 16)); put32(OBJ + 0x774, GRP);
        uint32_t P = PRM;
        const unsigned ov = rnd() % 10;
        if (ov == 0) P = OBJ + 0x28 + 4 * (rnd() % 17) - 0x20;   /* overlapping source (literal loop path; P = this+0x28 too) */
        else if (ov == 1) P = OBJ + 0x28 + 0x3B0 + 4 * (rnd() % 3);   /* adjacent / nearly adjacent */
        if (P == PRM) fill_floats(P, 0x3B0, -4.0f, 4.0f);
        aisac_world(P);
        put32(P + 0xd4 - 0x28, rnd() % 3 ? 1 : rnd() % 2 ? 0 : rnd32());
        { const unsigned k = rnd() % 5; put32(P + 0x3a4 - 0x28, k == 0 ? 0 : k == 1 ? 0x80000000u : k == 2 ? 0x7FC00000u : rnd32()); }
        put32(E + 4, P);
        reg(HOST_ECX, OBJ);
        region(OBJ, 0x800); region(PRM, 0x400); region(E - 0x200, 0x220);
        return 0x845250;
    }
    if (f == 1) {   /* 0x845650 (this = OBJ): logic2_native_diff.c's setup case 2 plus the flag words */
        const uint32_t V = OBJ;
        fill_floats(V, 0x800, -2.0f, 2.0f);
        for (int i = 0; i < 16; i++) put32(V + 4 * (rnd() % 0x200), rnd32());
        put8(V + 0x389, rnd() % 2 ? 0 : (uint8_t)rnd());
        put32(V + 0x28 + 0x398, rnd() % 4 ? rnd() & 7 : rnd32());
        put32(V + 0x28 + 0x39c, rnd() % 2 ? 0 : rnd32());
        put32(V + 0x28 + 0x3a4, rnd() % 4 ? rnd() & 0x7F : rnd32());
        for (int i = 0; i < 8; i++) put8(V + 0x28 + 0x3a8 + i, rnd() % 2 ? 0 : (uint8_t)rnd());
        put32(V + 0x470, rnd32()); put32(V + 0x28 + 0x98, rnd32());
        reg(HOST_ECX, V);
        region(V, 0x800); region(E - 0x200, 0x220);
        return 0x845650;
    }
    /* 0x83AA10(this = group, param*) */
    fill_floats(PRM, 0x400, -4.0f, 4.0f);
    aisac_world(PRM);
    put32(E + 4, PRM);
    reg(HOST_ECX, GRP);
    region(GRP, 0x40); region(SLOTS, 0x20); region(PRM, 0x400); region(E - 0x200, 0x220);
    return 0x83aa10;
}
static int isnanf32(uint32_t u) { return (u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu); }

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    setvbuf(stdout, NULL, _IONBF, 0);
    G1 = mmap(0, MEM + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); G2 = mmap(0, MEM + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (G1 == MAP_FAILED || G2 == MAP_FAILED) { fprintf(stderr, "mmap failed\n"); return 2; }
    {
        const char *exe = argc > 2 ? argv[2] : "game-files/steam/sonic2app.exe.unpacked.exe";
        FILE *fx = fopen(exe, "rb"); if (!fx) { fprintf(stderr, "cannot open %s\n", exe); return 2; }
        fseek(fx, 0, SEEK_END); const long n = ftell(fx); fseek(fx, 0, SEEK_SET);
        uint8_t *b = malloc((size_t)n); if (fread(b, 1, (size_t)n, fx) != (size_t)n) return 2; fclose(fx);
        uint32_t pe, base; uint16_t ns, opt; memcpy(&pe, b + 0x3C, 4); memcpy(&ns, b + pe + 6, 2); memcpy(&opt, b + pe + 20, 2); memcpy(&base, b + pe + 52, 4);
        for (unsigned i = 0; i < ns; i++) {
            const uint8_t *o = b + pe + 24 + opt + 40 * i; uint32_t vs, va, rs, ro;
            memcpy(&vs, o + 8, 4); memcpy(&va, o + 12, 4); memcpy(&rs, o + 16, 4); memcpy(&ro, o + 20, 4);
            const uint32_t len = rs < vs ? rs : vs;
            if (base + va + len <= MEM) { memcpy(G1 + base + va, b + ro, len); memcpy(G2 + base + va, b + ro, len); }
        }
        free(b);
    }
    sa2v_cri_nat = getenv("CRINAT_BITS") ? atoi(getenv("CRINAT_BITS")) : 7;
    mutate_calls = getenv("CRINAT_NOWRITE") ? 0 : 1; cn_trace = getenv("CN_TRACE") != NULL;
    printf("cri_nat bits %d, fake writes %s\n", sa2v_cri_nat, mutate_calls ? "on" : "off");
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    static const char *names[3] = {"0x845250 CriAuSynth sync", "0x845650 synth ramps", "0x83AA10 AISAC group update"};
    fn_t *tr[3] = {trn_845250, trn_845650, trn_83aa10};
    fn_t *na[3] = {native_845250, native_845650, native_83aa10};
    int fail = 0;
    for (int f = 0; f < 3; f++) {
        double ns_tr = 0, ns_na = 0;
        unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, calls = 0, nanonly = 0, badmark = 0, ret[4] = {0, 0, 0, 0};
        for (unsigned c = 0; c < 3 * cases; c++) {
            const int ci = c % 3; const uint16_t cw = cws[ci];
            const uint32_t pc = setup(f);
            memcpy(s1 + HOST_FPU_CW, &cw, 2); memcpy(s2, s1, sizeof s1);
            for (int r = 0; r < nrg; r++) memcpy(G2 + rg[r].a, G1 + rg[r].a, rg[r].n);
            memcpy(G2 + GRP, G1 + GRP, 0x6000);   /* the AISAC world, read by both */
            nlog[0] = nlog[1] = 0;
            if (cn_trace) fprintf(stderr, "f %d case %u tr\n", f, c);
            struct timespec q0, q1, q2; clock_gettime(CLOCK_MONOTONIC, &q0);
            side = 0; tr[f](s1, pc, G1);
            clock_gettime(CLOCK_MONOTONIC, &q1);
            if (cn_trace) fprintf(stderr, "  na\n");
            side = 1; sa2v_cur_fn = 0; na[f](s2, pc, G2);
            clock_gettime(CLOCK_MONOTONIC, &q2);
            ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
            if (sa2v_cri_nat & (1 << f) && sa2v_cur_fn != pc) badmark++;
            int diff = 0;
            for (int r = 0; r < nrg; r++) if (memcmp(G1 + rg[r].a, G2 + rg[r].a, rg[r].n))
                for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4) {
                    const uint32_t a = gr32(G1, rg[r].a + o), b = gr32(G2, rg[r].a + o);
                    if (a == b) continue;
                    if (isnanf32(a) && isnanf32(b)) nanonly++; else diff = 1;
                }
            if (memcmp(G1 + GRP, G2 + GRP, 0x6000)) diff = 1;
            const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
            for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff = 1;
            if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff = 1;
            {
                uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2);
                if ((w1 ^ w2) & 0x3800) diff = 1;
            }
            if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) {
                diff = 1;
                if (bad[ci] < 2) {
                    fprintf(stderr, "call logs differ (%u/%u calls)\n", nlog[0], nlog[1]);
                    for (unsigned q = 0; q < nlog[0] && q < nlog[1]; q++) if (memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                        for (int sd = 0; sd < 2; sd++) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  #%u va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x top %u\n", q, k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->top); }
                        break;
                    }
                }
            }
            calls += nlog[0];
            if (f == 0) { const uint32_t e = greg(s1, HOST_EAX); ret[e < 3 ? e : 3]++; }
            if (fegetround() != FE_TONEAREST) { diff = 1; fesetround(FE_TONEAREST); }
            runs[ci]++;
            if (diff && bad[ci]++ < 3) {
                fprintf(stderr, "%s cw %04x case %u differs:", names[f], cw, c);
                for (int i = 0; i < 8; i++) { const uint32_t a = greg(s1, regs[i]), b = greg(s2, regs[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
                for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                    if (gr32(G1, rg[r].a + o) != gr32(G2, rg[r].a + o)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, gr32(G1, rg[r].a + o), gr32(G2, rg[r].a + o)); break; }
                fprintf(stderr, "\n");
            }
        }
        printf("%s: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); %u faked calls; NaN-only dwords %u; sa2v_cur_fn wrong after %u",
               names[f], runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], calls, nanonly, badmark);
        if (f == 0) printf("; EAX 0/1/2: %u/%u/%u", ret[0], ret[1], ret[2]);
        if (getenv("CN_BENCH")) printf("; host ns/call (fakes included) translated %.0f native %.0f", ns_tr / (3 * cases), ns_na / (3 * cases));
        printf("\n");
        if (bad[0] || bad[1] || badmark || (f != 1 && !calls)) fail = 1;
    }
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF]) { if (miss++ < 50) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]); }
    if (sa2v_cri_nat & 7) { printf("label coverage: %u of %u generated labels reached\n", (unsigned)(NCOV - miss), (unsigned)NCOV); if (miss) fail = 1; }
    if (jumps) fail = 1;
    { char b[600]; if (sa2v_crinat_line(b, sizeof b) > 0) printf("%s\n", b); }
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
