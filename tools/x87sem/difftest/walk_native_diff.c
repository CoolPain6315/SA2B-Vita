/* walk_native_diff.c: difftest of runtime/native/sa2v_walknat.c (native 0x470010, the display-list walk, and its child
 * walkers 0x46F920..0x46FAB0; Phase 2 2f part 1, 2026-10-28) vs the translated code (build/x87sem/lift/boot_470010 and
 * boot_46f920..46fab0 .sa2v.host.o). Driver: walk_native_diff.sh (also runs the mutants, each of which must FAIL).
 *
 * Each case builds random task lists (the lists 0x1A5A254 / 0x1A5A258 and the four main lists 0x1A5A25C..0x1A5A268,
 * empty or 1..6 tasks, circular as the game keeps them), random child lists (+0Ch, up to three levels), random callback
 * pointers in the slots +14h / +1Ch..+30h (0 = none), random +34h, the 2P byte [0x174AFFD] (0..4), [0x1DD92A0] (0/1/2),
 * the queue capacity [0x1A5A3D0] and the float [0xB087CC] (signalling NaNs included: the fld/fstp quiets them), then
 * runs the translated walk on one guest image and the native on a copy. Every callee is a recording fake shared by both
 * sides: the task callbacks (through __remill_function_call) and 0x470D20 / 0x492F60 / 0x493A90 / 0x4785A0 log their
 * registers, 4 stack dwords, the walk's globals ([0x1A5A274], [0x25EFEE0]) and the x87 TOP; a fraction of them then
 * changes what the walk reads next (the 2P byte, [0x1DD92A0], the queue capacity, a list head, or unlinks the rest of
 * its own list by pointing the next task's link back at the list's first task), decided by a hash of the call so both
 * sides do the same thing. The translated walkers recurse through the dispatcher: the fake forwards a walker address to
 * the translated walker (side 0 only; the native must never call a walker through the dispatcher: counted).
 * Compared: the call logs, all task memory, the globals, the frame, all registers, the x87 TOP and control word.
 * Exit 0 = 0 differences at PC24 and PC53, the sampler mark right and every label of the natives reached. */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offsets_host.h"

