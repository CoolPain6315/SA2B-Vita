/* sa2v_shadownat.c: natives of the shadow pass's position-only chunk vertex path (display helper 2026-10-28;
 * work/fps-helpers-20261028/display/RESULT.md).
 *
 * Why: the shadow pass 0x46FBC0 is ~8-9 % of the display pass (host; ~2 ms on the Vita), ~76 % of it the player's
 * shadow 0x71E520, which draws the player's Ninja chunk models into the shadow mask. While [0x1A55798] != 0 the chunk
 * model draw 0x42D500 (native) takes its position-only branch: vertex walker 0x42D270 -> 0x42EF90 (type 2Ch, weighted)
 * and polygon interpreter 0x42CF30 -> 0x42E370 (strips). Those two leaves are translated code and the two hottest
 * translated functions of the shadow pass (host sampler: 11 % and 6 % of the pass); their main-pass siblings 0x42ED60 /
 * 0x42E1E0 are natives already (sa2v_native_ninja2.c). The bodies below follow those natives' verified arithmetic.
 *
 * Key: run.cfg shadow_nat=1 (host env SA2V_SHADOW_NAT=1), default 0 = the translated functions, unchanged: the
 * translated bodies are linked renamed tsx_42ef90 / tsx_42e370 (host: same-length Mach-O string patch in
 * tools/profile/build_dispprof.sh; Vita: arm-vita-eabi-objcopy --redefine-sym sub_42ef90=tsx_42ef90 etc., as nsh_46fbc0)
 * and called straight through; the only cost when off is one load + branch per call (~100 calls per frame).
 * Difftest: work/fps-helpers-20261028/display/shadow_native_diff.sh (translated vs native, PC24 / PC53).
 *
 * Precision as in sa2v_native_ninja2.c: PC24 products through mul24 (24-bit rounding at the x87's wide exponent first),
 * PC53 products of two floats are exact in double; float sums are exact either way. FLD/FSTP float copies quiet a
 * signalling NaN as the x87 does (fq below). Not reproduced (dead after the return): x87 register contents (left as
 * found), FOP/FIP, status flags, the callees' frames below the call. */
#include <stdint.h>
#include "sa2v_stripprof.h"
#include "sa2v_wpf.h"
#include "sa2v_skinjob.h"
#include "sa2v_nskin.h"   /* run.cfg ne_skin= (branch native-char2) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
typedef float __attribute__((may_alias, aligned(4))) f32a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
static inline float ldf(const u8 *p) { return *(const f32a *)p; }
static inline void stf(u8 *p, float v) { *(f32a *)p = v; }
static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline int32_t rd16s(const u8 *p) { int16_t v; memcpy(&v, p, 2); return v; }
/* FLD m32 + FSTP m32: the value unchanged except a signalling NaN, which comes back quiet (bit 22 set) */
static inline uint32_t fq(uint32_t v) { return ((v & 0x7FC00000u) == 0x7F800000u && (v & 0x003FFFFFu)) ? v | 0x00400000u : v; }

extern volatile uint32_t sa2v_cur_fn;
#define MARK(va) (sa2v_cur_fn = (va))
static inline int pc24(const u8 *s) { uint16_t cw; memcpy(&cw, s + N_CW, 2); return (cw & 0x300u) == 0; }

int sa2v_shadow_nat;   /* run.cfg shadow_nat= (main.c) / host env SA2V_SHADOW_NAT: bit 1 = 0x42EF90, bit 2 = 0x42E370 (3 = both), bit 4 = 0x42F640 (sa2v_shadownat2.c), bit 8 = 0x42E570 */
#if !defined(__arm__)
__attribute__((constructor)) static void shn_env(void) { const char *e = getenv("SA2V_SHADOW_NAT"); if (e) sa2v_shadow_nat = atoi(e); }
#endif

void sa2v_strip_start_x(unsigned char *s, unsigned char *g, void *r, uint32_t esp, uint32_t ret, uint32_t self);
void sa2v_mm_call_x(unsigned char *s, unsigned char *g, void *r, uint32_t esp, uint32_t ret, uint32_t self);
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_42ef90, tsx_42e370;            /* the translated bodies (renamed) */
static void *e570_nat(void *state, uint32_t pc, void *memory);
__attribute__((weak)) void *tsx_42e570(void *state, uint32_t pc, void *memory) { return e570_nat(state, pc, memory); }   /* shadow_nat bit 8 (strong: the renamed translated body; without it the native runs, exact) */
gfn sub_426cc0, sub_41bcf0, sub_7ab860;
/* host-only call clocks of the costfps natives (tools/costfps/census.c SA2V_CFK_CLOCK=1); nothing on the Vita */
#if !defined(__arm__) && !defined(__vita__)
__attribute__((weak)) uint64_t (*sa2v_cfk_clock)(void); __attribute__((weak)) uint64_t sa2v_cfk_ns[8]; __attribute__((weak)) uint32_t sa2v_cfk_calls[8];   /* (weak defaults, also in sa2v_native_ninja2.c; strong: tools/costfps/census.c) */
#define CFK_T0() const uint64_t cfk_t0_ = sa2v_cfk_clock ? sa2v_cfk_clock() : 0
#define CFK_T1(i) do { if (cfk_t0_) { sa2v_cfk_ns[i] += sa2v_cfk_clock() - cfk_t0_; sa2v_cfk_calls[i]++; } } while (0)
#else
#define CFK_T0() do { } while (0)
#define CFK_T1(i) do { } while (0)
#endif

