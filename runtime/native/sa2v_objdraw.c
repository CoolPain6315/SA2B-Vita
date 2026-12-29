/* sa2v_objdraw.c: exact natives of the object-draw shader-select chain (objdraw helper, 2026-10-30, branch objdraw from rc24
 * 737c017; generator tools/objdraw/gen.sh).
 *
 * Why (host tree probe tools/objdraw, VERIFIED: build/od/logs/f18.log / f25.log / f13.log in the objdraw worktree, display
 * pass 0x4704B0 with the Vita's chunkdraw=142215): every chunk-model draw selects its shader pair through 0x41B1F0 (the
 * blend/shader mode switch) -> 0x424050 (shader table entry, slot n) -> the device wrapper's +CCh 0x867040 -> +B0h 0x867160
 * (vertex shader) and +BCh 0x8670D0 (pixel shader), each first asking +A8h 0x85F880 (device lost?) and then comparing with
 * the wrapper's cache [[w+5Ch]] / [[w+5Ch]+4] (a D3D SetVertexShader / SetPixelShader only on a change). Six translated
 * functions and four indirect dispatches per call, 582 calls per frame on Dry Lagoon (369 Death Chamber, 297 City Escape);
 * host 168 / 107 / 92 us per frame inclusive, the largest translated item of the object draws there.
 *
 * What: the six functions, translated by x86c (tools/x87sem/x86c, unchanged; none has an x87 instruction, so the lean
 * register-only wrapper of sa2v_native_snd2.c), every guest load and store in the guest's order, every path. Calls inside
 * the chain are C calls of the natives (nh_*: the direct call 0x424050 and the four indirect calls when their target is the
 * expected method); any other target (the D3D device methods +170h / +1ACh, a different wrapper class) and 0x4248B0 (the
 * shader table rebuild) are guest calls through the state, as in the translated code. Only 0x41B1F0's entry is replaced
 * (through sa2v_partnat.c's sub_41b1f0 wrapper); the game's own sub_424050 / sub_867040 ... stay the translated code for
 * every other caller. Not reproduced (dead after the return, as in the other x86c natives): the integer flags.
 *
 * Key: run.cfg obj_draw= (host env SA2V_OBJ_DRAW), default 0 = the translated 0x41B1F0 (tsx_41b1f0): one load and a branch.
 * 1 = the natives. 2 = verify (hardware and host): every call runs the native, then (the state block, the guest stack window,
 * the globals the chain writes and the wrapper's two cache slots restored) the translated 0x41B1F0; the game continues with
 * the translated result; OBJDRAW line: calls, verified, mismatches (field mask, first field + byte), d3d (calls whose native
 * made a device call: re-run too, a shader set is idempotent), skipped (0x4248B0 or an unexpected indirect target reached:
 * not re-run, the native's result stands). Live A/B (ab_live): obj_draw 0/1. */
#include <stdint.h>
#include "sa2v_perdraw.h"   /* run.cfg perdraw= (SA2V_PD_CALL) */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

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
#  define N_FSB (VITA_DSBASE - 16)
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
#  define N_FSB (HOST_DSBASE - 16)
#endif

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline __attribute__((always_inline)) u8 *gp(u8 *g, uint32_t r) { return g + r; }
static inline uint32_t rd16z(const u8 *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline int par8(uint32_t v) { v ^= v >> 4; return (int)((0x6996u >> (v & 0xFu)) & 1u); }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
void *__remill_function_call(void *, uint32_t, void *);

#ifndef COVX
#define COVX(a)                 /* a coverage hook for the difftest (empty in the game) */
#endif
/* lean wrapper (sa2v_native_snd2.c): no x87 state is read or written (gen.sh refuses a body with x87 code) */
#define X86C_PROLOGUE \
    uint32_t eax = rd32(s + N_EAX), ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX), ebx = rd32(s + N_EBX); \
    uint32_t ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI), esp = rd32(s + N_ESP); \
    int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)p24; (void)SELF; \
    const uint32_t fsbase = rd32(s + N_FSB); (void)fsbase;
#define X86C_EPILOGUE \
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp);
#define X86C_CALL_(target) do { \
        wr32(g + esp - 4, (ret_)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        target; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
    } while (0)

int sa2v_obj_draw;   /* run.cfg obj_draw= (main.c) / host env SA2V_OBJ_DRAW: 1 = natives, 2 = verify */
static uint32_t od_n, od_ver, od_mism, od_skip, od_d3d, od_mfield, od_first = 0xFFFFFFFFu, od_first_off;
static int od_ext, od_dev;   /* set by the calls below: a non-idempotent guest call / a device call (verify) */

static void *nh_41b1f0(void *, uint32_t, void *);
static void *nh_424050(void *, uint32_t, void *);
static void *nh_867040(void *, uint32_t, void *);
static void *nh_867160(void *, uint32_t, void *);
static void *nh_8670d0(void *, uint32_t, void *);
static void *nh_85f880(void *, uint32_t, void *);
gfn sub_4248b0;   /* the shader table rebuild (translated) */

/* direct calls: the chain's own callee 0x424050 as its native; 0x4248B0 as the guest's */
#define CALL(fn, va, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t ret_ = (ret); \
        if ((va) != 0x424050u) od_ext = 1; \
        X86C_CALL_(fn(s, (va), g)); } while (0)
/* indirect calls: the expected wrapper methods as natives; anything else through the guest dispatch (a device method at
 * the two D3D call sites 0x867194 / 0x867104: od_dev; elsewhere: od_ext) */
#define CALLI(tv, ret, d0, d1) do { _Static_assert((d0) == 0 && (d1) == 0, "x87 call"); const uint32_t tgt_ = (tv), ret_ = (ret); \
        switch (tgt_) { \
        case 0x867040u: X86C_CALL_(nh_867040(s, tgt_, g)); break; \
        case 0x867160u: X86C_CALL_(nh_867160(s, tgt_, g)); break; \
        case 0x8670d0u: X86C_CALL_(nh_8670d0(s, tgt_, g)); break; \
        case 0x85f880u: X86C_CALL_(nh_85f880(s, tgt_, g)); break; \
        default: \
            if (ret_ == 0x86719eu || ret_ == 0x86710eu) od_dev = 1; else od_ext = 1; \
            X86C_CALL_(SA2V_PD_CALL(s, tgt_, g)); \
        } } while (0)

/* verify (obj_draw=2). Windows: the state block, guest bytes [ESP - 100h, ESP + 20h) (the frames of the six functions and
 * the caller's slots), the globals the chain writes ([0x1A5579C], the render-state flag [rs + 644h], rs = [0x1A557BC]) and the
 * wrapper's two shader cache slots [c], [c + 4], c = [w + 5Ch], w = [0x1A55764]. Compared: EAX..EDI / ESP, the stack window,
 * the globals and both cache slots. */
