/* _CIsqrt (guest 0x8290A0, the MSVC runtime's x87 square root) without the guest call: the direct path of
 * sub_8290a0 (sa2v_native_math.c, which uses this too), for natives that call _CIsqrt (their CALL macro takes it for
 * `call 0x8290a0` with one x87 value in and one out). Included after the file's N_* offsets, u8, rd32/wr32 and r24().
 *
 * cis_direct(s, g, e, v, sw0, ...): e = ESP at _CIsqrt's entry (the slot holding its return address), v = ST0 there,
 * sw0 = the status word there. Applies to a finite x >= +0 or x == -0 under a control word with round-to-nearest and
 * the precision exception masked (the game's 007Fh and 027Fh) while the state's PE flag is clear; returns 0 without
 * touching anything otherwise (the caller then makes the guest call: NaN, infinities, negative x, other control words
 * go through the runtime's own helpers). On success it does what the guest does: SUB ESP,0Ch; FST QWORD [ESP];
 * CALL 0x82C288; CALL 0x8290BD: PUSH EDX; FNSTCW [ESP]; when CW != 027Fh CALL 0x82C215 (FLDCW (CW & 300h) | 7Fh);
 * FSQRT (rounded to the precision field, as the translated code does it) unless x == -0; then [0x17517F8] == 0:
 * ECX = 922E60h and EAX = CW (027Fh) or CW & 20h after FNSTSW AX (the state's status flags become the status word);
 * POP EDX; ADD ESP,0Ch; RET. Every guest stack byte the guest writes is written (0x82C288's own frame excepted: it
 * makes none). Out: *res = ST0, *eax / *ecx / *edx as the guest leaves them, *sw = the status word afterwards. ESP
 * after the return is e + 4. The integer flags are not produced (dead: the callers test none after the call). */
#ifndef SA2V_NATIVE_SQRT_H
#define SA2V_NATIVE_SQRT_H
#ifndef N_SWF
#define N_SWF (N_CW - 32)   /* x87 status flags (FPUStatusFlags: c0 1, c1 3, c2 5, c3 7, pe 9, ..., ie 19) */
#endif
/* run.cfg sqrt_pe= (small-wins 2026-10-29, docs/SMALL_WINS.md): 0 = decline whenever the state's PE flag is set (as before);
 * 1 = also take the direct path with PE set: under CW 027Fh, or with [0x17517F8] != 0, the guest never reads PE; otherwise
 * the guest's FNSTSW at 0x82C2BC sees PE and calls the CRT error handler 0x82C1B7 with EAX = 8 (inexact), which (for a
 * control word with the precision exception masked: always here) only rewrites the stack and returns the same ST0:
 * cis_pe_path reproduces every guest write of that chain (0x82C1B7 -> 0x82E49B -> 0x7BD6FC -> 0x7BDCA0 (FLDPI; FSTP)
 * -> 0x7BDC77 -> 0x7BD8DE -> 0x7A597F); 2 = verify: the callers decline, sub_8290a0 (sa2v_native_math.c) runs both
 * paths and counts mismatches (SQRTPE line). One definition per program (weak: every file that includes this header). */
__attribute__((weak)) int sa2v_sqrt_pe;
__attribute__((weak)) uint32_t sa2v_sqrt_pe_calls;   /* PE-path calls taken (sqrt_pe=1) */
/* the PE path's guest writes (see cis_direct): k = the address space the stack writes go to (g, or a verify copy), r24 = 1
 * when the result was rounded to 24 bits (not needed: the double r is stored as it is); regs = {ebx, ebp, esi, edi} */
