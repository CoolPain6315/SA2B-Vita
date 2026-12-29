/* sa2v_guestcall.h: helpers for native wrappers of translated guest functions (mods: charsel, skins, bootstage).
 *
 * A wrapper has the translated-function signature void *sub_X(void *state, uint32_t pc, void *memory): `state` is the
 * guest register file, `memory` the guest address space (VA v = memory + v). On entry ESP points at the guest return
 * address. To replace the function natively: do the work, put the result in EAX, ESP += 4 (pop the return address,
 * the caller cleans cdecl arguments) and return `memory` (gc_return below), as sa2v_bootstage.c's save skip does.
 *
 * gc_call: call any guest function with a usercall register set (EAX/ECX/EDX/EBX/ESI/EDI as given, the rest kept)
 * and up to 4 stack dwords (cdecl), on a scratch stack 0x140 bytes below the current ESP (16-aligned). Every GPR is
 * restored afterwards; the result is EAX. */
#ifndef SA2V_GUESTCALL_H
#define SA2V_GUESTCALL_H
#include <stdint.h>
#include <string.h>

#if defined(__arm__)
#  include "offsets_vita.h"
#  define GC_EAX VITA_EAX
#  define GC_ECX VITA_ECX
#  define GC_EDX VITA_EDX
#  define GC_EBX VITA_EBX
#  define GC_ESI VITA_ESI
#  define GC_EDI VITA_EDI
#  define GC_EBP VITA_EBP
#  define GC_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define GC_EAX HOST_EAX
#  define GC_ECX HOST_ECX
#  define GC_EDX HOST_EDX
#  define GC_EBX HOST_EBX
#  define GC_ESI HOST_ESI
#  define GC_EDI HOST_EDI
#  define GC_EBP HOST_EBP
#  define GC_ESP HOST_ESP
#endif

typedef uint32_t __attribute__((may_alias, aligned(1))) gc_u32u;
typedef uint16_t __attribute__((may_alias, aligned(1))) gc_u16u;
static inline uint32_t gc_rd32(const void *p) { return *(const gc_u32u *)p; }
static inline void gc_wr32(void *p, uint32_t v) { *(gc_u32u *)p = v; }
static inline uint16_t gc_rd16(const void *p) { return *(const gc_u16u *)p; }
static inline void gc_wr16(void *p, uint16_t v) { *(gc_u16u *)p = v; }
#define GM8(g, va)  (((uint8_t *)(g))[(va)])
#define GM32(g, va) gc_rd32((uint8_t *)(g) + (va))

uint32_t sa2v_glue_call_on(void *state, uint32_t fn, unsigned nargs, const uint32_t *args);

/* which registers gc_call sets */
enum { GC_SET_EAX = 1, GC_SET_ECX = 2, GC_SET_EDX = 4, GC_SET_EBX = 8, GC_SET_ESI = 16, GC_SET_EDI = 32 };
typedef struct { unsigned set; uint32_t eax, ecx, edx, ebx, esi, edi; } gc_regs;

static inline uint32_t gc_call(void *state, uint32_t fn, const gc_regs *r, unsigned nargs, const uint32_t *args) {
    uint8_t *s = (uint8_t *)state;
    static const int regs[] = {GC_EAX, GC_ECX, GC_EDX, GC_EBX, GC_ESI, GC_EDI, GC_EBP, GC_ESP};
    uint32_t saved[8];
    for (int i = 0; i < 8; i++) saved[i] = gc_rd32(s + regs[i]);
    if (r) {
        if (r->set & GC_SET_EAX) gc_wr32(s + GC_EAX, r->eax);
        if (r->set & GC_SET_ECX) gc_wr32(s + GC_ECX, r->ecx);
        if (r->set & GC_SET_EDX) gc_wr32(s + GC_EDX, r->edx);
        if (r->set & GC_SET_EBX) gc_wr32(s + GC_EBX, r->ebx);
        if (r->set & GC_SET_ESI) gc_wr32(s + GC_ESI, r->esi);
        if (r->set & GC_SET_EDI) gc_wr32(s + GC_EDI, r->edi);
    }
    gc_wr32(s + GC_ESP, (saved[7] - 0x140u) & ~0xFu);
    const uint32_t eax = sa2v_glue_call_on(state, fn, nargs, args);
    for (int i = 0; i < 8; i++) gc_wr32(s + regs[i], saved[i]);
    return eax;
}
/* cdecl f(a0) */
static inline uint32_t gc_call1(void *state, uint32_t fn, uint32_t a0) { return gc_call(state, fn, NULL, 1, &a0); }
/* usercall f(EAX = a) */
static inline uint32_t gc_call_eax(void *state, uint32_t fn, uint32_t a) { gc_regs r = { GC_SET_EAX, a }; return gc_call(state, fn, &r, 0, NULL); }
/* thiscall-like f(ECX = a) */
static inline uint32_t gc_call_ecx(void *state, uint32_t fn, uint32_t a) { gc_regs r = { GC_SET_ECX, 0, a }; return gc_call(state, fn, &r, 0, NULL); }

/* finish a natively replaced guest function: EAX = result, pop the return address */
static inline void *gc_return(void *state, void *memory, uint32_t eax) {
    uint8_t *s = (uint8_t *)state;
    gc_wr32(s + GC_EAX, eax);
    gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);
    return memory;
}

/* a guest string (<= 0xE0 bytes) in the free area between the current ESP and gc_call's scratch stack, which starts
 * 0x140 below ESP: callees only push below their start, so the string survives the call. One string per call. */
static inline uint32_t gc_put_string(void *state, void *memory, const char *str) {
    const uint32_t esp = gc_rd32((uint8_t *)state + GC_ESP);
    const uint32_t b = (esp - 0x130u) & ~0xFu;
    size_t n = strlen(str); if (n > 0xDF) n = 0xDF;
    memcpy((uint8_t *)memory + b, str, n); ((uint8_t *)memory)[b + n] = 0;
    return b;
}
#endif