enum { OD_SB = 4096, OD_GLO = 0x100, OD_GW = 0x120 };
gfn tsx_41b1f0;   /* the translated 0x41B1F0 (renamed; sa2v_partnat.c links it) */
static void *od_verify(u8 *s, uint32_t pc, u8 *g) {
    static u8 sv[OD_SB], sn[OD_SB], gw0[OD_GW], gwn[OD_GW];
    static volatile int busy;
    if (busy) return tsx_41b1f0(s, pc, g);
    busy = 1;
    const uint32_t e = rd32(s + N_ESP), lo = e - OD_GLO;
    const uint32_t rs = rd32(g + 0x1A557BCu), w = rd32(g + 0x1A55764u), c = rd32(g + w + 0x5Cu);
    const uint32_t g0 = rd32(g + 0x1A5579Cu), f0 = g[rs + 0x644u], c0 = rd32(g + c), c1 = rd32(g + c + 4u);
    memcpy(sv, s, OD_SB); memcpy(gw0, g + lo, OD_GW);
    od_ext = od_dev = 0;
    nh_41b1f0(s, pc, g);
    if (od_ext) { od_skip++; busy = 0; return g; }   /* not re-run: the native's result stands */
    od_d3d += od_dev;
    const uint32_t gn = rd32(g + 0x1A5579Cu), fn_ = g[rs + 0x644u], cn0 = rd32(g + c), cn1 = rd32(g + c + 4u);
    memcpy(sn, s, OD_SB); memcpy(gwn, g + lo, OD_GW);
    memcpy(s, sv, OD_SB); memcpy(g + lo, gw0, OD_GW);
    wr32(g + 0x1A5579Cu, g0); g[rs + 0x644u] = (u8)f0; wr32(g + c, c0); wr32(g + c + 4u, c1);
    tsx_41b1f0(s, pc, g);
    const unsigned F[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    unsigned bad = 0;
    for (unsigned i = 0; i < 8; i++)
        if (memcmp(s + F[i], sn + F[i], 4)) {
            bad |= 1u << i;
            if (od_first == 0xFFFFFFFFu) { unsigned k = 0; while (s[F[i] + k] == sn[F[i] + k]) k++; od_first = i; od_first_off = k; }
        }
    if (memcmp(g + lo, gwn, OD_GW)) {
        bad |= 1u << 8;
        if (od_first == 0xFFFFFFFFu) { unsigned k = 0; while (g[lo + k] == gwn[k]) k++; od_first = 8; od_first_off = k; }
    }
    if (rd32(g + 0x1A5579Cu) != gn) { bad |= 1u << 9; if (od_first == 0xFFFFFFFFu) od_first = 9, od_first_off = 0; }
    if (g[rs + 0x644u] != fn_) { bad |= 1u << 10; if (od_first == 0xFFFFFFFFu) od_first = 10, od_first_off = 0; }
    if (rd32(g + c) != cn0 || rd32(g + c + 4u) != cn1) { bad |= 1u << 11; if (od_first == 0xFFFFFFFFu) od_first = 11, od_first_off = 0; }
    od_ver++; od_mfield |= bad; od_mism += bad != 0;
#if !defined(__arm__)
    static int shown;
    if (bad && shown++ < 5) { printf("ODVERIFY FAIL fields 0x%x eax %08x/%08x\n", bad, rd32(s + N_EAX), rd32(sn + N_EAX)); fflush(stdout); }
#endif
    busy = 0;
    return g;
}
void sa2v_objdraw_dump(void (*out)(const char *)) {
    if (!sa2v_obj_draw && !od_ver) return;
    char b[240];
    snprintf(b, sizeof b, "OBJDRAW mode %d calls 41b1f0:%u verify %u mism %u fields 0x%x first %d+%u d3d %u skipped %u",
             sa2v_obj_draw, (unsigned)od_n, (unsigned)od_ver, (unsigned)od_mism, (unsigned)od_mfield,
             od_first == 0xFFFFFFFFu ? -1 : (int)od_first, (unsigned)od_first_off, (unsigned)od_d3d, (unsigned)od_skip);
    out(b);
}
#if !defined(__arm__)
static void od_out(const char *l) { printf("%s\n", l); fflush(stdout); }
__attribute__((constructor)) static void objdraw_env(void) { const char *e = getenv("SA2V_OBJ_DRAW"); if (e) sa2v_obj_draw = atoi(e); }
__attribute__((destructor)) static void objdraw_stats(void) { sa2v_objdraw_dump(od_out); }
#define OD_COUNT() do { od_n++; if (od_n % 65536u == 0) sa2v_objdraw_dump(od_out); } while (0)
#else
#define OD_COUNT() (od_n++)
#endif

/* guest 0x85F880 (wrapper +A8h, "device lost": 4 instructions, by hand: x86c has no SETcc): xor eax, eax / cmp [ecx + 4], eax /
 * setg al / ret. EAX = ([ecx + 4] > 0, signed), plain ret; the other registers unchanged (flags dead) */
static void *nh_85f880(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; MARK(0x85F880u);
    const uint32_t esp = rd32(s + N_ESP);
    wr32(s + N_EAX, (int32_t)rd32(g + rd32(s + N_ECX) + 4u) > 0 ? 1u : 0u);
    wr32(s + N_ESP, esp + 4u);
    return memory;
}

/* ---- lst_sel (branch native-lst, 2026-11-24; docs/NATIVE_LST.md): the shader-select chain COMPUTED, not transcribed ----
 * The x86c natives above keep the x86 protocol (register file loaded / stored per function and per call, six bodies, four indirect
 * dispatch switches): ~1,350 ARM instructions static, ~900 per call on the "nothing changes" path, for a chain that reads a dozen
 * guest words. This is what the chain LEAVES, from the disassembly quoted in the generated bodies below:
 *   0x41B1F0 (EAX = mode): [0x1A55709] ? mode = [0x1A5579C] : [0x1A5579C] = mode. slot = mode 0: 0 | 1: [0x1AF1960] + 1 (> 7: return,
 *     EAX = that word) | 2..5: mode + 7 | else return (EAX = mode). ECX is restored (push ecx / pop ecx), EDX untouched on a return.
 *   0x424050 (slot): rs = [0x1A557BC]; [rs + 644h] != 0 -> the table rebuild 0x4248B0 (DECLINED here: the old path runs the call);
 *     e = [rs + 4 * slot + 648h]; w = [0x1A55764]; [w.vtbl + CCh](vs = [e + ECh], ps = [e + F4h]) = 0x867040 -> +B0h 0x867160 (vs),
 *     +BCh 0x8670D0 (ps); each: [w.vtbl + A8h] 0x85F880 ("lost": (int)[w + 4] > 0 -> EAX = 1, nothing else); object 0 -> nothing
 *     (EAX = 0); cur = [[w + 5Ch] (+ 4 for ps)]; cur != 0 and [obj + 0Ch] == [cur + 0Ch] -> nothing (EAX = cur); else the device
 *     method [[w + 38h].vtbl + 170h / 1ACh](dev, [obj + 0Ch]) and [[w + 5Ch] (+ 4)] = obj (EAX = [w + 5Ch]).
 *   Left: EAX / EDX of the pixel-shader stage (EDX = [w.vtbl + A8h] unless that stage made the device call: then the device
 *     method's), ECX / ESI / EDI / EBX / EBP as at entry, ESP + 4. Guest writes: [0x1A5579C] and the two cache slots, nothing else
 *     above ESP. NOT reproduced: the chain's dead stack frames below ESP (as land_nat3 / nl_light lean), the integer flags.
 *   A device call is made as the guest makes it: the same three stack words (return 0x86719E / 0x86710E, dev, id) at the same
 *   address (entry ESP - 64), the same registers, through SA2V_PD_CALL (as the x86c native does).
 * Any other wrapper class (a vtbl method that is not the expected one) or a pending rebuild: the old path (obj_draw / translated).
 * run.cfg lst_sel= (host env SA2V_LST_SEL): 0 off, 1 lean, 2 verify (the lean runs as a prediction with no write and no call, the
 * old path runs, registers + [0x1A5579C] + both cache slots are compared; LSTSEL line). ab_live key lst_sel 0/1. */
int sa2v_lst_sel, sa2v_lst_mut;
/* lst_dev (run.cfg lst_dev= / host env SA2V_LST_DEV; needs lst_sel=1): the lean chain's device call (SetVertexShader / SetPixelShader, 23 % of the calls make
 * two) 0 = through the dispatcher and the COM thunk as the guest makes it, 1 = straight into the FE body (sa2v_lst_setsh, sa2v_lstfa.inc: cdw_fe_call's
 * conditions, else the thunk), 2 = check: the thunk call is made and what it leaves is compared with what the direct call reproduces (EAX = 0, EDX = the
 * method address, ECX / ESI / EDI as set for the call, EBX / EBP untouched, ESP + 12, the front end's bound shader = this object; "eligible" counts the calls
 * the direct route would have taken). The three guest stack words (return address, device, id) below ESP are dead and not written by the direct route. */
int sa2v_lst_dev;
int sa2v_lst_setsh(void *state, void *memory, uint32_t dev, uint32_t m, int ps, uint32_t addr, uint32_t ret, int mode) __attribute__((weak));
uint32_t sa2v_lst_n[24];
enum { LSN_CALLS, LSN_LEAN, LSN_NOSEL, LSN_SAME, LSN_SETVS, LSN_SETPS, LSN_LOST, LSN_D_REBUILD, LSN_D_VTBL, LSN_D_ESP, LSN_VOK, LSN_VBAD, LSN_VFIELDS, LSN_VSKIP, LSN_DIRECT, LSN_THUNK, LSN_DOK, LSN_DBAD, LSN_DFIELDS, LSN_DELIG, LSN_DNOCHK };
typedef struct { uint32_t w79c, v79c, eax, edx, edx_dev, esp, c0w, c0, c1w, c1; } lst_res;
static void *od_old(void *state, uint32_t pc, void *memory);
/* one stage (ps = 0 vertex / 1 pixel shader) of 0x867040; returns 1 = it made (or, predicting, would make) the device call */
static inline __attribute__((always_inline)) int lst_stage(u8 *s, u8 *g, const int live, const int ps, const uint32_t w, const uint32_t ca_base, const uint32_t obj, const uint32_t esp0, lst_res *R, int *did_thunk) {
    if (!obj) { R->eax = 0u; return 0; }
    const uint32_t ca = ca_base + (ps ? 4u : 0u), cur = rd32(g + ca), id = rd32(g + obj + 0x0Cu);
    int same = cur != 0u && id == rd32(g + cur + 0x0Cu);
    if (__builtin_expect(sa2v_lst_mut == 2, 0) && ps) same = 1;   /* mutant: a needed pixel-shader set dropped */
    if (same) { R->eax = cur; return 0; }
    if (live) {
        const uint32_t dev = rd32(g + w + 0x38u), m = rd32(g + rd32(g + dev) + (ps ? 0x1ACu : 0x170u)), sp = esp0 - 64u;
        const int dm = sa2v_lst_dev;
        if (dm == 1 && sa2v_lst_setsh && (__builtin_expect(sa2v_lst_mut == 3, 0) && ps ? 1 : sa2v_lst_setsh(s, g, dev, m, ps, id, ps ? 0x0086710Eu : 0x0086719Eu, 1))) {
            if (ps) wr32(s + N_EDX, m);          /* what the thunk leaves in EDX (the guest's `mov edx, [eax + 1ACh]`); every other register is rewritten by lst_run */
            sa2v_lst_n[LSN_DIRECT]++;            /* (mutant 3: a pixel-shader set claimed and not made) */
        } else {
            const uint32_t esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI), ecx0 = rd32(s + N_ECX);
            *did_thunk = 1;
            wr32(g + sp, ps ? 0x0086710Eu : 0x0086719Eu); wr32(g + sp + 4u, dev); wr32(g + sp + 8u, id);
            wr32(s + N_EAX, dev); wr32(s + N_ECX, id); wr32(s + N_EDX, m); wr32(s + N_ESI, w); wr32(s + N_EDI, obj); wr32(s + N_ESP, sp);
            if (__builtin_expect(dm == 2, 0)) {
                const uint32_t ebx0 = rd32(s + N_EBX), ebp0 = rd32(s + N_EBP);
                const int el = sa2v_lst_setsh ? sa2v_lst_setsh(s, g, dev, m, ps, id, 0, 2) : 0;
                SA2V_PD_CALL(s, m, g);
                unsigned bad = 0;
                if (rd32(s + N_EAX) != 0u) bad |= 1u;
                if (rd32(s + N_EDX) != m) bad |= 2u;
                if (rd32(s + N_ECX) != id || rd32(s + N_ESI) != w || rd32(s + N_EDI) != obj) bad |= 4u;
                if (rd32(s + N_EBX) != ebx0 || rd32(s + N_EBP) != ebp0) bad |= 8u;
                if (rd32(s + N_ESP) != sp + 12u) bad |= 0x10u;
                const int is = sa2v_lst_setsh ? sa2v_lst_setsh(s, g, dev, m, ps, id, 0, 3) : -1;
                if (is == 0) bad |= 0x20u;
                if (is < 0) sa2v_lst_n[LSN_DNOCHK]++;
                sa2v_lst_n[bad ? LSN_DBAD : LSN_DOK]++; sa2v_lst_n[LSN_DFIELDS] |= bad; sa2v_lst_n[LSN_DELIG] += (uint32_t)(el == 1);
            } else SA2V_PD_CALL(s, m, g);
            wr32(s + N_ECX, ecx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0);
            MARK(0x41B1F0u);
            sa2v_lst_n[LSN_THUNK]++;
            if (__builtin_expect(rd32(s + N_ESP) != esp0 - 52u, 0)) sa2v_lst_n[LSN_D_ESP]++;
        }
        const uint32_t c2 = *did_thunk ? rd32(g + w + 0x5Cu) : ca_base;
        wr32(g + c2 + (ps ? 4u : 0u), obj); R->eax = c2;
        sa2v_lst_n[ps ? LSN_SETPS : LSN_SETVS]++;
    } else {
        R->eax = ca_base;
        if (ps) { R->c1w = 1; R->c1 = obj; } else { R->c0w = 1; R->c0 = obj; }
    }
    return 1;
}
/* returns 0 = declined (nothing written, nothing called), 1 = done / predicted */
static uint32_t s_lst_ok_vt;
static struct { uint32_t rs, w, ca_base, vs, po; } s_lst_sc[13];
static inline __attribute__((always_inline)) int lst_run(u8 *s, u8 *g, const int live, lst_res *R) {
    const uint32_t esp0 = rd32(s + N_ESP), eax0 = rd32(s + N_EAX);
    const int ov = g[0x01A55709u] != 0;
    const uint32_t mode = ov ? rd32(g + 0x01A5579Cu) : eax0;
    uint32_t slot;
    R->w79c = !ov; R->v79c = mode; R->esp = esp0 + 4u; R->edx_dev = 0; R->c0w = R->c1w = 0; R->edx = rd32(s + N_EDX); R->eax = mode;
    if (mode == 0u) slot = 0u;
    else if (mode == 1u) {
        const uint32_t k = rd32(g + 0x01AF1960u);
        if (k > 7u) { R->eax = k; goto nosel; }
        slot = k + 1u;
        if (__builtin_expect(sa2v_lst_mut == 1, 0)) slot ^= 1u;   /* mutant: the neighbouring shader pair */
    } else if (mode <= 5u) slot = mode + 7u;
    else goto nosel;
    {
        const uint32_t rs = rd32(g + 0x01A557BCu), w = rd32(g + 0x01A55764u), vt = rd32(g + w);
        if (__builtin_expect(g[rs + 0x644u] != 0, 0)) { memset(s_lst_sc, 0, sizeof s_lst_sc); sa2v_lst_n[LSN_D_REBUILD] += (uint32_t)live; return 0; }
        if (__builtin_expect(vt != s_lst_ok_vt, 0)) {
            if (rd32(g + vt + 0xCCu) != 0x00867040u || rd32(g + vt + 0xB0u) != 0x00867160u || rd32(g + vt + 0xBCu) != 0x008670D0u ||
                rd32(g + vt + 0xA8u) != 0x0085F880u) { sa2v_lst_n[LSN_D_VTBL] += (uint32_t)live; return 0; }
            s_lst_ok_vt = vt;
        }
        /* Wave 17: 13-slot same-shader-pair fast path (skips e/vs/po/id pointer chasing when bound objects already match slot) */
        if (__builtin_expect(live && !sa2v_lst_mut && (int32_t)rd32(g + w + 4u) <= 0, 1)) {
            const uint32_t ca_base = rd32(g + w + 0x5Cu);
            if (s_lst_sc[slot].rs == rs && s_lst_sc[slot].w == w && s_lst_sc[slot].ca_base == ca_base &&
                s_lst_sc[slot].vs != 0u && s_lst_sc[slot].po != 0u) {
                const uint32_t cur_v = rd32(g + ca_base), cur_p = rd32(g + ca_base + 4u);
                if (cur_v == s_lst_sc[slot].vs && cur_p == s_lst_sc[slot].po) {
                    if (!ov) wr32(g + 0x01A5579Cu, mode);
                    wr32(s + N_EAX, cur_p); wr32(s + N_EDX, 0x0085F880u);
                    sa2v_lst_n[LSN_SAME]++;
                    wr32(s + N_ESP, esp0 + 4u);
                    return 1;
                }
            }
        }
        const uint32_t e = rd32(g + rs + 4u * slot + 0x648u), vs = rd32(g + e + 0xECu), po = rd32(g + e + 0xF4u);
        if (live && !ov) wr32(g + 0x01A5579Cu, mode);
        int dv = 0, dp = 0, did_thunk = 0;
        if (__builtin_expect((int32_t)rd32(g + w + 4u) > 0, 0)) {
            R->eax = 1u; sa2v_lst_n[LSN_LOST] += 2u * (uint32_t)live;
        } else {
            const uint32_t ca_base = rd32(g + w + 0x5Cu);
            dv = lst_stage(s, g, live, 0, w, ca_base, vs, esp0, R, &did_thunk);
            dp = lst_stage(s, g, live, 1, w, did_thunk ? rd32(g + w + 0x5Cu) : ca_base, po, esp0, R, &did_thunk);
            if (live && !sa2v_lst_mut && !did_thunk && vs && po) {
                s_lst_sc[slot].rs = rs; s_lst_sc[slot].w = w; s_lst_sc[slot].ca_base = ca_base;
                s_lst_sc[slot].vs = vs; s_lst_sc[slot].po = po;
            }
        }
        R->edx = 0x0085F880u; R->edx_dev = (uint32_t)dp;
        if (live) {
            wr32(s + N_EAX, R->eax); if (!dp) wr32(s + N_EDX, R->edx);
            if (!(dv | dp)) sa2v_lst_n[LSN_SAME]++;
            wr32(s + N_ESP, esp0 + 4u);
        }
        return 1;
    }
nosel:
    if (live) { if (!ov) wr32(g + 0x01A5579Cu, mode); wr32(s + N_EAX, R->eax); wr32(s + N_ESP, esp0 + 4u); sa2v_lst_n[LSN_NOSEL]++; }
    return 1;
}
static __attribute__((noinline)) void *lst_verify(u8 *s, uint32_t pc, u8 *g) {
    lst_res R; const unsigned F[] = {N_ECX, N_EBX, N_EBP, N_ESI, N_EDI};
    uint32_t pre[5]; for (unsigned i = 0; i < 5; i++) pre[i] = rd32(s + F[i]);
    const uint32_t w = rd32(g + 0x01A55764u);
    if (!lst_run(s, g, 0, &R)) { sa2v_lst_n[LSN_VSKIP]++; return od_old(s, pc, g); }
    const uint32_t c = rd32(g + w + 0x5Cu), p0 = R.c0w ? R.c0 : rd32(g + c), p1 = R.c1w ? R.c1 : rd32(g + c + 4u);
    const uint32_t p79 = R.w79c ? R.v79c : rd32(g + 0x01A5579Cu);
    od_old(s, pc, g);
    unsigned bad = 0;
    if (rd32(s + N_EAX) != R.eax) bad |= 1u;
    if (!R.edx_dev && rd32(s + N_EDX) != R.edx) bad |= 2u;
    if (rd32(s + N_ESP) != R.esp) bad |= 4u;
    for (unsigned i = 0; i < 5; i++) if (rd32(s + F[i]) != pre[i]) bad |= 8u << i;
    if (rd32(g + 0x01A5579Cu) != p79) bad |= 0x100u;
    if (rd32(g + c) != p0) bad |= 0x200u;
    if (rd32(g + c + 4u) != p1) bad |= 0x400u;
    sa2v_lst_n[bad ? LSN_VBAD : LSN_VOK]++; sa2v_lst_n[LSN_VFIELDS] |= bad;
#if !defined(__arm__)
    static int shown; if (bad && shown++ < 5) { printf("LSTSEL VERIFY FAIL fields 0x%x eax %08x/%08x edx %08x/%08x\n", bad, rd32(s + N_EAX), R.eax, rd32(s + N_EDX), R.edx); fflush(stdout); }
#endif
    return g;
}
int sa2v_lst_line(char *b, int n) {
    const uint32_t *c = sa2v_lst_n;
    extern uint64_t lst_t_sum_, lst_t_cnt_, lst_t_cal_;
    const double per = lst_t_cnt_ ? (double)lst_t_sum_ / (double)lst_t_cnt_ - (double)lst_t_cal_ : 0.0;
    return snprintf(b, (size_t)n, "LSTSEL mode %d (obj_draw %d): calls %u lean %u (no select %u, both cached %u, VS sets %u, PS sets %u, lost %u) declined: rebuild %u vtbl %u; "
                    "device ESP surprises %u | verify ok %u BAD %u fields 0x%x not compared %u | timed (nl_time) %llu calls, %.0f ns per call (timer pair %llu ns removed), total %.1f ms",
                    sa2v_lst_sel, sa2v_obj_draw, c[LSN_CALLS], c[LSN_LEAN], c[LSN_NOSEL], c[LSN_SAME],
                    c[LSN_SETVS], c[LSN_SETPS], c[LSN_LOST], c[LSN_D_REBUILD], c[LSN_D_VTBL], c[LSN_D_ESP], c[LSN_VOK], c[LSN_VBAD], c[LSN_VFIELDS], c[LSN_VSKIP],
                    (unsigned long long)lst_t_cnt_, per, (unsigned long long)lst_t_cal_, per * (double)lst_t_cnt_ / 1e6);
}
int sa2v_lst_dev_line(char *b, int n) {
    const uint32_t *c = sa2v_lst_n;
    return snprintf(b, (size_t)n, "LSTDEV mode %d (lst_sel %d): device calls direct %u thunk %u | check ok %u BAD %u fields 0x%x, eligible for direct %u, shader not checkable %u",
                    sa2v_lst_dev, sa2v_lst_sel, c[LSN_DIRECT], c[LSN_THUNK], c[LSN_DOK], c[LSN_DBAD], c[LSN_DFIELDS], c[LSN_DELIG], c[LSN_DNOCHK]);
}
#if !defined(__arm__)
__attribute__((constructor)) static void lst_env(void) { const char *e = getenv("SA2V_LST_SEL"); if (e) sa2v_lst_sel = atoi(e); e = getenv("SA2V_LST_MUT"); if (e) sa2v_lst_mut = atoi(e); e = getenv("SA2V_LST_DEV"); if (e) sa2v_lst_dev = atoi(e); }
static void lst_sink(const char *l) { printf("%s\n", l); }
void sa2v_ln3_report(void (*)(const char *)) __attribute__((weak));
int sa2v_lfa_line(char *, int, int) __attribute__((weak));
__attribute__((destructor)) static void lst_exit(void) { char b[900]; sa2v_lst_line(b, sizeof b); printf("%s\n", b); sa2v_lst_dev_line(b, sizeof b); printf("%s\n", b); if (sa2v_lfa_line) { sa2v_lfa_line(b, sizeof b, 0); printf("%s\n", b); sa2v_lfa_line(b, sizeof b, 1); printf("%s\n", b); } if (sa2v_ln3_report) sa2v_ln3_report(lst_sink); fflush(stdout); }
#endif