static __attribute__((noinline)) void cis_pe_path(u8 *k, const u8 *g, const uint32_t e, const double x, const double r,
                                                  const uint16_t cw, const uint16_t img, const uint32_t ebx,
                                                  const uint32_t ebp, const uint32_t esi, const uint32_t edi) {
    uint64_t xb; memcpy(&xb, &x, 8);
    sa2v_sqrt_pe_calls++;
#define W32(a, v) wr32(k + (uint32_t)(a), (uint32_t)(v))
    W32(e - 0x18u, 0x82C2CEu);                    /* 0x82C2C9 CALL 0x82C1B7 */
    W32(e - 0x1Cu, ebp);                          /* 0x82C1B7 PUSH EBP; EBP = e-1Ch; ESP = e-3Ch */
    W32(e - 0x3Cu, 8u);                           /* [EBP-20h] = EAX (8) */
    memcpy(k + (uint32_t)(e - 0x24u), &r, 8);     /* FSTP QWORD [EBP-8] */
    W32(e - 0x38u, 0x922E60u);                    /* [EBP-1Ch] = ECX */
    W32(e - 0x34u, (uint32_t)xb); W32(e - 0x30u, (uint32_t)(xb >> 32));   /* [EBP-18h], [EBP-14h] = the argument (EBP+10h/14h) */
    W32(e - 0x40u, e - 0x14u); W32(e - 0x44u, e - 0x3Cu); W32(e - 0x48u, 5u);   /* PUSH EAX (&cw); PUSH ECX (&rec); PUSH EDX (5) */
    W32(e - 0x4Cu, 0x82C1E0u);                    /* CALL 0x82E49B */
    W32(e - 0x50u, ebx); W32(e - 0x54u, e - 0x3Cu); W32(e - 0x58u, e - 0x3Cu);   /* PUSH EBX; EBX = e-50h; PUSH ECX x2 */
    const uint32_t B = (e - 0x58u) & ~0xFu;       /* AND ESP,-10h; ADD ESP,4; PUSH EBP: EBP = B */
    W32(B, e - 0x1Cu); W32(B + 4u, 0x82C1E0u);
    const uint32_t ck = rd32(g + 0x917300u);      /* __security_cookie */
    W32(B - 4u, ck ^ B);
    W32(B - 0x8Cu, esi); W32(B - 0x88u, cw); W32(B - 0x90u, edi); W32(B - 0x84u, 0x10u);
    W32(B - 0x94u, cw); W32(B - 0x98u, e - 0x24u); W32(B - 0x9Cu, 0x10u); W32(B - 0xA0u, 0x82E544u);   /* _handle_exc(10h, &res, cw) */
    W32(B - 0xA4u, B); W32(B - 0xA8u, 0x10u); W32(B - 0xBCu, e - 0x50u); W32(B - 0xC0u, e - 0x3Cu);
    W32(B - 0xC4u, 0x20u); W32(B - 0xC8u, 0x7BD8CFu);   /* _set_statfp(20h) */
    W32(B - 0xCCu, B - 0xA4u);
    { const double pi = 3.141592653589793; memcpy(k + (uint32_t)(B - 0xD4u), &pi, 8); }   /* FLDPI; FSTP QWORD [EBP-8] */
    W32(B - 0x94u, cw); W32(B - 0x98u, cw); W32(B - 0x9Cu, 0x82E5A4u);   /* _ctrlfp(cw, FFFFh): [EBP+0Ch] = new cw, below */
    W32(B - 0xA0u, B); W32(B - 0xA4u, img);       /* PUSH EBP; PUSH ECX (20h) + FNSTCW: the low half = img, upper 0 */
    W32(B - 0x94u, 8u); W32(B - 0x98u, 0x82E5C6u); W32(B - 0x9Cu, B);   /* PUSH [ESI] (8); CALL 0x7BD8DE; PUSH EBP */
    W32(B - 0x8Cu, 0x82E5D3u);                    /* CALL 0x7A597F (the cookie check) */
#undef W32
}
static inline __attribute__((always_inline)) int cis_core(const u8 *s, u8 *g, const uint32_t e, const double v,
                                                          const uint16_t sw0, double *res, uint32_t *eax,
                                                          uint32_t *ecx, uint32_t *edx, uint16_t *sw, const uint32_t ebx,
                                                          const uint32_t ebp, const uint32_t esi, const uint32_t edi,
                                                          const int pe_ok) {
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    uint64_t b; memcpy(&b, &v, 8);
    const uint32_t hi = (uint32_t)(b >> 32), lo = (uint32_t)b;
    if ((hi & 0x7FF00000u) == 0x7FF00000u || ((hi >> 31) && (hi != 0x80000000u || lo != 0)) || (cw & 0xC20u) != 0x20u ||
        ((s[N_SWF + 9] & 1u) && !pe_ok))
        return 0;
    memcpy(g + (uint32_t)(e - 0xCu), &v, 8);                          /* FST QWORD [ESP] */
    wr32(g + (uint32_t)(e - 0x10u), 0x8290B0u);                       /* (0x8290AB first, overwritten by the second call) */
    const uint32_t pushed = (*edx & 0xFFFF0000u) | cw;                /* PUSH EDX; FNSTCW [ESP] */
    wr32(g + (uint32_t)(e - 0x14u), pushed);
    uint32_t edx_out = pushed;
    if (cw != 0x27Fu) {
        const uint16_t img = (uint16_t)((cw & 0x300u) | 0x7Fu);      /* 0x82C215's FLDCW image */
        wr32(g + (uint32_t)(e - 0x18u), 0x8290D5u);
        memcpy(g + (uint32_t)(e - 0x12u), &img, 2);
        edx_out = (pushed & 0xFFFFu) | (uint32_t)img << 16;
    }
    double r = v;
    if (!(hi >> 31)) {
        r = __builtin_sqrt(v);
        if ((cw & 0x300u) == 0) r = r24(r);
    }
    uint32_t a = hi;
    uint16_t sw_out = sw0;
    if (rd32(g + 0x017517F8u) == 0) {
        *ecx = 0x922E60u;
        if (cw == 0x27Fu) a = (hi & 0xFFFF0000u) | 0x27Fu;
        else {   /* WAIT; FNSTSW AX (the state's status flags into the status word and AX); AND AX, 20h */
            const u8 *f = s + N_SWF;
            const unsigned pe = f[9] & 1u;
            sw_out = (uint16_t)((sw0 & 0xB8C0u) | (f[1] & 1u) << 8 | (f[3] & 1u) << 9 | (f[5] & 1u) << 10 |
                                (f[7] & 1u) << 14 | pe << 5 | (f[11] & 1u) << 4 | (f[13] & 1u) << 3 | (f[15] & 1u) << 2 |
                                (f[17] & 1u) << 1 | (f[19] & 1u));
            if (!pe) a = hi & 0xFFFF0000u;
            else {   /* sqrt_pe=1: MOV EAX,8; CALL 0x82C1B7 (cis_pe_path); EAX = MOVSX of the CW _ctrlfp read (img),
                      * ECX = the cookie (the check XORs EBP back out) */
                const uint16_t img = (uint16_t)((cw & 0x300u) | 0x7Fu);
                cis_pe_path(g, g, e, v, r, cw, img, ebx, ebp, esi, edi);
                a = (uint32_t)(int32_t)(int16_t)img;
                *ecx = rd32(g + 0x917300u);
            }
        }
    }
    *res = r; *eax = a; *edx = edx_out; *sw = sw_out;
    return 1;
}
static inline __attribute__((always_inline)) int cis_direct(const u8 *s, u8 *g, const uint32_t e, const double v,
                                                            const uint16_t sw0, double *res, uint32_t *eax,
                                                            uint32_t *ecx, uint32_t *edx, uint16_t *sw, const uint32_t ebx,
                                                            const uint32_t ebp, const uint32_t esi, const uint32_t edi) {
    return cis_core(s, g, e, v, sw0, res, eax, ecx, edx, sw, ebx, ebp, esi, edi, sa2v_sqrt_pe == 1);
}
#endif