typedef void *fn_t(void *, uint32_t, void *);
fn_t sub_470010, native_470010, sub_46f920, sub_46f970, sub_46f9c0, sub_46fa10, sub_46fa60, sub_46fab0;
int sa2v_chunkdraw_mode = 262144;
volatile uint8_t sa2v_preempt_flag;
volatile uint32_t sa2v_cur_fn;
void sa2v_preempt(void *s) { (void)s; }
void *__remill_function_return(void *s, uint32_t pc, void *m) { (void)s; (void)pc; return m; }
void *__remill_error(void *s, uint32_t pc, void *m) { (void)s; (void)pc; abort(); return m; }
double __sa2v_round24_wide(double v) {   /* the runtime's version (tools/x87sem/runtime/sa2v_x87_rt.c) */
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
/* label coverage of the native (COVX hook) */
#include "walk_cov.h"
static unsigned covd[sizeof cov_labels / sizeof cov_labels[0]];
void walk_cov(unsigned a) { for (unsigned i = 0; i < sizeof cov_labels / sizeof cov_labels[0]; i++) if (cov_labels[i] == a) { covd[i]++; return; } }

#define MEM (48u << 20)
static uint8_t *g1, *g2;
static uint8_t s1[4096], s2[4096];
static int side;
static uint32_t greg(const uint8_t *s, unsigned o) { uint32_t v; memcpy(&v, s + o, 4); return v; }
static void sreg(uint8_t *s, unsigned o, uint32_t v) { memcpy(s + o, &v, 4); }
static uint32_t gr32(const uint8_t *g, uint32_t a) { uint32_t v; memcpy(&v, g + a, 4); return v; }
static void gw32(uint8_t *g, uint32_t a, uint32_t v) { memcpy(g + a, &v, 4); }

static const uint32_t TASK = 0x00900000u, TSZ = 0x40u, E0 = 0x00F00000u;
enum { NTASK = 400 };
static uint32_t ntask, first_of[NTASK];   /* first_of[i]: the first task of task i's list (for the unlink effect) */
static unsigned effects[6], dispatched_walkers[2], walker_calls_tr;

/* recording fakes (cdecl `ret`; EAX/ECX/EDX = a hash of what they saw) */
typedef struct { uint32_t va, r[8], st[4], cur_cb, pass, top, cw; uint8_t two_p; } call_rec;
#define NLOG 4096
static call_rec logv[2][NLOG]; static unsigned nlog[2], lost[2];
static uint32_t fake(void *state, uint32_t va, uint8_t *g) {
    uint8_t *s = state;
    const unsigned o[8] = {HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_EBP, HOST_ESI, HOST_EDI, HOST_ESP};
    uint32_t h = va;
    call_rec c; memset(&c, 0, sizeof c);
    c.va = va;
    for (int i = 0; i < 8; i++) { c.r[i] = greg(s, o[i]); h = h * 31 + c.r[i]; }
    for (int i = 0; i < 4; i++) { c.st[i] = gr32(g, c.r[7] + 4 * i); h = h * 17 + c.st[i]; }
    c.cur_cb = gr32(g, 0x01A5A274u); c.pass = gr32(g, 0x025EFEE0u); c.two_p = g[0x0174AFFDu];
    { uint16_t w; memcpy(&w, s + HOST_FPU_SW, 2); c.top = (w >> 11) & 7; memcpy(&w, s + HOST_FPU_CW, 2); c.cw = w; }
    if (nlog[side] < NLOG) logv[side][nlog[side]++] = c; else lost[side]++;
    /* effects on what the walk reads next (same on both sides when the calls so far are the same) */
    const uint32_t k = (h ^ (h >> 13)) * 0x9E3779B1u;
    switch ((k >> 24) % 24u) {
    case 0: g[0x0174AFFDu] = (uint8_t)((k >> 8) % 5u); effects[0]++; break;                 /* the 2P byte */
    case 1: gw32(g, 0x01DD92A0u, (k >> 8) % 3u); effects[1]++; break;
    case 2: gw32(g, 0x01A5A3D0u, (k >> 8) & 1u ? 0u : 8u); effects[2]++; break;             /* queue capacity */
    case 3: if (va != 0x470d20u && va != 0x492f60u && va != 0x493a90u && va != 0x4785a0u) {  /* unlink the rest of the list */
                const uint32_t t = c.st[1];
                if (t >= TASK && t < TASK + NTASK * TSZ && !((t - TASK) % TSZ)) {
                    const uint32_t i = (t - TASK) / TSZ, nx = gr32(g, t);
                    if (nx != first_of[i]) { gw32(g, nx, first_of[i]); effects[3]++; }
                }
            } break;
    case 4: gw32(g, 0x01A5A254u + 4u * ((k >> 8) % 6u), 0); effects[4]++; break;          /* a list emptied */
    case 5: gw32(g, 0x025EFEE0u, k); effects[5]++; break;                                   /* the pass flags */
    default: break;
    }
    sreg(s, HOST_ESP, greg(s, HOST_ESP) + 4);
    sreg(s, HOST_EAX, h ^ 0x1234); sreg(s, HOST_ECX, h * 3); sreg(s, HOST_EDX, h * 5);
    return h;
}
void *__remill_function_call(void *s, uint32_t pc, void *m) {
    fn_t *w = pc == 0x46f920u ? sub_46f920 : pc == 0x46f970u ? sub_46f970 : pc == 0x46f9c0u ? sub_46f9c0 : pc == 0x46fa10u ? sub_46fa10
            : pc == 0x46fa60u ? sub_46fa60 : pc == 0x46fab0u ? sub_46fab0 : NULL;
    if (w) { dispatched_walkers[side]++; return w(s, pc, m); }   /* the translated walkers' recursion */
    fake(s, pc, m); return m;
}
#define FAKE(va) void *sub_##va(void *s, uint32_t pc, void *m) { (void)pc; fake(s, 0x##va, m); return m; }
FAKE(470d20) FAKE(492f60) FAKE(493a90) FAKE(4785a0)

static uint32_t rng = 4242;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t rnd32(void) { return (rnd() << 16) ^ rnd(); }
static void put32(uint32_t a, uint32_t v) { gw32(g1, a, v); gw32(g2, a, v); }
static void put8(uint32_t a, uint32_t v) { g1[a] = g2[a] = (uint8_t)v; }
static void reg(unsigned off, uint32_t v) { memcpy(s1 + off, &v, 4); memcpy(s2 + off, &v, 4); }
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) put32(a + i, rnd32()); }