/* the game's entry 0x41B1F0 (called from sa2v_partnat.c's sub_41b1f0 wrapper) */
static inline __attribute__((always_inline)) void *lst_entry(void *state, uint32_t pc, void *memory);
/* nl_time > 0 (the land timer key): every call of the chain is timed, whichever path runs (LSTSEL line: calls, ns per call with the
 * calibrated timer pair removed); the Vita sizing of lst_sel and its result in one pair of runs (lst_sel 0 / 1) */
extern int sa2v_nl_time; uint64_t sa2v_nlt_now(void);
uint64_t lst_t_sum_, lst_t_cnt_, lst_t_cal_;
void *sa2v_od_41b1f0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_nl_time > 0, 0)) {
        if (!lst_t_cnt_) { uint64_t c = 0; for (int i = 0; i < 64; i++) { const uint64_t a = sa2v_nlt_now(); c += sa2v_nlt_now() - a; } lst_t_cal_ = c / 64u; }
        const uint64_t t0 = sa2v_nlt_now();
        void *r = lst_entry(state, pc, memory);
        lst_t_sum_ += sa2v_nlt_now() - t0; lst_t_cnt_++;
        return r;
    }
    return lst_entry(state, pc, memory);
}
static inline __attribute__((always_inline)) void *lst_entry(void *state, uint32_t pc, void *memory) {
    const int l_ = sa2v_lst_sel;
#if !defined(__arm__)
    { static uint32_t hn; if ((++hn & 0xFFFFu) == 0u) lst_exit(); }   /* host: the harness leaves through _exit; LSTSEL + LN3 / LN3FC lines */
#endif
    if (__builtin_expect(l_ != 0, 0)) {
        sa2v_lst_n[LSN_CALLS]++;
        if (l_ == 2) return lst_verify((u8 *)state, pc, (u8 *)memory);
        lst_res R;
        MARK(0x41B1F0u);
        if (__builtin_expect(lst_run((u8 *)state, (u8 *)memory, 1, &R), 1)) { sa2v_lst_n[LSN_LEAN]++; return memory; }
    }
    return od_old(state, pc, memory);
}
static void *od_old(void *state, uint32_t pc, void *memory) {
    const int m_ = sa2v_obj_draw;
    if (!m_) return tsx_41b1f0(state, pc, memory);   /* key off: one load, a test, a tail branch */
    OD_COUNT();
    if (m_ & 2) return od_verify((u8 *)state, pc, (u8 *)memory);
    return nh_41b1f0(state, pc, memory);
}

