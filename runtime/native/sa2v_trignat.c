/* sa2v_trignat.c: exact native of the MSVC runtime's x87 atan2 entry 0x859B6A (traffic-camera helper 2026-10-29,
 * docs/TRAFFIC_CAMERA.md).
 *
 * Why: the camera callback 0x4EB8E0, the traffic cars 0x5DE0B0 and Sonic's collision call atan2 ~52 times per game tick
 * from translated code (host objprof split, work/tc/objprof_trig.log) plus the calls the land-query / surface natives
 * make; each translated call runs the whole CRT wrapper (FNSTCW/FLDCW twice, two FXAMs, an xlat class table and an
 * indirect JMP through the 0x938B70 descriptor, the error-check tail 0x859F1A) around one FPATAN.
 *
 * Path reproduced (both x87 arguments normal numbers; anything else takes the translated code, tsx_859b6a):
 *   859B6A mov edx,938B70h; jmp 859E50: push ebp; mov ebp,esp; add esp,-2D0h; push ebx; fnstcw [ebp-A4h];
 *          [918314h] == 0 -> fst qword [ebp-86h] = ST1, fst qword [ebp-7Eh] = ST0
 *   82C037 [938B7Eh] != 5 -> bx = 133Fh; [ebp-A2h] = bx; fldcw (PC64, RC nearest); ebx = 922EFCh; fxam ST0;
 *          [ebp-94h] = edx; fnstsw [ebp-A0h]; [ebp-90h] = 0; fxam ST1 (via fxch); fnstsw; cl/ch = the two images'
 *          high bytes, shl/sar/rol, xlat (class 0 = normal), and ecx,404h; jmp [938B80h] = 85A34C
 *   85A34C [ebp-90h] = -2; fabs both; fpatan; ST0 < 0: fldpi; fsubrp; ST1 < 0: fchs; ret (to 859E70)
 *   859E70 or byte [ebp-2C8h],3; call 859F1A: [17517F8h] == 0 -> fst qword [ebp-2D0h]; al = -2 -> 859F7A: the
 *          result's exponent field is neither 0 nor 7FFh -> 859F4D: CW & 20h (precision masked) -> 859F72: fldcw
 *          [ebp-A4h]; ret; pop ebx; leave; ret
 * Every guest stack byte the translated path writes is written here (below ESP: dead after the return, written anyway so
 * the verify mode can compare the whole frame). The integer flags are not produced (dead: callers test none after the
 * call; the x86c natives make the same assumption).
 * Conditions for the native path (else tsx_859b6a, the translated function, runs unchanged): control word RC = nearest
 * and PM set (the game's 007Fh / 027Fh), [938B7Eh] != 5, [17517F8h] == 0, ST0 and ST1 normal, result exponent field
 * not 0 / 7FFh. FPATAN is the translator's own: sa2_df80_atan2 (the double-mode shim, libm atan2 at round-to-nearest).
 *
 * Key: run.cfg trig_nat= (host env SA2V_TRIG_NAT), default 0 = translated, unchanged: 1 = native atan2, 2 = verify
 * (each call: the native on a copy of the state and the guest frame, then the translated code on the real state;
 * compared: the 8 registers, CW, SW, x87 status flags, the 8 x87 slots, guest bytes [ESP-2E0h, ESP+4); the translated
 * result is kept). TRIGNAT line at stop. 0/1 can switch at any time (a pure function): live A/B "trig_nat".
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
#  define N_SW  VITA_FPU_SW
#  define N_ST0 VITA_ST0
#  define N_STS VITA_ST_STRIDE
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
#  define N_SW  HOST_FPU_SW
#  define N_ST0 HOST_ST0
#  define N_STS HOST_ST_STRIDE
#endif
#define N_SWF (N_CW - 32)   /* x87 status flags (FPUStatusFlags: c0 1, c1 3, c2 5, c3 7, pe 9, ue 11, oe 13, ze 15, de 17, ie 19) */

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_859b6a;                        /* the translated 0x859B6A (lifted object, symbol renamed) */
double sa2_df80_atan2(double, double); /* the translator's FPATAN (double-mode shim) */
extern volatile uint32_t sa2v_cur_fn;

int sa2v_trig_nat;                     /* run.cfg trig_nat= / host env SA2V_TRIG_NAT */
static uint32_t tn_fast, tn_slow, tn_ver, tn_mism, tn_mfield;   /* counters (main thread; verify: also per field) */
static uint32_t tn_why[4];
#if !defined(__arm__)
static uint32_t tn_fediff, tn_fe_or;   /* host: verify also compares the host FP exception flags */
#endif   /* slow-path reasons: control word / globals, ST0 not normal, ST1 not normal, result */
static uint32_t tn_first_field = 0xFFFFFFFFu, tn_first_off;

static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }
static inline void wr16(u8 *p, uint32_t v) { const uint16_t w = (uint16_t)v; memcpy(p, &w, 2); }
static inline int normal_d(double v) {
    uint64_t b; memcpy(&b, &v, 8);
    const uint32_t ex = (uint32_t)(b >> 52) & 2047u;
    return ex != 0 && ex != 2047u;
}

