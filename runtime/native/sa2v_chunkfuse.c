/* sa2v_chunkfuse.c: chunk_fuse (chunk-fuse helper, 2026-11-06; branch chunk-fuse off chao-diag / chao-draw2 cd15720c).
 *
 * Target: the main-thread polygon pass of 0x42D500 = the chunk interpreter 0x42CAD0 (sa2v_native_ninja2.c). Chao garden, Neutral,
 * evidence/chaodr1-1106-1737 e1_strip_garden.log STRIPPROF: the pass costs 14.5 ms/frame, ~520 chunk iterations; the three
 * constant-upload leaves it calls once per strip group are 0x56E4D0 (184 calls x 3.8 us), 0x56E470 and 0x424480 (184 x 2.8 us).
 * What those leaves are (disassembled from the unpacked exe, 2026-11-06): nothing but float stores into their own frame, two to
 * five SetVertex/PixelShaderConstantF uploads through the device wrapper's +F8h (0x866E80, kind/reg/data/nfloats) and +F0h
 * (0x866DE0, kind/reg/data), and one render-state store. Each upload went guest call -> dispatcher -> translated wrapper -> COM
 * thunk (~0.7-1.3 us each), although in practice (strip groups of one model) the constants almost never change between two
 * groups. Here they are exact C on the caller's registers that issue the same uploads through chunkdraw's direct route
 * (sa2v_cf_866e80 / sa2v_cf_866de0 = cdw_866e80 / cdw_866de0: no dispatcher, and with chunkdraw bit 512 an upload whose registers
 * already hold the front end's bits is not issued at all; the front end would compare every register bitwise and drop it).
 *
 *   0x56E4D0 / 0x56E470 (plain `ret`, no arguments; sub esp,8): F = E-8: [F] = 1.0f (56E4D0) / 0.0f (56E470, the float at 0x8AF004);
 *     upload VS c9Bh <- 16 bytes at F (kind 0, +F8h); [F+4] = the float at 0x8AF004 (56E4D0) / 0x104DD30 (56E470); upload PS c0 <-
 *     16 bytes at F+4 (kind 1, +F8h); 56E4D0 only: [rs+5E8h] = 0 (rs = [0x1A557BC]) and upload VS c0A0h.. (4 registers) <- rs+3E8h
 *     (+F0h). The data of the first two uploads includes the guest's neighbouring stack dwords (the stale cell [E-4] on the first,
 *     the return address and the caller's two cells above E on both): they are what the guest has there, so the routes write
 *     the same cells in the same order and read the data from the guest stack, never from locals.
 *   0x424480 (stdcall (arg), `ret 4`, ebx = slot, edx -> a 4x4 matrix; callers 0x42CAD0 and others): as sa2v_native_ninja2.c's
 *     sub_424480 with the three uploads direct (+F0h x2, +F8h for slot 0) and the frame cells (saved esi/edi at E-4Ch / E-50h, the
 *     transposed matrix at E-40h..E-1, the float (arg + 0.5) at E-44h) written as that native writes them.
 *   Only taken when chunkdraw bit 128 (CDW_DIRECT) is set and the device wrapper's +F0h / +F8h are 0x866DE0 / 0x866E80; else the
 *   reference runs (the translated body tsx_X, the native sub_424480). Registers out: EAX = 0 (D3D_OK), ECX/EDX untouched (the
 *   reference leaves the COM thunk's values, dead in every caller: 0x42CAD0 sets them before use, 0x56D8D2 / 0x56D93B /
 *   0x56D974 / 0x56DD4E assign them), EBX/EBP/ESI/EDI as on entry.
 *
 * run.cfg chunk_fuse= (host env SA2V_CHUNK_FUSE), default 0 = unchanged. 1 = on. 2 = verify: every call runs the route with the
 * real uploads first, then the state (registers, the live stack window, the render-state block, the front end's constant
 * registers) is put back and the reference runs; compared fields (bit k of the mask): 0 EAX/EBX/EBP/ESI/EDI/ESP, 1 stack window,
 * 2 render-state block, 3 front-end constants, 4 x87 status word; ECX/EDX counted on their own. The reference result is kept.
 * CHUNKFUSE line at exit: routes taken / fell back per leaf, uploads not issued, verify runs / mismatches, interpreter
 * coverage and chunk statistics (texture/material repeats). */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "sa2v_chunkdraw_amb.h"   /* 0x42DA00 / 0x42DB70 leaves of 0x42C3F0 (difftested: tools/chunkdraw/amb_diff.sh) */

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#  define N_SW  VITA_FPU_SW
#  define N_CW  VITA_FPU_CW
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#  define N_SW  HOST_FPU_SW
#  define N_CW  HOST_FPU_CW
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
/* fld/fstp of a float: a signalling NaN comes out quiet */
static inline uint32_t cf_quiet(uint32_t b) {
    return ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu) && !(b & 0x00400000u)) ? b | 0x00400000u : b;
}

