/* Differential test: runtime/native/sa2v_41c9b0.c (guest 0x41C9B0; the wrapper built as native_41c9b0) against the translated guest
 * function (build/x87sem/lift/boot_41c9b0.sa2v.host.o renamed trn_41c9b0) on random display lists and configurations, with the game
 * executable's sections loaded, at the control words 0x7F (PC24) and 0x27F (PC53) (0x37F informational).
 * Every callee is a recording fake (target, eight registers, 8 stack dwords, x87 TOP) that models the callee's contract on the
 * caller's state: 0x41C8A0 returns 0 / 1, 0x421030 builds the local list (proxy + head node from a bump heap), 0x41BC60 writes 8 bytes
 * at the staging cursor and bumps it, 0x41BE30 fills the element descriptor (kind, counts, vertex array), 0x422590 makes a node
 * (links + the 7-dword element), 0x4225D0 counts, 0x41C070 clears the staging globals, 0x421240 answers the map lookup, 0x7A4B64
 * allocates, 0x7AB860 copies (up to 256 bytes), 0x7A613F / 0x7A5974 scribble the freed block, 0x4210A0 returns the map value (or the
 * local list), 0x70A520 empties a list, 0x423920 splices; each also returns h-derived EAX / ECX / EDX (h = hash of its inputs), so
 * a native that keeps a register or a memory value across a call differs.
 * Compared: the frame window, the staging globals, the staging buffer, the bump heap, the map / value objects, the eight registers,
 * CW, TOP, and the call logs. Mode 2 (N41_MODE=2): the shipped verify engine (native + replayed translated copy vsx_41c9b0) on the
 * native side; the call logs then hold the replay's re-run leaves too, so they are not compared (memory and registers are).
 * Run: tools/n41c9b0/diff.sh [cases per control word] */
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t trn_41c9b0, native_41c9b0;
extern int sa2v_ne_41c9b0;
int sa2v_n41_line(char *, int);
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
double __sa2v_round24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}

#define MEM (1ull << 32)
static const uint32_t E = 0x00F00000u, LIST = 0x00A00000u, ARR = 0x00B00000u, VB = 0x00C00000u, DECL = 0x00D00000u, TEB = 0x00E00000u,
                      HEAP = 0x02800000u, VAL = 0x02900000u, MAPH = 0x02A00000u;