static uint32_t cb_ptr(void) { return rnd() % 3 == 0 ? 0u : 0x00A00000u + 16u * (rnd() % 4096); }
/* a circular list of n tasks (n = 0: 0), children up to `depth` levels */
static uint32_t make_list(unsigned n, int depth) {
    if (!n || ntask + n > NTASK) return 0;
    const uint32_t i0 = ntask; ntask += n;
    for (unsigned j = 0; j < n; j++) {
        const uint32_t t = TASK + TSZ * (i0 + j);
        fill_random(t, TSZ);
        first_of[i0 + j] = TASK + TSZ * i0;
        put32(t + 0x00, TASK + TSZ * (i0 + (j + 1) % n));
        put32(t + 0x14, cb_ptr());
        for (uint32_t sl = 0x1C; sl <= 0x30; sl += 4) put32(t + sl, cb_ptr());
        put32(t + 0x34, rnd() % 3 == 0 ? 0u : rnd32());
        put32(t + 0x0C, depth > 0 && rnd() % 3 == 0 ? make_list(1 + rnd() % 3, depth - 1) : 0u);
    }
    return TASK + TSZ * i0;
}
static void setup(void) {
    memset(s1, 0, sizeof s1);
    ntask = 0;
    memset(g1 + TASK, 0, NTASK * TSZ); memset(g2 + TASK, 0, NTASK * TSZ);
    const uint32_t E = E0 - 4 * (rnd() % 4);
    reg(HOST_ESP, E); put32(E, 0x004708B5u);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_ECX, rnd32()); reg(HOST_EDX, rnd32());
    reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    fill_random(E - 0x100, 0x110);
    for (uint32_t l = 0; l < 6; l++) put32(0x01A5A254u + 4 * l, make_list(rnd() % 4 == 0 ? 0 : 1 + rnd() % 6, 3));
    put32(0x01A5A26Cu, rnd32()); put32(0x01A5A274u, rnd32());
    put8(0x0174AFFDu, rnd() % 5); put32(0x01DD92A0u, rnd() % 3);
    put32(0x01A5A3D0u, rnd() & 1 ? 0u : 1u + rnd() % 16);
    put32(0x025EFEE0u, rnd32());
    const unsigned fk = rnd() % 8;   /* the float 0xB087CC (0.0f in the game) */
    put32(0x00B087CCu, fk == 0 ? 0x7F800001u + (rnd() & 0x3FFFFFu) : fk == 1 ? 0xFFC00000u : fk == 2 ? 0x80000000u : fk == 3 ? rnd32() : 0u);
}
static int is_snan32(uint32_t v) { return (v & 0x7FC00000u) == 0x7F800000u && (v & 0x003FFFFFu); }
static const struct { uint32_t a, n; } rg[] = {
    {0x01A5A254u, 0x24}, {0x01A5A3D0u, 4}, {0x0174AFFCu, 4}, {0x01DD92A0u, 4}, {0x025EFEE0u, 4}, {0x00B087CCu, 4},
    {E0 - 0x110, 0x120}, {TASK, NTASK * TSZ}};