/* the native path; returns 0 (nothing written) when its conditions do not hold */
#if !defined(__arm__)
#include <math.h>
#include <time.h>
#include <fenv.h>
static int tn_mut;
#endif
static inline int is_zero_d(double v) { uint64_t b; memcpy(&b, &v, 8); return (b << 1) == 0; }
static inline __attribute__((always_inline)) int atan2_direct(u8 *s, u8 *g) {
    uint16_t cw, sw0; memcpy(&cw, s + N_CW, 2); memcpy(&sw0, s + N_SW, 2);
    if ((cw & 0xC20u) != 0x20u || g[0x938B7Eu] == 5 || rd32(g + 0x17517F8u) != 0) { tn_why[0]++; return 0; }
    const unsigned t0 = (sw0 >> 11) & 7u, t1 = (t0 + 1u) & 7u;
    u8 *p0 = s + N_ST0 + N_STS * t0, *p1 = s + N_ST0 + N_STS * t1;
    double x, y; memcpy(&x, p0, 8); memcpy(&y, p1, 8);   /* ST0 = x, ST1 = y: atan2(y, x) */
    /* case A: both normal (handler 85A34C); case B: ST1 == +-0 and ST0 normal or +-0 (handler 85A3A5: FXAM gives C1 = 0
     * for a zero, so its sign is lost: the result is pi when ST0 is a negative normal, else +0; [ebp-90h] stays 0 and the
     * exponent test of 859F7A is not made) */
    const int zx = is_zero_d(x), zy = is_zero_d(y);
    if (!normal_d(y) && !zy) { tn_why[2]++; return 0; }
    if (!normal_d(x) && !zx) { tn_why[1]++; return 0; }
    /* case C: ST0 == +-0, ST1 normal (handler 85A3C8: pop x; mov cl,ch; call 85A39C: pop y, fld tbyte [922EEAh] = pi/2;
     * 82C193: fchs when y < 0) */
    const int zc = zx && !zy;
    if (zc && memcmp(g + 0x922EEAu, "\x35\xc2\x68\x21\xa2\xda\x0f\xc9\xff\x3f", 10)) { tn_why[1]++; return 0; }
    const double pi = 3.141592653589793115997963468544185161590576171875;   /* FLDPI at RC nearest: 400921FB54442D18h */
    const int sx = !zx && __builtin_signbit(x) != 0, sy = !zy && __builtin_signbit(y) != 0;
    const double ax = sx ? -x : x;
    double r;
    if (zc) {
        r = 1.5707963267948965579989817342720925807952880859375;   /* the f80 pi/2 as a double (3FF921FB54442D18h) */
        if (sy) r = -r;
    } else if (!zy) {
        const double ay = sy ? -y : y;
        r = sa2_df80_atan2(ay, ax);
        if (sx) r = pi - r;      /* fldpi; fsubrp st(1),st at PC64: the double subtraction */
        if (sy) r = -r;
        uint64_t rb; memcpy(&rb, &r, 8);
        const uint32_t ex = (uint32_t)(rb >> 48) & 0x7FF0u;
        if (ex == 0 || ex == 0x7FF0u) { tn_why[3]++; return 0; }
    } else r = sx ? pi : 0.0;    /* fstp st(0); fstp st(0); fldpi / fldz */
    /* commit: guest frame (e = ESP at entry, holding the return address; ebp = e - 4) */
    const uint32_t e = rd32(s + N_ESP), ebp0 = rd32(s + N_EBP), ebx0 = rd32(s + N_EBX);
    wr32(g + (uint32_t)(e - 4u), ebp0);                                    /* push ebp */
    wr32(g + (uint32_t)(e - 0x2D8u), ebx0);                                /* push ebx */
    wr16(g + (uint32_t)(e - 0xA8u), cw);                                   /* fnstcw [ebp-A4h] */
    if (rd32(g + 0x918314u) == 0) {                                         /* fst qword [ebp-86h] / [ebp-7Eh] */
        memcpy(g + (uint32_t)(e - 0x8Au), &y, 8); memcpy(g + (uint32_t)(e - 0x82u), &x, 8);
    }
    wr16(g + (uint32_t)(e - 0xA6u), 0x133Fu);                              /* [ebp-A2h] = bx */
    wr32(g + (uint32_t)(e - 0x98u), 0x938B70u);                            /* [ebp-94h] = edx */
    /* FXAM ST1 (normal): c0 0, c1 sign, c2 1, c3 0; FNSTSW: the flags into the status word image */
    u8 *f = s + N_SWF;
    f[1] = 0; f[3] = (u8)sy; f[5] = (u8)!zy; f[7] = (u8)zy;   /* (a zero: c0 0, c1 0, c2 0, c3 1) */
    const uint16_t img = (uint16_t)((sw0 & 0xB8C0u) | (f[1] & 1u) << 8 | (f[3] & 1u) << 9 | (f[5] & 1u) << 10 |
                                    (f[7] & 1u) << 14 | (f[9] & 1u) << 5 | (f[11] & 1u) << 4 | (f[13] & 1u) << 3 |
                                    (f[15] & 1u) << 2 | (f[17] & 1u) << 1 | (f[19] & 1u));
    wr16(g + (uint32_t)(e - 0xA4u), img);                                  /* fnstsw [ebp-A0h] (the second) */
    g[(uint32_t)(e - 0x94u)] = (zy || zc) ? 0u : 0xFEu;                     /* [ebp-90h] = 0, then -2 (case A) */
    if (zc) wr32(g + (uint32_t)(e - 0x2E0u), 0x85A3D3u);                    /* call 85A39C */
    wr32(g + (uint32_t)(e - 0x2DCu), 0x859E7Cu);                           /* return addresses of the two calls */
    g[(uint32_t)(e - 0x2CCu)] |= 3u;                                        /* or byte [ebp-2C8h], 3 */
    memcpy(g + (uint32_t)(e - 0x2D4u), &r, 8);                             /* fst qword [ebp-2D0h] */
    /* x87: case A: slot t0 = |x| (or pi after fldpi), case B: x stays; slot t1 = the result; TOP + 1 */
    if (!zy && !zc) { const double lo = sx ? pi : ax; memcpy(p0, &lo, 8); }
    memcpy(p1, &r, 8);
    wr16(s + N_SW, (uint16_t)((img & ~0x3800u) | (t1 << 11)));
    wr32(s + N_EAX, 0x20u);                                                 /* mov ax,[ebp-A4h]; and ax,20h (upper half 0) */
    wr32(s + N_ECX, zc ? (sy ? 0x404u : 0u) : (sx ? 4u : 0u) | (sy ? 0x400u : 0u));   /* case C: mov cl,ch */
    wr32(s + N_EDX, 0x938B70u);
    wr32(s + N_ESP, e + 4u);
#if !defined(__arm__)
    if (tn_mut) {   /* host mutation check of the verify compare (SA2V_TRIG_MUT=1..5): each must be caught */
        if (tn_mut == 1) { r = nextafter(r, 9.0); memcpy(p1, &r, 8); }
        else if (tn_mut == 2) s[N_SW + 1] ^= 2u;
        else if (tn_mut == 3) g[(uint32_t)(e - 0x2CCu)] ^= 4u;
        else if (tn_mut == 4) p0[0] ^= 1u;
        else if (tn_mut == 5) s[N_SWF + 3] ^= 1u;
    }
#endif
    return 1;
}