enum { HEAPN = 0x40000, VBN = 0x10000 };
typedef struct { uint32_t va, r[8], st[8], top; } call_rec;
static call_rec logv[2][4096]; static unsigned nlog[2]; static int side;
static uint8_t *G1, *G2;
static uint32_t greg(uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static unsigned x87_top(uint8_t *s) { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); return (w >> 11) & 7; }
static void gw32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }
static uint32_t gr32(uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static uint32_t heap_top[2];
static uint32_t halloc(uint32_t n) { const int k = side > 0; uint32_t p = HEAP + heap_top[k]; heap_top[k] += (n + 15u) & ~15u; if (heap_top[k] > HEAPN - 0x1000) heap_top[k] = 0x100; return p; }
static int trace;
/* record the call; h = hash of the inputs; pop = bytes the callee pops besides the return address */
static uint32_t fake(void *state, uint32_t va, uint8_t *g, uint32_t pop) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c); c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, o[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 8; i++) { c.st[i] = gr32(g, c.r[7] + 4 * i); h = h * 17 + c.st[i]; }
    c.top = x87_top(s); h = h * 7 + c.top; h ^= h >> 13; h *= 0x9E3779B1u; h ^= h >> 16;
    const int k = side > 0;
    if (nlog[k] < 4096) logv[k][nlog[k]++] = c;
    if (trace) fprintf(stderr, "  [%d] call %06x esp %08x eax %08x a0 %08x a1 %08x\n", side, va, c.r[7], c.r[0], c.st[1], c.st[2]);
    sreg(s, HOST_ESP, c.r[7] + 4 + pop);
    sreg(s, HOST_EAX, h ^ 0x5A5A0000u); sreg(s, HOST_ECX, h * 3u); sreg(s, HOST_EDX, h * 5u);
    return h;
}
#define ARG(i) gr32(g, greg((uint8_t *)st, HOST_ESP) + 4u + 4u * (i))
#define FAKE(va) void *sub_##va(void *st, uint32_t pc, void *m)
FAKE(41c8a0) { (void)pc; uint8_t *g = m; const uint32_t h = fake(st, 0x41c8a0, g, 0); sreg(st, HOST_EAX, h % 9 == 0 ? 1u : 0u); return m; }
FAKE(421030) {   /* stdcall (list*), ret 4 */
    (void)pc; uint8_t *g = m; const uint32_t a = ARG(0); fake(st, 0x421030, g, 4);
    const uint32_t h = gr32(g, a) ^ a, px = h % 13 == 0 ? 0u : halloc(4), hd = halloc(0x24);   /* proxy 0: the checked-iterator failure paths */
    if (px) gw32(g, px, a); gw32(g, hd, hd); gw32(g, hd + 4, hd);
    gw32(g, a, px); gw32(g, a + 0x14, hd); gw32(g, a + 0x18, 0); sreg(st, HOST_EAX, a);
    return m;
}
FAKE(41bc60) {   /* AX = index, [esp+4] = float scale (cdecl) */
    (void)pc; uint8_t *g = m; const uint32_t h = fake(st, 0x41bc60, g, 0);
    const uint32_t c = gr32(g, 0x01933F0Cu), b = gr32(g, 0x01933EF8u);
    gw32(g, b + c, h); gw32(g, b + c + 4, h ^ ARG(0)); gw32(g, 0x01933F0Cu, c + 8);
    return m;
}
FAKE(41be30) {   /* (desc*, flag) cdecl: the element's kind / counts / vertex array */
    (void)pc; uint8_t *g = m; const uint32_t d = ARG(0); const uint32_t h = fake(st, 0x41be30, g, 0);
    const uint32_t cnt = (h >> 5) % 9, str = 4 + 4 * ((h >> 9) % 5);   /* a vertex array of exactly cnt * str bytes (as the real one) */
    gw32(g, d + 0x04, h % 5 == 0 ? 2u : 3u + (h >> 3) % 2u); gw32(g, d + 0x08, h % 7); gw32(g, d + 0x0c, cnt);
    gw32(g, d + 0x10, str); gw32(g, d + 0x14, h % 11 == 0 ? 0 : halloc(cnt ? cnt * str : str));
    return m;
}
FAKE(422590) {   /* stdcall (next, prev, elem*), ret 0xC */
    (void)pc; uint8_t *g = m; const uint32_t a0 = ARG(0), a1 = ARG(1), a2 = ARG(2); fake(st, 0x422590, g, 12);
    const uint32_t n = halloc(0x24); gw32(g, n, a0); gw32(g, n + 4, a1);
    for (int i = 0; i < 7; i++) gw32(g, n + 8 + 4 * i, gr32(g, a2 + 4 * i));
    sreg(st, HOST_EAX, n); sreg(st, HOST_ECX, n + 4);
    return m;
}
FAKE(4225d0) { (void)pc; uint8_t *g = m; const uint32_t t = greg(st, HOST_ECX); fake(st, 0x4225d0, g, 0); gw32(g, t + 0x18, gr32(g, t + 0x18) + 1); return m; }
FAKE(41c070) {
    (void)pc; uint8_t *g = m; fake(st, 0x41c070, g, 0);
    const uint32_t z[6] = {0x01933EFCu, 0x01933F00u, 0x01933F04u, 0x01933F08u, 0x01933F10u, 0x01933F14u};
    for (int i = 0; i < 6; i++) gw32(g, z[i], 0);
    return m;
}
FAKE(421240) {   /* edi = map, stdcall (out*, key*), ret 8: [out] = the iterator's container */
    (void)pc; uint8_t *g = m; const uint32_t o = ARG(0); const uint32_t h = fake(st, 0x421240, g, 8);
    gw32(g, o, h % 6 == 0 ? 0u : h % 6 == 1 ? MAPH + 0x40 : gr32(g, 0x01AF10C4u)); gw32(g, o + 4, h); sreg(st, HOST_EAX, o);
    return m;
}
FAKE(7a7e65) { (void)pc; fake(st, 0x7a7e65, m, 0); return m; }
FAKE(7a4b64) { (void)pc; uint8_t *g = m; const uint32_t n = ARG(0); fake(st, 0x7a4b64, g, 0); sreg(st, HOST_EAX, halloc(n < 0x8000 ? n : 0x8000)); return m; }
FAKE(7ab860) {   /* memcpy(dst, src, n) cdecl (into the bump heap only) */
    (void)pc; uint8_t *g = m; const uint32_t d = ARG(0), sr = ARG(1), n = ARG(2); fake(st, 0x7ab860, g, 0);
    if (d >= HEAP && n <= 0x8000u && d + n <= HEAP + HEAPN && sr >= 0x10000u && sr < 0xF0000000u) memmove(g + d, g + sr, n);
    sreg(st, HOST_EAX, d);
    return m;
}
FAKE(7a613f) { (void)pc; uint8_t *g = m; const uint32_t p = ARG(0); const uint32_t h = fake(st, 0x7a613f, g, 0); if (p >= HEAP && p < HEAP + HEAPN) gw32(g, p, h); return m; }
FAKE(7a5974) { (void)pc; uint8_t *g = m; const uint32_t p = ARG(0); const uint32_t h = fake(st, 0x7a5974, g, 0); if (p >= HEAP && p < HEAP + HEAPN) gw32(g, p + 8, h); return m; }
FAKE(4210a0) {   /* ecx = map, stdcall (key*), ret 4: the value (a list + [+1Ch]); sometimes the caller's local list [E-0x58] (the skip path) */
    (void)pc; uint8_t *g = m; const uint32_t h = fake(st, 0x4210a0, g, 4);
    sreg(st, HOST_EAX, h % 4 == 0 ? E - 0x58u : VAL);
    return m;
}
FAKE(70a520) { (void)pc; uint8_t *g = m; const uint32_t o = greg(st, HOST_ESI); fake(st, 0x70a520, g, 0); gw32(g, o + 0x18, 0); return m; }
FAKE(423920) { (void)pc; uint8_t *g = m; const uint32_t a = ARG(0); const uint32_t h = fake(st, 0x423920, g, 0x20); gw32(g, a + 0x18, h & 0xFF); return m; }

