/* sa2v_objd.c: native object display ("objd", branch native-objdisp, 2026-11-23; docs/NATIVE_OBJDISP.md).
 *
 * What: the hottest per-object display callbacks of the template shape
 *     push the Ninja matrix (0x1A557FC stack) -> njTranslate(Data1 position) -> njRotateZ/X/Y (Data1 angles, each only when
 *     non-zero) -> texlist / flags -> ONE model draw call -> pop the matrix
 * run as plain C instead of the translated callback: no translated body (its x87 code), no register-file crossings into the
 * matrix leaves (they run as the proven direct C leaves of sa2v_leafdirect.h, on the guest's own stack frames), no _ftol guest
 * calls, no dispatcher entry. The model draw itself is the SAME guest function, called once with the registers, stack argument,
 * matrix stack, texlist and flags the translated callback would give it (drawer internals untouched).
 *
 * Covered (exact template, verified from the disassembly of the unpacked exe; the three emitter displays are byte-identical up to
 * their table constants and the draw call):
 *   0x6475A0  Dry Lagoon ambient emitter (sorted display, Delayed2)   [task+4Ch] == 0 path: 0x716520(scale = Data1.scale.x + 1.0)
 *   0x6458A0  Dry Lagoon ambient emitter (sorted display, Delayed2)   same, other tables
 *   0x640730  Dry Lagoon ambient emitter (display walk)               [task+4Ch] == 0 path: 0x6937E0(scale), EAX = table entry
 *   0x6E7340  common object (rings-type, DL / SH)                      texlist 0xB11D48, flags |= 2400h, 0x42E6C0(model 0xB11ECC)
 * Anything outside the proven path runs the translated callback unchanged (counted per reason): FPU control word other than PC24 +
 * round-to-nearest, matrix stack full, [task+4Ch] != 0 (the motion-draw path), |Data1.scale.z| not below 2^31 or NaN (the table
 * index), the SSE2 flag [0x1D19BA4] clear (the x87 _ftol path), a null Data1.
 *
 * Exactness: every write the callback makes before the draw is reproduced bit for bit (matrix copy, translate / rotate results with
 * the x87 PC24 rounding, the leaves' own stack frames and return addresses, texlist, flags, the stack argument), the draw is the guest
 * function with the guest's registers (EAX EBX ESI EDI EBP ESP; ECX / EDX as the SSE2 _ftol path leaves them), the pop as the guest.
 * Not reproduced (dead after the return, as in the other natives): the callback's own pushes / locals below ESP and _ftol's frame.
 * Proof: host difftest (tools/objdisp/diff.sh: per display pass draw hash + task state, objd 0 vs 1, poison of the dead stack,
 * mutants) and the verify mode below (host + Vita).
 *
 * Keys: run.cfg objd= (host env SA2V_OBJD), default 0 = off. 1 = natives. 2 = verify: the native runs DRY on the real input (all its
 * writes up to the draw, then the draw call's inputs are captured and every write is undone), then the translated callback runs
 * (authoritative) and the draw call's inputs are captured again at the draw function's entry (sa2v_drawwrap.c hook for 0x716520 /
 * 0x42E6C0, the --wrap of 0x6937E0) and compared: EAX EBX ESI EDI EBP ESP (+ ECX EDX), the stack argument, the matrix-stack pointer,
 * the 12 matrix words at the top, the texlist slot, the flags word. ab_live objd=0/1. OBJD line at shutdown. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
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
#  define N_CW  HOST_FPU_CW
#endif
#pragma STDC FP_CONTRACT OFF
#if defined(__clang__)
#pragma clang fp contract(off)
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
typedef float __attribute__((may_alias, aligned(1))) f32a;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
static inline __attribute__((always_inline)) double r24(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    return r24_wide(v);
}
#define LFD_COUNT(i) ((void)0)
#include "sa2v_native_trig.h"
#include "sa2v_leafdirect.h"

#define A_MSP     0x01A557FCu   /* Ninja matrix stack pointer (current matrix) */
#define A_MSLIM   0x02670588u   /* push limit */
#define A_MSBASE  0x0267053Cu   /* pop floor */
#define A_TEXH    0x02670544u   /* texlist holder: [[A_TEXH] + 20h] = current texlist */
#define A_FLAGS   0x025F02D8u   /* draw flags word */
#define A_SSE2    0x01D19BA4u   /* CRT: SSE2 available (_ftol 0x8287C0 takes cvttsd2si) */

int sa2v_objd;                  /* run.cfg objd= / host SA2V_OBJD: 0 off, 1 native, 2 verify */
#ifndef __arm__
int sa2v_objd_mut;              /* host mutants (SA2V_OBJD_MUT=n): the difftest / verify must flag each */
int sa2v_objd_poison;           /* host poison (SA2V_OBJD_POISON=1): the dead stack below the callback filled with 0xA5 before every native */
#define MUT(n) (sa2v_objd_mut == (n))
#else
#define MUT(n) 0
#endif