/* chunkdraw's direct route (sa2v_chunkdraw.c) */
int sa2v_cf_direct_ok(const void *memory);
void sa2v_cf_866e80(void *state, void *memory, void *regs_, uint32_t esp, uint32_t ret, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data, int32_t nf);
void sa2v_cf_866de0(void *state, void *memory, void *regs_, uint32_t esp, uint32_t dev, uint32_t kind, uint32_t reg, uint32_t data);
int sa2v_cf_fe_consts(int put, int ps, uint32_t reg, uint32_t n, float (*buf)[4]);
int sa2v_cf_direct_ok5c(const void *memory);
int sa2v_cf_direct_okf4(const void *memory);
int sa2v_cf_direct_okec(const void *memory);
int sa2v_cf_41f4e0(void *state, void *memory, void *regs_, uint32_t E, uint32_t ret);
void sa2v_cf_41fa60(void *state, void *memory, void *regs_, uint32_t esp, uint32_t mat, uint32_t arg);
void sa2v_cf_869070(void *state, void *memory, void *regs_, uint32_t sp, uint32_t dev, uint32_t st, uint32_t value);
extern uint32_t sa2v_chunkdraw_cskip;

#ifndef CF_MUTANT
#define CF_MUTANT 0   /* host difftest self-check only: 1 stale lane cell not written, 2 wrong kind, 3 [rs+5E8h] not cleared, 4 wrong float, 5 reg off by one, 6 matrix not transposed, 7 slot-0 upload dropped, 8 saved esi cell dropped, 9 table value off by one (420480), 10 table scan one short (420480), 11 colour byte shifted (42C3F0), 12 float add dropped, 13 wrong slot */
#endif

static inline int cf_vmode(void);
int sa2v_chunk_fuse;               /* run.cfg chunk_fuse= / host env SA2V_CHUNK_FUSE: 0 off, 1 on, 2 verify */
/* 0..11 taken / fell back per leaf k = 0..5 (56E4D0, 56E470, 424480, 420480, 42C3F0, 41FA60); then the named counters below */
unsigned sa2v_cf_cnt[32];
/* keys: 1 leaves 0..3, 2 their verify, 3 + vertex-job range sync (sa2v_native_ninja2.c), 4 verify of both, 5 + 0x42C3F0 / 0x41FA60 (the heavy part of 0x42C4D0) routes, 6 verify of all */
static inline int cf_vmode(void) { return sa2v_chunk_fuse == 2 || sa2v_chunk_fuse == 4 || sa2v_chunk_fuse == 6; }
#define C_VRUN 12
#define C_MISM 13
#define C_NA 14
#define C_VOL 15
#define C_SKIP 16
#define C_STRIP 17
#define C_FULL 18
#define C_MASK 19
#define C_DEP 20        /* verify: the reference's result depends on the dead stack below the compared window (two runs from different junk differ) */
#define C_DEADBOTH 21   /* verify: dead cells both the route and the reference wrote, with different values */
#define C_REFONLY 22    /* ... only the reference wrote (its callees' scratch) */
#define C_ROUTEONLY 23  /* ... only the route wrote */
/* interpreter statistics (counted while the key is non-zero): 0 chunk iterations, 1 texture chunks, 2 same texture word as the previous texture chunk of the call,
 * 3 material chunks, 4 same material word as the previous, 5 strip groups drawn (40h/41h/42h), 6 of them with the same material state, 7 0x42CAD0 calls */
unsigned sa2v_cf_an[16];
void (*sa2v_cf_log)(const char *);

/* ---- the routes -------------------------------------------------------------------------------------------------------------- */
static int cf_ok(const u8 *g) { return sa2v_cf_direct_ok(g); }
/* 0x56E4D0 (full) / 0x56E470; E = the entry ESP (the return address is at E) */
static int cf_r56(u8 *s, u8 *g, regs *r, uint32_t E, int full) {
    if (!cf_ok(g)) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u), F = E - 8u;
    wr32(g + F, full ? 0x3F800000u : cf_quiet(rd32(g + 0x008AF004u)));
    sa2v_cf_866e80(s, g, r, F - 0x14u, full ? 0x0056E4F6u : 0x0056E49Au, dev, 0, 0x9Bu + (CF_MUTANT == 5), F, 1);
    if (CF_MUTANT != 1) wr32(g + F + 4u, cf_quiet(rd32(g + (full ? 0x008AF004u : 0x0104DD30u))) + (CF_MUTANT == 4));
    sa2v_cf_866e80(s, g, r, F - 0x14u, full ? 0x0056E51Bu : 0x0056E4BFu, dev, 1 + (CF_MUTANT == 2), 0, F + 4u, 1);
    if (full) {
        const uint32_t rs = rd32(g + 0x01A557BCu);
        if (CF_MUTANT != 3) wr32(g + rs + 0x5E8u, 0);
        sa2v_cf_866de0(s, g, r, F - 0x10u, dev, 0, 0xA0u, rs + 0x3E8u);
    }
    r->eax = 0;
    return 1;
}
static int cf_r4e4d0(u8 *s, u8 *g, regs *r, uint32_t E) { return cf_r56(s, g, r, E, 1); }
static int cf_r4e470(u8 *s, u8 *g, regs *r, uint32_t E) { return cf_r56(s, g, r, E, 0); }
/* 0x424480 */
static int cf_r424480(u8 *s, u8 *g, regs *r, uint32_t E) {
    const uint32_t arg = rd32(g + E + 4u), slot = r->ebx, mtx = r->edx;
    if (arg > 2u || slot > 3u || !cf_ok(g)) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u), F = E - 0x50u;
    if (CF_MUTANT != 8) wr32(g + E - 0x4Cu, r->esi);
    wr32(g + E - 0x50u, r->edi);
    for (uint32_t k = 0; k < 4; k++)
        for (uint32_t j = 0; j < 4; j++) {
            const uint32_t v = CF_MUTANT == 6 ? rd32(g + mtx + 16u * k + 4u * j) : rd32(g + mtx + 16u * j + 4u * k);
            wr32(g + F + 0x10u + 16u * k + 4u * j, cf_quiet(v));
        }
    const uint32_t dst = rd32(g + 0x01A557BCu) + 0x3E8u + (slot << 6);
    for (uint32_t i = 0; i < 64u; i += 4u) wr32(g + dst + i, rd32(g + F + 0x10u + i));
    sa2v_cf_866de0(s, g, r, F - 0x10u, dev, 0, 4u * slot + 0xA0u, F + 0x10u);
    sa2v_cf_866de0(s, g, r, F - 0x10u, dev, 1, 4u * slot + 0xA0u, F + 0x10u);
    const float f = (float)((double)(int32_t)arg + 0.5);
    uint32_t fb; memcpy(&fb, &f, 4); wr32(g + F + 0x0Cu, fb);
    if (slot == 0 && CF_MUTANT != 7) sa2v_cf_866e80(s, g, r, F - 0x14u, 0x00424511u, dev, 0, 0x8Cu, F + 0x0Cu, 1);
    return 1;
}
/* 0x420480 (cdecl (x), esi / edi = blend keys, plain `ret`): the native's three calls of the wrapper's +5Ch (0x869070: SetState(7, x == 1), (8, table[esi]), (9, table[edi]);
 * the wrapper compares its cache [dev + 300h + 4 * state] and calls the COM method only on a change) as cdw_869070 direct calls; the argument / return-address cells of the
 * three pushes are written as the native writes them (E-4 value, E-8 state, E-0Ch the return address; the wrapper's own frames below are dead) */