/* the slow r24 path, as sa2v_native_ninja2.c */
static __attribute__((noinline, cold)) double r24_wide(double v) {
    double a = v < 0 ? -v : v;
    if (!(a - a == 0) || a == 0) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
extern int sa2v_r24x __attribute__((weak));
static inline float mul24(float a, float b) {
    const double p = (double)a * b;
    const double m = p < 0 ? -p : p;
    return (m >= 0x1p-125 || m == 0) ? (float)p : (float)r24_wide(p);
}
/* njCalcPoint 0x426CC0 (a point: translation added), the guest's operation order (= sa2v_native_ninja2.c calc_f/_d) */
static inline void calc_f(const u8 *m, const u8 *v, float out[3]) {
    float x = ldf(m + 0x04) * ldf(v + 4) + ldf(m + 0x00) * ldf(v + 0); x = x + ldf(m + 0x08) * ldf(v + 8);
    float y = ldf(m + 0x10) * ldf(v + 0) + ldf(m + 0x14) * ldf(v + 4); y = y + ldf(m + 0x18) * ldf(v + 8);
    float z = ldf(m + 0x20) * ldf(v + 0) + ldf(m + 0x24) * ldf(v + 4); z = z + ldf(m + 0x28) * ldf(v + 8);
    out[0] = ldf(m + 0x0C) + x; out[1] = ldf(m + 0x1C) + y; out[2] = ldf(m + 0x2C) + z;
}
static inline void calc_d(const u8 *m, const u8 *v, float out[3]) {
    double x = (double)ldf(m + 0x04) * ldf(v + 4) + (double)ldf(m + 0x00) * ldf(v + 0); x = x + (double)ldf(m + 0x08) * ldf(v + 8);
    double y = (double)ldf(m + 0x10) * ldf(v + 0) + (double)ldf(m + 0x14) * ldf(v + 4); y = y + (double)ldf(m + 0x18) * ldf(v + 8);
    double z = (double)ldf(m + 0x20) * ldf(v + 0) + (double)ldf(m + 0x24) * ldf(v + 4); z = z + (double)ldf(m + 0x28) * ldf(v + 8);
    const float fx = (float)x, fy = (float)y, fz = (float)z;
    out[0] = (float)((double)ldf(m + 0x0C) + fx); out[1] = (float)((double)ldf(m + 0x1C) + fy);
    out[2] = (float)((double)ldf(m + 0x2C) + fz);
}

/* guest 0x0042EF90, weighted chunk vertex loop, positions only (the shadow branch's 0x42ED60). In: eax -> {dst base,
 * src, count}; edi the mode; a dword flag at [E+4]; plain `ret`. Source entries 1Ch bytes: position (3 floats), 3
 * unused dwords, then (weight << 16 | index). Per entry: with the flag the position through njCalcPoint with
 * [0x01A557FC] goes to the frame temporaries E-0Ch, -8, -4; without it the 3 position dwords are copied to dst base and
 * the temporaries keep their previous (scaled) values. w = (word >> 16) * (double)(1/255.f) [0x9057C0] -> float (E-10h);
 * the 3 temporaries are scaled by w (each to float); dst base + index * 20h: mode 0 stores them, 1 and 2 add them, others
 * nothing. Registers out: ECX past the last entry; count > 0: EAX the last destination, EDX the scaled z bits (mode 0)
 * or the last weight integer (other modes). Frame: saved EBX/EBP/ESI at E-14h/-18h/-1Ch; with the flag the pushed 0 at
 * E-20h and the return address 0x42EFD3 at E-24h. */
void *sub_42ef90(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_shadow_nat & 1)) return tsx_42ef90(state, pc, memory);
    const uint32_t SELF = 0x42EF90U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    uint32_t src = rd32(g + st + 4);
    const uint32_t dstb = rd32(g + st);
    const int32_t n = (int32_t)rd32(g + st + 8);
    wr32(g + E - 0x14, rd32(s + N_EBX)); wr32(g + E - 0x18, rd32(s + N_EBP)); wr32(g + E - 0x1C, rd32(s + N_ESI));
    if (n > 0) {
        const uint32_t mode = rd32(s + N_EDI);
        const int xform = rd32(g + E + 4) != 0, p24 = pc24(s);
        const u8 *m = g + rd32(g + 0x01A557FCu);
        float t[3];
        for (int k = 0; k < 3; k++) t[k] = ldf(g + E - 0x0C + 4 * k);
        float w = 0;
        uint32_t eax = 0, edx = 0;
        const int wf = (sa2v_wpf & 8) != 0;
        if (wf) { sa2v_wpf_cnt[4]++; for (uint32_t k = 0; k < 8 && (int32_t)k < n; k++) __builtin_prefetch(g + src + 0x1Cu * k, 0, 3); }
        /* skin_job (sa2v_skinjob.h): 1 = split between this thread and the vertex worker, 2 = verify (this loop is the reference) */
        int skj_done = 0, skj_v = 0;
        {
            extern int sa2v_shd_job __attribute__((weak));
            extern int sa2v_vj_post_ef90(uint8_t *, uint32_t, uint32_t, int32_t, uint32_t, int, const uint8_t *) __attribute__((weak));
            if (&sa2v_shd_job && sa2v_shd_job && xform && mode <= 2u && &sa2v_vj_post_ef90 &&
                sa2v_vj_post_ef90(g, dstb, src, n, mode, p24, m)) {
                const u8 *vl = g + src + 0x1Cu * (uint32_t)(n - 1);
                if (p24) calc_f(m, vl, t); else calc_d(m, vl, t);
                const uint32_t word = rd32(vl + 0x18);
                edx = word >> 16;
                w = (float)edx * (1.0f / 255.0f);
                eax = dstb + ((word & 0xFFFFu) << 5);
                if (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) for (int k = 0; k < 3; k++) t[k] = mul24(t[k], w);
                else for (int k = 0; k < 3; k++) t[k] = t[k] * w;
                if (mode == 0) edx = fbits(t[2]);
                src += 0x1Cu * (uint32_t)n;
                skj_done = 1;
            }
        }
        if (!skj_done) {
            extern int sa2v_shd_job __attribute__((weak)); extern void (*sa2v_cpk_sync)(void) __attribute__((weak));
            if (&sa2v_shd_job && sa2v_shd_job && &sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync();
        }
        if (!skj_done && SKJ_WANT(xform, mode, n)) {
            if (sa2v_skin_job == 1) {
                sa2v_skj_out so;
                if (sa2v_skj_run(SKJ_KIND_SHADOW, g, src, n, dstb, mode, p24, m, &so)) {
                    for (int k = 0; k < 3; k++) t[k] = so.t[k];
                    w = so.w; edx = so.word >> 16; eax = dstb + ((so.word & 0xFFFFu) << 5);
                    if (mode == 0) edx = fbits(t[2]);
                    src += 0x1Cu * (uint32_t)n; skj_done = 1;
                }
            } else skj_v = sa2v_skj_vbegin(SKJ_KIND_SHADOW, g, src, n, dstb, mode);
        }
        if (!skj_done && sa2v_nskin_any) {   /* ne_skin (sa2v_nskin.h): the NEON weighted loop; 0 = refused, the loop below runs */
            uint32_t word;
            if (sa2v_nskin_ef90(g, g + dstb, src, n, mode, m, t, &w, &word, (xform ? 0 : 4) | (p24 ? 0 : 8))) {
                edx = mode == 0 ? fbits(t[2]) : word >> 16; eax = dstb + ((word & 0xFFFFu) << 5);
                src += 0x1Cu * (uint32_t)n; skj_done = 1;
            }
        }
        const uint32_t skj_src0 = src;
        if (!skj_done)
        for (int32_t i = 0; i < n; i++) {
            const u8 *v = g + src;
            if (wf) __builtin_prefetch(g + src + 0x1Cu * 8u, 0, 3);
            if (xform) {
                if (p24) calc_f(m, v, t); else calc_d(m, v, t);
            } else {
                u8 *o = g + dstb;
                wr32(o, rd32(v)); wr32(o + 4, rd32(v + 4)); wr32(o + 8, rd32(v + 8));
            }
            const uint32_t word = rd32(g + src + 0x18);
            src += 0x1C;
            edx = word >> 16;
            w = (float)edx * (1.0f / 255.0f);      /* exact product of a 16-bit integer and (double)(1/255.f), one rounding */
            eax = dstb + ((word & 0xFFFFu) << 5);
            if (p24 && !(&sa2v_r24x && sa2v_r24x == 3)) for (int k = 0; k < 3; k++) t[k] = mul24(t[k], w);
            else for (int k = 0; k < 3; k++) t[k] = t[k] * w;
            u8 *o = g + eax;
            if (mode == 0) {
                stf(o, t[0]); stf(o + 4, t[1]); stf(o + 8, t[2]);
                edx = fbits(t[2]);
            } else if (mode == 1 || mode == 2) {
                stf(o, ldf(o) + t[0]); stf(o + 4, ldf(o + 4) + t[1]); stf(o + 8, ldf(o + 8) + t[2]);
            }
        }
        if (skj_v) { sa2v_skj_out ro; for (int k = 0; k < 3; k++) ro.t[k] = t[k]; ro.w = w; ro.word = rd32(g + src - 0x1Cu + 0x18); sa2v_skj_vend(SKJ_KIND_SHADOW, g, skj_src0, n, dstb, mode, p24, m, &ro); }
        if (xform) { wr32(g + E - 0x20, 0); wr32(g + E - 0x24, 0x0042EFD3u); }
        stf(g + E - 0x10, w);
        for (int k = 0; k < 3; k++) stf(g + E - 0x0C + 4 * k, t[k]);
        wr32(s + N_EAX, eax); wr32(s + N_EDX, edx);
    }
    wr32(s + N_ECX, src);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* guest call helpers as sa2v_native_ninja2.c (callee frame built as the guest builds it; all registers read back) */
typedef struct { uint32_t eax, ecx, edx, ebx, ebp, esi, edi; } regs;
static void get_regs(const u8 *s, regs *r) {
    r->eax = rd32(s + N_EAX); r->ecx = rd32(s + N_ECX); r->edx = rd32(s + N_EDX); r->ebx = rd32(s + N_EBX);
    r->ebp = rd32(s + N_EBP); r->esi = rd32(s + N_ESI); r->edi = rd32(s + N_EDI);
}
static void put_regs(u8 *s, const regs *r) {
    wr32(s + N_EAX, r->eax); wr32(s + N_ECX, r->ecx); wr32(s + N_EDX, r->edx); wr32(s + N_EBX, r->ebx);
    wr32(s + N_EBP, r->ebp); wr32(s + N_ESI, r->esi); wr32(s + N_EDI, r->edi);
}
static void gcall(u8 *s, u8 *g, regs *r, uint32_t esp, uint32_t ret, gfn *f, uint32_t va, uint32_t self) {
    wr32(g + esp - 4, ret);
    put_regs(s, r);
    wr32(s + N_ESP, esp - 4);
    f(s, va, g);
    MARK(self);
    get_regs(s, r);
}

/* guest 0x0042E370, chunk strip expansion, positions only (the shadow branch's 0x42E1E0). In: eax the strip list, ebx
 * the vertex array (20h per vertex), [E+4] the strip count (& 3FFFh; counted down, a do-while as the guest). Per strip:
 * count (int16, negative = reversed winding) -> 0x41BCF0(eax = count); for each of |count| entries (int16 index + 4
 * unused bytes) the vertex's 3 position floats are appended at [0x1933EF8] + [0x1933F0C] (offset += 0Ch per vertex);
 * after the strip, when [0x1933F04] > 2 and [0x1933F10] != 0, 0x7AB860(base + [F10], base + [F10] + size, size), size =
 * [[0x174F7E8] + 24h]. FLD/FSTP copies through the frame: [E+4] = y, [E-4] = z of the last vertex (so ECX out = z bits,
 * popped from E-4). Registers out: EAX/EDX as the guest leaves them (callees tracked), EBX unchanged by this code,
 * EBP/ESI/EDI restored from the frame (E-8, E-0Ch, E-10h). */
static void *e370_old(void *state, uint32_t pc, void *memory) {
    (void)pc;
    { extern int sa2v_shd_job __attribute__((weak)); extern void (*sa2v_cpk_sync)(void) __attribute__((weak));
      if (&sa2v_shd_job && sa2v_shd_job && &sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); }
    const uint32_t SELF = 0x42E370U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ecx); wr32(g + E - 8, r.ebp);
    r.ebp = rd32(g + E + 4) & 0x3FFFu;
    wr32(g + E - 0x0C, r.esi); wr32(g + E - 0x10, r.edi);
    r.esi = r.eax;
#ifdef SA2V_STRIPPROF
    const uint64_t sp_call0 = SPR_NOW();
#endif
    do {
#ifdef SA2V_STRIPPROF
        const int sp_on = ((++sa2v_sp_ctr) & 7u) == 0;
        uint64_t sp_t0 = 0, sp_t1 = 0, sp_t2 = 0, sp_t3 = 0;
        if (sp_on) sp_t0 = SPR_NOW();
#endif
        r.edi = (uint32_t)rd16s(g + r.esi); r.eax = r.edi;
        r.esi += 2;
        sa2v_strip_start_x(s, g, &r, E - 0x10, 0x0042E38Du, SELF);
#ifdef SA2V_STRIPPROF
        if (sp_on) sp_t1 = SPR_NOW();
#endif
        if ((int32_t)r.edi < 0) r.edi = 0u - r.edi;
        /* the buffer base and write offset stay in locals over the strip (no call inside the vertex loop; the guest
         * re-reads both each vertex and adds 0Ch to the offset in memory), the offset is written back after it */
        const uint32_t base = rd32(g + 0x01933EF8u);
        uint32_t off = rd32(g + 0x01933F0Cu);
        uint32_t y = 0, z = 0;
        do {
            const uint32_t a = (uint32_t)(rd16s(g + r.esi) << 5) + r.ebx;
            r.edx = off; r.eax = a;
            r.esi += 6;
            y = fq(rd32(g + a + 4)); wr32(g + E + 4, y);
            z = fq(rd32(g + a + 8)); wr32(g + E - 4, z);
            u8 *o = g + base + off;
            wr32(o, fq(rd32(g + a))); wr32(o + 4, y); wr32(o + 8, z);
            r.ecx = base + off + 4;
            off += 0x0Cu;
            r.edi -= 1;
        } while (r.edi != 0);
        wr32(g + 0x01933F0Cu, off);
#ifdef SA2V_STRIPPROF
        if (sp_on) sp_t2 = SPR_NOW();
#endif
        const uint32_t f04 = rd32(g + 0x01933F04u);
        r.ecx = f04 ? f04 - 2 : 0;
        r.eax = rd32(g + rd32(g + 0x0174F7E8u) + 0x24);
        if ((int32_t)r.ecx > 0) {
            r.ecx = rd32(g + 0x01933F10u);
            if (r.ecx) {
                r.edx = rd32(g + 0x01933EF8u);
                wr32(g + E - 0x14, r.eax);
                r.ecx += r.edx; r.eax += r.ecx;
                wr32(g + E - 0x18, r.eax); wr32(g + E - 0x1C, r.ecx);
                sa2v_mm_call_x(s, g, &r, E - 0x1C, 0x0042E42Du, SELF);
            }
        }
#ifdef SA2V_STRIPPROF
        if (sp_on) { sp_t3 = SPR_NOW(); SPR_ADD(1, sp_t1 - sp_t0); SPR_ADD(2, sp_t2 - sp_t1); SPR_ADD(3, sp_t3 - sp_t2); SPR_ADD(4, sp_t3 - sp_t0); }
#endif
        r.ebp -= 1;
    } while (r.ebp != 0);
#ifdef SA2V_STRIPPROF
    SPR_ADD(0, SPR_NOW() - sp_call0);
#endif
    r.edi = rd32(g + E - 0x10); r.esi = rd32(g + E - 0x0C); r.ebp = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* ---- fps-char strip_fuse: the same function with the vertex-buffer globals (0x1933F00..F14, 0x1933EFC) in locals and written back once,
 * the inline 0x41BCF0 / memmove transliterated in place (same stack cells in the same order, same registers out), the vertex loop's
 * dead [E+4] / [E-4] stores done once per strip. run.cfg strip_fuse=0|1|2 (2 = verify against e370_old, STRIPFUSE line). */
int sa2v_strip_fuse;
void (*sa2v_fz_log)(const char *);
int sa2v_fz_fail_alloc;             /* host test: make the next N allocations fail */   /* set by main.c: the first verify skip is logged with its numbers */
unsigned sa2v_strip_fuse_cnt[10];   /* fused calls, verify runs, mismatches, verify skipped (all), skipped by reason: base 0, list scan, vertex size, window too long */
extern int sa2v_strip_inl, sa2v_mm_fast;
void sa2v_mm_core(u8 *g, uint32_t dst, uint32_t src, uint32_t n, uint32_t *pecx, uint32_t *pedx);
/* a memmove call site: ret cell, then the copy with the ECX/EDX the guest path leaves (sa2v_mm_core's contract) */
static inline void fz_mm(u8 *g, uint32_t esp, uint32_t ret, uint32_t *eax, uint32_t *ecx, uint32_t *edx) {
    wr32(g + esp - 4, ret);
    const uint32_t dst = rd32(g + esp), src = rd32(g + esp + 4), n = rd32(g + esp + 8);
    if (sa2v_mm_fast == 1 && (dst & 3u) == 0 && (n & 3u) == 0 && n && n <= 64 && (dst + n <= src || src + n <= dst)) {
        for (uint32_t i = 0; i < n; i += 4) { uint32_t v = rd32(g + src + i); __asm__ volatile("" : "+r"(v)); wr32(g + dst + i, v); }
        const uint32_t q = n >> 2;
        *ecx = q >= 8 ? 0 : q; *edx = 0;
    } else sa2v_mm_core(g, dst, src, n, ecx, edx);
    *eax = dst;
}
static void *e370_fused(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42E370U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t E1 = E - 0x14;                         /* the 0x41BCF0 frame: call from esp E-0x10, return address at E-0x14 */
    wr32(g + E - 4, r.ecx); wr32(g + E - 8, r.ebp);
    r.ebp = rd32(g + E + 4) & 0x3FFFu;
    wr32(g + E - 0x0C, r.esi); wr32(g + E - 0x10, r.edi);
    r.esi = r.eax;
    uint32_t f04 = rd32(g + 0x01933F04u), f0c = rd32(g + 0x01933F0Cu), f10 = rd32(g + 0x01933F10u), f14 = rd32(g + 0x01933F14u);
    uint32_t f00 = rd32(g + 0x01933F00u), fefc = rd32(g + 0x01933EFCu), f08 = rd32(g + 0x01933F08u);
    const uint32_t base = rd32(g + 0x01933EF8u), fmt = rd32(g + 0x0174F7E8u);
    do {
        r.edi = (uint32_t)rd16s(g + r.esi); r.eax = r.edi;
        r.esi += 2;
        /* ---- 0x41BCF0 (sc41_core with E' = E1, globals in locals) ---- */
        wr32(g + E1, 0x0042E38Du);
        wr32(g + E1 - 4, r.ebx); wr32(g + E1 - 8, r.ebp); wr32(g + E1 - 0x0C, r.esi); wr32(g + E1 - 0x10, r.edi);
        {
            uint32_t bx = r.eax, bp = 1, di, ax, cx = 0, dx, si;
            if ((int16_t)bx > 0) di = 0; else { bx = (0u - bx) & 0xFFFFu; di = 1; }
            ax = f04 ? f04 - 2 : 0;
            dx = fmt;
            si = rd32(g + dx + 0x24);
            if (f04 == 0) {
                ax = f0c; f14 = di; f00 = 0; f10 = 0;
                cx = (uint32_t)(int32_t)(int16_t)bx;
                f04 += cx; fefc = 0x98; f08 = ax;
            } else {
                if ((int32_t)ax > 0) {
                    const int odd = (ax & 1) != 0;
                    ax = f0c;
                    wr32(g + E1 - 0x14, si);
                    dx = ax - si;
                    const int two = odd ? di == 0 : di != 0;
                    cx = base;
                    dx += cx; ax += cx;
                    wr32(g + E1 - 0x18, dx); wr32(g + E1 - 0x1C, ax);
                    if (two) {
                        fz_mm(g, E1 - 0x1C, 0x0041BD6Bu, &ax, &cx, &dx);
                        ax = f0c; cx = base;
                        f04 += bp;
                        ax += si;
                        dx = ax - si;
                        wr32(g + E1 - 0x20, si);
                        dx += cx;
                        f0c = ax;
                        wr32(g + E1 - 0x24, dx);
                        ax += cx;
                        wr32(g + E1 - 0x28, ax);
                        fz_mm(g, E1 - 0x28, 0x0041BD93u, &ax, &cx, &dx);
                    } else {
                        fz_mm(g, E1 - 0x1C, 0x0041BDAFu, &ax, &cx, &dx);
                    }
                    f0c += si;
                    f04 += bp;
                }
                ax = f0c;
                cx = fmt;
                f10 = ax;
                f14 = di;
                ax += rd32(g + cx + 0x24);
                f0c = ax;
                ax = f04;
                dx = (uint32_t)(int32_t)(int16_t)bx;
                ax += bp + dx;
                f04 = ax;
            }
            r.eax = ax; r.ecx = cx; r.edx = dx;           /* ebx / ebp / esi / edi come back from the frame = unchanged */
        }
        if ((int32_t)r.edi < 0) r.edi = 0u - r.edi;
        uint32_t off = f0c, y = 0, z = 0;
        wpf_strip(g, base + off, r.edi * 12u, r.esi, 6u, r.ebx, r.edi);
        do {
            const uint32_t a = (uint32_t)(rd16s(g + r.esi) << 5) + r.ebx;
            r.edx = off; r.eax = a;
            r.esi += 6;
            y = fq(rd32(g + a + 4));
            z = fq(rd32(g + a + 8));
            u8 *o = g + base + off;
            wr32(o, fq(rd32(g + a))); wr32(o + 4, y); wr32(o + 8, z);
            r.ecx = base + off + 4;
            off += 0x0Cu;
            r.edi -= 1;
        } while (r.edi != 0);
        wr32(g + E + 4, y); wr32(g + E - 4, z);           /* the guest's FLD/FSTP slots: only the last vertex's values survive */
        f0c = off;
        r.ecx = f04 ? f04 - 2 : 0;
        r.eax = rd32(g + rd32(g + 0x0174F7E8u) + 0x24);
        if ((int32_t)r.ecx > 0) {
            r.ecx = f10;
            if (r.ecx) {
                r.edx = base;
                wr32(g + E - 0x14, r.eax);
                r.ecx += r.edx; r.eax += r.ecx;
                wr32(g + E - 0x18, r.eax); wr32(g + E - 0x1C, r.ecx);
                fz_mm(g, E - 0x1C, 0x0042E42Du, &r.eax, &r.ecx, &r.edx);
            }
        }
        r.ebp -= 1;
    } while (r.ebp != 0);
    wr32(g + 0x01933F04u, f04); wr32(g + 0x01933F0Cu, f0c); wr32(g + 0x01933F10u, f10); wr32(g + 0x01933F14u, f14);
    wr32(g + 0x01933F00u, f00); wr32(g + 0x01933EFCu, fefc); wr32(g + 0x01933F08u, f08);
    r.edi = rd32(g + E - 0x10); r.esi = rd32(g + E - 0x0C); r.ebp = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* 0x42E570 as e370_fused (strip_fuse=1 with shadow_nat bit 8): the vertex-buffer globals in locals, written back once, 0x41BCF0 / memmove inline in place (same stack
 * cells in the same order, same registers out); frame offsets, stride and the strip counter [E+8] as sub_42e570 above. */
static void *e570_fused(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42E570U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    const uint32_t E1 = E - 0x18;                         /* the 0x41BCF0 frame: call from esp E-0x14, return address at E-0x18 */
    wr32(g + E - 4, r.ecx);
    r.ecx = rd32(g + E + 8);
    wr32(g + E - 8, r.ebx); wr32(g + E - 0x0C, r.ebp);
    r.ebp = rd32(g + E + 4);
    wr32(g + E - 0x10, r.esi); r.esi = r.eax;
    r.eax = (r.ecx >> 14) & 3u; r.ecx &= 0x3FFFu;
    wr32(g + E - 0x14, r.edi);
    uint32_t left = r.ecx;                                 /* [E+8], counted down in place by the guest: only its final 0 is written (no callee reads it) */
    r.ebx = r.eax + r.eax + 2u;
    uint32_t f04 = rd32(g + 0x01933F04u), f0c = rd32(g + 0x01933F0Cu), f10 = rd32(g + 0x01933F10u), f14 = rd32(g + 0x01933F14u);
    uint32_t f00 = rd32(g + 0x01933F00u), fefc = rd32(g + 0x01933EFCu), f08 = rd32(g + 0x01933F08u);
    const uint32_t base = rd32(g + 0x01933EF8u), fmt = rd32(g + 0x0174F7E8u);
    do {
        r.edi = (uint32_t)rd16s(g + r.esi); r.eax = r.edi;
        r.esi += 2;
        /* ---- 0x41BCF0 (sc41_core with E' = E1, globals in locals) ---- */
        wr32(g + E1, 0x0042E5A2u);
        wr32(g + E1 - 4, r.ebx); wr32(g + E1 - 8, r.ebp); wr32(g + E1 - 0x0C, r.esi); wr32(g + E1 - 0x10, r.edi);
        {
            uint32_t bx = r.eax, bp = 1, di, ax, cx = 0, dx, si;
            if ((int16_t)bx > 0) di = 0; else { bx = (0u - bx) & 0xFFFFu; di = 1; }
            ax = f04 ? f04 - 2 : 0;
            dx = fmt;
            si = rd32(g + dx + 0x24);
            if (f04 == 0) {
                ax = f0c; f14 = di; f00 = 0; f10 = 0;
                cx = (uint32_t)(int32_t)(int16_t)bx;
                f04 += cx; fefc = 0x98; f08 = ax;
            } else {
                if ((int32_t)ax > 0) {
                    const int odd = (ax & 1) != 0;
                    ax = f0c;
                    wr32(g + E1 - 0x14, si);
                    dx = ax - si;
                    const int two = odd ? di == 0 : di != 0;
                    cx = base;
                    dx += cx; ax += cx;
                    wr32(g + E1 - 0x18, dx); wr32(g + E1 - 0x1C, ax);
                    if (two) {
                        fz_mm(g, E1 - 0x1C, 0x0041BD6Bu, &ax, &cx, &dx);
                        ax = f0c; cx = base;
                        f04 += bp;
                        ax += si;
                        dx = ax - si;
                        wr32(g + E1 - 0x20, si);
                        dx += cx;
                        f0c = ax;
                        wr32(g + E1 - 0x24, dx);
                        ax += cx;
                        wr32(g + E1 - 0x28, ax);
                        fz_mm(g, E1 - 0x28, 0x0041BD93u, &ax, &cx, &dx);
                    } else {
                        fz_mm(g, E1 - 0x1C, 0x0041BDAFu, &ax, &cx, &dx);
                    }
                    f0c += si;
                    f04 += bp;
                }
                ax = f0c;
                cx = fmt;
                f10 = ax;
                f14 = di;
                ax += rd32(g + cx + 0x24);
                f0c = ax;
                ax = f04;
                dx = (uint32_t)(int32_t)(int16_t)bx;
                ax += bp + dx;
                f04 = ax;
            }
            r.eax = ax; r.ecx = cx; r.edx = dx;           /* ebx / ebp / esi / edi come back from the frame = unchanged */
        }
        if ((int32_t)r.edi < 0) r.edi = 0u - r.edi;
        uint32_t off = f0c, y = 0, z = 0;
        wpf_strip(g, base + off, r.edi * 12u, r.esi, r.ebx, r.ebp, r.edi);
        do {
            const uint32_t a = (uint32_t)(rd16s(g + r.esi) << 5) + r.ebp;
            r.edx = off; r.eax = a;
            r.esi += r.ebx;
            y = fq(rd32(g + a + 4));
            z = fq(rd32(g + a + 8));
            u8 *o = g + base + off;
            wr32(o, fq(rd32(g + a))); wr32(o + 4, y); wr32(o + 8, z);
            r.ecx = base + off + 4;
            off += 0x0Cu;
            r.edi -= 1;
        } while (r.edi != 0);
        wr32(g + E + 4, y); wr32(g + E - 4, z);           /* the guest's FLD/FSTP slots: only the last vertex's values survive */
        f0c = off;
        r.ecx = f04 ? f04 - 2 : 0;
        r.eax = rd32(g + rd32(g + 0x0174F7E8u) + 0x24);
        if ((int32_t)r.ecx > 0) {
            r.ecx = f10;
            if (r.ecx) {
                r.edx = base;
                wr32(g + E - 0x18, r.eax);
                r.ecx += r.edx; r.eax += r.ecx;
                wr32(g + E - 0x1C, r.eax); wr32(g + E - 0x20, r.ecx);
                fz_mm(g, E - 0x20, 0x0042E63Du, &r.eax, &r.ecx, &r.edx);
            }
        }
        left -= 1;
    } while (left != 0);
    wr32(g + E + 8, left);
    wr32(g + 0x01933F04u, f04); wr32(g + 0x01933F0Cu, f0c); wr32(g + 0x01933F10u, f10); wr32(g + 0x01933F14u, f14);
    wr32(g + 0x01933F00u, f00); wr32(g + 0x01933EFCu, fefc); wr32(g + 0x01933F08u, f08);
    r.edi = rd32(g + E - 0x14); r.esi = rd32(g + E - 0x10); r.ebp = rd32(g + E - 0x0C); r.ebx = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* guest 0x0042E570, chunk strip expansion with positions only for strip type 40h (costfps 2026-11-16; shadow_nat bit 8): the shadow branch 0x42CF30's
 * sibling of 0x42E370 for strips without UVs (Metal Knuckles' chrome, Ninja / Uekawa Rouge; translated everywhere before). cdecl (vertex array, strip count |
 * skip << 14), eax = the strip list, plain `ret`; entries are an int16 index + 2 * skip words (stride 2 + 2 * skip, VERIFIED: disassembly 0x42E570..0x42E650).
 * Frame (E = entry ESP): [E-4] ecx, [E-8] ebx, [E-0Ch] ebp, [E-10h] esi, [E-14h] edi; [E+8] = the masked strip count, counted down in place. Per strip:
 * 0x41BCF0(eax = count) from ESP E-14h (return 0x42E5A2); per entry the vertex's 3 position dwords appended at [0x1933EF8] + [0x1933F0C] (+= 0Ch) through
 * FLD/FSTP (signalling NaNs come back quiet), whose float temporaries are [E+4] (y) and [E-4] (z) (so EBP is the array, [E+4] is not re-read, and ECX out
 * = the last z bits popped from E-4); after the strip, when [0x1933F04] > 2 and [0x1933F10] != 0: memmove 0x7AB860(base + [F10], base + [F10] + size, size)
 * from ESP E-20h (return 0x42E63D). No begin / flush calls (0x42CF30 does those). Registers out: EAX / EDX as left by the code and its callees, EBX / EBP /
 * ESI / EDI / ECX from the frame. Key bit 8 clear = the translated body (tsx_42e570), unchanged. */
/* guest 0x0042E520, rigid (type 29h) chunk vertex loop, positions only (costfps 2026-11-16; shadow_nat bit 16): the shadow branch 0x42D270's sibling of 0x42E440.
 * In: eax -> {dst, src, count}, ebx the transform flag; plain `ret` (VERIFIED: disassembly 0x42E520..0x42E563). Per vertex (source stride 18h, destination 20h):
 * ebx != 0: njCalcPoint 0x426CC0(eax = [0x1A557FC], ecx = src, edx = dst, pushed 0 = a point), i.e. `push 0` at E-0Ch and the return address 0x42E542 at E-10h
 * (E = entry ESP; esi / edi saved at E-4 / E-8), the call's arithmetic exactly the native sub_426cc0's (sa2v_native_ninja.c calc_f / calc_d: PC24 / PC53; the
 * native leaves its x87 temporaries unwritten, so does this); ebx == 0: the 3 position dwords copied. Registers out: ECX / EDX past the last source / destination
 * vertex, EAX the matrix (flag) or the last copied dword (no flag), unchanged when count <= 0; ESI / EDI restored. Bit 16 clear = the translated body. */
static void *e520_nat(void *state, uint32_t pc, void *memory);
__attribute__((weak)) void *tsx_42e520(void *state, uint32_t pc, void *memory) { return e520_nat(state, pc, memory); }   /* strong: the renamed translated body; without it the native runs (exact) */
typedef struct { uint32_t a, c, d, sp, si, di; } regs_t0_;
unsigned sa2v_shadow520_cnt[2];   /* native calls, vertices */
unsigned sa2v_shadow520_vf[3];   /* shadow_nat bit 32 (verify, host diagnostic): compared calls, mismatches, skipped (too long) */
static void *e520_disp(void *state, uint32_t pc, void *memory);
void *sub_42e520(void *state, uint32_t pc, void *memory) { CFK_T0(); void *r = e520_disp(state, pc, memory); CFK_T1(2); return r; }
static void *e520_disp(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_shadow_nat & 16)) return tsx_42e520(state, pc, memory);
    if (sa2v_shadow_nat & 32) {   /* (without the translated body linked this compares the native with itself) */   /* verify: translated on the live state, then the native on a restored copy; registers, frame cells and slots compared; the translated result kept */
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX), dst = rd32(g + st);
        const int32_t n = (int32_t)rd32(g + st + 8);
        const uint32_t nb = n > 0 ? (uint32_t)n * 0x20u : 0u;
        static u8 d0[0x40000], d1[0x40000]; u8 k0[0x20], k1[0x20];
        if (nb > sizeof d0) { sa2v_shadow520_vf[2]++; return tsx_42e520(state, pc, memory); }
        const regs_t0_ q0 = { rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_ESP), rd32(s + N_ESI), rd32(s + N_EDI) };
        memcpy(d0, g + dst, nb); memcpy(k0, g + E - 0x1C, 0x20);
        tsx_42e520(state, pc, memory);
        const regs_t0_ q1 = { rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_ESP), rd32(s + N_ESI), rd32(s + N_EDI) };
        memcpy(d1, g + dst, nb); memcpy(k1, g + E - 0x1C, 0x20);
        memcpy(g + dst, d0, nb); memcpy(g + E - 0x1C, k0, 0x20);
        wr32(s + N_EAX, q0.a); wr32(s + N_ECX, q0.c); wr32(s + N_EDX, q0.d); wr32(s + N_ESP, q0.sp); wr32(s + N_ESI, q0.si); wr32(s + N_EDI, q0.di);
        e520_nat(state, pc, memory);
        const regs_t0_ q2 = { rd32(s + N_EAX), rd32(s + N_ECX), rd32(s + N_EDX), rd32(s + N_ESP), rd32(s + N_ESI), rd32(s + N_EDI) };
        sa2v_shadow520_vf[0]++;
        /* frame cells: the translated 0x426CC0 also leaves its x87 temporaries at E-1Ch..E-14h (dead; the native sub_426cc0 does not write them): only E-10h..E-4 compared */
        if (memcmp(&q1, &q2, sizeof q1) || memcmp(d1, g + dst, nb) || memcmp(k1 + 0x0C, g + E - 0x10, 0x10)) sa2v_shadow520_vf[1]++;
        memcpy(g + dst, d1, nb); memcpy(g + E - 0x1C, k1, 0x20);
        wr32(s + N_EAX, q1.a); wr32(s + N_ECX, q1.c); wr32(s + N_EDX, q1.d); wr32(s + N_ESP, q1.sp); wr32(s + N_ESI, q1.si); wr32(s + N_EDI, q1.di);
        return memory;
    }
    return e520_nat(state, pc, memory);
}
static void *e520_nat(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x42E520U; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), st = rd32(s + N_EAX);
    uint32_t src = rd32(g + st + 4), dst = rd32(g + st), eax = st;
    const int32_t n = (int32_t)rd32(g + st + 8);
    wr32(g + E - 4, rd32(s + N_ESI)); wr32(g + E - 8, rd32(s + N_EDI));
    const uint32_t mat = rd32(g + 0x01A557FCu);
    sa2v_shadow520_cnt[0]++;
    if (n > 0) {
        sa2v_shadow520_cnt[1] += (uint32_t)n;
        if (rd32(s + N_EBX)) {
            const u8 *m = g + mat; const int p24 = pc24(s);
            extern int sa2v_shd_job __attribute__((weak));
            extern int sa2v_vj_post_e520(uint8_t *, uint32_t, uint32_t, int32_t, int, const uint8_t *) __attribute__((weak));
            if (&sa2v_shd_job && sa2v_shd_job && &sa2v_vj_post_e520 && sa2v_vj_post_e520(g, dst, src, n, p24, m)) {
                src += 0x18u * (uint32_t)n;
                dst += 0x20u * (uint32_t)n;
                wr32(g + E - 0x0C, 0); wr32(g + E - 0x10, 0x0042E542u);
                eax = mat;
                goto e520_done;
            }
            { extern void (*sa2v_cpk_sync)(void) __attribute__((weak));
              if (&sa2v_shd_job && sa2v_shd_job && &sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); }
            for (int32_t i = 0; i < n; i++, src += 0x18u, dst += 0x20u) {
                float r[3];
                if (p24) calc_f(m, g + src, r); else calc_d(m, g + src, r);
                u8 *o = g + dst; stf(o, r[0]); stf(o + 4, r[1]); stf(o + 8, r[2]);
            }
            wr32(g + E - 0x0C, 0); wr32(g + E - 0x10, 0x0042E542u);   /* the last call's pushed 0 and return address */
            eax = mat;
        } else {
            { extern int sa2v_shd_job __attribute__((weak)); extern void (*sa2v_cpk_sync)(void) __attribute__((weak));
              if (&sa2v_shd_job && sa2v_shd_job && &sa2v_cpk_sync && sa2v_cpk_sync) sa2v_cpk_sync(); }
            for (int32_t i = 0; i < n; i++, src += 0x18u, dst += 0x20u) {
                eax = rd32(g + src); wr32(g + dst, eax);
                eax = rd32(g + src + 4); wr32(g + dst + 4, eax);
                eax = rd32(g + src + 8); wr32(g + dst + 8, eax);
            }
        }
    }