enum { K_EMIT = 0, K_RING = 1 };
typedef struct {
    uint32_t va; uint8_t kind; const char *name;
    uint32_t tex_tbl, draw_tbl, draw_fn, draw_ret;   /* K_EMIT: [tex_tbl + 4i] texlist, [draw_tbl + 4i] entry; K_RING: tex_tbl = texlist value, draw_tbl = model */
    uint8_t draw_esi_from_entry;                     /* K_EMIT: 1 = ESI = [entry + 4] (0x716520 takes the model in ESI), 0 = EAX = entry, ESI = matrix */
    uint32_t n_native, n_fb[8], n_vcall, n_vbad, n_vmiss, first_bad;
} objd_t;
enum { FB_CW, FB_FULL, FB_CNT, FB_IDX, FB_SSE, FB_D1, FB_DEPTH, FB_N };
static const char *const fb_name[FB_N] = {"cw", "stackfull", "cnt", "index", "x87ftol", "nodata1", "nested"};
static objd_t T[] = {
    { 0x6475A0u, K_EMIT, "dl_emit_6475a0", 0xDEB444u, 0xDEE538u, 0x716520u, 0x6476BEu, 1 },
    { 0x6458A0u, K_EMIT, "dl_emit_6458a0", 0xDF299Cu, 0xE020B0u, 0x716520u, 0x6459BEu, 1 },
    { 0x640730u, K_EMIT, "dl_emit_640730", 0xE26CF4u, 0xE34768u, 0x6937E0u, 0x64084Bu, 0 },
    { 0x6E7340u, K_RING, "ring_6e7340",    0xB11D48u, 0xB11ECCu, 0x42E6C0u, 0x6E73C0u, 0 },
};
#define NT (sizeof T / sizeof T[0])
static inline objd_t *find(uint32_t va) {
    switch (va) { case 0x6475A0u: return &T[0]; case 0x6458A0u: return &T[1]; case 0x640730u: return &T[2]; case 0x6E7340u: return &T[3]; default: return 0; }
}

int sa2v_objd_walkhook = 1;   /* host timing aid (SA2V_OBJD_WALKHOOK=0): the walk does not offer callbacks, the host entry wrappers take all */
int sa2v_objd_covers(uint32_t va) { return sa2v_objd_walkhook && find(va) != 0; }
void *__remill_function_call(void *, uint32_t, void *);
__attribute__((weak)) int sa2v_d1_scope;
void *sub_716520(void *, uint32_t, void *);
void *sub_42e6c0(void *, uint32_t, void *);
void *sub_6937e0(void *, uint32_t, void *);

/* ---- the draw-call boundary record (verify) ---- */
typedef struct { uint32_t va, eax, ebx, ecx, edx, esi, edi, ebp, esp, arg, msp, tex, flags, m[12]; int got; } cap_t;
static cap_t cap_nat, cap_tr;
static volatile int cap_armed; static uint32_t cap_want;
static void capture(cap_t *c, uint32_t va, const u8 *s, const u8 *g) {
    c->va = va; c->eax = rd32(s + N_EAX); c->ebx = rd32(s + N_EBX); c->ecx = rd32(s + N_ECX); c->edx = rd32(s + N_EDX);
    c->esi = rd32(s + N_ESI); c->edi = rd32(s + N_EDI); c->ebp = rd32(s + N_EBP); c->esp = rd32(s + N_ESP);
    c->arg = rd32(g + c->esp + 4); c->msp = rd32(g + A_MSP); c->tex = rd32(g + rd32(g + A_TEXH) + 0x20u); c->flags = rd32(g + A_FLAGS);
    memcpy(c->m, g + c->msp, 48); c->got = 1;
}
/* called at the entry of the draw functions (sa2v_drawwrap.c DW_ENTRY for 0x716520 / 0x42E6C0, __wrap_sub_6937e0 below) */
void sa2v_objd_dwhook(uint32_t va, void *state, void *memory) {
    if (cap_armed && va == cap_want) { cap_armed = 0; capture(&cap_tr, va, (const u8 *)state, (const u8 *)memory); }
}
void (*sa2v_objd_dwhook_p)(uint32_t, void *, void *);   /* non-null while a verify capture is armed */
/* 0x6937E0 (640730's draw) has no native entry to hook: the Vita link wraps it (--wrap=sub_6937e0); the host objd harness renames the
 * lifted function oxx_6937e0 and wraps it in tools/objdisp/probe.c */
#if defined(__arm__)
void *__real_sub_6937e0(void *, uint32_t, void *);
void *__wrap_sub_6937e0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_objd_dwhook_p != 0, 0)) sa2v_objd_dwhook_p(0x6937E0u, state, memory);
    return __real_sub_6937e0(state, pc, memory);
}
#endif


/* ==== S2 slice 1: prep-ahead of the emitter instance matrices on the vertex worker (run.cfg s2=, docs/NATIVE_S2.md) ==================================================
 * The first data-only piece of the deferred model renderer: the per-instance matrix of the three emitter templates (push copy, njTranslate, up to three rotations:
 * the whole pre-draw arithmetic of run_emit) is EVALUATED on the vertex worker (core 1) for the instances the previous frame drew, in that order, and COMMITTED by the
 * main thread in its own order when the callback runs: 48 bytes copied instead of the leaves. Nothing is deferred and nothing is owned by the worker: the main thread
 * never waits (a record that is not ready, not predicted or not valid = the inline arithmetic, as before).
 * Exactness: a record is used only if (a) it was made for this task and Data1 pointer, (b) the six input words it was computed from (position, the three angles)
 * equal the live words, (c) the base matrix snapshot the batch was computed from equals the live matrix at the stack top, at the same address. The kernels are the
 * SAME functions as the inline path (lfd_427470 / lfd_rot, PC24: run_emit's gate), run on a private page of the guest window (S2_PRIV, the runtime arena: nobody
 * else maps it) under the main thread's FP control word. So the 48 bytes are the bytes the inline path would write. Racy reads of guest memory by the worker
 * (a task freed or rewritten meanwhile) can only make a record that fails (a) / (b).
 * The leaves' own stack frames ([A-9Ch, A-40h): return addresses, saved registers, the matrix copy and sine / cosine slots of the last rotation, the table
 * lookups' result / fraction slots) are reproduced too: the worker's private frames travel in the record and s2_frames writes exactly the bytes the inline path
 * leaves (a poison run showed the draw call does NOT overwrite all of them: the lookup result slot survives every call). The values that hold main-side
 * addresses or registers (ESI / EDI / EBP pushes, the lookups' ESI push, the callback's own return addresses and arguments) are written from the live values.
 * Threads: main posts ONE cooperative OP_AUX job per batch (sa2v_vj_aux_post); the job returns as soon as anything is published behind it or any thread waits on the
 * queue (sa2v_vj_aux_behind / _yield_seq), so a vertex op is never delayed by more than one item; main re-posts the rest when it next misses. Shared words: `done`
 * (worker writes, release; main reads, acquire; records below `done` are final and never written again), `want` / `cancel` (main writes), `active` (main sets
 * before the post, the worker clears as its last store). The prediction list and the base snapshot are written by main only while no job exists (cancel + wait).
 * No __thread (emutls) anywhere. Keys: s2 = 0 off (default), 1 on, 2 verify (the inline arithmetic runs; every usable record is compared with its 48 bytes).
 * ab_live s2=0/1. S2 line at shutdown. Host: SA2V_S2, SA2V_S2_MUT (1 = one bit of every record's matrix, 2 = one angle compare left out, 3 = the lookup result slot not written). */