static int cf_r420480(u8 *s, u8 *g, regs *r, uint32_t E) {
    if (!sa2v_cf_direct_ok5c(g)) return 0;
    const uint32_t dev = rd32(g + 0x01A557C0u);
    uint32_t i, v = rd32(g + E + 4u) == 1;
    wr32(g + E - 4u, v); wr32(g + E - 8u, 7u); wr32(g + E - 12u, 0x0042049Cu);
    sa2v_cf_869070(s, g, r, E - 24u, dev, 7, v);
    for (i = 0; i < 10; i++) if (rd32(g + 0x0174BBF0u + 8u * i) == r->esi) break;
    v = i < 10 ? rd32(g + 0x0174BBF4u + 8u * i) : 0;
    if (CF_MUTANT == 9) v += 1;
    wr32(g + E - 4u, v); wr32(g + E - 8u, 8u); wr32(g + E - 12u, 0x004204C1u);
    sa2v_cf_869070(s, g, r, E - 24u, dev, 8, v);
    for (i = 0; i < (CF_MUTANT == 10 ? 9u : 10u); i++) if (rd32(g + 0x0174BBF0u + 8u * i) == r->edi) break;
    v = i < 10 ? rd32(g + 0x0174BBF4u + 8u * i) : 0;
    wr32(g + E - 4u, v); wr32(g + E - 8u, 9u); wr32(g + E - 12u, i < 10 ? 0x00420505u : 0x004204E4u);
    sa2v_cf_869070(s, g, r, E - 24u, dev, 9, v);
    r->eax = 0;
    return 1;
}

static inline int cf_pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }
/* 0x42C3F0 (cdecl (flags), ecx -> two chunk words; plain `ret`; its only caller is 0x42CAD0): flags bit 0 clear = nothing. Else the four colour bytes
 * [E+4] = w1 lo, [E+5] = w0 hi, [E+6] = w0 lo, [E+7] = w1 hi (the argument cell is reused), then by the byte [0x25F02D8]: bit 10h 0x42DA00(0x25EFFD0 -> bytes),
 * bit 20h 0x42DB70(bytes -> floats at E-10h), each float += [0x25EFFD0 + 4i] (x87 add, PC24 rounds), 0x42DA00(floats -> bytes); then the tail jump 0x41F4E0(eax = 4)
 * on the colour dword [E+4] = chunkdraw's cdw_41f4e0 (ambient slot 0: the render-state colour and one VS register c42h upload, direct). The leaves are cdwa_*. */
static int cf_r42c3f0(u8 *s, u8 *g, regs *r, uint32_t E) {
    const uint32_t arg = rd32(g + E + 4u);
    if (!(arg & 1u)) return 1;
    if (!sa2v_cf_direct_okf4(g)) return 0;
    const uint32_t ptr = r->ecx, w0 = (uint32_t)*(const uint16_t *)(g + ptr), w1 = (uint32_t)*(const uint16_t *)(g + ptr + 2u);
    g[E + 4u] = (u8)w1; g[E + 6u] = (u8)w0; g[E + 7u] = (u8)(w1 >> 8); g[E + 5u] = (u8)(w0 >> (CF_MUTANT == 11 ? 7 : 8));
    const uint8_t al = g[0x025F02D8u];
    const int p24 = cf_pc24(s);
    if (al & 0x10u) (void)cdwa_pack(g, 0x025EFFD0u, E + 4u, p24);
    else if (al & 0x20u) {
        const uint32_t F = E - 0x10u; uint32_t edx;
        (void)cdwa_unpack_bytes(g, E + 4u, F, E - 0x14u, p24, &edx);
        for (uint32_t k = 0; k < 4; k++) {
            const double sum = (double)cdwa_ldf(g + 0x025EFFD0u + 4u * k) + (double)cdwa_ldf(g + F + 4u * k);
            if (CF_MUTANT != 12) cdwa_stf(g + F + 4u * k, (float)(p24 ? cdwa_r24(sum) : sum));
        }
        (void)cdwa_pack(g, F, E + 4u, p24);
    }
    if (CF_MUTANT == 15) { uint16_t w; memcpy(&w, s + N_SW, 2); w |= 0x0800; memcpy(s + N_SW, &w, 2); }   /* TOP changed: must be reported */
    if (CF_MUTANT == 16) { uint16_t w; memcpy(&w, s + N_SW, 2); w |= 0x0100; memcpy(s + N_SW, &w, 2); }   /* C0 only: must not be */
    r->eax = 4 + (CF_MUTANT == 13);
    return sa2v_cf_41f4e0(s, g, r, E, rd32(g + E)) ? 1 : 0;   /* (refusal is excluded by okf4 above: nothing was written before it) */
}
/* 0x41FA60 (cdecl (arg), edi -> the material, plain `ret`; the texture-stage record of 0x42C4D0): chunkdraw's cdw_41fa60 (render-state map keys, the wrapper's +ECh
 * = 0x867540 texture + 7 sampler states with its caches, 0x4243F0) with the native's saved-register cells; ESI/EBP/EBX/ECX come back from them. */