e520_done:
    wr32(s + N_EAX, eax); wr32(s + N_ECX, src); wr32(s + N_EDX, dst);
    wr32(s + N_ESP, E + 4);   /* `ret` */
    return memory;
}
unsigned sa2v_shadow570_cnt[4];   /* native calls, strips, vertices */
static void *e570_body(void *state, uint32_t pc, void *memory);
void *sub_42e570(void *state, uint32_t pc, void *memory) { CFK_T0(); void *r = e570_body(state, pc, memory); CFK_T1(1); return r; }
static void *e570_fused(void *state, uint32_t pc, void *memory);
extern int sa2v_strip_fuse;
static void *e570_body(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_shadow_nat & 8)) return tsx_42e570(state, pc, memory);
    return e570_nat(state, pc, memory);
}
static void *e570_nat(void *state, uint32_t pc, void *memory) {
    if (sa2v_strip_fuse == 1) { sa2v_shadow570_cnt[3]++; return e570_fused(state, pc, memory); }
    (void)pc;
    const uint32_t SELF = 0x42E570U; MARK(SELF);
    sa2v_shadow570_cnt[0]++;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    regs r; get_regs(s, &r);
    wr32(g + E - 4, r.ecx);
    r.ecx = rd32(g + E + 8);
    wr32(g + E - 8, r.ebx); wr32(g + E - 0x0C, r.ebp);
    r.ebp = rd32(g + E + 4);
    wr32(g + E - 0x10, r.esi); r.esi = r.eax;
    r.eax = (r.ecx >> 14) & 3u; r.ecx &= 0x3FFFu;
    wr32(g + E - 0x14, r.edi);
    wr32(g + E + 8, r.ecx);
    r.ebx = r.eax + r.eax + 2u;
    uint32_t left;
    do {
        r.edi = (uint32_t)rd16s(g + r.esi); r.eax = r.edi;
        r.esi += 2;
        sa2v_strip_start_x(s, g, &r, E - 0x14, 0x0042E5A2u, SELF);
        if ((int32_t)r.edi < 0) r.edi = 0u - r.edi;
        sa2v_shadow570_cnt[1]++; sa2v_shadow570_cnt[2] += r.edi;
        const uint32_t base = rd32(g + 0x01933EF8u);
        uint32_t off = rd32(g + 0x01933F0Cu), y = 0, z = 0;
        do {
            const uint32_t a = (uint32_t)(rd16s(g + r.esi) << 5) + r.ebp;
            r.edx = off; r.eax = a;
            r.esi += r.ebx;
            y = fq(rd32(g + a + 4)); z = fq(rd32(g + a + 8));
            u8 *o = g + base + off;
            wr32(o, fq(rd32(g + a))); wr32(o + 4, y); wr32(o + 8, z);
            r.ecx = base + off + 4;
            off += 0x0Cu;
            r.edi -= 1;
        } while (r.edi != 0);
        wr32(g + E + 4, y); wr32(g + E - 4, z);           /* the FLD/FSTP temporaries: only the last vertex's values survive */
        wr32(g + 0x01933F0Cu, off);
        const uint32_t f04 = rd32(g + 0x01933F04u);
        r.ecx = f04 ? f04 - 2 : 0;
        r.eax = rd32(g + rd32(g + 0x0174F7E8u) + 0x24);
        if ((int32_t)r.ecx > 0) {
            r.ecx = rd32(g + 0x01933F10u);
            if (r.ecx) {
                r.edx = rd32(g + 0x01933EF8u);
                wr32(g + E - 0x18, r.eax);
                r.ecx += r.edx; r.eax += r.ecx;
                wr32(g + E - 0x1C, r.eax); wr32(g + E - 0x20, r.ecx);
                sa2v_mm_call_x(s, g, &r, E - 0x20, 0x0042E63Du, SELF);
            }
        }
        left = rd32(g + E + 8) - 1u;
        wr32(g + E + 8, left);
    } while (left != 0);
    r.edi = rd32(g + E - 0x14); r.esi = rd32(g + E - 0x10); r.ebp = rd32(g + E - 0x0C); r.ebx = rd32(g + E - 8); r.ecx = rd32(g + E - 4);
    put_regs(s, &r);
    wr32(s + N_ESP, E + 4);
    return memory;
}