#include "sa2v_rt.h"
#define S2_PRIV   0x02BD0000u   /* one private 4 KiB page of the guest window (runtime arena 0x2B40000..0x2C40000, ~4 KiB used from its base; cf. CS_PRIV_TL, CJ_PW) */
#define S2_PM     (S2_PRIV + 0x040u)   /* the worker's matrix */
#define S2_PET    (S2_PRIV + 0x200u)   /* the worker's njTranslate entry ESP */
#define S2_PE     (S2_PRIV + 0x400u)   /* the worker's rotation entry ESP (frames down to -54h, the angle at +4) */
#define S2_MAX    512u
typedef struct { uint32_t task, D, in[6], m[12], win[21], flags, pad[6]; } s2_rec;   /* 192 bytes = six 32-byte lines (Cortex-A9). win = the worker's frame bytes [E-54h, E) of the
                                                                                      * rotation entry ESP; flags: 1 = a rotation ran, 2 = a lookup had a fraction, bits 2-3 = the last rotation's index */
_Static_assert(sizeof(s2_rec) == 192, "s2_rec");
int sa2v_s2;                         /* run.cfg s2= / host SA2V_S2 */
uint32_t sa2v_s2_fid;                /* frames (Present), bumped by sa2v_s2_frame */
uint32_t sa2v_vj_aux_post(void (*fn)(void *), void *arg) __attribute__((weak));
uint64_t sa2v_vj_aux_wait(uint32_t ticket) __attribute__((weak));
uint32_t sa2v_vj_aux_yield_seq(void) __attribute__((weak));
int sa2v_vj_aux_behind(void) __attribute__((weak));
uint64_t sa2v_plat_mono_us(void);
#if defined(__arm__)
static inline uint32_t s2_csr(void) { uint32_t f; __asm__ volatile("vmrs %0, fpscr" : "=r"(f) :: "memory"); return f; }
static inline void s2_setcsr(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" :: "r"(f) : "memory"); }
#define S2_CSR_MODE 0x07C00000u   /* FPSCR: rounding mode, flush-to-zero, default NaN, AHP (everything that can change a result; not the cumulative flags) */
#else
#define S2_CSR_MODE 0x0000E040u   /* MXCSR: rounding control, flush-to-zero, denormals-are-zero */
#include <xmmintrin.h>
static inline uint32_t s2_csr(void) { __asm__ volatile("" ::: "memory"); const uint32_t f = _mm_getcsr(); __asm__ volatile("" ::: "memory"); return f; }
static inline void s2_setcsr(uint32_t f) { __asm__ volatile("" ::: "memory"); _mm_setcsr(f); __asm__ volatile("" ::: "memory"); }
static int s2_mut;
#endif
static struct {
    s2_rec rec[S2_MAX] __attribute__((aligned(32)));
    uint32_t list[2][S2_MAX];        /* task per emitter call: [cur] this frame's calls (main appends), [cur ^ 1] the previous frame's = the batch the worker evaluates */
    uint32_t cur, n_seq, n_pred, pos, fid_seen, ticket, reposts_f;
    u8 *g; uint32_t ms, csr; uint32_t base[12];
    volatile uint32_t done __attribute__((aligned(32)));   /* worker's line */
    volatile uint32_t active;
    volatile uint32_t want __attribute__((aligned(32)));   /* main's line */
    volatile uint32_t cancel;
    /* stats: main's */
    uint32_t hit __attribute__((aligned(32))), notready, nopred, invalid, basemiss, csrmiss, posts, reposts, v_ok, v_bad, v_badm, v_badw, v_first, frames;
    /* stats: the worker's own lines (read by main after the last join) */
    uint32_t w_items __attribute__((aligned(32))), w_skipped, w_oob, w_yields, w_jobs; uint64_t w_us;
} S2 __attribute__((aligned(32)));

void sa2v_s2_frame(void) { sa2v_s2_fid++; }   /* Present (runtime/d3d9/sa2v_d3d9.c) */

/* the worker: one record. Reads guest memory that main may be writing (validated at the commit); writes only the private page and its record. */
static void s2_eval(u8 *g, uint32_t i, const uint32_t *list, const uint32_t *base) {
    s2_rec *r = &S2.rec[i];
    const uint32_t task = list[i];
    r->task = 0;
    if (task < SA2V_WINDOW_LO || task > SA2V_WINDOW_HI - 0x50u) { S2.w_oob++; return; }
    const uint32_t D = rd32(g + task + 0x34);
    if (D < SA2V_WINDOW_LO || D > SA2V_WINDOW_HI - 0x30u) { S2.w_oob++; return; }
    uint32_t in[6];
    in[0] = rd32(g + D + 0x14); in[1] = rd32(g + D + 0x18); in[2] = rd32(g + D + 0x1C);     /* position */
    in[3] = rd32(g + D + 0x10); in[4] = rd32(g + D + 0x08); in[5] = rd32(g + D + 0x0C);     /* angles in the callback's order: Z, X, Y */
    memcpy(g + S2_PM, base, 0x30);
    wr32(g + S2_PRIV, in[0]); wr32(g + S2_PRIV + 4, in[1]); wr32(g + S2_PRIV + 8, in[2]);   /* (the floats are read back as run_emit reads Data1) */
    lfd_st(g, S2_PET + 4, ldf(g + S2_PRIV)); lfd_st(g, S2_PET + 8, ldf(g + S2_PRIV + 4)); lfd_st(g, S2_PET + 0x0C, ldf(g + S2_PRIV + 8));
    lfd_427470(g, S2_PET, 1, S2_PM);
    uint32_t eax = 0, ecx = 0, edx = 0;
    static const uint8_t rkind[3] = {2, 0, 1};
    uint32_t fl = 0;
    for (int k = 0; k < 3; k++) {
        if (!in[3 + k]) continue;
        wr32(g + S2_PE + 4, in[3 + k]);
        lfd_rot(g, S2_PE, 1, rkind[k], S2_PM, 0, 0, 0, &eax, &ecx, &edx);
        fl = (fl & 2u) | 1u | ((in[3 + k] & 0xFu) ? 2u : 0u) | ((uint32_t)k << 2);
    }
    memcpy(r->m, g + S2_PM, 0x30);
    memcpy(r->win, g + S2_PE - 0x54u, 0x54); r->flags = fl;
#ifndef __arm__
    if (s2_mut == 1) r->m[3] ^= 0x100u;
#endif
    r->D = D; memcpy(r->in, in, sizeof in);
    r->task = task;
    S2.w_items++;
}
static void s2_job(void *arg) {
    (void)arg;
    u8 *g = S2.g;
    const uint32_t csr0 = s2_csr(); s2_setcsr(S2.csr);
    const uint64_t t0 = sa2v_plat_mono_us();
    const uint32_t n = S2.n_pred, y0 = sa2v_vj_aux_yield_seq ? sa2v_vj_aux_yield_seq() : 0u;
    const uint32_t *const list = S2.list[S2.cur ^ 1u];
    uint32_t base[12]; memcpy(base, S2.base, sizeof base);   /* (the batch header sits on lines main writes during the frame: read once) */
    uint32_t i = __atomic_load_n(&S2.done, __ATOMIC_RELAXED);
    for (;;) {
        const uint32_t w = __atomic_load_n(&S2.want, __ATOMIC_RELAXED);
        if (i < w && i < n) {                         /* main is already past these: no record */
            while (i < w && i < n) { S2.rec[i].task = 0; i++; S2.w_skipped++; }
            __atomic_store_n(&S2.done, i, __ATOMIC_RELEASE);
        }
        if (i >= n || __atomic_load_n(&S2.cancel, __ATOMIC_RELAXED)) break;
        if ((sa2v_vj_aux_behind && sa2v_vj_aux_behind()) || (sa2v_vj_aux_yield_seq && sa2v_vj_aux_yield_seq() != y0)) { S2.w_yields++; break; }
        s2_eval(g, i, list, base); i++;
        __atomic_store_n(&S2.done, i, __ATOMIC_RELEASE);
    }
    S2.w_us += sa2v_plat_mono_us() - t0; S2.w_jobs++;
    s2_setcsr(csr0);
    __atomic_store_n(&S2.active, 0u, __ATOMIC_RELEASE);
}
static void s2_post(void) {
    if (!sa2v_vj_aux_post) return;
    __atomic_store_n(&S2.cancel, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&S2.active, 1u, __ATOMIC_RELEASE);
    S2.ticket = sa2v_vj_aux_post(s2_job, &S2);
    if (!S2.ticket) __atomic_store_n(&S2.active, 0u, __ATOMIC_RELEASE); else S2.posts++;
}
/* main: no job exists after this (the running one sees `cancel` within one item; a queued one returns at once) */
static void s2_quiesce(void) {
    if (!S2.ticket) return;
    __atomic_store_n(&S2.cancel, 1u, __ATOMIC_RELEASE);
    if (sa2v_vj_aux_wait) sa2v_vj_aux_wait(S2.ticket);
    S2.ticket = 0;
}
/* main, the first emitter call of a frame: the calls of the previous frame become the batch */
static void s2_begin(u8 *g, uint32_t ms) {
    s2_quiesce();
    S2.fid_seen = sa2v_s2_fid; S2.frames++;
    S2.cur ^= 1u; S2.n_pred = S2.n_seq; S2.n_seq = 0; S2.pos = 0; S2.reposts_f = 0;
    __atomic_store_n(&S2.done, 0u, __ATOMIC_RELAXED); __atomic_store_n(&S2.want, 0u, __ATOMIC_RELAXED);
    if (S2.n_pred < 4u) { S2.n_pred = 0; return; }
    S2.g = g; S2.ms = ms; memcpy(S2.base, g + ms, 0x30); S2.csr = s2_csr();
    s2_post();
}
/* main, inside run_emit before the push: 0 = compute inline; otherwise the record whose 48 bytes are the matrix (mode 1: use them, mode 2: compare after computing) */
static const s2_rec *s2_take(u8 *g, uint32_t task, uint32_t D, uint32_t ms) {
    if (S2.fid_seen != sa2v_s2_fid) s2_begin(g, ms);
    if (S2.n_seq < S2_MAX) S2.list[S2.cur][S2.n_seq++] = task;
    const uint32_t *pl = S2.list[S2.cur ^ 1u];
    uint32_t i = S2.pos; const uint32_t e = S2.n_pred < i + 16u ? S2.n_pred : i + 16u;
    while (i < e && pl[i] != task) i++;
    if (i >= e) { S2.nopred++; return 0; }
    S2.pos = i + 1u;
    __atomic_store_n(&S2.want, i + 1u, __ATOMIC_RELAXED);
    if (i >= __atomic_load_n(&S2.done, __ATOMIC_ACQUIRE)) {
        S2.notready++;
        if (!__atomic_load_n(&S2.active, __ATOMIC_ACQUIRE) && S2.pos < S2.n_pred && S2.reposts_f < 16u) { S2.reposts_f++; S2.reposts++; s2_post(); }
        return 0;
    }
    const s2_rec *r = &S2.rec[i];
    if (r->task != task || r->D != D || r->in[0] != rd32(g + D + 0x14) || r->in[1] != rd32(g + D + 0x18) || r->in[2] != rd32(g + D + 0x1C) ||
        r->in[3] != rd32(g + D + 0x10) || (r->in[4] != rd32(g + D + 0x08)
#ifndef __arm__
        && s2_mut != 2
#endif
        ) || r->in[5] != rd32(g + D + 0x0C)) { S2.invalid++; return 0; }
    if (ms != S2.ms || memcmp(g + ms, S2.base, 0x30)) { S2.basemiss++; return 0; }
    if ((s2_csr() ^ S2.csr) & S2_CSR_MODE) { S2.csrmiss++; return 0; }   /* the FP modes the worker computed under are not the ones the inline arithmetic would run under now */
    return r;
}
/* the stack bytes [A-9Ch, A-40h) as the inline arithmetic leaves them, written at w (w[k] = the byte at A-9Ch + k): the njTranslate frame (return address, x y z),
 * then, if a rotation ran, the last rotation's frame over it (lfd_rot + trig_sin / trig_cos: see their comments) and the callback's own return address / angle. */
static void s2_frames(u8 *w, const s2_rec *r, const objd_t *t, const u8 *g, uint32_t D, uint32_t M, uint32_t ebp, uint32_t edi0) {
    static const uint8_t rret[3] = {0x68, 0x81, 0x9A};
    wr32(w + 0x4C, t->va + 0x56u);
    lfd_st(w, 0x50, ldf(g + D + 0x14)); lfd_st(w, 0x54, ldf(g + D + 0x18)); lfd_st(w, 0x58, ldf(g + D + 0x1C));
    if (!(r->flags & 1u)) return;
    const uint32_t kl = (r->flags >> 2) & 3u;
    memcpy(w + 0x0C, (const u8 *)r->win + 0x0C, 0x48);                    /* [E-48h, E): lookup return address, EDI ESI EBP, sine / cosine slots, the matrix copy */
    wr32(w + 0x10, edi0); wr32(w + 0x14, M); wr32(w + 0x18, ebp);
#ifndef __arm__
    if (s2_mut != 3)
#endif
    wr32(w + 0x04, r->win[1]);                                            /* [E-50h]: the last lookup's result */
    if (r->flags & 2u) { wr32(w + 0x08, r->win[2]); wr32(w + 0x00, M + 0x30u); }   /* [E-4Ch] fraction, [E-54h] the lookup's ESI push (= matrix + 30h) */
    wr32(w + 0x54, t->va + rret[kl]); wr32(w + 0x58, r->in[3 + kl]);      /* the callback's call: return address, the angle */
}
int sa2v_s2_set(int v) {
    if (v < 0 || v > 2) return -1;
    if (!v && sa2v_s2) s2_quiesce();
    sa2v_s2 = v; return 0;
}

/* ---- the natives ----
 * E0 = the callback's entry ESP ([E0] return address, [E0 + 4] task). dry: stop at the draw call, capture its inputs into cap_nat.
 * Returns 0 when the call must run translated (nothing written), 1 when done. */
static int run_emit(objd_t *t, u8 *s, u8 *g, uint32_t E0, int dry, int *why) {
    const uint32_t task = rd32(g + E0 + 4), D = rd32(g + task + 0x34);
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); if ((cw & 0xF00u) != 0) { *why = FB_CW; return 0; } }   /* PC24 + nearest */
    if (!D) { *why = FB_D1; return 0; }
    if (rd32(g + task + 0x4C) != 0) { *why = FB_CNT; return 0; }
    if (!rd32(g + A_SSE2)) { *why = FB_SSE; return 0; }
    const uint32_t ms = rd32(g + A_MSP);
    if (ms + 0x30u > rd32(g + A_MSLIM)) { *why = FB_FULL; return 0; }
    /* |Data1.scale.z| through fld / fabs / fstp dword: the _ftol input; index = trunc & 1 (non-negative: the 80000001h trick is a no-op) */
    uint32_t ab = rd32(g + D + 0x28) & 0x7FFFFFFFu;
    float av; memcpy(&av, &ab, 4);
    if (!(av < 2147483648.0f)) { *why = FB_IDX; return 0; }   /* NaN, >= 2^31: the indefinite / x87 path */
    const uint32_t idx = (uint32_t)(int32_t)av & 1u;
    const uint32_t eb = rd32(s + N_EBP), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI), ebx0 = rd32(s + N_EBX);
    const uint32_t A = (E0 - 4u) & ~7u;   /* push ebp; mov ebp, esp; and esp, -8 */
    const uint32_t ebp = E0 - 4u;
    (void)eb; (void)ebx0;