/* ==== generated by tools/objdraw/gen.sh (do not edit below; regenerate) ==== */

/* guest 0x41B1F0 (x86c) */
static inline __attribute__((always_inline)) void body_41b1f0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_41b1f0: COVX(0x41b1f0);
        /* 41b1f0 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 41b1f1 cmp byte ptr [0x1a55709], 0x0 */
        const uint32_t t1 = (uint32_t)g[(uint32_t)(0x1a55709u)];
        const uint32_t t2 = 0x0u;
        /* 41b1f8 jne 0x41b201 */
        if ((uint8_t)t1 != (uint8_t)t2) {
        fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
        goto L_41b201;
        }
        fl_z = (uint8_t)t1 == (uint8_t)t2; fl_s = ((int8_t)(uint8_t)(t1 - t2) < 0);
        goto L_41b1fa;
        L_41b201: COVX(0x41b201);
        /* 41b201 mov eax, dword ptr [0x1a5579c] */
        eax = rd32(g + (uint32_t)(0x1a5579cu));
        goto L_41b206;
        L_41b1fa: COVX(0x41b1fa);
        /* 41b1fa mov dword ptr [0x1a5579c], eax */
        wr32(g + (uint32_t)(0x1a5579cu), eax);
        /* 41b1ff jmp 0x41b206 */
        goto L_41b206;
        L_41b206: COVX(0x41b206);
        /* 41b206 test eax, eax */
        const uint32_t t3 = (eax & eax);
        /* 41b208 jne 0x41b212 */
        if (t3 != 0) {
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_41b212;
        }
        fl_z = t3 == 0; fl_s = ((int32_t)t3 < 0);
        goto L_41b20a;
        L_41b212: COVX(0x41b212);
        /* 41b212 cmp eax, 0x1 */
        const uint32_t t4 = eax;
        const uint32_t t5 = 0x1u;
        /* 41b215 jne 0x41b274 */
        if (t4 != t5) {
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_41b274;
        }
        fl_z = (uint32_t)t4 == (uint32_t)t5; fl_s = ((int32_t)(uint32_t)(t4 - t5) < 0);
        goto L_41b217;
        L_41b20a: COVX(0x41b20a);
        /* 41b20a push eax */
        const uint32_t t6 = eax;
        esp -= 4; wr32(gp(g, esp), t6);
        /* 41b20b call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b210u, 0, 0);
        /* 41b210 pop ecx */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        ecx = t7;
        /* 41b211 ret  */
        esp += 4;
        goto out;
        L_41b274: COVX(0x41b274);
        /* 41b274 cmp eax, 0x2 */
        const uint32_t t8 = eax;
        const uint32_t t9 = 0x2u;
        /* 41b277 jne 0x41b282 */
        if (t8 != t9) {
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_41b282;
        }
        fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
        goto L_41b279;
        L_41b217: COVX(0x41b217);
        /* 41b217 mov eax, dword ptr [0x1af1960] */
        eax = rd32(g + (uint32_t)(0x1af1960u));
        /* 41b21c cmp eax, 0x7 */
        const uint32_t t10 = eax;
        const uint32_t t11 = 0x7u;
        /* 41b21f ja 0x41b2aa */
        if (t10 > t11) {
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41b2aa;
        }
        fl_z = (uint32_t)t10 == (uint32_t)t11; fl_s = ((int32_t)(uint32_t)(t10 - t11) < 0);
        goto L_41b225;
        L_41b282: COVX(0x41b282);
        /* 41b282 cmp eax, 0x3 */
        const uint32_t t12 = eax;
        const uint32_t t13 = 0x3u;
        /* 41b285 jne 0x41b290 */
        if (t12 != t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_41b290;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_41b287;
        L_41b279: COVX(0x41b279);
        /* 41b279 push 0x9 */
        const uint32_t t14 = 0x9u;
        esp -= 4; wr32(gp(g, esp), t14);
        /* 41b27b call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b280u, 0, 0);
        /* 41b280 pop ecx */
        const uint32_t t15 = rd32(gp(g, esp));
        esp += 4;
        ecx = t15;
        /* 41b281 ret  */
        esp += 4;
        goto out;
        L_41b2aa: COVX(0x41b2aa);
        /* 41b2aa pop ecx */
        const uint32_t t16 = rd32(gp(g, esp));
        esp += 4;
        ecx = t16;
        /* 41b2ab ret  */
        esp += 4;
        goto out;
        L_41b225: COVX(0x41b225);
        /* 41b225 jmp dword ptr [4*eax + 0x41b2ac] */
        switch (eax) {
        case 0u:
        goto L_41b22c;
        case 1u:
        goto L_41b235;
        case 2u:
        goto L_41b23e;
        case 3u:
        goto L_41b247;
        case 4u:
        goto L_41b250;
        case 5u:
        goto L_41b259;
        case 6u:
        goto L_41b262;
        case 7u:
        goto L_41b26b;
        default: __builtin_unreachable();
        }
        L_41b290: COVX(0x41b290);
        /* 41b290 cmp eax, 0x4 */
        const uint32_t t17 = eax;
        const uint32_t t18 = 0x4u;
        /* 41b293 jne 0x41b29e */
        if (t17 != t18) {
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_41b29e;
        }
        fl_z = (uint32_t)t17 == (uint32_t)t18; fl_s = ((int32_t)(uint32_t)(t17 - t18) < 0);
        goto L_41b295;
        L_41b287: COVX(0x41b287);
        /* 41b287 push 0xa */
        const uint32_t t19 = 0xau;
        esp -= 4; wr32(gp(g, esp), t19);
        /* 41b289 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b28eu, 0, 0);
        /* 41b28e pop ecx */
        const uint32_t t20 = rd32(gp(g, esp));
        esp += 4;
        ecx = t20;
        /* 41b28f ret  */
        esp += 4;
        goto out;
        L_41b22c: COVX(0x41b22c);
        /* 41b22c push 0x1 */
        const uint32_t t21 = 0x1u;
        esp -= 4; wr32(gp(g, esp), t21);
        /* 41b22e call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b233u, 0, 0);
        /* 41b233 pop ecx */
        const uint32_t t22 = rd32(gp(g, esp));
        esp += 4;
        ecx = t22;
        /* 41b234 ret  */
        esp += 4;
        goto out;
        L_41b235: COVX(0x41b235);
        /* 41b235 push 0x2 */
        const uint32_t t23 = 0x2u;
        esp -= 4; wr32(gp(g, esp), t23);
        /* 41b237 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b23cu, 0, 0);
        /* 41b23c pop ecx */
        const uint32_t t24 = rd32(gp(g, esp));
        esp += 4;
        ecx = t24;
        /* 41b23d ret  */
        esp += 4;
        goto out;
        L_41b23e: COVX(0x41b23e);
        /* 41b23e push 0x3 */
        const uint32_t t25 = 0x3u;
        esp -= 4; wr32(gp(g, esp), t25);
        /* 41b240 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b245u, 0, 0);
        /* 41b245 pop ecx */
        const uint32_t t26 = rd32(gp(g, esp));
        esp += 4;
        ecx = t26;
        /* 41b246 ret  */
        esp += 4;
        goto out;
        L_41b247: COVX(0x41b247);
        /* 41b247 push 0x4 */
        const uint32_t t27 = 0x4u;
        esp -= 4; wr32(gp(g, esp), t27);
        /* 41b249 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b24eu, 0, 0);
        /* 41b24e pop ecx */
        const uint32_t t28 = rd32(gp(g, esp));
        esp += 4;
        ecx = t28;
        /* 41b24f ret  */
        esp += 4;
        goto out;
        L_41b250: COVX(0x41b250);
        /* 41b250 push 0x5 */
        const uint32_t t29 = 0x5u;
        esp -= 4; wr32(gp(g, esp), t29);
        /* 41b252 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b257u, 0, 0);
        /* 41b257 pop ecx */
        const uint32_t t30 = rd32(gp(g, esp));
        esp += 4;
        ecx = t30;
        /* 41b258 ret  */
        esp += 4;
        goto out;
        L_41b259: COVX(0x41b259);
        /* 41b259 push 0x6 */
        const uint32_t t31 = 0x6u;
        esp -= 4; wr32(gp(g, esp), t31);
        /* 41b25b call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b260u, 0, 0);
        /* 41b260 pop ecx */
        const uint32_t t32 = rd32(gp(g, esp));
        esp += 4;
        ecx = t32;
        /* 41b261 ret  */
        esp += 4;
        goto out;
        L_41b262: COVX(0x41b262);
        /* 41b262 push 0x7 */
        const uint32_t t33 = 0x7u;
        esp -= 4; wr32(gp(g, esp), t33);
        /* 41b264 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b269u, 0, 0);
        /* 41b269 pop ecx */
        const uint32_t t34 = rd32(gp(g, esp));
        esp += 4;
        ecx = t34;
        /* 41b26a ret  */
        esp += 4;
        goto out;
        L_41b26b: COVX(0x41b26b);
        /* 41b26b push 0x8 */
        const uint32_t t35 = 0x8u;
        esp -= 4; wr32(gp(g, esp), t35);
        /* 41b26d call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b272u, 0, 0);
        /* 41b272 pop ecx */
        const uint32_t t36 = rd32(gp(g, esp));
        esp += 4;
        ecx = t36;
        /* 41b273 ret  */
        esp += 4;
        goto out;
        L_41b29e: COVX(0x41b29e);
        /* 41b29e cmp eax, 0x5 */
        const uint32_t t37 = eax;
        const uint32_t t38 = 0x5u;
        /* 41b2a1 jne 0x41b2aa */
        if (t37 != t38) {
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_41b2aa;
        }
        fl_z = (uint32_t)t37 == (uint32_t)t38; fl_s = ((int32_t)(uint32_t)(t37 - t38) < 0);
        goto L_41b2a3;
        L_41b295: COVX(0x41b295);
        /* 41b295 push 0xb */
        const uint32_t t39 = 0xbu;
        esp -= 4; wr32(gp(g, esp), t39);
        /* 41b297 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b29cu, 0, 0);
        /* 41b29c pop ecx */
        const uint32_t t40 = rd32(gp(g, esp));
        esp += 4;
        ecx = t40;
        /* 41b29d ret  */
        esp += 4;
        goto out;
        L_41b2a3: COVX(0x41b2a3);
        /* 41b2a3 push 0xc */
        const uint32_t t41 = 0xcu;
        esp -= 4; wr32(gp(g, esp), t41);
        /* 41b2a5 call 0x424050 */
        CALL(nh_424050, 0x424050u, 0x41b2aau, 0, 0);
        goto L_41b2aa;
    
out:
    X86C_EPILOGUE
}
static void *nh_41b1f0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x41B1F0U; MARK(SELF);
    body_41b1f0(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    return memory;
}
/* guest 0x424050 (x86c) */
static inline __attribute__((always_inline)) void body_424050(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_424050: COVX(0x424050);
        /* 424050 push ecx */
        const uint32_t t0 = ecx;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 424051 push esi */
        const uint32_t t1 = esi;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 424052 mov esi, dword ptr [0x1a557bc] */
        esi = rd32(g + (uint32_t)(0x1a557bcu));
        /* 424058 cmp byte ptr [esi + 0x644], 0x0 */
        const uint32_t t2 = (uint32_t)g[(uint32_t)(esi + 0x644u)];
        const uint32_t t3 = 0x0u;
        /* 42405f je 0x42406f */
        if ((uint8_t)t2 == (uint8_t)t3) {
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_42406f;
        }
        fl_z = (uint8_t)t2 == (uint8_t)t3; fl_s = ((int8_t)(uint8_t)(t2 - t3) < 0);
        goto L_424061;
        L_42406f: COVX(0x42406f);
        /* 42406f mov eax, dword ptr [esp + 0xc] */
        eax = rd32((gp(g, esp) + 0xc));
        /* 424073 mov esi, dword ptr [esi + 4*eax + 0x648] */
        esi = rd32(g + (uint32_t)(esi + 4*eax + 0x648u));
        /* 42407a mov eax, dword ptr [esi + 0xf4] */
        eax = rd32((gp(g, esi) + 0xf4));
        /* 424080 mov ecx, dword ptr [0x1a55764] */
        ecx = rd32(g + (uint32_t)(0x1a55764u));
        /* 424086 mov edx, dword ptr [ecx] */
        edx = rd32(gp(g, ecx));
        /* 424088 mov edx, dword ptr [edx + 0xcc] */
        edx = rd32((gp(g, edx) + 0xcc));
        /* 42408e push eax */
        const uint32_t t4 = eax;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 42408f mov eax, dword ptr [esi + 0xec] */
        eax = rd32((gp(g, esi) + 0xec));
        /* 424095 push eax */
        const uint32_t t5 = eax;
        esp -= 4; wr32(gp(g, esp), t5);
        /* 424096 call edx */
        const uint32_t t6 = edx;
        CALLI(t6, 0x424098u, 0, 0);
        /* 424098 pop esi */
        const uint32_t t7 = rd32(gp(g, esp));
        esp += 4;
        esi = t7;
        /* 424099 pop ecx */
        const uint32_t t8 = rd32(gp(g, esp));
        esp += 4;
        ecx = t8;
        /* 42409a ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_424061: COVX(0x424061);
        /* 424061 mov ecx, esi */
        ecx = esi;
        /* 424063 call 0x4248b0 */
        CALL(sub_4248b0, 0x4248b0u, 0x424068u, 0, 0);
        /* 424068 mov byte ptr [esi + 0x644], 0x0 */
        g[(uint32_t)(esi + 0x644u)] = (u8)(0x0u);
        goto L_42406f;
    
out:
    X86C_EPILOGUE
}
static void *nh_424050(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x424050U; MARK(SELF);
    body_424050(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    return memory;
}
/* guest 0x867040 (x86c) */
static inline __attribute__((always_inline)) void body_867040(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_867040: COVX(0x867040);
        /* 867040 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 867041 mov esi, ecx */
        esi = ecx;
        /* 867043 mov ecx, dword ptr [esp + 0x8] */
        ecx = rd32((gp(g, esp) + 0x8));
        /* 867047 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 867049 mov edx, dword ptr [eax + 0xb0] */
        edx = rd32((gp(g, eax) + 0xb0));
        /* 86704f push ecx */
        const uint32_t t1 = ecx;
        esp -= 4; wr32(gp(g, esp), t1);
        /* 867050 mov ecx, esi */
        ecx = esi;
        /* 867052 call edx */
        const uint32_t t2 = edx;
        CALLI(t2, 0x867054u, 0, 0);
        /* 867054 mov ecx, dword ptr [esp + 0xc] */
        ecx = rd32((gp(g, esp) + 0xc));
        /* 867058 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 86705a mov edx, dword ptr [eax + 0xbc] */
        edx = rd32((gp(g, eax) + 0xbc));
        /* 867060 push ecx */
        const uint32_t t3 = ecx;
        esp -= 4; wr32(gp(g, esp), t3);
        /* 867061 mov ecx, esi */
        ecx = esi;
        /* 867063 call edx */
        const uint32_t t4 = edx;
        CALLI(t4, 0x867065u, 0, 0);
        /* 867065 pop esi */
        const uint32_t t5 = rd32(gp(g, esp));
        esp += 4;
        esi = t5;
        /* 867066 ret 0x8 */
        esp += 4 + 0x8;
        goto out;
    
out:
    X86C_EPILOGUE
}
static void *nh_867040(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x867040U; MARK(SELF);
    body_867040(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    return memory;
}
/* guest 0x867160 (x86c) */
static inline __attribute__((always_inline)) void body_867160(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_867160: COVX(0x867160);
        /* 867160 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 867161 mov esi, ecx */
        esi = ecx;
        /* 867163 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 867165 mov edx, dword ptr [eax + 0xa8] */
        edx = rd32((gp(g, eax) + 0xa8));
        /* 86716b call edx */
        const uint32_t t1 = edx;
        CALLI(t1, 0x86716du, 0, 0);
        /* 86716d test al, al */
        const uint32_t t2 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
        /* 86716f jne 0x8671a4 */
        if (t2 != 0) {
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_8671a4;
        }
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_867171;
        L_8671a4: COVX(0x8671a4);
        /* 8671a4 pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 8671a5 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_867171: COVX(0x867171);
        /* 867171 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 867172 mov edi, dword ptr [esp + 0xc] */
        edi = rd32((gp(g, esp) + 0xc));
        /* 867176 test edi, edi */
        const uint32_t t5 = (edi & edi);
        /* 867178 je 0x8671a3 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_8671a3;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_86717a;
        L_8671a3: COVX(0x8671a3);
        /* 8671a3 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        goto L_8671a4;
        L_86717a: COVX(0x86717a);
        /* 86717a mov eax, dword ptr [esi + 0x5c] */
        eax = rd32((gp(g, esi) + 0x5c));
        /* 86717d cmp dword ptr [eax], 0x0 */
        const uint32_t t7 = rd32(gp(g, eax));
        const uint32_t t8 = 0x0u;
        /* 867180 je 0x86718c */
        if (t7 == t8) {
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_86718c;
        }
        fl_z = (uint32_t)t7 == (uint32_t)t8; fl_s = ((int32_t)(uint32_t)(t7 - t8) < 0);
        goto L_867182;
        L_86718c: COVX(0x86718c);
        /* 86718c mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 86718f mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 867192 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 867194 mov edx, dword ptr [edx + 0x170] */
        edx = rd32((gp(g, edx) + 0x170));
        /* 86719a push ecx */
        const uint32_t t9 = ecx;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 86719b push eax */
        const uint32_t t10 = eax;
        esp -= 4; wr32(gp(g, esp), t10);
        /* 86719c call edx */
        const uint32_t t11 = edx;
        CALLI(t11, 0x86719eu, 0, 0);
        /* 86719e mov eax, dword ptr [esi + 0x5c] */
        eax = rd32((gp(g, esi) + 0x5c));
        /* 8671a1 mov dword ptr [eax], edi */
        wr32(gp(g, eax), edi);
        goto L_8671a3;
        L_867182: COVX(0x867182);
        /* 867182 mov eax, dword ptr [eax] */
        eax = rd32(gp(g, eax));
        /* 867184 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 867187 cmp ecx, dword ptr [eax + 0xc] */
        const uint32_t t12 = ecx;
        const uint32_t t13 = rd32((gp(g, eax) + 0xc));
        /* 86718a je 0x8671a3 */
        if (t12 == t13) {
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_8671a3;
        }
        fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
        goto L_86718c;
    
out:
    X86C_EPILOGUE
}
static void *nh_867160(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x867160U; MARK(SELF);
    body_867160(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    return memory;
}
/* guest 0x8670D0 (x86c) */
static inline __attribute__((always_inline)) void body_8670d0(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
        L_8670d0: COVX(0x8670d0);
        /* 8670d0 push esi */
        const uint32_t t0 = esi;
        esp -= 4; wr32(gp(g, esp), t0);
        /* 8670d1 mov esi, ecx */
        esi = ecx;
        /* 8670d3 mov eax, dword ptr [esi] */
        eax = rd32(gp(g, esi));
        /* 8670d5 mov edx, dword ptr [eax + 0xa8] */
        edx = rd32((gp(g, eax) + 0xa8));
        /* 8670db call edx */
        const uint32_t t1 = edx;
        CALLI(t1, 0x8670ddu, 0, 0);
        /* 8670dd test al, al */
        const uint32_t t2 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
        /* 8670df jne 0x867115 */
        if (t2 != 0) {
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_867115;
        }
        fl_z = t2 == 0; fl_s = ((int8_t)t2 < 0);
        goto L_8670e1;
        L_867115: COVX(0x867115);
        /* 867115 pop esi */
        const uint32_t t3 = rd32(gp(g, esp));
        esp += 4;
        esi = t3;
        /* 867116 ret 0x4 */
        esp += 4 + 0x4;
        goto out;
        L_8670e1: COVX(0x8670e1);
        /* 8670e1 push edi */
        const uint32_t t4 = edi;
        esp -= 4; wr32(gp(g, esp), t4);
        /* 8670e2 mov edi, dword ptr [esp + 0xc] */
        edi = rd32((gp(g, esp) + 0xc));
        /* 8670e6 test edi, edi */
        const uint32_t t5 = (edi & edi);
        /* 8670e8 je 0x867114 */
        if (t5 == 0) {
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_867114;
        }
        fl_z = t5 == 0; fl_s = ((int32_t)t5 < 0);
        goto L_8670ea;
        L_867114: COVX(0x867114);
        /* 867114 pop edi */
        const uint32_t t6 = rd32(gp(g, esp));
        esp += 4;
        edi = t6;
        goto L_867115;
        L_8670ea: COVX(0x8670ea);
        /* 8670ea mov eax, dword ptr [esi + 0x5c] */
        eax = rd32((gp(g, esi) + 0x5c));
        /* 8670ed mov eax, dword ptr [eax + 0x4] */
        eax = rd32((gp(g, eax) + 0x4));
        /* 8670f0 test eax, eax */
        const uint32_t t7 = (eax & eax);
        /* 8670f2 je 0x8670fc */
        if (t7 == 0) {
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_8670fc;
        }
        fl_z = t7 == 0; fl_s = ((int32_t)t7 < 0);
        goto L_8670f4;
        L_8670fc: COVX(0x8670fc);
        /* 8670fc mov eax, dword ptr [esi + 0x38] */
        eax = rd32((gp(g, esi) + 0x38));
        /* 8670ff mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 867102 mov edx, dword ptr [eax] */
        edx = rd32(gp(g, eax));
        /* 867104 mov edx, dword ptr [edx + 0x1ac] */
        edx = rd32((gp(g, edx) + 0x1ac));
        /* 86710a push ecx */
        const uint32_t t8 = ecx;
        esp -= 4; wr32(gp(g, esp), t8);
        /* 86710b push eax */
        const uint32_t t9 = eax;
        esp -= 4; wr32(gp(g, esp), t9);
        /* 86710c call edx */
        const uint32_t t10 = edx;
        CALLI(t10, 0x86710eu, 0, 0);
        /* 86710e mov eax, dword ptr [esi + 0x5c] */
        eax = rd32((gp(g, esi) + 0x5c));
        /* 867111 mov dword ptr [eax + 0x4], edi */
        wr32((gp(g, eax) + 0x4), edi);
        goto L_867114;
        L_8670f4: COVX(0x8670f4);
        /* 8670f4 mov ecx, dword ptr [edi + 0xc] */
        ecx = rd32((gp(g, edi) + 0xc));
        /* 8670f7 cmp ecx, dword ptr [eax + 0xc] */
        const uint32_t t11 = ecx;
        const uint32_t t12 = rd32((gp(g, eax) + 0xc));
        /* 8670fa je 0x867114 */
        if (t11 == t12) {
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_867114;
        }
        fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
        goto L_8670fc;
    
out:
    X86C_EPILOGUE
}
static void *nh_8670d0(void *state, uint32_t pc, void *memory) {
    (void)pc; u8 *s = (u8 *)state, *g = (u8 *)memory; const uint32_t SELF = 0x8670D0U; MARK(SELF);
    body_8670d0(s, g, SELF, 0);   /* no x87 code: one body for both precision settings */
    return memory;
}