/* the dispatcher: 0 = e370_old (the strip_inl / mm_fast code), 1 = fused, 2 = verify (old, restore, fused, compare, keep old) */
static unsigned fz_cap_cur = 0x40000u;
static inline unsigned fz_cap_now(void) { return fz_cap_cur; }
#define FZ_STK 0x60u
#define FZ_BUF_INIT 0x40000u
#define FZ_BUF 0x40000u      /* verify window cap (256 KB per image, one 512 KB allocation, verify mode only) */
void *sub_42e370(void *state, uint32_t pc, void *memory) {
    if (!(sa2v_shadow_nat & 2)) return tsx_42e370(state, pc, memory);
    if (sa2v_strip_fuse == 0) return e370_old(state, pc, memory);
    if (sa2v_strip_fuse == 1) { sa2v_strip_fuse_cnt[0]++; return e370_fused(state, pc, memory); }
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP);
    /* verify window: stack below/at the call, the globals, and the vertex-buffer bytes the call can touch (list scan bound) */
    const uint32_t list = rd32(s + N_EAX), nstrips = rd32(g + E + 4) & 0x3FFFu, base = rd32(g + 0x01933EF8u), f0c = rd32(g + 0x01933F0Cu), f10 = rd32(g + 0x01933F10u);
    const uint32_t vsz = rd32(g + rd32(g + 0x0174F7E8u) + 0x24);
    uint32_t nv = 0, p = list, i;
    for (i = 0; i < nstrips && nv < 0x4000u; i++) { int32_t c = rd16s(g + p); if (c < 0) c = -c; nv += (uint32_t)c; p += 2u + 6u * (uint32_t)c; }
    const uint32_t lo = base + (f10 < f0c ? f10 : f0c), len = (f0c - (f10 < f0c ? f10 : f0c)) + nv * 12u + nstrips * (4u * vsz + 16u) + 64u;
    if (!base || i < nstrips || vsz > 0x100u || len > fz_cap_now()) {
        sa2v_strip_fuse_cnt[3]++; sa2v_strip_fuse_cnt[!base ? 4 : i < nstrips ? 5 : vsz > 0x100u ? 6 : 7]++;
        if (sa2v_strip_fuse_cnt[3] == 1) { char b[160]; snprintf(b, sizeof b, "STRIPFUSE first skip: base %#x nstrips %u scanned %u nv %u vsz %u f0c %u f10 %u len %u", base, nstrips, i, nv, vsz, f0c, f10, len); if (sa2v_fz_log) sa2v_fz_log(b); }
        return e370_old(state, pc, memory);
    }
    /* ONE lazy allocation for both window images, retried a few times; if it never succeeds the call runs the old path (counted), never a NULL copy.
     * (Job 220040 crashed because b0 and b1 were allocated separately: b1 failed, b0 stayed set, the next call copied into the NULL b1.) */
    static u8 *fzbuf; static unsigned fztries, fzcap = FZ_BUF;
    if (!fzbuf && fztries < 4) {
        fztries++; if (fztries > 1) fzcap = FZ_BUF / 4;      /* the first try wants 2 x 256 KB, later tries 2 x 64 KB (small C heap) */
        fzbuf = sa2v_fz_fail_alloc > 0 ? (sa2v_fz_fail_alloc--, (u8 *)0) : (u8 *)malloc(2u * fzcap);
    }
    if (!fzbuf) { sa2v_strip_fuse_cnt[3]++; sa2v_strip_fuse_cnt[8]++; return e370_old(state, pc, memory); }
    fz_cap_cur = fzcap;
    if (len > fzcap) { sa2v_strip_fuse_cnt[3]++; sa2v_strip_fuse_cnt[7]++; return e370_old(state, pc, memory); }
    u8 *const b0 = fzbuf, *const b1 = fzbuf + fzcap;
    static u8 s0[FZ_STK], s1[FZ_STK], g0[0x20], g1[0x20];
    regs q0, q1, q2; get_regs(s, &q0); const uint32_t esp0 = E;
    memcpy(b0, g + lo, len); memcpy(s0, g + E - FZ_STK + 8, FZ_STK); memcpy(g0, g + 0x01933EF8u, 0x20);
    e370_old(state, pc, memory);
    get_regs(s, &q1); const uint32_t esp1 = rd32(s + N_ESP);
    memcpy(b1, g + lo, len); memcpy(s1, g + E - FZ_STK + 8, FZ_STK); memcpy(g1, g + 0x01933EF8u, 0x20);
    memcpy(g + lo, b0, len); memcpy(g + E - FZ_STK + 8, s0, FZ_STK); memcpy(g + 0x01933EF8u, g0, 0x20);
    put_regs(s, &q0); wr32(s + N_ESP, esp0);
    e370_fused(state, pc, memory);
    get_regs(s, &q2); const uint32_t esp2 = rd32(s + N_ESP);
    sa2v_strip_fuse_cnt[1]++;
    if (memcmp(b1, g + lo, len) || memcmp(s1, g + E - FZ_STK + 8, FZ_STK) || memcmp(g1, g + 0x01933EF8u, 0x20) || memcmp(&q1, &q2, sizeof q1) || esp1 != esp2)
        sa2v_strip_fuse_cnt[2]++;
    memcpy(g + lo, b1, len); memcpy(g + E - FZ_STK + 8, s1, FZ_STK); memcpy(g + 0x01933EF8u, g1, 0x20);
    put_regs(s, &q1); wr32(s + N_ESP, esp1);
    return memory;
}