#ifndef __arm__
    if (sa2v_objd_poison) memset(g + A - 0x90u, 0xA5, E0 - (A - 0x90u));   /* the stock callback's own frame + its leaves' frames */
#endif
    /* push */
    const uint32_t M = ms + 0x30u;
    const s2_rec *s2r = (__builtin_expect(sa2v_s2 != 0, 0) && !dry) ? s2_take(g, task, D, ms) : 0;   /* S2 prep-ahead: this instance's matrix from the worker (validated) */
    uint32_t E;
    u8 s2w[0x5C];
    if (s2r && sa2v_s2 == 1) {
        memcpy(g + M, s2r->m, 0x30); wr32(g + A_MSP, M); S2.hit++;
        s2_frames(g + A - 0x9Cu, s2r, t, g, D, M, ebp, edi0);
    } else {
    if (s2r) memcpy(s2w, g + A - 0x9Cu, sizeof s2w);   /* s2=2: the stack window before the inline arithmetic */
    memcpy(g + M, g + ms, 0x30); wr32(g + A_MSP, M);
    /* njTranslate(Data1 + 14h..1Ch): args at [A-4Ch..A-44h], the leaf's entry ESP A-50h */
    E = A - 0x50u;
    lfd_st(g, E + 4, ldf(g + D + 0x14)); lfd_st(g, E + 8, ldf(g + D + 0x18)); lfd_st(g, E + 0x0C, ldf(g + D + 0x1C));
    wr32(g + E, t->va + 0x56u);
    lfd_427470(g, E, 1, M);
    /* rotations: [D+10h] 0x427680 (Z), [D+8] 0x4274E0 (X), [D+0Ch] 0x4275B0 (Y); EBX = matrix, ESI = matrix, EDI = the caller's */
    uint32_t eax = 0, ecx = 0, edx = 0;
    static const uint8_t roff[3] = {0x10, 0x08, 0x0C}, rkind[3] = {2, 0, 1}, rret[3] = {0x68, 0x81, 0x9A};
    E = A - 0x48u;
    for (int k = 0; k < 3; k++) {
        const int kk = MUT(1) ? (k == 1 ? 2 : k == 2 ? 1 : 0) : k;
        const uint32_t ang = rd32(g + D + roff[kk]);
        if (!ang) continue;
        wr32(g + E + 4, ang); wr32(g + E, t->va + rret[k]);
        lfd_rot(g, E, 1, rkind[kk], M, ebp, M, edi0, &eax, &ecx, &edx);
    }
    if (s2r) {   /* s2=2: the record against the inline result: the matrix, and the stack window with the commit's frame writes applied to its old bytes */
        s2_frames(s2w, s2r, t, g, D, M, ebp, edi0);
        const int okm = !memcmp(g + M, s2r->m, 0x30), okw = !memcmp(s2w, g + A - 0x9Cu, sizeof s2w);
        if (okm && okw) S2.v_ok++; else { S2.v_bad++; if (!okm) S2.v_badm++; if (!okw) S2.v_badw++; if (!S2.v_first) S2.v_first = task; }
    }
    }
    /* texlist */
    const uint32_t texh = rd32(g + A_TEXH), texv = rd32(g + t->tex_tbl + 4u * idx);
    if (!MUT(2)) wr32(g + texh + 0x20u, texv);
    /* the draw: scale = Data1.scale.x + 1.0 (PC24), stack argument at [A-44h], call from A-48h */
    const double sc = r24((double)ldf(g + D + 0x20) + (MUT(3) ? 0.0 : 1.0));
    const uint32_t esp_c = A - 0x48u;
    lfd_st(g, esp_c + 4, sc);
    wr32(g + esp_c, t->draw_ret);
    const uint32_t ent = rd32(g + t->draw_tbl + 4u * idx);
    const uint32_t r_eax = ent, r_esi = t->draw_esi_from_entry ? rd32(g + ent + 4u) : M;
    wr32(s + N_EAX, r_eax); wr32(s + N_EBX, D); wr32(s + N_ECX, texv); wr32(s + N_EDX, texh);
    wr32(s + N_ESI, r_esi); wr32(s + N_EDI, task + 0x4Cu); wr32(s + N_EBP, ebp); wr32(s + N_ESP, esp_c);
    if (dry) { capture(&cap_nat, t->draw_fn, s, g); return 1; }
    sa2v_d1_scope = 1;   /* D1 (sa2v_nce.c): this draw call is an emitter instance */
    if (t->draw_fn == 0x716520u) sub_716520(s, 0x716520u, g); else sub_6937e0(s, 0x6937E0u, g);
    sa2v_d1_scope = 0;
    MARK(t->va);
    /* pop */
    const uint32_t p = rd32(g + A_MSP) - 0x30u;
    if (p >= rd32(g + A_MSBASE)) wr32(g + A_MSP, p);
    wr32(s + N_EAX, p); wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, eb); wr32(s + N_ESP, E0 + 4u);
    return 1;
}