static int cf_r41fa60(u8 *s, u8 *g, regs *r, uint32_t E) {
    if (!sa2v_cf_direct_okec(g)) return 0;
    wr32(g + E - 4u, r->ecx); wr32(g + E - 8u, r->ebx); wr32(g + E - 0x0Cu, r->ebp); wr32(g + E - 0x10u, r->esi);
    sa2v_cf_41fa60(s, g, r, E - 0x10u, r->edi, rd32(g + E + 4u));
    r->esi = rd32(g + E - 0x10u); r->ebp = rd32(g + E - 0x0Cu); r->ebx = rd32(g + E - 8u); r->ecx = rd32(g + E - 4u);
    return 1;
}
typedef int cf_route_fn(u8 *, u8 *, regs *, uint32_t);
#define CF_NK 6
static cf_route_fn *const cf_route[CF_NK] = {cf_r4e4d0, cf_r4e470, cf_r424480, cf_r420480, cf_r42c3f0, cf_r41fa60};
static const uint32_t cf_pop[CF_NK] = {4, 4, 8, 4, 4, 4};          /* ESP after the return: E + 4 (`ret`), E + 8 (`ret 4`) */
/* the strictly compared stack window starts at E - cf_lo (cells the route and the reference both write by construction, and that later code reads);
 * [E - 200h - cf_lo, that) is the dead region (classified by the junk runs below, not compared) */
static const uint32_t cf_lo[CF_NK] = {CF_MUTANT == 14 ? 0 : 8, 8, 0x50, 12, 0, 0};   /* (mutant 14: the stale lane cell E-4 of 0x56E4D0 moves into the dead region: the dead-stack trap must report a read) */

#ifndef CF_TEST
gfn tsx_56e4d0, tsx_56e470, sub_424480, sub_420480, sub_42c3f0, sub_41fa60;
static gfn *const cf_ref[CF_NK] = {tsx_56e4d0, tsx_56e470, sub_424480, sub_420480, sub_42c3f0, sub_41fa60};
static const uint32_t cf_va[CF_NK] = {0x56E4D0u, 0x56E470u, 0x424480u, 0x420480u, 0x42C3F0u, 0x41FA60u};
static int cf_inref[CF_NK];   /* the verify's reference call of a hooked sub_X is running: its hook stands aside */
#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
#define NATLOG(...) do { char nl_[300]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
#else
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif

/* ---- verify (keys 2, 4, 6) ------------------------------------------------------------------------------------------------------
 * The route runs with real uploads, the state is put back and the reference runs; the game continues with the reference result. Besides the compared fields
 * (0 registers, 1 strict stack window, 2 watched memory blocks, 3 front-end constants, 4 status word, 6 reads of the dead stack) the check
 * of the DEAD stack, below the strict window, is differential and precise (a "stack-read trap" without a debugger):
 *   - the reference runs twice from the same state with the dead region [E - 200h - lo, E - lo) filled with two different junk patterns; if anything it computes
 *     (registers, strict window, watched blocks, front-end constants) differs between the two, it READS that region (C_DEP, field 6);
 *   - the route runs twice likewise, so the cells each side writes are known (equal across its two runs); cells written by both with different values are counted
 *     (field 5), cells only the reference writes (callee scratch) / only the route writes are counted apart (C_REFONLY / C_ROUTEONLY: dead and unread when C_DEP is 0);
 *   - afterwards the cells the reference did not write get their original content back, so the junk never leaks into the game. */
