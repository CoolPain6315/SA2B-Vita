/* sa2v_gcuv.c: gcuv_fast (branch ce60-cecpu, 2026-12-05; run.cfg gcuv_fast=, host SA2V_GCUV_FAST; default 0).
 * 0x41BC60 is the GC renderer's per-vertex UV conversion leaf: AX = UV index, [esp+4] = float scale S. With p = [1933F48h] + index * [1933F4Ch] (two int16):
 *   tv = _ftol((float)p[1] * S), tu = _ftol((float)p[0] * S), out = [1933EF8h] + [1933F0Ch]:
 *   out[0] = (float)(int16)tu * C, out[1] = (float)(int16)tv * C (C = the double at 9057C0h = (float)(1/255) widened), [1933F0Ch] += 8.
 * City Escape calls it ~400 times a frame from 0x41C9B0 (queued car models, 0x494890 from the queue flush 0x493A90), each call translated code plus two
 * calls of the native _ftol. The Vita's BCALL table has 0x494890 at 0.25 ms a frame in normal frames and 1.85 ms in slow (car-smash) frames.
 * The native does the same arithmetic in plain C:
 *   - p * S: the x87 product of an int16 and a float is rounded to the control word's precision. PC24: one float multiply (same single rounding).
 *     PC53 / PC64: exact (16 + 24 bits), a double multiply. _ftol on its SSE2 path ([1D19BA4h] != 0) stores the value as a double (exact here) and
 *     truncates (cvttsd2si): out of range gives 80000000h.
 *   - (int16) * C: C is a float value, so the product has at most 40 bits and x87 (any precision) + the 32-bit store round it once to 24 bits = one
 *     float multiply.
 * Registers as the stock code leaves them: EAX = tu (32 bits), ECX = (int32)p[1] (the saved-ECX slot is the function's local), EDX = (int16)tv; the
 * argument slot [esp+4] holds (int16)tv (the caller drops it). Not reproduced: the integer flags, the x87 status word / the contents of freed x87
 * slots and the guest stack below ESP (all dead: the two call sites 0x41CC9D / 0x41CCB0 continue with `add esp,4`).
 * Stock path: _ftol not on its SSE2 path, a NaN / infinite scale.
 * 1 = on; 2 = verify (native on copies, then the stock code; compares the two floats, the cursor and EAX / ECX / EDX: GCUV line); 3 = verify + mutant. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#if defined(__vita__) || defined(__arm__)
#  include "offsets_vita.h"
#  define GU_CW VITA_FPU_CW
#  define WRAPPED(va) __wrap_sub_##va
#  define REAL(va) __real_sub_##va
#else
#  include "offsets_host.h"
#  define GU_CW HOST_FPU_CW
#  define WRAPPED(va) sub_##va
#  define REAL(va) cpw_##va
#endif
void *REAL(41bc60)(void *, uint32_t, void *);
int sa2v_gcuv_fast;
uint32_t sa2v_gcuv_st[4];   /* native, stock (refused), verify ok, verify bad */
void sa2v_gcuv_dump(void (*sink)(const char *)) {
    char line[160];
    if (!(sa2v_gcuv_st[0] | sa2v_gcuv_st[1])) return;
    snprintf(line, sizeof line, "GCUV key %d: native %u stock %u | verify ok %u bad %u", sa2v_gcuv_fast, sa2v_gcuv_st[0], sa2v_gcuv_st[1], sa2v_gcuv_st[2], sa2v_gcuv_st[3]);
    sink(line);
}
#if !defined(__vita__) && !defined(__arm__)
static void gu_emit(const char *l) { fprintf(stderr, "%s\n", l); }
__attribute__((constructor)) static void gu_init(void) { const char *e = getenv("SA2V_GCUV_FAST"); if (e) sa2v_gcuv_fast = atoi(e); }
#  define GU_TICK() do { if (!((sa2v_gcuv_st[0] + sa2v_gcuv_st[1]) & 0xFFFFu)) sa2v_gcuv_dump(gu_emit); } while (0)   /* (the harness leaves through _exit) */
#else
#  define GU_TICK() do { } while (0)
#endif
typedef struct { uint32_t eax, ecx, edx, fu, fv; } gu_out;
static inline uint32_t gu_ftol(double t) { return (t > -2147483649.0 && t < 2147483648.0) ? (uint32_t)(int32_t)t : 0x80000000u; }
static inline uint32_t gu_fbits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
/* 1 = computed; 0 = stock code */
static inline int gu_calc(const uint8_t *s, const uint8_t *g, uint32_t idx, uint32_t sbits, gu_out *o) {
    if ((sbits & 0x7F800000u) == 0x7F800000u || !gc_rd32(g + 0x01D19BA4u)) return 0;
    float S; memcpy(&S, &sbits, 4);
    const uint32_t p = gc_rd32(g + 0x01933F48u) + (idx & 0xFFFFu) * gc_rd32(g + 0x01933F4Cu);
    const int16_t ru = (int16_t)gc_rd16(g + p), rv = (int16_t)gc_rd16(g + p + 2u);
    uint16_t cw; memcpy(&cw, s + GU_CW, 2);
    uint32_t tu, tv;
    if ((cw & 0x300u) == 0) { const volatile float a = (float)rv * S, b = (float)ru * S; tv = gu_ftol((double)a); tu = gu_ftol((double)b); }
    else { tv = gu_ftol((double)rv * (double)S); tu = gu_ftol((double)ru * (double)S); }
    const float C = 0x1.01010200000000p-8f;   /* 9057C0h: 3F70101020000000 */
    const volatile float fu = (float)(int16_t)tu * C, fv = (float)(int16_t)tv * C;
    o->eax = tu; o->ecx = (uint32_t)(int32_t)rv; o->edx = (uint32_t)(int32_t)(int16_t)tv; o->fu = gu_fbits(fu); o->fv = gu_fbits(fv);
    return 1;
}
void *WRAPPED(41bc60)(void *state, uint32_t pc, void *memory) {
    const int fast = sa2v_gcuv_fast;
    if (__builtin_expect(!fast, 1)) return REAL(41bc60)(state, pc, memory);
    uint8_t *s = (uint8_t *)state, *g = (uint8_t *)memory;
    const uint32_t esp = gc_rd32(s + GC_ESP);
    gu_out o;
    if (!gu_calc(s, g, gc_rd32(s + GC_EAX), gc_rd32(g + esp + 4u), &o)) { sa2v_gcuv_st[1]++; GU_TICK(); return REAL(41bc60)(state, pc, memory); }
    const uint32_t cur = gc_rd32(g + 0x01933F0Cu), out = gc_rd32(g + 0x01933EF8u) + cur;
    if (fast == 3) o.fv ^= 1u;
    if (fast >= 2) {
        void *r = REAL(41bc60)(state, pc, memory);
        const int ok = gc_rd32(g + out) == o.fu && gc_rd32(g + out + 4u) == o.fv && gc_rd32(g + 0x01933F0Cu) == cur + 8u && gc_rd32(s + GC_EAX) == o.eax &&
                       gc_rd32(s + GC_ECX) == o.ecx && gc_rd32(s + GC_EDX) == o.edx && gc_rd32(g + esp + 4u) == o.edx;
        sa2v_gcuv_st[ok ? 2 : 3]++; sa2v_gcuv_st[0]++; GU_TICK();
        return r;
    }
    gc_wr32(g + out, o.fu); gc_wr32(g + out + 4u, o.fv); gc_wr32(g + 0x01933F0Cu, cur + 8u);
    gc_wr32(s + GC_EAX, o.eax); gc_wr32(s + GC_ECX, o.ecx); gc_wr32(s + GC_EDX, o.edx);
    gc_wr32(g + esp + 4u, o.edx);
    gc_wr32(s + GC_ESP, esp + 4u);   /* ret */
    sa2v_gcuv_st[0]++; GU_TICK();
    return memory;
}