static int run_ring(objd_t *t, u8 *s, u8 *g, uint32_t E0, int dry, int *why) {
    const uint32_t task = rd32(g + E0 + 4), D = rd32(g + task + 0x34);
    { uint16_t cw; memcpy(&cw, s + N_CW, 2); if ((cw & 0xF00u) != 0) { *why = FB_CW; return 0; } }
    if (!D) { *why = FB_D1; return 0; }
    const uint32_t ms = rd32(g + A_MSP);
    if (ms + 0x30u > rd32(g + A_MSLIM)) { *why = FB_FULL; return 0; }
    const uint32_t ebx0 = rd32(s + N_EBX), esi0 = rd32(s + N_ESI), edi0 = rd32(s + N_EDI), ebp0 = rd32(s + N_EBP);
#ifndef __arm__
    if (sa2v_objd_poison) memset(g + E0 - 0x60u, 0xA5, 0x60u);   /* the stock callback's own frame + its leaves' frames */
#endif
    const uint32_t texh = rd32(g + A_TEXH);
    if (!MUT(2)) wr32(g + texh + 0x20u, t->tex_tbl);
    wr32(g + E0 - 4u, ebx0);   /* push ebx: the slot above the draw's return address ([ESP + 4] at the draw) */
    const uint32_t M = ms + 0x30u;
    memcpy(g + M, g + ms, 0x30); wr32(g + A_MSP, M);
    uint32_t E = E0 - 0x14u;   /* push ebx; sub esp, 0Ch; call */
    lfd_st(g, E + 4, ldf(g + D + 0x14)); lfd_st(g, E + 8, ldf(g + D + 0x18)); lfd_st(g, E + 0x0C, ldf(g + D + 0x1C));
    wr32(g + E, 0x6E7397u);
    lfd_427470(g, E, 1, M);
    uint32_t eax = M, ecx = 0, edx = rd32(g + D + 0x0C);   /* EAX = the matrix, ECX = 0 after rep movsd, EDX = the Y angle (tested) */
    if (edx) {
        E = E0 - 0x0Cu;
        wr32(g + E + 4, edx); wr32(g + E, 0x6E73A9u);
        lfd_rot(g, E, 1, MUT(1) ? 0 : 1, M, ebp0, esi0, edi0, &eax, &ecx, &edx);
    }
    wr32(g + A_FLAGS, rd32(g + A_FLAGS) | 0x2400u);
    const uint32_t esp_c = E0 - 8u;
    wr32(g + esp_c, t->draw_ret);
    wr32(s + N_EAX, t->draw_tbl); wr32(s + N_EBX, M); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0); wr32(s + N_ESP, esp_c);
    if (dry) { capture(&cap_nat, t->draw_fn, s, g); return 1; }
    sub_42e6c0(s, 0x42E6C0u, g);
    MARK(t->va);
    const uint32_t m0 = rd32(g + A_MSP);
    wr32(g + A_FLAGS, rd32(g + A_FLAGS) & 0xFFFFDBFFu);
    const uint32_t p = m0 - 0x30u;
    if (p >= rd32(g + A_MSBASE)) wr32(g + A_MSP, p);
    wr32(s + N_EAX, p); wr32(s + N_EBX, ebx0); wr32(s + N_ESI, esi0); wr32(s + N_EDI, edi0); wr32(s + N_EBP, ebp0); wr32(s + N_ESP, E0 + 4u);
    return 1;
}