enum { CF_SB = 4096, CF_HI = 0x40, CF_DEAD = 0x200, CF_RGN = 0x300, CF_NRG = 3 };
static const struct { int ps; uint32_t reg, n; } cf_fe[5] = {{0, 0x8C, 4}, {0, 0x9B, 4}, {0, 0xA0, 12}, {0, 0x42, 4}, {1, 0, 4}};
enum { CF_FEN = 28, CF_FEF = CF_FEN * 4 };
static int cf_fe_get(float *out) {
    unsigned o = 0;
    for (int i = 0; i < 5; i++) { if (!sa2v_cf_fe_consts(0, cf_fe[i].ps, cf_fe[i].reg, cf_fe[i].n, (float (*)[4])(out + o))) return 0; o += cf_fe[i].n * 4; }
    return 1;
}
static void cf_fe_put(const float *in) {
    unsigned o = 0;
    for (int i = 0; i < 5; i++) { sa2v_cf_fe_consts(1, cf_fe[i].ps, cf_fe[i].reg, cf_fe[i].n, (float (*)[4])(in + o)); o += cf_fe[i].n * 4; }
}
typedef struct { uint32_t lo, wn, dlo; int fe; struct { uint32_t a, n; } rg[CF_NRG]; } cf_ctx;
typedef struct { u8 st[CF_SB]; u8 w[0x200]; u8 d[CF_DEAD]; u8 rg[CF_NRG][CF_RGN]; float fe[CF_FEF]; } cf_snap;
static void cf_ctx_make(cf_ctx *x, const u8 *g, uint32_t E, int k) {
    memset(x, 0, sizeof *x);
    x->lo = E - cf_lo[k]; x->wn = cf_lo[k] + CF_HI; x->dlo = x->lo - CF_DEAD; x->fe = k != 3 && k != 5;
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    switch (k) {
    case 0: case 1: case 2: x->rg[0].a = rs + 0x3E8u; x->rg[0].n = 0x204; break;
    case 3: x->rg[0].a = dev + 0x300u; x->rg[0].n = 0x80; break;
    case 4: x->rg[0].a = rs + 0x300u; x->rg[0].n = 0x40; x->rg[1].a = 0x025EFFD0u; x->rg[1].n = 0x10; break;
    default: x->rg[0].a = rs + 0x620u; x->rg[0].n = 0x28; x->rg[1].a = dev + 0xF0u; x->rg[1].n = 0x290; x->rg[2].a = 0x01AF1960u; x->rg[2].n = 4; break;
    }
}
static int cf_take(cf_snap *c, const cf_ctx *x, u8 *s, const u8 *g) {
    memcpy(c->st, s, CF_SB); memcpy(c->w, g + x->lo, x->wn); memcpy(c->d, g + x->dlo, CF_DEAD);
    for (int i = 0; i < CF_NRG; i++) if (x->rg[i].n) memcpy(c->rg[i], g + x->rg[i].a, x->rg[i].n);
    return x->fe ? cf_fe_get(c->fe) : 1;
}
static void cf_put(const cf_snap *c, const cf_ctx *x, u8 *s, u8 *g) {
    memcpy(s, c->st, CF_SB); memcpy(g + x->lo, c->w, x->wn); memcpy(g + x->dlo, c->d, CF_DEAD);
    for (int i = 0; i < CF_NRG; i++) if (x->rg[i].n) memcpy(g + x->rg[i].a, c->rg[i], x->rg[i].n);
    if (x->fe) cf_fe_put(c->fe);
}
static void cf_poison(u8 *g, const cf_ctx *x, uint32_t pat) { for (uint32_t i = 0; i < CF_DEAD / 4; i++) wr32(g + x->dlo + 4u * i, (pat ^ (i * 0x9E3779B1u)) | 1u); }
static unsigned cf_diff(const u8 *a, const u8 *b, unsigned n) { unsigned k = 0; while (k < n && a[k] == b[k]) k++; return k; }
static cf_snap *cf_sn;   /* 5 snapshots: pre, route, route (junk), reference (junk 1), reference (junk 2) */
static int cf_inref_hooked(int k);
static unsigned cf_dbg_logged, cf_mfield, cf_nlog, cf_seen[CF_NK], cf_fcnt[CF_NK][8];
/* compare two result snapshots on everything that is not dead; returns the first differing field + 1 (0 = equal); vol: skip EAX/ECX/EDX (leaf-specific) */
static int cf_cmp(const cf_snap *a, const cf_snap *b, const cf_ctx *x, int k, unsigned *detail, int vol_eax) {
    static const unsigned keep[5] = {N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    for (int i = 0; i < 5; i++) if (memcmp(a->st + keep[i], b->st + keep[i], 4)) { *detail = (unsigned)i; return 1; }
    if (!vol_eax && memcmp(a->st + N_EAX, b->st + N_EAX, 4)) { *detail = 9; return 1; }
    /* the condition bits C0/C2/C3 (4500h) the translated 0x42DA00 / 0x41B1F0 compares leave in the status word (k 4, 5) are dead: tools/difftest/chunk_fuse/sw_consumers.py finds no
     * call site of 0x42C3F0 (1) or 0x41FA60 (15) whose straight-line code reads them (FNSTSW / FCMOV) before an x87 compare; TOP and the rest must match */
    if ((rd32(a->st + N_SW) ^ rd32(b->st + N_SW)) & (k >= 4 ? ~0x4500u : 0xFFFFu) & 0xFFFFu) { *detail = (rd32(a->st + N_SW) & 0xFFFFu) << 16 | (rd32(b->st + N_SW) & 0xFFFFu); return 5; }
    if (memcmp(a->w, b->w, x->wn)) { *detail = cf_diff(a->w, b->w, x->wn); return 2; }
    for (int i = 0; i < CF_NRG; i++) if (x->rg[i].n && memcmp(a->rg[i], b->rg[i], x->rg[i].n)) { *detail = (unsigned)(i << 12) | cf_diff(a->rg[i], b->rg[i], x->rg[i].n); return 3; }
    if (x->fe && memcmp(a->fe, b->fe, CF_FEF * 4)) { *detail = cf_diff((const u8 *)a->fe, (const u8 *)b->fe, CF_FEF * 4); return 4; }
    (void)k;
    return 0;
}
/* state holds the registers and ESP = E of a call to leaf k with the return address at E; returns 1 when the call was made (the reference's result stands) */
static int cf_verify(u8 *s, u8 *g, int k) {
    const uint32_t E = rd32(s + N_ESP);
    if (!cf_sn && !(cf_sn = (cf_snap *)malloc(5u * sizeof(cf_snap)))) return 0;
    cf_snap *P = cf_sn, *A = cf_sn + 1, *B = cf_sn + 2, *C = cf_sn + 3, *D = cf_sn + 4;
    cf_ctx x; cf_ctx_make(&x, g, E, k);
    if (!cf_ok(g)) return 0;                       /* (the routes check their own preconditions again; this one only skips the cost) */
    if (!cf_take(P, &x, s, g)) { sa2v_cf_cnt[C_NA]++; return 0; }
    regs r; get_regs(s, &r);
    const uint32_t cs0 = sa2v_chunkdraw_cskip;
    if (!cf_route[k](s, g, &r, E)) return 0;      /* nothing was changed before the refusal */
    sa2v_cf_cnt[C_SKIP] += sa2v_chunkdraw_cskip - cs0;
    put_regs(s, &r); wr32(s + N_ESP, E + cf_pop[k]);
    cf_take(A, &x, s, g);                           /* route, real dead content */
    cf_put(P, &x, s, g); cf_poison(g, &x, 0xA5C30000u);
    regs rb; get_regs(s, &rb);
    cf_route[k](s, g, &rb, E); put_regs(s, &rb); wr32(s + N_ESP, E + cf_pop[k]);
    cf_take(B, &x, s, g);                           /* route, junk 1 */
    cf_put(P, &x, s, g); cf_poison(g, &x, 0xA5C30000u);
    if (cf_inref_hooked(k)) cf_inref[k] = 1;
    cf_ref[k](s, cf_va[k], g); cf_inref[k] = 0;
    cf_take(C, &x, s, g);                           /* reference, junk 1 */
    cf_put(P, &x, s, g); cf_poison(g, &x, 0x5A3C0000u);
    if (cf_inref_hooked(k)) cf_inref[k] = 1;
    cf_ref[k](s, cf_va[k], g); cf_inref[k] = 0;
    cf_take(D, &x, s, g);                           /* reference, junk 2 (the state the game continues with) */
    sa2v_cf_cnt[C_VRUN]++;
    /* dead cells: classify, then give the cells the reference did not write their original content back */
    unsigned deadboth = 0, refonly = 0, routeonly = 0, first_off = 0;
    for (uint32_t i = 0; i < CF_DEAD / 4; i++) {
        const u8 *pa = A->d + 4 * i, *pb = B->d + 4 * i, *pc = C->d + 4 * i, *pd = D->d + 4 * i;
        const int rw = !memcmp(pa, pb, 4), fw = !memcmp(pc, pd, 4);
        if (rw && fw) { if (memcmp(pa, pc, 4)) { if (!deadboth) first_off = i; deadboth++; } }
        else if (fw) refonly++; else if (rw) routeonly++;
        if (!fw) wr32(g + x.dlo + 4u * i, rd32(P->d + 4 * i));
    }
    sa2v_cf_cnt[C_REFONLY] += refonly; sa2v_cf_cnt[C_ROUTEONLY] += routeonly;
    unsigned detail = 0; int bad = 0, field = 0;
    const int vol_eax = k >= 2;
    int f = cf_cmp(A, C, &x, k, &detail, vol_eax);
    if (memcmp(A->st + N_ECX, C->st + N_ECX, 4) || memcmp(A->st + N_EDX, C->st + N_EDX, 4) || (vol_eax && memcmp(A->st + N_EAX, C->st + N_EAX, 4))) sa2v_cf_cnt[C_VOL]++;
    if (f) { bad = 1; field = f == 5 ? 4 : f - 1; cf_mfield |= 1u << field; }
    if (deadboth) { sa2v_cf_cnt[C_DEADBOTH] += deadboth; if (!cf_dbg_logged++) NATLOG("CHUNKFUSE dead cells written by both with different values (info, not a mismatch): leaf %x first cell E%+d route %08x ref %08x", cf_va[k], (int)(x.dlo + 4u * first_off) - (int)E, (unsigned)rd32(A->d + 4 * first_off), (unsigned)rd32(C->d + 4 * first_off)); }
    unsigned ddet = 0;
    if (cf_cmp(C, D, &x, k, &ddet, vol_eax)) {          /* the reference's own two runs differ: it reads the dead region */
        sa2v_cf_cnt[C_DEP]++; cf_mfield |= 1u << 6;
        if (!bad) { bad = 1; field = 6; detail = ddet; }
    }
    if (bad) {
        sa2v_cf_cnt[C_MISM]++; sa2v_cf_cnt[C_MASK] = cf_mfield;
        cf_fcnt[k][field < 8 ? field : 7]++;
        if (cf_nlog < 32 && !(cf_seen[k] & (1u << field))) { cf_seen[k] |= 1u << field; cf_nlog++; NATLOG("CHUNKFUSE MISMATCH leaf %x field %d detail 0x%x (verify run %u) ret %08x", cf_va[k], field, detail, sa2v_cf_cnt[C_VRUN], (unsigned)rd32(g + E)); }
    }
    return 1;
}
static int cf_inref_hooked(int k) { return k == 3 || k == 5; }

/* ---- the entries: translated callers of 0x56E4D0 / 0x56E470 (0x56D8D2, 0x56D93B, 0x56D974, 0x56DD4E, the dispatcher) ---- */
static void *cf_entry(u8 *s, uint32_t pc, u8 *g, int k) {
    if (cf_vmode()) { if (cf_verify(s, g, k)) return g; return cf_ref[k](s, pc, g); }
    regs r; get_regs(s, &r);
    const uint32_t E = rd32(s + N_ESP), cs0 = sa2v_chunkdraw_cskip;
    if (cf_route[k](s, g, &r, E)) {
        sa2v_cf_cnt[2 * k]++; sa2v_cf_cnt[C_SKIP] += sa2v_chunkdraw_cskip - cs0;
        put_regs(s, &r); wr32(s + N_ESP, E + cf_pop[k]);
        return g;
    }
    sa2v_cf_cnt[2 * k + 1]++;
    return cf_ref[k](s, pc, g);
}
void *sub_56e4d0(void *state, uint32_t pc, void *memory) {
    if (!sa2v_chunk_fuse || pc != 0x56E4D0u) return tsx_56e4d0(state, pc, memory);
    return cf_entry((u8 *)state, pc, (u8 *)memory, 0);
}
void *sub_56e470(void *state, uint32_t pc, void *memory) {
    if (!sa2v_chunk_fuse || pc != 0x56E470u) return tsx_56e470(state, pc, memory);
    return cf_entry((u8 *)state, pc, (u8 *)memory, 1);
}

/* ---- the hooks in sa2v_native_ninja2.c's sub_420480 (k 3, every caller) and sub_41fa60 (k 5, key >= 5): 1 = handled ---- */
static int cf_hook(void *state, void *memory, int k) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (cf_inref[k]) return 0;
    if (cf_vmode()) return cf_verify(s, g, k);
    regs r; get_regs(s, &r);
    const uint32_t E = rd32(s + N_ESP);
    if (!cf_route[k](s, g, &r, E)) { sa2v_cf_cnt[2 * k + 1]++; return 0; }
    sa2v_cf_cnt[2 * k]++;
    put_regs(s, &r); wr32(s + N_ESP, E + cf_pop[k]);
    return 1;
}
int sa2v_cf_420480(void *state, void *memory) { return cf_hook(state, memory, 3); }
int sa2v_cf_424480(void *state, void *memory) { return cf_hook(state, memory, 2); }
int sa2v_cf_41fa60h(void *state, void *memory) { return sa2v_chunk_fuse >= 5 && cf_hook(state, memory, 5); }

