
/* ---- tools/n41c9b0/extra.c: the call macro of the generated body ---- */
gfn sub_41c8a0, sub_421030, sub_41bc60, sub_41be30, sub_422590, sub_4225d0, sub_41c070, sub_421240, sub_7a7e65, sub_7a4b64,
    sub_7ab860, sub_7a613f, sub_7a5974, sub_4210a0, sub_70a520, sub_423920;   /* the direct callees (translated, or natives elsewhere) */
gfn tsx_41c9b0, vsx_41c9b0;   /* the translated body (renamed) and its verify copy (callees renamed v41_X) */
/* ne_41c9b0=2: the native's run records every callee call (n41_rec_call, tail.c) */
static void n41_rec_call(u8 *s, u8 *g, uint32_t va, gfn *fn);
/* a guest call as x86c's CALL (all 16 call sites hand over no x87 values: d0 = d1 = 0, checked by gen.sh), without the preamble's
 * _CIsqrt / leaf hooks (none of these callees); VM = 1 only in the verify instance of the body */
#undef CALL
#define CALL(fn, va, ret, d0, d1) do { \
        { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } \
        wr32(g + (uint32_t)(esp - 4), (ret)); \
        wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx); \
        wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4); \
        if (VM) n41_rec_call(s, g, (va), fn); else fn(s, (va), g); \
        MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; } \
    } while (0)