static inline int run_one(objd_t *t, u8 *s, u8 *g, uint32_t E0, int dry, int *why) {
    return t->kind == K_EMIT ? run_emit(t, s, g, E0, dry, why) : run_ring(t, s, g, E0, dry, why);
}

/* ---- verify ---- */
static int depth;
static int verify_one(objd_t *t, u8 *s, u8 *g, uint32_t target, uint32_t E0) {
    /* snapshot: the registers, the matrix stack pointer + the two slots above it, texlist slot, flags, the stack window */
    enum { WLO = 0x400u };
    static u8 sw[WLO + 8], sm[0x60], sregs[8 * 4];
    const uint32_t ms = rd32(g + A_MSP), texa = rd32(g + A_TEXH) + 0x20u;
    const uint32_t r_[8] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
    for (int i = 0; i < 8; i++) memcpy(sregs + 4 * i, s + r_[i], 4);
    memcpy(sw, g + E0 - WLO, WLO + 8); memcpy(sm, g + ms, 0x60);
    const uint32_t texv0 = rd32(g + texa), fl0 = rd32(g + A_FLAGS);
    int why = -1;
    cap_nat.got = 0;
    const int ok = run_one(t, s, g, E0, 1, &why);
    /* undo */
    memcpy(g + E0 - WLO, sw, WLO + 8); memcpy(g + ms, sm, 0x60); wr32(g + A_MSP, ms); wr32(g + texa, texv0); wr32(g + A_FLAGS, fl0);
    for (int i = 0; i < 8; i++) memcpy(s + r_[i], sregs + 4 * i, 4);
    if (!ok) { if (why >= 0) t->n_fb[why]++; __remill_function_call(s, target, g); return 1; }
    t->n_vcall++;
    cap_tr.got = 0; cap_want = t->draw_fn; cap_armed = 1; sa2v_objd_dwhook_p = sa2v_objd_dwhook;
    __remill_function_call(s, target, g);   /* the translated callback: authoritative */
    cap_armed = 0; sa2v_objd_dwhook_p = 0;
    if (!cap_tr.got) { t->n_vmiss++; return 1; }
    uint32_t bad = 0;
    if (cap_tr.eax != cap_nat.eax) bad |= 1u; if (cap_tr.ebx != cap_nat.ebx) bad |= 2u; if (cap_tr.esi != cap_nat.esi) bad |= 4u;
    if (cap_tr.edi != cap_nat.edi) bad |= 8u; if (cap_tr.ebp != cap_nat.ebp) bad |= 0x10u; if (cap_tr.esp != cap_nat.esp) bad |= 0x20u;
    if (cap_tr.arg != cap_nat.arg) bad |= 0x40u; if (cap_tr.msp != cap_nat.msp) bad |= 0x80u; if (cap_tr.tex != cap_nat.tex) bad |= 0x100u;
    if (cap_tr.flags != cap_nat.flags) bad |= 0x200u; if (memcmp(cap_tr.m, cap_nat.m, 48)) bad |= 0x400u;
    if (cap_tr.ecx != cap_nat.ecx) bad |= 0x800u; if (cap_tr.edx != cap_nat.edx) bad |= 0x1000u;
    if (bad) {
        t->n_vbad++; if (!t->first_bad) t->first_bad = bad;
#ifndef __arm__
        static int shown; if (shown < 8 && getenv("SA2V_OBJD_BADLOG")) { shown++;
            fprintf(stderr, "OBJDBAD %s mask %x eax %x/%x ebx %x/%x ecx %x/%x edx %x/%x esi %x/%x esp %x/%x arg %x/%x m0 %x/%x m3 %x/%x\n", t->name, bad,
                cap_tr.eax, cap_nat.eax, cap_tr.ebx, cap_nat.ebx, cap_tr.ecx, cap_nat.ecx, cap_tr.edx, cap_nat.edx, cap_tr.esi, cap_nat.esi,
                cap_tr.esp, cap_nat.esp, cap_tr.arg, cap_nat.arg, cap_tr.m[0], cap_nat.m[0], cap_tr.m[3], cap_nat.m[3]); }
#endif
    }
    return 1;
}