/* ---- the call from the fused interpreter (sa2v_native_ninja2.c sub_42cad0): `call leaf` with ESP = esp before the call; returns 1 when
 * the leaf ran (registers in *r), 0 = not taken (the caller does its guest call) ---- */
int sa2v_cf_leaf(void *state, void *memory, void *regs_, uint32_t esp, uint32_t ret, int k) {
    u8 *s = (u8 *)state, *g = (u8 *)memory; regs *r = (regs *)regs_;
    const uint32_t E = esp - 4u;
    if (k >= 4 && sa2v_chunk_fuse < 5) return 0;
    if (!cf_vmode()) {
        const uint32_t cs0 = sa2v_chunkdraw_cskip;
        wr32(g + E, ret);
        if (!cf_route[k](s, g, r, E)) { sa2v_cf_cnt[2 * k + 1]++; return 0; }
        sa2v_cf_cnt[2 * k]++; sa2v_cf_cnt[C_SKIP] += sa2v_chunkdraw_cskip - cs0;
        return 1;
    }
    wr32(g + E, ret); put_regs(s, r); wr32(s + N_ESP, E);
    if (!cf_verify(s, g, k)) return 0;
    get_regs(s, r);
    return 1;
}

/* ---- chunk_merge support (sa2v_native_ninja2.c sub_42cad0): counters, device-state fingerprint (key 2), the LIVE line ---- */
int sa2v_chunk_merge;               /* run.cfg chunk_merge= : 0 off, 1 on, 2 verify */
/* 0 candidate strip draws, 1 submits saved (key 1) / that would be saved (key 2), 2 flushes forced by a state change or another draw, 3 by a non-strip chunk, 4 by the end of the list,
 * 5 passes, 6 verify: draws that would have merged and were compared, 7 their state mismatches, 10 strip draws not mergeable (hook, other drawer, groups, cache modes) */