/* ---- acos 0x86BF10 / asin 0x86BC80 (x87 path; [1D18A5Ch] == 0, i.e. no SSE2 dispatch) ----
 * 86BF10 cmp [1D18A5Ch],0 / je 86BF4B: sub esp,0Ch; fst qword [esp]; call 82C288 (eax = hi & 7FF00000h, ZF on
 * NaN/inf); call 86BF68: push edx; fnstcw [esp]; cw != 027Fh -> call 82C215 (fldcw (cw & 300h) | 7Fh, its image in the
 * upper half of the pushed slot); |x| < 1 (exponent field < 3FFh): fld1; fadd st,st(1); fld1; fsub st,st(2); fmulp;
 * fsqrt (each rounded to the precision field); acos: fxch; fpatan = atan2(s, x) / asin: fpatan = atan2(x, s);
 * x == +-1: fstp; acos fldpi (x < 0) / fldz, asin fld tbyte pi/2, fchs when x < 0;
 * tail ([17517F8h] == 0): edx = 0Dh / 0Eh, ecx = 1751570h / 1751560h, 82C2AB: cw == 027Fh -> EAX low = 027Fh, else
 * WAIT; FNSTSW AX (the status flags into the status word), AND AX,20h (PE: must be 0 here, else the error call:
 * translated), fldcw [esp]; pop edx; ret; add esp,0Ch; ret. Same frame as _CIsqrt (sa2v_native_sqrt.h cis_direct). */
static inline __attribute__((always_inline)) double tn_r24(double v) {   /* the translator's PC24 rounding (logic3 r24) */
    uint64_t b; memcpy(&b, &v, 8);
    if (((uint32_t)(b >> 52) & 2047u) - 898u < 251u) return (double)(float)v;
    if ((b & UINT64_C(0x7fffffffffffffff)) == 0) return v;
    double a = v < 0 ? -v : v;
    if (!(a - a == 0)) return v;
    double scale = 1;
    for (int i = 0; i < 9 && a >= 0x1p126; i++) { v *= 0x1p-128; a *= 0x1p-128; scale *= 0x1p128; }
    for (int i = 0; i < 9 && a < 0x1p-125; i++) { v *= 0x1p128; a *= 0x1p128; scale *= 0x1p-128; }
    if (!(a >= 0x1p-125 && a < 0x1p126)) return v * scale;
    return (double)(float)v * scale;
}
#ifndef TN_AC_ONE
#define TN_AC_ONE 0
#endif
static uint32_t ac_why[2][3];   /* [acos/asin][control word / globals, argument domain, PE set] */
static inline __attribute__((always_inline)) int asincos_direct(u8 *s, u8 *g, const int is_acos, const int pro) {
    const int k = !is_acos;
    uint16_t cw, sw0; memcpy(&cw, s + N_CW, 2); memcpy(&sw0, s + N_SW, 2);
    /* only the game's control words: the translated path itself traps under others (host stress, CW 037Fh) */
    if ((cw != 0x7Fu && cw != 0x27Fu) || (rd32(g + 0x1D18A5Cu) != 0) != pro || rd32(g + 0x17517F8u) != 0) { ac_why[k][0]++; return 0; }
    if (s[N_SWF + 9] & 1u) { ac_why[k][2]++; return 0; }
    const unsigned t0 = (sw0 >> 11) & 7u, tm1 = (t0 + 7u) & 7u, tm2 = (t0 + 6u) & 7u;
    u8 *p0 = s + N_ST0 + N_STS * t0, *pm1 = s + N_ST0 + N_STS * tm1, *pm2 = s + N_ST0 + N_STS * tm2;
    double x; memcpy(&x, p0, 8);
    uint64_t b; memcpy(&b, &x, 8);
    const uint32_t hi = (uint32_t)(b >> 32), lo = (uint32_t)b, ex = hi & 0x7FF00000u;
    const int pc24 = (cw & 0x300u) == 0, pc64 = (cw & 0x300u) == 0x300u;
    #define TR(v) (pc24 ? tn_r24(v) : (v))   /* PC53 / PC64 in the double-mode emulator: the double itself */
    (void)pc64;
    double r; uint32_t eax_hi;
    const int one = ex == 0x3FF00000u;
    if (ex < 0x3FF00000u && (ex >= 0x3C300000u || (hi << 1 | lo) == 0)) {   /* |x| >= 2^-60 or +-0: tiny x takes the
        translated code (its asin path reached the CRT error code for x = 2^-100 in the host stress) */
        const double t = TR(1.0 + x), u = TR(1.0 - x), q = TR(t * u);
        const double sq = q == 0 ? q : TR(__builtin_sqrt(q));
        if (is_acos) { r = sa2_df80_atan2(sq, x); memcpy(pm1, &x, 8); }
        else { r = sa2_df80_atan2(x, sq); memcpy(pm1, &sq, 8); }
        memcpy(pm2, &u, 8);
        s[N_SWF + 1] = 0; s[N_SWF + 5] = 0; s[N_SWF + 7] = 0;   /* FADD: c0, c2, c3 "undefined" = 0 (__remill_undefined_8) */
        eax_hi = ex;
    } else if (TN_AC_ONE && one && (hi & 0xFFFFFu) == 0 && lo == 0) {   /* off: the translated +-1 path traps on the host
        (TRAP jump to 0x0082C01B, host stress 2026-10-29), so it is left to the translated code, unchanged */
        const int neg = (int)(hi >> 31);
        if (is_acos) r = neg ? 3.141592653589793115997963468544185161590576171875 : 0.0;
        else {
            if (memcmp(g + 0x922EEAu, "\x35\xc2\x68\x21\xa2\xda\x0f\xc9\xff\x3f", 10)) { ac_why[k][1]++; return 0; }
            r = 1.5707963267948965579989817342720925807952880859375; if (neg) r = -r;
        }
        eax_hi = 0;
    } else { ac_why[k][1]++; return 0; }
    #undef TR
    /* commit (e = ESP at entry) */
    const uint32_t e = rd32(s + N_ESP);
    if (pro) {   /* the SSE2 test first: sub esp,8; stmxcsr [esp+4] (MXCSR not all masked: the x87 path follows) */
        const uint32_t mx = rd32(s + N_CW + 24) & ~0x6020u;
        wr32(g + (uint32_t)(e - 4u), mx); wr32(s + N_CW + 24, mx);
    }
    memcpy(g + (uint32_t)(e - 0xCu), &x, 8);                                     /* fst qword [esp] */
    wr32(g + (uint32_t)(e - 0x10u), is_acos ? 0x86BF5Bu : 0x86BCCBu);           /* (82C288's, then 86BF68's return) */
    const uint32_t edx0 = rd32(s + N_EDX), pushed = (edx0 & 0xFFFF0000u) | cw;  /* push edx; fnstcw [esp] */
    wr32(g + (uint32_t)(e - 0x14u), pushed);
    uint32_t edx_out = pushed;
    if (cw != 0x27Fu) {
        const uint16_t img = (uint16_t)((cw & 0x300u) | 0x7Fu);
        wr32(g + (uint32_t)(e - 0x18u), is_acos ? 0x86BF7Cu : 0x86BCECu);
        wr16(g + (uint32_t)(e - 0x12u), img);
        edx_out = (pushed & 0xFFFFu) | (uint32_t)img << 16;
    }
    memcpy(p0, &r, 8);
    uint16_t sw_out = sw0; uint32_t a;
    if (cw == 0x27Fu) a = eax_hi | 0x27Fu;
    else {
        const u8 *f = s + N_SWF;
        sw_out = (uint16_t)((sw0 & 0xB8C0u) | (f[1] & 1u) << 8 | (f[3] & 1u) << 9 | (f[5] & 1u) << 10 |
                            (f[7] & 1u) << 14 | (f[11] & 1u) << 4 | (f[13] & 1u) << 3 | (f[15] & 1u) << 2 |
                            (f[17] & 1u) << 1 | (f[19] & 1u));
        a = eax_hi;
    }
    wr16(s + N_SW, sw_out);
    wr32(s + N_EAX, a);
    wr32(s + N_ECX, is_acos ? 0x1751570u : 0x1751560u);
    wr32(s + N_EDX, edx_out);
    wr32(s + N_ESP, e + 4u);
#if !defined(__arm__)
    if (tn_mut == 6) p0[0] ^= 1u;
    else if (tn_mut == 7) pm2[1] ^= 1u;
    else if (tn_mut == 8) g[(uint32_t)(e - 0x12u)] ^= 1u;
#endif
    return 1;
}

