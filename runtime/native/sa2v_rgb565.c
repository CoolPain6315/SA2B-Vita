/* guest 0x00420F10: RGB565 pack, native (chao-fps, 2026-11-05). Vita sampler: 0x420F10 is 3.9 % of the samples in the Chao race (2.8 + 1.1 %),
 * 0.8 % in the Neutral garden; the translated version carries the lifted call protocol around ten integer operations.
 * In: AL = the 6-bit channel's byte, cdecl args [ESP+4], [ESP+8] = the two 5-bit channel bytes (only the low byte of each is read); each
 * channel c becomes c*K/255 by the compiler's signed magic division (K = 63 / 31 / 31). Out: AX = (q63(al)&3F | q31(a1)<<6)<<5 | q31(a2)&1F,
 * the upper 16 bits of EAX 0; ECX = a2*31, EDX = the third division's shifted high product; ESI restored; ESP = E + 4 (plain ret); the
 * guest's `push esi` leaves ESI at [E-4] (dead stack memory, written identically). Pure integer.
 * Key: run.cfg rgb_nat= (sa2v_rgb_nat): 0 = the translated function (default), 1 = this native, 2 = verify (the native's result is computed
 * first, then the translated function runs for real and its registers and [E-4] are compared; "RGBNAT" lines in the log).
 * Host check: tools/x87sem/difftest/rgb565_native_diff.sh (all 256 values per channel + random registers/stack, native vs translated). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__arm__)
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));   /* Vita log.txt; stderr on the host */
#define NATLOG(...) do { char nl_[640]; snprintf(nl_, sizeof nl_, __VA_ARGS__); if (sa2v_d3d9_diag_log) sa2v_d3d9_diag_log(nl_); } while (0)
#else
#define NATLOG(...) do { fprintf(stderr, __VA_ARGS__); fputc(10, stderr); } while (0)
#endif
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
#endif
typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }
extern volatile uint32_t sa2v_cur_fn;
void *tsx_420f10(void *state, uint32_t pc, void *memory);   /* the translated body (renamed, CMake sa2v_tsx_gen) */
int sa2v_rgb_nat;
static uint32_t rgb_calls, rgb_bad;

static inline uint32_t rgb_div255(uint32_t x, uint32_t *edx) {
    const int64_t p = (int64_t)(int32_t)0x80808081u * (int32_t)x;
    const int32_t e = (int32_t)((uint32_t)(p >> 32) + x) >> 7;
    *edx = (uint32_t)e;
    return (uint32_t)e + ((uint32_t)e >> 31);
}
typedef struct { uint32_t eax, ecx, edx, esp, esi_slot; } rgb_out;
static inline void rgb_calc(const u8 *s, const u8 *g, rgb_out *o) {
    const uint32_t E = rd32(s + N_ESP), al = rd32(s + N_EAX) & 0xFFu;
    const uint32_t a1 = rd32(g + (uint32_t)(E + 4u)) & 0xFFu, a2 = rd32(g + (uint32_t)(E + 8u)) & 0xFFu;
    uint32_t edx;
    const uint32_t q0 = rgb_div255(al * 63u, &edx), q1 = rgb_div255(a1 * 31u, &edx), q2 = rgb_div255(a2 * 31u, &edx);
    o->eax = ((((q0 & 0x3Fu) | (q1 << 6)) << 5) | (q2 & 0x1Fu)) & 0xFFFFu;
    o->ecx = a2 * 31u; o->edx = edx; o->esp = E + 4u; o->esi_slot = rd32(s + N_ESI);
}
void *sub_420f10(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!sa2v_rgb_nat) return tsx_420f10(state, pc, memory);
    rgb_out o; rgb_calc(s, g, &o);
    const uint32_t E = rd32(s + N_ESP);
    if (sa2v_rgb_nat == 2) {   /* verify: the translated function runs for real */
        const uint32_t ebx = rd32(s + N_EBX), ebp = rd32(s + N_EBP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
        void *r = tsx_420f10(state, pc, memory);
        const int bad = rd32(s + N_EAX) != o.eax || rd32(s + N_ECX) != o.ecx || rd32(s + N_EDX) != o.edx || rd32(s + N_ESP) != o.esp ||
                        rd32(g + (uint32_t)(E - 4u)) != o.esi_slot || rd32(s + N_EBX) != ebx || rd32(s + N_EBP) != ebp ||
                        rd32(s + N_ESI) != esi || rd32(s + N_EDI) != edi;
        rgb_calls++;
        if (bad) { rgb_bad++; if (rgb_bad <= 10) NATLOG("RGBNAT MISMATCH #%u eax %08x/%08x ecx %08x/%08x edx %08x/%08x", rgb_bad, rd32(s + N_EAX), o.eax, rd32(s + N_ECX), o.ecx, rd32(s + N_EDX), o.edx); }
        if ((rgb_calls & 0xFFFFu) == 1u) NATLOG("RGBNAT calls %u mismatches %u", rgb_calls, rgb_bad);
        return r;
    }
    sa2v_cur_fn = 0x420f10u;
    wr32(g + (uint32_t)(E - 4u), o.esi_slot);
    wr32(s + N_EAX, o.eax); wr32(s + N_ECX, o.ecx); wr32(s + N_EDX, o.edx); wr32(s + N_ESP, o.esp);
    return memory;
}