unsigned sa2v_chunk_merge_cnt[16];
extern uint64_t sa2v_plat_mono_us(void);
/* the device state a strip draw depends on: the render-state block (matrices, blend / texture-stage records), the device wrapper's state / texture / sampler caches, the material and
 * texture globals, the front end's constant registers */
uint64_t sa2v_cf_state_fp(const void *memory) {
    const u8 *g = (const u8 *)memory;
    uint64_t h = 1469598103934665603ull;
#define FP(a, n) do { const u8 *q_ = g + (a); for (uint32_t i_ = 0; i_ < (uint32_t)(n); i_ += 4) h = (h ^ rd32(q_ + i_)) * 1099511628211ull; } while (0)
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    FP(rs + 0x3E8u, 0x218); FP(rs + 0x620u, 0x28); FP(dev + 0xF0u, 0x290);
    FP(0x0174F7E8u, 4); FP(0x01934738u, 0x68); FP(0x01A55830u, 0x20); FP(0x025F0264u, 4); FP(0x025EFE50u, 4); FP(0x01AF1960u, 4); FP(0x025EFFD0u, 0x10);
#undef FP
    float fe[CF_FEF];
    if (cf_fe_get(fe)) for (unsigned i = 0; i < CF_FEF; i++) { uint32_t u; memcpy(&u, &fe[i], 4); h = (h ^ u) * 1099511628211ull; }
    return h;
}
void sa2v_cm_tick(void) {
    static struct { unsigned c[16]; uint32_t sec; unsigned n; } prev;
    if ((++prev.n & 1023u) != 0) return;
    const uint32_t sec = (uint32_t)(sa2v_plat_mono_us() / 1000000ull);
    if (sec < prev.sec + 5u) return;
    const unsigned *c = sa2v_chunk_merge_cnt;
    NATLOG("CHUNKMERGE LIVE t=%us key %d: passes +%u strip draws +%u submits %s +%u | flushes: state/other +%u non-strip chunk +%u end of list +%u | not mergeable +%u (other drawer +%u, skin hook +%u, groups/cache/cap +%u, short strip +%u) | verify would-merge +%u state mismatches +%u",
           sec, sa2v_chunk_merge, c[5] - prev.c[5], c[0] + c[10] - prev.c[0] - prev.c[10], sa2v_chunk_merge == 2 ? "that would be saved" : "saved", c[1] - prev.c[1], c[2] - prev.c[2], c[3] - prev.c[3], c[4] - prev.c[4],
           c[10] - prev.c[10], c[11] - prev.c[11], c[12] - prev.c[12], c[13] - prev.c[13], c[14] - prev.c[14], c[6] - prev.c[6], c[7] - prev.c[7]);
    memcpy(prev.c, c, sizeof prev.c); prev.sec = sec;
}