/* the entry from the display walk (sa2v_ne.c run_sub, display slots) and from the sorted display (sa2v_sortdisp.c 0x471118):
 * the guest frame is already built ([E0] return address, [E0 + 4] task, ESP = E0). 1 = handled (state as after the callback's
 * ret: ESP = E0 + 4, EBX ESI EDI EBP as on entry), 0 = make the translated call. */
int sa2v_objd_run(void *state, void *memory, uint32_t target, uint32_t E0) {
    objd_t *t = find(target);
    if (!t) return 0;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (depth) { if (sa2v_objd != 2) t->n_fb[FB_DEPTH]++; return 0; }   /* never nested (verify's own translated run; a draw reaching another covered callback) */
    depth++;
    int r;
    if (sa2v_objd == 2) r = verify_one(t, s, g, target, E0);
    else {
        int why = -1;
        MARK(t->va);
        r = run_one(t, s, g, E0, 0, &why);
        if (r) t->n_native++; else if (why >= 0) t->n_fb[why]++;
    }
    depth--;
    return r;
}

int sa2v_objd_nowrap;   /* host: set by the walk around a translated call it already offered to objd (the host entry wrappers skip it) */
int sa2v_objd_set(int v) { if (v < 0 || v > 2) return -1; sa2v_objd = v; return 0; }
#ifndef __arm__
__attribute__((constructor)) static void objd_env(void) {
    const char *e;
    if ((e = getenv("SA2V_OBJD"))) sa2v_objd = atoi(e);
    if ((e = getenv("SA2V_OBJD_MUT"))) sa2v_objd_mut = atoi(e);
    if ((e = getenv("SA2V_OBJD_POISON"))) sa2v_objd_poison = atoi(e);
    if ((e = getenv("SA2V_OBJD_WALKHOOK"))) sa2v_objd_walkhook = atoi(e);
    if ((e = getenv("SA2V_S2"))) sa2v_s2 = atoi(e);
    if ((e = getenv("SA2V_S2_MUT"))) s2_mut = atoi(e);
}
#endif
void sa2v_objd_report(void (*sink)(const char *), double frames) {
    char b[400];
    if (frames < 1) frames = 1;
    if (sa2v_s2 || S2.posts || S2.frames) {
        s2_quiesce();
        const double fr = S2.frames ? (double)S2.frames : 1.0;
        snprintf(b, sizeof b, "S2 mode %d: frames %u hit %u (%.1f/frame) notready %u nopred %u invalid %u basemiss %u csrmiss %u | posts %u reposts %u | verify ok %u bad %u (matrix %u frames %u) first %x",
                 sa2v_s2, S2.frames, S2.hit, S2.hit / fr, S2.notready, S2.nopred, S2.invalid, S2.basemiss, S2.csrmiss, S2.posts, S2.reposts, S2.v_ok, S2.v_bad, S2.v_badm, S2.v_badw, S2.v_first);
        sink(b);
        snprintf(b, sizeof b, "S2W worker: jobs %u items %u (%.1f/frame) skipped %u oob %u yields %u, %.3f ms total = %.2f us/item, %.3f ms/frame",
                 S2.w_jobs, S2.w_items, S2.w_items / fr, S2.w_skipped, S2.w_oob, S2.w_yields, S2.w_us / 1000.0, S2.w_items ? (double)S2.w_us / S2.w_items : 0.0, S2.w_us / 1000.0 / fr);
        sink(b);
    }
    for (unsigned i = 0; i < NT; i++) {
        const objd_t *t = &T[i];
        unsigned fb = 0; for (int k = 0; k < FB_N; k++) fb += t->n_fb[k];
        if (!t->n_native && !fb && !t->n_vcall) continue;
        int n = snprintf(b, sizeof b, "OBJD %s mode %d: native %u (%.1f/frame) verify %u bad %u missed %u first %x | fallback", t->name, sa2v_objd,
                         t->n_native, t->n_native / frames, t->n_vcall, t->n_vbad, t->n_vmiss, t->first_bad);
        for (int k = 0; k < FB_N && n < (int)sizeof b - 24; k++) if (t->n_fb[k]) n += snprintf(b + n, sizeof b - n, " %s %u", fb_name[k], t->n_fb[k]);
        sink(b);
    }
}