int main(int argc, char **argv) {
    const unsigned cases = argc > 1 ? (unsigned)atoi(argv[1]) : 3000;
    g1 = calloc(1, MEM); g2 = calloc(1, MEM);
    const uint16_t cws[2] = {0x007F, 0x027F};
    unsigned bad[2] = {0, 0}, runs[2] = {0, 0}, calls = 0, badmark = 0, tasks = 0, cbs = 0, overflow = 0, snan_args = 0;
    for (unsigned c = 0; c < 2 * cases; c++) {
        const int ci = c % 2; const uint16_t cw = cws[ci];
        setup();
        tasks += ntask;
        memcpy(s1 + HOST_FPU_CW, &cw, 2);
        { const uint16_t sw = (uint16_t)((rnd() % 8) << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2); }
        memcpy(s2, s1, sizeof s1);
        nlog[0] = nlog[1] = lost[0] = lost[1] = 0;
        side = 0; sub_470010(s1, 0x470010, g1);
        side = 1; sa2v_cur_fn = 0; native_470010(s2, 0x470010, g2);
        if (sa2v_cur_fn != 0x470010u) badmark++;
        if (lost[0] || lost[1]) overflow++;
        int diff = 0;
        for (unsigned r = 0; r < sizeof rg / sizeof rg[0]; r++) if (memcmp(g1 + rg[r].a, g2 + rg[r].a, rg[r].n)) diff = 1;
        const unsigned regs[8] = {HOST_ESP, HOST_EAX, HOST_ECX, HOST_EDX, HOST_EBX, HOST_ESI, HOST_EDI, HOST_EBP};
        for (int i = 0; i < 8; i++) if (greg(s1, regs[i]) != greg(s2, regs[i])) diff = 1;
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_SW, 2); memcpy(&w2, s2 + HOST_FPU_SW, 2); if ((w1 ^ w2) & 0x3800) diff = 1; }
        { uint16_t w1, w2; memcpy(&w1, s1 + HOST_FPU_CW, 2); memcpy(&w2, s2 + HOST_FPU_CW, 2); if (w1 != w2) diff = 1; }
        if (nlog[0] != nlog[1] || memcmp(logv[0], logv[1], nlog[0] * sizeof(call_rec))) diff = 1;
        for (unsigned i = 0; i < nlog[0]; i++) {
            if (logv[0][i].va >= 0x00A00000u && logv[0][i].va < 0x00A10000u) cbs++;
            if (logv[0][i].va == 0x492f60u && is_snan32(gr32(g1, 0x00B087CCu))) snan_args++;
        }
        calls += nlog[0];
        runs[ci]++;
        if (diff && bad[ci]++ < 3) {
            fprintf(stderr, "0x470010 cw %04x case %u differs: calls %u/%u", cw, c, nlog[0], nlog[1]);
            for (unsigned i = 0; i < nlog[0] && i < nlog[1]; i++) if (memcmp(&logv[0][i], &logv[1][i], sizeof(call_rec))) { fprintf(stderr, " first call diff #%u va %x/%x", i, logv[0][i].va, logv[1][i].va); break; }
            for (int i = 0; i < 8; i++) if (greg(s1, regs[i]) != greg(s2, regs[i])) fprintf(stderr, " reg%d %08x/%08x", i, greg(s1, regs[i]), greg(s2, regs[i]));
            for (unsigned r = 0; r < sizeof rg / sizeof rg[0]; r++) for (uint32_t o = 0; o < rg[r].n; o += 4)
                if (memcmp(g1 + rg[r].a + o, g2 + rg[r].a + o, 4)) { fprintf(stderr, " [%08x] %08x/%08x", rg[r].a + o, gr32(g1, rg[r].a + o), gr32(g2, rg[r].a + o)); break; }
            fprintf(stderr, "\n");
        }
    }
    unsigned miss = 0, nl = (unsigned)(sizeof cov_labels / sizeof cov_labels[0]);
    for (unsigned i = 0; i < nl; i++) if (!covd[i]) { if (miss < 8) fprintf(stderr, "0x470010 label %#x never reached\n", cov_labels[i]); miss++; }
    printf("0x470010 display-list walk: PC24 %u cases, %u differ; PC53 %u cases, %u differ; %u callee calls compared (%u task callbacks), "
           "%u tasks set up; effects: 2P byte %u, [1DD92A0] %u, queue capacity %u, unlinks %u, lists emptied %u, pass flags %u; "
           "0x492F60 calls with a signalling-NaN [B087CC] %u; walker calls through the dispatcher: translated %u, native %u (must be 0); "
           "log overflows %u; sa2v_cur_fn wrong after %u; labels reached %u of %u\n",
           runs[0], bad[0], runs[1], bad[1], calls, cbs, tasks, effects[0], effects[1], effects[2], effects[3], effects[4], effects[5],
           snan_args, dispatched_walkers[0], dispatched_walkers[1], overflow, badmark, nl - miss, nl);
    return (bad[0] || bad[1] || badmark || miss || !calls || dispatched_walkers[1] || overflow) ? 1 : 0;
}