/* ---- the CHUNKFUSE lines ---- */
void sa2v_chunkfuse_dump(void (*out)(const char *)) {
    if (!sa2v_chunk_fuse && !sa2v_cf_an[7] && !sa2v_chunk_merge) return;
    char b[900];
    const unsigned *c = sa2v_cf_cnt, *a = sa2v_cf_an;
    snprintf(b, sizeof b, "CHUNKFUSE key %d: 56e4d0 taken %u fb %u, 56e470 taken %u fb %u, 424480 taken %u fb %u, 420480 taken %u fb %u, 42c3f0 taken %u fb %u, 41fa60 taken %u fb %u | uploads not issued %u | verify runs %u mism %u (fields 0x%x) na %u vol %u | strip iters %u all-routed %u",
             sa2v_chunk_fuse, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10], c[11], c[C_SKIP], c[C_VRUN], c[C_MISM], c[C_MASK], c[C_NA], c[C_VOL], c[C_STRIP], c[C_FULL]);
    out(b);
    snprintf(b, sizeof b, "CHUNKFUSE dead stack (verify): reference reads junk-dependent %u | dead cells written by both with different values %u, by the reference only %u, by the route only %u (cells over all runs)",
             c[C_DEP], c[C_DEADBOTH], c[C_REFONLY], c[C_ROUTEONLY]);
    out(b);
    snprintf(b, sizeof b, "CHUNKFUSE mismatches by leaf, fields (0 regs, 1 stack, 2 blocks, 3 FE consts, 4 sw, 5 dead both, 6 dead-read) 56e4d0 %u/%u/%u/%u/%u/%u/%u, 56e470 %u/%u/%u/%u/%u/%u/%u, 424480 %u/%u/%u/%u/%u/%u/%u, 420480 %u/%u/%u/%u/%u/%u/%u, 42c3f0 %u/%u/%u/%u/%u/%u/%u, 41fa60 %u/%u/%u/%u/%u/%u/%u",
#define F7(k) cf_fcnt[k][0], cf_fcnt[k][1], cf_fcnt[k][2], cf_fcnt[k][3], cf_fcnt[k][4], cf_fcnt[k][5], cf_fcnt[k][6]
             F7(0), F7(1), F7(2), F7(3), F7(4), F7(5));
    out(b);
    snprintf(b, sizeof b, "CHUNKFUSE chunks: calls %u iterations %u | texture %u same-as-previous %u | material %u same %u | strips %u same-material %u",
             a[7], a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
    out(b);
    if (sa2v_chunk_merge || sa2v_chunk_merge_cnt[5]) {
        const unsigned *m = sa2v_chunk_merge_cnt;   /* (the merge counters, not the leaf counters c) */
        snprintf(b, sizeof b, "CHUNKMERGE key %d: passes %u, strip draws %u mergeable %u (not mergeable %u: other drawer %u, skin hook %u, groups/cache/cap %u, short strip %u), submits %s %u | flushes: state/other %u non-strip chunk %u end of list %u | verify: would-merge draws compared %u, device-state mismatches %u",
                 sa2v_chunk_merge, m[5], m[0] + m[10], m[0], m[10], m[11], m[12], m[13], m[14], sa2v_chunk_merge == 2 ? "that would be saved" : "saved", m[1], m[2], m[3], m[4], m[6], m[7]);
        out(b);
    }
    snprintf(b, sizeof b, "CHUNKFUSE range sync (key >=3): requests %u fell back to the full sync %u | verify (keys 4, 6): checked %u hash differs %u", a[8], a[9], a[10], a[11]);
    out(b);
}
#endif   /* !CF_TEST */

/* host difftest access (tools/difftest/chunk_fuse): the routes without the key */
#ifdef CF_TEST
int cf_test_route(int k, void *s, void *g, void *r, uint32_t E) { return cf_route[k]((u8 *)s, (u8 *)g, (regs *)r, E); }
#endif