/* ---- the SSE2 dispatch ([1D18A5Ch] != 0: the emulated CPUID reports SSE2, tools/x87sem/difftest/rt_mem.c, so the
 * game takes it on the host and the Vita) ----
 * 86BF10 / 86BC80: sub esp,8; stmxcsr [esp+4] (the emulator: MXCSR with PE cleared and RC = the host rounding mode,
 * written back to the state too); MXCSR masks all (1F80h) and CW & 7Fh == 7Fh -> fnstcw [esp]; lea esp,[esp+8];
 * jmp 86CB10 / 86C140: push ebp; mov ebp,esp; sub esp,8; and esp,-10h; fstp qword [esp]; movq xmm0,[esp];
 * call core (86CB2E / 86C15E, generated in sa2v_trignat_sse.h: the main range; the others run translated);
 * core: sub esp,10h; movlpd [esp+4],xmm0; fld qword [esp+4]; add esp,10h; ret; leave; ret. */
#define N_XMM(i) (16 + 64 * (i))       /* Remill State: ArchState (16 bytes), then vec[32] of 64 bytes */
#define N_MXCSR (N_CW + 24)            /* FXSAVE mxcsr */
typedef struct { uint64_t l, h; } xr;
static inline uint64_t rq(const u8 *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline double dq(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
static inline uint64_t qd(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline xr pshufd(xr a, unsigned imm) {
    const uint32_t w[4] = {(uint32_t)a.l, (uint32_t)(a.l >> 32), (uint32_t)a.h, (uint32_t)(a.h >> 32)};
    xr r; r.l = (uint64_t)w[imm & 3] | (uint64_t)w[(imm >> 2) & 3] << 32; r.h = (uint64_t)w[(imm >> 4) & 3] | (uint64_t)w[(imm >> 6) & 3] << 32;
    return r;
}
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif
#include "sa2v_trignat_sse.h"
static __attribute__((optimize("fp-contract=off"))) int sse_asincos_direct(u8 *s, u8 *g, const int is_acos) {
    const int k = !is_acos;
    uint16_t cw, sw0; memcpy(&cw, s + N_CW, 2); memcpy(&sw0, s + N_SW, 2);
    const uint32_t mx = rd32(s + N_MXCSR) & ~0x6020u;   /* STMXCSR as the emulator makes it (RC nearest required below) */
    if ((cw != 0x7Fu && cw != 0x27Fu) || (mx & 0x1F80u) != 0x1F80u) { ac_why[k][0]++; return 0; }
    const unsigned t0 = (sw0 >> 11) & 7u;
    u8 *p0 = s + N_ST0 + N_STS * t0;
    double x; memcpy(&x, p0, 8);
    xr xm[8]; for (int i = 0; i < 8; i++) { xm[i].l = rq(s + N_XMM(i)); xm[i].h = rq(s + N_XMM(i) + 8); }
    xr x0 = {qd(x), 0};
    uint32_t eax = 0x7Fu, ecx = rd32(s + N_ECX), edx = rd32(s + N_EDX); double r;
    const int ok = is_acos ? sse_acos_core(g, x0, xm, &eax, &ecx, &edx, &r) : sse_asin_core(g, x0, xm, &eax, &ecx, &edx, &r);
    if (!ok) { ac_why[k][1]++; return 0; }
    /* commit (e = ESP at entry) */
    const uint32_t e = rd32(s + N_ESP), A = (e - 12u) & ~15u;
    wr16(g + (uint32_t)(e - 8u), cw);                                       /* fnstcw [esp] (the stmxcsr slot [e-4] is overwritten by push ebp) */
    wr32(g + (uint32_t)(e - 4u), rd32(s + N_EBP));                          /* push ebp */
    memcpy(g + A, &x, 8);                                                   /* fstp qword [esp] */
    wr32(g + (uint32_t)(A - 4u), is_acos ? 0x86CB26u : 0x86C156u);          /* call core */
    memcpy(g + (uint32_t)(A - 16u), &r, 8);                                 /* movlpd [esp+4], xmm0 */
    wr32(s + N_MXCSR, mx);
    memcpy(p0, &r, 8);                                                      /* fstp; fld: slot TOP, TOP unchanged */
    for (int i = 0; i < 8; i++) { memcpy(s + N_XMM(i), &xm[i].l, 8); memcpy(s + N_XMM(i) + 8, &xm[i].h, 8); }
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx);
    wr32(s + N_ESP, e + 4u);
#if !defined(__arm__)
    if (tn_mut == 9) p0[0] ^= 1u;
    else if (tn_mut == 10) s[N_XMM(4) + 9] ^= 1u;
    else if (tn_mut == 11) g[(uint32_t)(A - 4u)] ^= 1u;
#endif
    return 1;
}

/* verify mode: state bytes compared (offset, length) */
#define TN_SBYTES 4096   /* the glue's state block (SA2V_GLUE_STATE_BYTES) */
#define TN_GBYTES 0x2E4u   /* guest bytes [ESP-2E0h, ESP+4) */
static int tn_compare(const u8 *s, const u8 *sn, const u8 *g, const u8 *gn, uint32_t lo);
#if !defined(__arm__)
static unsigned tn_stress_n, tn_stress_ok, tn_stress_mism, tn_stress_done;
static uint64_t tn_rng = 0x9E3779B97F4A7C15ull;
static uint64_t tn_rand(void) { tn_rng ^= tn_rng << 13; tn_rng ^= tn_rng >> 7; tn_rng ^= tn_rng << 17; return tn_rng; }
static double tn_rval(void) {
    const uint64_t r = tn_rand(); float f; uint32_t u; double d;
    switch (r % 8) {
    case 0: return (r >> 8) & 1 ? -0.0 : 0.0;
    case 1: u = (uint32_t)(r >> 16); memcpy(&f, &u, 4); return f;                 /* any float bit pattern (NaN, inf, denormal) */
    case 2: memcpy(&d, &(uint64_t){tn_rand()}, 8); return d;                      /* any double bit pattern */
    case 3: return ((double)(int64_t)(r >> 11) / 9007199254740992.0) * 1e-30;     /* tiny */
    default: return (float)(((double)(int64_t)(r >> 11) / 4503599627370496.0) * (double)(1u << ((r >> 4) % 16)));   /* game-like */
    }
}
/* SA2V_TRIG_STRESS=N (host): on the first verified call, N random argument pairs and control words through both paths
 * (the translated code only where the native takes the call; the state and frame are restored after each) */
static void tn_stress(u8 *s, uint32_t pc, u8 *g) {
    static u8 sv[TN_SBYTES], sn[TN_SBYTES], gsv[0x2E4], gn[0x2E4];
    static const uint16_t cws[] = {0x7F, 0x27F, 0x37F, 0x7F, 0x27F, 0x47F, 0x5F, 0xC7F};
    const uint32_t e = rd32(s + N_ESP), lo = e - 0x2E0u;
    memcpy(sv, s, sizeof sv); memcpy(gsv, g + lo, sizeof gsv);
    fenv_t fenv_save; fegetenv(&fenv_save);
    uint16_t sw0; memcpy(&sw0, s + N_SW, 2); const unsigned t0 = (sw0 >> 11) & 7u, t1 = (t0 + 1u) & 7u;
    for (unsigned i = 0; i < tn_stress_n; i++) {
        double x = tn_rval(), y = tn_rval();
        memcpy(s + N_ST0 + N_STS * t0, &x, 8); memcpy(s + N_ST0 + N_STS * t1, &y, 8);
        wr16(s + N_CW, cws[tn_rand() % 8]);
        s[N_SWF + 1] = (u8)(tn_rand() & 1); s[N_SWF + 3] = (u8)(tn_rand() & 1); s[N_SWF + 7] = (u8)(tn_rand() & 1);
        static u8 sb[TN_SBYTES], gb[0x2E4]; memcpy(sb, s, sizeof sb); memcpy(gb, g + lo, sizeof gb);
        if (atan2_direct(s, g)) {
            tn_stress_ok++;
            memcpy(sn, s, sizeof sn); memcpy(gn, g + lo, sizeof gn);
            memcpy(s, sb, sizeof sb); memcpy(g + lo, gb, sizeof gb);
            uint16_t cw; memcpy(&cw, s + N_CW, 2); extern int sa2_x87_fesetround(int); sa2_x87_fesetround(cw & 0xC00);
            tsx_859b6a(s, pc, g);
            sa2_x87_fesetround(0);
            if (tn_compare(s, sn, g, gn, lo)) { if (tn_stress_mism < 4) printf("TRIGSTRESS mism x %a y %a cw %x\n", x, y, cw); tn_stress_mism++; }
        }
        memcpy(s, sv, sizeof sv); memcpy(g + lo, gsv, sizeof gsv);
    }
    fesetenv(&fenv_save);
    printf("TRIGSTRESS cases %u native %u mism %u\n", tn_stress_n, tn_stress_ok, tn_stress_mism); fflush(stdout);
    {   /* host speed: the same game-like call 100000 times each way (state + frame restored, not timed apart) */
        struct timespec a, b; double tt[2] = {0, 0};
        for (int k = 0; k < 2; k++) {
            clock_gettime(CLOCK_MONOTONIC, &a);
            for (int i = 0; i < 100000; i++) {
                const double x = -0.75 - 1e-6 * (i & 255), y = 0.5 + 1e-6 * (i & 127);
                memcpy(s + N_ST0 + N_STS * t0, &x, 8); memcpy(s + N_ST0 + N_STS * t1, &y, 8); wr16(s + N_CW, 0x7Fu);
                wr16(s + N_SW, sw0); wr32(s + N_ESP, e);
                if (k == 0) tsx_859b6a(s, pc, g); else atan2_direct(s, g);
            }
            clock_gettime(CLOCK_MONOTONIC, &b);
            tt[k] = (double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec);
        }
        printf("TRIGBENCH host ns/call translated %.1f native %.1f\n", tt[0] / 1e5, tt[1] / 1e5); fflush(stdout);
        memcpy(s, sv, sizeof sv); memcpy(g + lo, gsv, sizeof gsv);
    }
}
#endif
typedef struct { int (*direct)(u8 *, u8 *); gfn *tsx; uint32_t va, fast, slow, ver, mism; } tn_fn;
static int d_atan2(u8 *s, u8 *g) { return atan2_direct(s, g); }
/* which path the guest takes: no SSE2 flag -> x87; SSE2 flag with MXCSR (as STMXCSR stores it) not all masked -> x87
 * after the SSE2 test (the game's case: the emulator's MXCSR starts at 0); masked -> the SSE2 core (if CW & 7Fh == 7Fh) */
static inline int ac_dispatch(u8 *s, u8 *g, const int is_acos) {
    if (!rd32(g + 0x1D18A5Cu)) return asincos_direct(s, g, is_acos, 0);
    if ((rd32(s + N_CW + 24) & 0x1F80u) != 0x1F80u) return asincos_direct(s, g, is_acos, 1);
    return sse_asincos_direct(s, g, is_acos);
}
static int d_acos(u8 *s, u8 *g) { return ac_dispatch(s, g, 1); }
static int d_asin(u8 *s, u8 *g) { return ac_dispatch(s, g, 0); }
gfn tsx_86bf10, tsx_86bc80;           /* the translated acos / asin (lifted objects, symbols renamed) */
static tn_fn tn_acos = {d_acos, tsx_86bf10, 0x86BF10u, 0, 0, 0, 0}, tn_asin = {d_asin, tsx_86bc80, 0x86BC80u, 0, 0, 0, 0};
/* verify one call of f: the native on a copy, then the translated code on the real state, compared */
static void tn_verify_fn(u8 *s, uint32_t pc, u8 *g, tn_fn *f) {
#if !defined(__arm__)
    if (tn_mut >= 12 && tn_mut <= 15 && f->va != 0x859B6Au) s[N_SWF + 1 + 2 * (tn_mut - 12)] = 1;   /* host experiment: force c0/c1/c2/c3 = 1 at entry */
#endif
    static u8 sv[TN_SBYTES], sn[TN_SBYTES], gsv[0x2E4], gn[0x2E4];   /* static: no 7 KB stack frame (main thread) */
    static volatile int busy;
    if (busy) { f->slow++; f->tsx(s, pc, g); return; }   /* another thread inside verify: translated only */
    busy = 1;
    const uint32_t e = rd32(s + N_ESP), lo = e - 0x2E0u;
    memcpy(sv, s, TN_SBYTES); memcpy(gsv, g + lo, sizeof gsv);
#if !defined(__arm__)
    fexcept_t fe0; fegetexceptflag(&fe0, FE_ALL_EXCEPT);
#endif
    const int ok = f->direct(s, g);
    if (!ok) { busy = 0; f->slow++; f->tsx(s, pc, g); return; }
    memcpy(sn, s, TN_SBYTES); memcpy(gn, g + lo, sizeof gn);
    memcpy(s, sv, TN_SBYTES); memcpy(g + lo, gsv, sizeof gsv);
#if !defined(__arm__)
    const int fe_n = fetestexcept(FE_ALL_EXCEPT); fesetexceptflag(&fe0, FE_ALL_EXCEPT);
#endif
    f->tsx(s, pc, g);
#if !defined(__arm__)
    { const int fe_t = fetestexcept(FE_ALL_EXCEPT); if (fe_t != fe_n) { tn_fediff++; tn_fe_or |= (unsigned)(fe_t ^ fe_n); } }
#endif
    f->ver++;
    const int bad = tn_compare(s, sn, g, gn, lo);
    f->mism += (uint32_t)bad;
#if !defined(__arm__)
    static int shown;
    if (bad && shown < 3) {
        shown++; uint16_t a, b2, sw0; memcpy(&a, s + N_SW, 2); memcpy(&b2, sn + N_SW, 2); memcpy(&sw0, sv + N_SW, 2);
        double x; memcpy(&x, sv + N_ST0 + N_STS * ((sw0 >> 11) & 7u), 8);
        printf("TRIGDBG va %x x %a sw in %04x tsx %04x nat %04x swf tsx", f->va, x, sw0, a, b2);
        for (int i = 0; i < 20; i++) printf(" %d", s[N_SWF + i]);
        printf(" nat"); for (int i = 0; i < 20; i++) printf(" %d", sn[N_SWF + i]);
        uint16_t cw; memcpy(&cw, sv + N_CW, 2); printf(" cw %x\n", cw);
    }
#endif
    busy = 0;
}
static void tn_verify(u8 *s, uint32_t pc, u8 *g) {
#if !defined(__arm__)
    if (tn_stress_n && !tn_stress_done) { tn_stress_done = 1; tn_stress(s, pc, g); }
#endif
    tn_fn f = {d_atan2, tsx_859b6a, 0x859B6Au, 0, 0, 0, 0};
    tn_verify_fn(s, pc, g, &f);
    tn_slow += f.slow; tn_ver += f.ver; tn_mism += f.mism;
}
static int tn_compare(const u8 *s, const u8 *sn, const u8 *g, const u8 *gn, uint32_t lo) {
    static const struct { unsigned off, len; } F[] = {
        {N_EAX, 4}, {N_ECX, 4}, {N_EDX, 4}, {N_EBX, 4}, {N_EBP, 4}, {N_ESI, 4}, {N_EDI, 4}, {N_ESP, 4},
        {N_CW, 2}, {N_SW, 2}, {N_SWF, 20}, {N_ST0, 8 * N_STS}};
    int bad = 0;
    for (unsigned i = 0; i < sizeof F / sizeof F[0]; i++)
        if (memcmp(s + F[i].off, sn + F[i].off, F[i].len)) {
            bad = 1; tn_mfield |= 1u << i;
            if (tn_first_field == 0xFFFFFFFFu) {
                tn_first_field = i; unsigned k = 0; while (s[F[i].off + k] == sn[F[i].off + k]) k++; tn_first_off = k;
            }
        }
    /* field 13: the whole state block except the integer flags (ArithFlags + rflags, [2064, 2088): dead after the call) */
    if (memcmp(s, sn, 2064) || memcmp(s + 2088, sn + 2088, TN_SBYTES - 2088)) {
        bad = 1; tn_mfield |= 1u << 13;
        if (tn_first_field == 0xFFFFFFFFu) {
            tn_first_field = 13; unsigned k = 0; while (k < TN_SBYTES && (s[k] == sn[k] || (k >= 2064 && k < 2088))) k++; tn_first_off = k;
        }
    }
    if (memcmp(g + lo, gn, TN_GBYTES)) {
        bad = 1; tn_mfield |= 1u << 12;
        if (tn_first_field == 0xFFFFFFFFu) {
            tn_first_field = 12; unsigned k = 0; while (g[lo + k] == gn[k]) k++; tn_first_off = k;
        }
    }
    return bad;
}

#if !defined(__arm__)
static void tn_host_line(const char *l) { printf("%s\n", l); fflush(stdout); }
#define TN_HOST_TICK() do { if (((tn_fast + tn_slow + tn_ver + tn_acos.ver + tn_asin.ver) & 2047u) == 0) sa2v_trignat_dump(tn_host_line); } while (0)   /* the host harness ends with _exit */
#else
#define TN_HOST_TICK() do { } while (0)
#endif
void sa2v_trignat_dump(void (*out)(const char *));
static __attribute__((noinline)) void *tn_run(void *state, uint32_t pc, void *memory, const int m) {   /* apart: the
    key-off path below saves no registers */
    if (m & 2) { tn_verify((u8 *)state, pc, (u8 *)memory); TN_HOST_TICK(); return memory; }
    sa2v_cur_fn = 0x859B6Au;
    if (atan2_direct((u8 *)state, (u8 *)memory)) { tn_fast++; TN_HOST_TICK(); return memory; }
    tn_slow++; TN_HOST_TICK();
    return tsx_859b6a(state, pc, memory);
}
void *sub_859b6a(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_trig_nat;
    if (!(m & 3)) return tsx_859b6a(state, pc, memory);
    return tn_run(state, pc, memory, m);
}

/* acos / asin: trig_nat bit 4 (5 = native, 6 = verify, with atan2) */
#if !defined(__arm__)
static unsigned tn_ac_stress_n, tn_ac_stress_done;
static void tn_ac_stress(u8 *s, uint32_t pc, u8 *g, int only);
#endif
static __attribute__((noinline)) void *tn_run_ac(void *state, uint32_t pc, void *memory, const int m, tn_fn *f) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (m & 2) {
#if !defined(__arm__)
        if (tn_ac_stress_n && tn_ac_stress_done < tn_ac_stress_n && f->ver >= 2000) tn_ac_stress(s, pc, g, f == &tn_asin);   /* 8 random trials per real call, from the 2000th verified call (in the stage) */
#endif
        tn_verify_fn(s, pc, g, f); TN_HOST_TICK(); return memory;
    }
    sa2v_cur_fn = f->va;
    if (f->direct(s, g)) { f->fast++; return memory; }
    f->slow++;
    return f->tsx(state, pc, memory);
}
void *sub_86bf10(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_trig_nat;
    if (!(m & 4)) return tsx_86bf10(state, pc, memory);
    return tn_run_ac(state, pc, memory, m, &tn_acos);
}
void *sub_86bc80(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_trig_nat;
    if (!(m & 4)) return tsx_86bc80(state, pc, memory);
    return tn_run_ac(state, pc, memory, m, &tn_asin);
}
#if !defined(__arm__)
/* SA2V_TRIG_STRESS_AC=N (host): N random arguments / control words / PE states through acos and asin, both paths */
static void tn_ac_stress(u8 *s, uint32_t pc, u8 *g, int only) {   /* only: the function of the real call (the
    translated code of the OTHER function, run inside this call, reached the CRT error code: a harness artefact) */
    static u8 sv[TN_SBYTES], sn[TN_SBYTES], gsv[0x2E4], gn[0x2E4], sb[TN_SBYTES], gb[0x2E4];
    static const uint16_t cws[] = {0x7F, 0x27F, 0x37F, 0x7F, 0x27F, 0x47F, 0x5F, 0x17F};
    const uint32_t e = rd32(s + N_ESP), lo = e - 0x2E0u;
    memcpy(sv, s, sizeof sv); memcpy(gsv, g + lo, sizeof gsv);
    uint16_t sw0; memcpy(&sw0, s + N_SW, 2); const unsigned t0 = (sw0 >> 11) & 7u;
    static unsigned ok[2], bad[2];
    fenv_t fenv_save; fegetenv(&fenv_save);   /* trials must not leave host FP flags behind (the translator's OF/UF guards read them) */
    static int per = -1; if (per < 0) { const char *e = getenv("SA2V_TRIG_STRESS_PER"); per = e ? atoi(e) : 8; }
    for (int i = 0; i < per; i++) {
        tn_ac_stress_done++;
        const uint64_t r = tn_rand(); double x;
        switch (r % 6) {
        case 0: x = tn_rval(); break;
        case 1: x = (r >> 8) & 1 ? -1.0 : 1.0; break;
        case 2: x = (float)((double)(int64_t)(r >> 11) / 4503599627370496.0); break;               /* (-1, 1) floats */
        case 3: x = (double)(int64_t)(r >> 11) / 4503599627370496.0 * 1.0000001; break;           /* doubles near +-1 */
        default: x = (float)((double)(int64_t)(r >> 11) / 4503599627370496.0 * 0.999999); break;
        }
        for (int k = only; k == only; k++) {
            memcpy(s + N_ST0 + N_STS * t0, &x, 8);
            if (getenv("SA2V_TRIG_STRESS_CW")) {   /* off by default: the translated code traps on such synthetic states (see TRAFFIC_CAMERA.md) */
                wr16(s + N_CW, cws[tn_rand() % 8]);
                s[N_SWF + 1] = (u8)(tn_rand() & 1); s[N_SWF + 3] = (u8)(tn_rand() & 1); s[N_SWF + 9] = (u8)((tn_rand() % 8) == 0);
            }
            if (getenv("SA2V_TRIG_STRESS_EDX")) wr32(s + N_EDX, (uint32_t)tn_rand());
            memcpy(sb, s, sizeof sb); memcpy(gb, g + lo, sizeof gb);
            tn_fn *f = k ? &tn_asin : &tn_acos;
            if (f->direct(s, g)) {
                ok[k]++;
                memcpy(sn, s, sizeof sn); memcpy(gn, g + lo, sizeof gn);
                memcpy(s, sb, sizeof sb); memcpy(g + lo, gb, sizeof gb);
                if (getenv("SA2V_TRIG_STRESS_TRACE")) { uint16_t cw_; memcpy(&cw_, sb + N_CW, 2); printf("TRIGST run %s x %a cw %x mx %x swf %d%d%d%d pe %d sw %04x edx %x\n", k ? "asin" : "acos", x, cw_, rd32(sb + N_CW + 24), sb[N_SWF+1], sb[N_SWF+3], sb[N_SWF+5], sb[N_SWF+7], sb[N_SWF+9], rd32(sb + N_SW) & 0xffff, rd32(sb + N_EDX)); fflush(stdout); }
                f->tsx(s, pc, g);
                if (getenv("SA2V_TRIG_STRESS_TRACE")) { printf("TRIGST done\n"); fflush(stdout); }
                if (tn_compare(s, sn, g, gn, lo)) { if (bad[k] < 4) { uint16_t cw; memcpy(&cw, sb + N_CW, 2); printf("TRIGSTRESS %s mism x %a cw %x\n", k ? "asin" : "acos", x, cw); } bad[k]++; }
            }
            memcpy(s, sv, sizeof sv); memcpy(g + lo, gsv, sizeof gsv);
        }
    }
    fesetenv(&fenv_save);
    if ((tn_ac_stress_done & 8191u) == 0 || tn_ac_stress_done >= tn_ac_stress_n) { printf("TRIGSTRESS acos/asin cases %u native %u/%u mism %u/%u\n", tn_ac_stress_done, ok[0], ok[1], bad[0], bad[1]); fflush(stdout); }

    memcpy(s, sv, sizeof sv); memcpy(g + lo, gsv, sizeof gsv);
}
#endif

void sa2v_trignat_dump(void (*out)(const char *)) {
    if (!sa2v_trig_nat && !tn_fast && !tn_ver) return;
    char b[256];
    snprintf(b, sizeof b, "TRIGNAT mode %d atan2 fast %u slow %u (cw %u x %u y %u res %u) verify %u mism %u fields 0x%x first %d+%u",
             sa2v_trig_nat, (unsigned)tn_fast, (unsigned)tn_slow, (unsigned)tn_why[0], (unsigned)tn_why[1], (unsigned)tn_why[2], (unsigned)tn_why[3], (unsigned)tn_ver, (unsigned)tn_mism,
             (unsigned)tn_mfield, tn_first_field == 0xFFFFFFFFu ? -1 : (int)tn_first_field, (unsigned)tn_first_off);
    out(b);
    if (sa2v_trig_nat & 4) {
        snprintf(b, sizeof b, "TRIGNAT acos fast %u slow %u (cw %u dom %u pe %u) verify %u mism %u | asin fast %u slow %u (cw %u dom %u pe %u) verify %u mism %u",
                 (unsigned)tn_acos.fast, (unsigned)tn_acos.slow, (unsigned)ac_why[0][0], (unsigned)ac_why[0][1], (unsigned)ac_why[0][2],
                 (unsigned)tn_acos.ver, (unsigned)tn_acos.mism, (unsigned)tn_asin.fast, (unsigned)tn_asin.slow, (unsigned)ac_why[1][0],
                 (unsigned)ac_why[1][1], (unsigned)ac_why[1][2], (unsigned)tn_asin.ver, (unsigned)tn_asin.mism);
        out(b);
    }
#if !defined(__arm__)
    snprintf(b, sizeof b, "TRIGNAT host fenv differs %u (bits 0x%x)", (unsigned)tn_fediff, tn_fe_or); out(b);
#endif
}

#if !defined(__arm__)
static void tn_host_dump(void) { sa2v_trignat_dump(tn_host_line); }
__attribute__((constructor)) static void trignat_env(void) {
    const char *e = getenv("SA2V_TRIG_NAT"); if (e) sa2v_trig_nat = atoi(e);
    e = getenv("SA2V_TRIG_MUT"); if (e) tn_mut = atoi(e);
    e = getenv("SA2V_TRIG_STRESS"); if (e) tn_stress_n = (unsigned)atoi(e);
    e = getenv("SA2V_TRIG_STRESS_AC"); if (e) tn_ac_stress_n = (unsigned)atoi(e);
    atexit(tn_host_dump);
}
#endif