static const uint32_t cov_labels[] = {
#include "n41_cov.h"
};
#define NCOV (sizeof cov_labels / sizeof cov_labels[0])
static uint8_t cov_map[0x1000000];
void n41_cov(uint32_t a) { cov_map[a & 0xFFFFFF] = 1; }

static uint8_t s1[4096], s2[4096];
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { gw32(G1, a, v); gw32(G2, a, v); }
static void put8(uint32_t a, uint8_t v) { G1[a] = G2[a] = v; }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static uint32_t odd_bits(void) {
    switch (rnd() % 7) {
    case 0: return 0x7F800001u | (rnd() & 0x3FFFFF);            /* signalling NaN */
    case 1: return 0xFF800001u | (rnd() & 0x3FFFFF);
    case 2: return 0xFFC00000u | rnd();                          /* quiet NaN */
    case 3: return rnd() & 1 ? 0x7F800000u : 0xFF800000u;
    case 4: return rnd() % 0x00800000u | (rnd() & 1) << 31;       /* denormal */
    case 5: return (rnd() & 1) << 31;
    default: return rnd32();
    }
}
static void fill_arr(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd() % 5 == 0 ? odd_bits() : 0x3F000000u + rnd() % 0x01000000u); }
static unsigned nflag1, nhit, nprims;
static uint32_t setup(void) {
    memset(s1, 0, sizeof s1);
    for (uint32_t a = E - 0x800; a < E + 0x20; a += 4) put32(a, rnd32());
    put32(E, 0x0042BF4Eu);
    reg(HOST_ESP, E);
    { const unsigned r[7] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI}; for (int i = 0; i < 7; i++) reg(r[i], rnd32()); }
    { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); memcpy(s2 + HOST_FPU_SW, &sw, 2); }
    reg(HOST_DSBASE - 16, TEB); put32(TEB, rnd32());
    /* configuration */
    const int na = (int)(rnd() % 5) - (rnd() % 8 == 0);   /* -1 .. 4 */
    const uint32_t at2 = rnd() % 5 == 0 ? rnd() % 16 : (rnd() & 1 ? 0xAu : 0xBu);
    const int op = rnd() % 3 != 0, on = rnd() % 3 != 0, oc = rnd() % 3 != 0, ot = rnd() % 3 != 0;
    put32(0x0174F7E4u, (uint32_t)na); put32(0x0174F70Cu, at2);
    put32(0x0174F5D0u, op ? 2u : rnd() % 2 ? 1u : 3u); put32(0x0174F5D4u, on ? 2u : 1u); put32(0x0174F5D8u, oc ? 2u : 0u); put32(0x0174F5E0u, ot ? 2u : 4u);
    put8(0x0174F664u, rnd() % 3 == 0 ? 0 : (uint8_t)(rnd() % 4 == 0 ? rnd() : 8 + rnd() % 12));
    const int flag = rnd() % 3 == 0; nflag1 += flag; put8(0x0093BEB3u, (uint8_t)flag);
    put32(0x0174F7E8u, DECL); put32(DECL + 0x24, 12 + 4 * (rnd() % 6));
    put32(0x01AF10C4u, MAPH); put32(0x01A5578Cu, rnd32());
    for (uint32_t a = VAL; a < VAL + 0x40; a += 4) put32(a, rnd32());
    /* arrays */
    const uint32_t ps = 12 + 4 * (rnd() % 3), ns = 12 + 4 * (rnd() % 2), cs = 4 + 4 * (rnd() % 2), ts = 4 + 4 * (rnd() % 2);
    put32(0x01933F18u, ARR); put32(0x01933F1Cu, ps); put32(0x01933F24u, ARR + 0x10000); put32(0x01933F28u, ns);
    put32(0x01933F30u, ARR + 0x20000); put32(0x01933F34u, cs); put32(0x01933F48u, ARR + 0x30000); put32(0x01933F4Cu, ts);
    fill_arr(ARR, 0x40000);
    for (uint32_t a = 0x01933EF8u; a < 0x01933F60u; a += 4) if (a != 0x01933F18u && a != 0x01933F1Cu && a != 0x01933F24u && a != 0x01933F28u &&
        a != 0x01933F30u && a != 0x01933F34u && a != 0x01933F48u && a != 0x01933F4Cu) put32(a, rnd32());
    put32(0x01933EF8u, VB); put32(0x01933F0Cu, 4 * (rnd() % 64));
    for (uint32_t a = VB; a < VB + VBN; a += 4) put32(a, rnd32());
    /* the display list: pads, 0x90 / 0x98 primitives (the guest loops forever on any other opcode) */
    const unsigned vbytes = (na >= 1 ? (op ? 1u : 2u) : 0u) + (na >= 2 && at2 == 0xAu ? (on ? 1u : 2u) : 0u) +
                            (na >= 2 && at2 == 0xBu ? (oc ? 1u : 2u) : 0u) + (na >= 3 ? (ot ? 1u : 2u) : 0u);
    uint32_t i = 0; const unsigned np = rnd() % 6;
    for (unsigned p = 0; p < np; p++) {
        while (rnd() % 4 == 0) put8(LIST + i++, 0);
        const unsigned cnt = rnd() % 8 == 0 ? 0 : rnd() % 14;
        put8(LIST + i, rnd() & 1 ? 0x90 : 0x98); put8(LIST + i + 1, (uint8_t)(cnt >> 8)); put8(LIST + i + 2, (uint8_t)cnt); i += 3;
        for (unsigned k = 0; k < cnt * vbytes; k++) put8(LIST + i++, (uint8_t)(rnd() % (k % 2 ? 256 : 3)));
        nprims++;
    }
    if (rnd() % 4 == 0) put8(LIST + i++, 0);
    put32(E + 4, LIST); put32(E + 8, i);
    return 0x41c9b0;
}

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
    sa2v_ne_41c9b0 = getenv("N41_MODE") ? atoi(getenv("N41_MODE")) : 1;
    trace = getenv("N41_TRACE") != NULL;
    const int bench = getenv("N41_BENCH") != NULL;
    printf("ne_41c9b0 mode %d\n", sa2v_ne_41c9b0);
    const uint16_t cws[3] = {0x007F, 0x027F, 0x037F};
    struct { uint32_t a, n; } rg[] = {{E - 0x800, 0x820}, {0x01933EF8u, 0x68}, {VB, VBN}, {HEAP, HEAPN}, {VAL, 0x80}, {MAPH, 0x80}, {TEB, 4}, {0x0174F5D0u, 0x300}};
    const int nrg = sizeof rg / sizeof rg[0];
    unsigned bad[3] = {0, 0, 0}, runs[3] = {0, 0, 0}, calls = 0, logdiff = 0;
    double ns_tr = 0, ns_na = 0;
    int fail = 0;
    for (unsigned c = 0; c < 3 * cases; c++) {
        const int ci = c % 3; const uint16_t cw = cws[ci];
        const uint32_t pc = setup();
        memcpy(s1 + HOST_FPU_CW, &cw, 2); memcpy(s2, s1, sizeof s1);
        memset(G1 + HEAP, 0xA5, HEAPN); memset(G2 + HEAP, 0xA5, HEAPN);
        heap_top[0] = heap_top[1] = 0x100;
        nlog[0] = nlog[1] = 0;
        if (getenv("N41_TRACE_CASE")) trace = c == (unsigned)atoi(getenv("N41_TRACE_CASE"));
        if (trace) fprintf(stderr, "case %u\n", c);
        struct timespec q0, q1, q2; clock_gettime(CLOCK_MONOTONIC, &q0);
        side = 0; trn_41c9b0(s1, pc, G1);
        clock_gettime(CLOCK_MONOTONIC, &q1);
        side = 1; native_41c9b0(s2, pc, G2);
        clock_gettime(CLOCK_MONOTONIC, &q2);
        ns_tr += (q1.tv_sec - q0.tv_sec) * 1e9 + (q1.tv_nsec - q0.tv_nsec); ns_na += (q2.tv_sec - q1.tv_sec) * 1e9 + (q2.tv_nsec - q1.tv_nsec);
        int diff = 0;
        for (int r = 0; r < nrg; r++) if (memcmp(G1 + rg[r].a, G2 + rg[r].a, rg[r].n)) diff |= 1;
        if (memcmp(G1 + LIST, G2 + LIST, 0x1000)) diff |= 1;
        const unsigned regs[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESP, HOST_EBP, HOST_ESI, HOST_EDI};
        for (int i = 0; i < 8; i++) if (memcmp(s1 + regs[i], s2 + regs[i], 4)) diff |= 2;
        if (memcmp(s1 + HOST_FPU_CW, s2 + HOST_FPU_CW, 2)) diff |= 4;
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff |= 4; }
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) {
            logdiff++;
            if (sa2v_ne_41c9b0 != 2) {
                diff |= 8;
                if (bad[ci] < 2) for (unsigned q = 0; q < nlog[0] || q < nlog[1]; q++) if (q >= nlog[0] || q >= nlog[1] || memcmp(&logv[0][q], &logv[1][q], sizeof(call_rec))) {
                    fprintf(stderr, "call logs differ at #%u (%u/%u calls)\n", q, nlog[0], nlog[1]);
                    for (int sd = 0; sd < 2; sd++) if (q < nlog[sd]) { const call_rec *k = &logv[sd][q]; fprintf(stderr, "  va %06x eax %08x ecx %08x edx %08x ebx %08x ebp %08x esi %08x edi %08x esp %08x st %08x %08x %08x top %u\n", k->va, k->r[0], k->r[1], k->r[2], k->r[3], k->r[4], k->r[5], k->r[6], k->r[7], k->st[0], k->st[1], k->st[2], k->top); }
                    break;
                }
            }
        }
        calls += nlog[0];
        if (fegetround() != FE_TONEAREST) { diff |= 16; fesetround(FE_TONEAREST); }
        runs[ci]++;
        if (diff && bad[ci]++ < 3) {
            fprintf(stderr, "cw %04x case %u differs (mask %d):", cw, c, diff);
            for (int i = 0; i < 8; i++) { const uint32_t a = greg(s1, regs[i]), b = greg(s2, regs[i]); if (a != b) fprintf(stderr, " reg%d %08x/%08x", i, a, b); }
            for (int r = 0; r < nrg; r++) for (uint32_t o = 0; o + 4 <= rg[r].n; o += 4)
                if (gr32(G1, rg[r].a + o) != gr32(G2, rg[r].a + o)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, gr32(G1, rg[r].a + o), gr32(G2, rg[r].a + o)); break; }
            fprintf(stderr, "\n");
        }
    }
    printf("0x41C9B0: PC24 %u cases, %u differ; PC53 %u cases, %u differ; PC64 %u cases, %u differ (informational); %u faked calls (translated side); flag-1 cases %u; primitives %u; call-log differences %u%s\n",
           runs[0], bad[0], runs[1], bad[1], runs[2], bad[2], calls, nflag1, nprims, logdiff, sa2v_ne_41c9b0 == 2 ? " (mode 2: the replay re-runs leaves; not compared)" : "");
    if (bench) printf("host ns/call (fakes included) translated %.0f native %.0f\n", ns_tr / (3 * cases), ns_na / (3 * cases));
    if (bad[0] || bad[1] || !calls) fail = 1;
    unsigned miss = 0;
    for (unsigned i = 0; i < NCOV; i++) if (!cov_map[cov_labels[i] & 0xFFFFFF]) { if (miss++ < 50) fprintf(stderr, "label 0x%x never reached\n", cov_labels[i]); }
    if (sa2v_ne_41c9b0) printf("label coverage: %u of %u generated labels reached\n", (unsigned)(NCOV - miss), (unsigned)NCOV);
    { char b[600]; if (sa2v_n41_line(b, sizeof b) > 0) printf("%s\n", b); }
    printf(fail ? "FAIL\n" : "PASS\n");
    return fail;
}
