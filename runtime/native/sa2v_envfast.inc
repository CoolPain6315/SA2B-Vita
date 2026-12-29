/* sa2v_envfast.inc (included by sa2v_neenv.inc): env_fast, a fast EXACT twin of the environment particle quad builders 0x491600 (Green Forest)
 * and 0x491830 (White Jungle, unrotated quads) for the ne_env path. Branch ce60-envfast, 2026-12-05; docs/ENVFAST_20261205.md.
 *
 * Why: with env_part=1 + ne_env=1 the draws are gone, but the x86c natives still emulate every x87 instruction of the builders: per quad ~60 guest
 * stack stores / reloads, a double-precision operation + PC24 rounding helper per x87 result, 24 vertex words written through the guest cursor
 * global (re-read and re-written 3 times per vertex) and a recorded 0x41C070 call with a full register round trip.
 *
 * What the builders compute (read from the disassembly; both are the same kernel with different frame offsets):
 *   per point p:  v = ((c1*p.y + c0*p.x) + c2*p.z) + t        (the rows of the 3x4 matrix at [1A557FCh]; every x87 result rounded to 24 bits)
 *                 skipped when v.z > K ([8AF004h])
 *                 quad = (v.x -+ B, v.y -+ C, v.z + A), colour, UV {K,K 1,1} x {K,1,K,1}; 4 vertices of 24 bytes at the vertex cursor; draw.
 * Fast version: the matrix columns, A / B / C / K and the colour are read ONCE per call; each point is 3 vector multiplies + 5 vector adds in
 * single precision (NEON on the Vita, SSE on the host: the same shim macros), the 96 vertex bytes are written straight through a host pointer,
 * the quad is recorded for ne_env's stitched draw without a guest call, and the guest-visible leftovers of the original (the builder's stack
 * frame, the registers, the status word, the cursor / descriptor globals) are written once at the end exactly as the x86c native leaves them.
 *
 * Exactness: every x87 operation here has float operands and a result rounded to 24 bits, so a single-precision IEEE operation gives the same
 * bits (+, -, * with p = 53 >= 2 * 24 + 2: double rounding is innocuous) EXCEPT when a result is tiny / overflows (the x87 register keeps
 * the wide exponent; NEON flushes to zero) or a NaN / denormal goes in. Those cases are detected, not assumed away: the call clears the
 * cumulative FP flags (invalid, denormal input, overflow, underflow), computes speculatively (only vertex bytes beyond the cursor are
 * written), and if a flag was raised or any v is NaN it declines: nothing guest-visible was committed and the x86c native runs instead.
 * A flush in the middle (more than NEE_CAP quads in a call, common in White Jungle) is replayed at commit with the guest state the x86c
 * native has at that call (frame, registers, SW, descriptor), so the stitched strip lands at the same cursor.
 * Not taken (the x86c native runs, counted): PC53 or a rounding mode other than nearest, count 0, White Jungle's rotated quads (angle != 0),
 * no room in the vertex buffer, aliasing of the output with the inputs, too many flushes.
 * A declined call leaves its speculative vertex bytes beyond the cursor (dead bytes; the x86c native overwrites what it uses).
 *
 * env_fast=3 additionally writes ne_env's stitched strip directly (no plain quads, no second copy in nee_flush); the draws and every drawn
 * byte are the same, the vertex cursor advances less and the strips of a call are all drawn at its end. 4 = verify of 3 (drawn bytes, cursor).
 * Key: run.cfg env_fast= (host env SA2V_ENV_FAST), default 0. 1 = on (needs env_part=1 and ne_env=1; live ab_live=env_fast 0/1).
 *      2 = verify: fast twin and x86c native both run "dry" (flush draws suppressed, their inputs hashed) from the same snapshot and
 *      everything guest-visible is compared (state block, stack frame window, globals, matrix window, vertex bytes, recorded quads, flush
 *      inputs); then the x86c native runs for real. ENVFAST line at stop. Host: SA2V_ENVFAST_MUT=n mutants, SA2V_NEE_CAP=n small flush cap. */
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
typedef float32x4_t efv; typedef uint32x4_t efm;
static inline efv efv_set(float a, float b, float c, float d) { const float t[4] = { a, b, c, d }; return vld1q_f32(t); }
static inline efm efm_set(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { const uint32_t t[4] = { a, b, c, d }; return vld1q_u32(t); }
#define EFV_ADD(a, b) vaddq_f32((a), (b))
#define EFV_SUB(a, b) vsubq_f32((a), (b))
#define EFV_MULS(a, f) vmulq_n_f32((a), (f))
#define EFV_EQ(a, b) vceqq_f32((a), (b))
#define EFM_AND(a, b) vandq_u32((a), (b))
#define EFV_SEL(m, a, b) vbslq_f32((m), (a), (b))
#define EFV_BITS(u) vreinterpretq_f32_u32(vdupq_n_u32(u))
#define EFV_LANE0(v) vgetq_lane_f32((v), 0)
#define EFV_LANE1(v) vgetq_lane_f32((v), 1)
#define EFV_LANE2(v) vgetq_lane_f32((v), 2)
/* lane 2 of a > lane 2 of b, for non-NaN operands (a NaN declines the call anyway), built from quiet NEON operations: max(a, b) == a and
 * not a == b. (GCC 15 lowers vcgtq_f32 to four scalar VFP compares under -ftrapping-math; this stays in NEON, one NEON -> core move.) */
#define EFV_GT2(a, b) (vgetq_lane_u32(vbicq_u32(vceqq_f32(vmaxq_f32((a), (b)), (a)), vceqq_f32((a), (b))), 2) != 0u)
static inline uint32x4_t ef_gtq(float32x4_t a, float32x4_t b) {
    uint32x4_t r; __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline uint32x2_t ef_gtd(float32x2_t a, float32x2_t b) {
    uint32x2_t r; __asm__("vcgt.f32 %P0, %P1, %P2" : "=w"(r) : "w"(a), "w"(b)); return r;
}
static inline void efv_st(u8 *p, efv v) { vst1q_u8(p, vreinterpretq_u8_f32(v)); }
static inline int efm_all(efm m) { const uint32x2_t t = vand_u32(vget_low_u32(m), vget_high_u32(m)); return (vget_lane_u32(t, 0) & vget_lane_u32(t, 1)) == 0xFFFFFFFFu; }
#define EF_FM 0x8Du   /* FPSCR cumulative IOC | OFC | UFC | IDC */
#elif defined(__SSE2__)
#include <emmintrin.h>
typedef __m128 efv; typedef __m128 efm;
static inline efv efv_set(float a, float b, float c, float d) { return _mm_set_ps(d, c, b, a); }
static inline efm efm_set(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return _mm_castsi128_ps(_mm_set_epi32((int)d, (int)c, (int)b, (int)a)); }
#define EFV_ADD(a, b) _mm_add_ps((a), (b))
#define EFV_SUB(a, b) _mm_sub_ps((a), (b))
#define EFV_MULS(a, f) _mm_mul_ps((a), _mm_set1_ps(f))
#define EFV_EQ(a, b) _mm_cmpeq_ps((a), (b))
#define EFM_AND(a, b) _mm_and_ps((a), (b))
#define EFV_SEL(m, a, b) _mm_or_ps(_mm_and_ps((m), (a)), _mm_andnot_ps((m), (b)))
#define EFV_BITS(u) _mm_castsi128_ps(_mm_set1_epi32((int)(u)))
#define EFV_LANE0(v) _mm_cvtss_f32((v))
#define EFV_LANE1(v) _mm_cvtss_f32(_mm_shuffle_ps((v), (v), 1))
#define EFV_LANE2(v) _mm_cvtss_f32(_mm_movehl_ps((v), (v)))
#define EFV_GT2(a, b) ((_mm_movemask_ps(_mm_andnot_ps(_mm_cmpeq_ps((a), (b)), _mm_cmpeq_ps(_mm_max_ps((a), (b)), (a)))) & 4) != 0)   /* the NEON formula */
static inline void efv_st(u8 *p, efv v) { _mm_storeu_ps((float *)(void *)p, v); }
static inline int efm_all(efm m) { return _mm_movemask_ps(m) == 0xF; }
#define EF_FM 0x1Bu   /* MXCSR IE | DE | OE | UE */
#else
#error "sa2v_envfast.inc: NEON or SSE2 needed"
#endif

int sa2v_env_fast;
#define EF_MAXN  0x4000u   /* points per call (GF ~200, WJ ~730) */
#define EF_MAXFL 64u       /* flushes inside one call */
#define EF_VBN   0x40000u  /* verify: vertex bytes compared from the entry cursor */
#define EF_STK_LO 0x200u
#define EF_STK_N  (EF_STK_LO + 0x40u)
typedef struct { efv acc, v, lo4, hi4; uint32_t i; } ef_snap;
static ef_snap ef_fl[EF_MAXFL];
static uint32_t ef_cst[EF_MAXFL + 2u], ef_cnv[EF_MAXFL + 2u];   /* direct stitch (env_fast=3): start and vertex count of each strip of a call */
static struct {
    uint64_t fast[2], quads[2], culled[2], flushes, poserr, direct, strips;
    uint64_t d_cw, d_cnt, d_rot, d_room, d_alias, d_flags, d_nan, d_pend;
    uint64_t v, vbad, vdecl, vsaved, fields; int first; unsigned off;
    uint64_t ns_body[2], ns_flush[2], calls[2], ns_quads[2];
} EF = { .first = -1 };
#if !defined(__arm__)
#include <time.h>
static int ef_mut;
static inline uint64_t ef_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
__attribute__((constructor)) static void ef_env(void) {
    const char *e = getenv("SA2V_ENV_FAST"); if (e) sa2v_env_fast = atoi(e);
    e = getenv("SA2V_ENVFAST_MUT"); if (e) ef_mut = atoi(e);
    e = getenv("SA2V_NEE_CAP"); if (e && atoi(e) >= 2 && atoi(e) <= (int)NEE_CAP) nee_cap_v = (uint32_t)atoi(e);
    /* self-test of the cull compare formula against the scalar `>` (signed zeros, equal values, infinities, the smallest normals / denormals) */
    static const float T[] = { 0.0f, -0.0f, 1.0f, -1.0f, 1.0000001f, 0x1p-126f, -0x1p-126f, 0x1p-149f, -0x1p-149f, 3.4e38f, -3.4e38f, __builtin_inff(), -__builtin_inff(), 123.25f };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) for (unsigned k = 0; k < sizeof T / sizeof T[0]; k++)
        if (EFV_GT2(efv_set(9.0f, -9.0f, T[i], 0.0f), efv_set(-9.0f, 9.0f, T[k], 0.0f)) != (T[i] > T[k])) { fprintf(stderr, "ENVFAST self-test: EFV_GT2(%g, %g) wrong\n", (double)T[i], (double)T[k]); abort(); }
}
#else
#define ef_mut 0
#endif
static inline float ef_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline void ef_wf(u8 *p, float f) { uint32_t u; memcpy(&u, &f, 4); wr32(p, u); }
static inline int ef_disj(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) { return (uint64_t)a + an <= b || (uint64_t)b + bn <= a; }
/* FNSTSW AX after the builder's FCOM (X86C_FNSTSW's effects for condition image c at x87 depth d): the state's flag bytes, the new SW base, AX */
static inline uint32_t ef_sw(u8 *s, uint32_t sw0, unsigned c, unsigned d, uint32_t *ax) {
    const unsigned top0 = (sw0 >> 11) & 7u;
    u8 *f_ = s + N_SWF;
    f_[1] = (u8)((c >> 8) & 1u); f_[5] = (u8)((c >> 10) & 1u); f_[7] = (u8)((c >> 14) & 1u);
    const uint32_t i_ = (sw0 & 0x80C0u) | c | (f_[3] & 1u) << 9 | (f_[9] & 1u) << 5 | (f_[11] & 1u) << 4 | (f_[13] & 1u) << 3 | (f_[15] & 1u) << 2 | (f_[17] & 1u) << 1 | (f_[19] & 1u);
    *ax = i_ | (((top0 - d) & 7u) << 11);
    return i_;
}
/* the builder's stack frame as the x86c native has it after a point (E = the entry ESP): the saved registers, the UV tables, the count
 * slot (an argument, counted down), the scratch dot product and v of the LAST point, and for the last VISIBLE point the 4 corners and the
 * return address of its draw call */
static inline void ef_frame_out(const int wj, u8 *g, uint32_t E, uint32_t remaining, const uint32_t *r0, uint32_t kb, efv acc, efv v, int any, efv lo4, efv hi4) {
    u8 *e = g + E; const uint32_t one = 0x3F800000u;
    if (!wj) { wr32(e - 0x64, r0[3]); wr32(e - 0x68, r0[4]); wr32(e - 0x6C, r0[5]); wr32(e - 0x70, r0[6]); }
    else     { wr32(e - 0x6C, r0[4]); wr32(e - 0x70, r0[6]); wr32(e - 0x74, r0[3]); wr32(e - 0x78, r0[5]); }
    wr32(e - 0x50, kb); wr32(e - 0x4C, kb); wr32(e - 0x48, one); wr32(e - 0x44, one);
    wr32(e - 0x40, kb); wr32(e - 0x3C, one); wr32(e - 0x38, kb); wr32(e - 0x34, one);
    wr32(e + (wj ? 8 : 4), remaining);
    u8 t[16];
    efv_st(t, acc); wr32(e - (wj ? 0x68 : 0x60), rd32(t + 8));
    efv_st(t, v); wr32(e - 0x5C, rd32(t)); wr32(e - 0x58, rd32(t + 4)); wr32(e - 0x54, rd32(t + 8));
    if (any) {
        u8 l[16], h[16]; efv_st(l, lo4); efv_st(h, hi4);
        const uint32_t lx = rd32(l), ly = rd32(l + 4), hx = rd32(h), hy = rd32(h + 4), z = rd32(h + 8);
        wr32(e - 0x30, lx); wr32(e - 0x2C, ly); wr32(e - 0x28, z);
        wr32(e - 0x24, lx); wr32(e - 0x20, hy); wr32(e - 0x1C, z);
        wr32(e - 0x18, hx); wr32(e - 0x14, ly); wr32(e - 0x10, z);
        wr32(e - 0x0C, hx); wr32(e - 0x08, hy); wr32(e - 0x04, z);
        wr32(e - (wj ? 0x7C : 0x74), wj ? 0x491B95u : 0x4917F3u);
    }
}
/* 1 = the call was done here (guest state as the x86c native + ne_env leave it); 0 = declined, nothing committed */
static __attribute__((noinline)) int ef_run(const int wj, const int direct, u8 *s, u8 *g) {
    uint16_t cw; memcpy(&cw, s + N_CW, 2);
    if (__builtin_expect((cw & 0xF00u) != 0, 0)) { EF.d_cw++; return 0; }   /* PC24 + round to nearest only */
    static const unsigned RF[8] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
    uint32_t r0[8]; for (int i = 0; i < 8; i++) r0[i] = rd32(s + RF[i]);
    const uint32_t E = r0[7];
    const uint32_t count = rd32(g + E + (wj ? 8u : 4u)), pts = wj ? rd32(g + E + 4u) : r0[0];
    if (__builtin_expect(count == 0 || count > EF_MAXN, 0)) { EF.d_cnt++; return 0; }
    const uint32_t rot = wj ? (rd32(g + E + 0x18u) & 0xFFFFu) : 0u;
    if (rot && !(direct && sa2v_env_fast == 3)) { EF.d_rot++; return 0; }   /* Wave 67D: rotated WJ quads handled on env_fast=3 fast path */
    if (__builtin_expect(nee_p.n != 0, 0)) { EF.d_pend++; return 0; }
    const u8 *ap = g + E + (wj ? 0x0Cu : 8u);
    const uint32_t ab = rd32(ap), bb = rd32(ap + 4), cb = rd32(ap + 8), col = wj ? 0x708080FFu : rd32(g + E + 0x14u);
    const uint32_t kb = rd32(g + 0x008AF004u), M = rd32(g + 0x01A557FCu), vb = rd32(g + 0x01933EF8u), c0 = rd32(g + 0x01933F0Cu);
#define EF_NF(u) (((u) & 0x7F800000u) == 0x7F800000u)
    if (__builtin_expect(EF_NF(ab) || EF_NF(bb) || EF_NF(cb) || EF_NF(kb), 0)) { EF.d_nan++; return 0; }
#undef EF_NF
    const uint32_t cap = nee_cap, strip = 24u * (6u * cap - 2u), nflmax = (count - 1u) / cap;
    const uint64_t span = direct ? 144ull * count : 96ull * count + (uint64_t)nflmax * strip;   /* direct: at most 6 vertices a quad, nothing else */
    if (__builtin_expect(nflmax > EF_MAXFL || !vb || (uint64_t)c0 + span + 144ull * cap > 0x01400000u, 0)) { EF.d_room++; return 0; }
    {   /* the output must not overlap anything the original reads between its vertex writes */
        const uint32_t o = vb + c0, on = (uint32_t)span + strip;
        if (__builtin_expect(!ef_disj(o, on, pts, 12u * count) || !ef_disj(o, on, M, 0x30u) || !ef_disj(o, on, E - 0x200u, 0x240u) || !ef_disj(o, on, 0x01933EF8u, 0x20u) ||
                             !ef_disj(o, on, 0x008AF004u, 4u) || !ef_disj(o, on, 0x01A557FCu, 4u) || !ef_disj(pts, 12u * count, E - 0x200u, 0x240u) ||
                             !ef_disj(M, 0x30u, E - 0x200u, 0x240u), 0)) { EF.d_alias++; return 0; }
    }
    const u8 *m = g + M;
    const efv c0v = efv_set(ldf(m), ldf(m + 0x10), ldf(m + 0x20), 0.0f), c1v = efv_set(ldf(m + 4), ldf(m + 0x14), ldf(m + 0x24), 0.0f);
    const efv c2v = efv_set(ldf(m + 8), ldf(m + 0x18), ldf(m + 0x28), 0.0f), tv = efv_set(ldf(m + 0xC), ldf(m + 0x1C), ldf(m + 0x2C), 0.0f);
    const efv pb = efv_set(ef_f(bb), ef_f(cb), ef_f(ab), 0.0f), colv = EFV_BITS(col);
    const efm m3 = efm_set(0, 0, 0, ~0u), m23 = efm_set(0, 0, ~0u, ~0u), m1 = efm_set(0, ~0u, 0, 0);
    const float K = ef_f(kb); const uint32_t one = 0x3F800000u; const efv kv = efv_set(0.0f, 0.0f, K, 0.0f);
    /* Wave 66C: dedicated zero-stall pure-NEON 6-plane frustum cull loop for direct mode (env_fast==3, not verify 2/4).
     * Exact per-axis half-extents (rx=|b|+0.1, ry=|c|+0.1) + inline vcgt.f32 (0 VFP ops, 0 vgetq_lane_f32, 1 NEON->ARM test). */
    const float fa560 = ldf(g + 0x02670560u), fa564 = ldf(g + 0x02670564u);
    const int ef_fcull = (direct && sa2v_env_fast == 3 && (rd32(g + 0x025F02D8u) & 0x100u) && (fa560 > fa564));
    efm okm = efm_set(~0u, ~0u, ~0u, ~0u);
    efv acc = efv_set(0, 0, 0, 0), v = acc, lo4 = acc, hi4 = acc, ph = acc;
    uint32_t pos = c0, j = 0, run = 0, nfl = 0, nch = 0; int lastvis = 0;
    ef_cst[0] = c0;
    const u8 *p = g + pts; u8 *vbp = g + vb;
    const uint32_t f0 = lean_csr(); lean_setcsr(f0 & ~EF_FM);
    int ef_used_up = 0;
    if (__builtin_expect(ef_fcull, 1)) {
        const float fk0 = ldf(g + 0x02670300u), fa568 = ldf(g + 0x02670568u), fa56c = ldf(g + 0x0267056Cu);
        const float fk4 = ldf(g + 0x02670304u), fa570 = ldf(g + 0x02670570u), fa574 = ldf(g + 0x02670574u);
        const float af = ef_f(ab), bf = ef_f(bb), cf = ef_f(cb);
        float ux = bf, uy = 0.0f, wx = 0.0f, wy = cf;
        if (__builtin_expect(rot != 0u, 0)) {
            const uint32_t si = (rot >> 4) & 0xFFFu, ci = ((rot + 0x4000u) >> 4) & 0xFFFu, fr = rot & 0xFu;
            float sn, cs;
            {
                const uint32_t q = si & 0xC00u;
                float a = (q == 0x000u) ? ldf(g + 0x008ACF88u + 4u * si)
                        : (q == 0x400u) ? ldf(g + (0x008AEF88u - 4u * si))
                        : (q == 0x800u) ? -ldf(g + 0x008AAF88u + 4u * si)
                                        : -ldf(g + (0x008B0F88u - 4u * si));
                if (fr) {
                    const uint32_t si1 = (si + 1u) & 0xFFFu, q1 = si1 & 0xC00u;
                    float b = (q1 == 0x000u) ? ldf(g + 0x008ACF88u + 4u * si1)
                            : (q1 == 0x400u) ? ldf(g + (0x008AEF88u - 4u * si1))
                            : (q1 == 0x800u) ? -ldf(g + 0x008AAF88u + 4u * si1)
                                             : -ldf(g + (0x008B0F88u - 4u * si1));
                    a += (b - a) * ((float)fr * 0.0625f);
                }
                sn = a;
            }
            {
                const uint32_t q = ci & 0xC00u;
                float a = (q == 0x000u) ? ldf(g + 0x008ACF88u + 4u * ci)
                        : (q == 0x400u) ? ldf(g + (0x008AEF88u - 4u * ci))
                        : (q == 0x800u) ? -ldf(g + 0x008AAF88u + 4u * ci)
                                        : -ldf(g + (0x008B0F88u - 4u * ci));
                if (fr) {
                    const uint32_t ci1 = (ci + 1u) & 0xFFFu, q1 = ci1 & 0xC00u;
                    float b = (q1 == 0x000u) ? ldf(g + 0x008ACF88u + 4u * ci1)
                            : (q1 == 0x400u) ? ldf(g + (0x008AEF88u - 4u * ci1))
                            : (q1 == 0x800u) ? -ldf(g + 0x008AAF88u + 4u * ci1)
                                             : -ldf(g + (0x008B0F88u - 4u * ci1));
                    a += (b - a) * ((float)fr * 0.0625f);
                }
                cs = a;
            }
            ux = bf * cs; uy = bf * sn; wx = -cf * sn; wy = cf * cs;
        }
        const float rx = __builtin_fabsf(ux) + __builtin_fabsf(wx) + 0.1f;
        const float ry = __builtin_fabsf(uy) + __builtin_fabsf(wy) + 0.1f;
        const float ak0 = __builtin_fabsf(fk0), ak4 = __builtin_fabsf(fk4);
        const float nz = -fa564 - af;
        const float z_hi = (K < nz) ? K : nz;
        const float z_far = fa560 + af;
        const efv d0v = efv_set(-ux - wx, -uy - wy, af, 0.0f);
        const efv d1v = efv_set(-ux + wx, -uy + wy, af, 0.0f);
        const efv d2v = efv_set( ux - wx,  uy - wy, af, 0.0f);
        const efv d3v = efv_set( ux + wx,  uy + wy, af, 0.0f);
        static float ef_vis4[4096u * 4u] __attribute__((aligned(16)));
        const int use_2pass = (count <= 4096u);
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        /* Wave 68C: zero-spill 6-Q-reg Pass 1 (matrix rows + packed frustum via vmulq_lane_f32, 16B-aligned ef_vis4 + vst4q_f32
         * all-visible fast path) + zero-STL 9x16B-aligned WC-burst Pass 2 directly into GPU UP ring + chunk_cap=2730! */
        if (__builtin_expect(use_2pass, 1)) {
            const float32x4_t row0 = vld1q_f32((const float *)(const void *)(m + 0x00));
            const float32x4_t row1 = vld1q_f32((const float *)(const void *)(m + 0x10));
            const float32x4_t row2 = vld1q_f32((const float *)(const void *)(m + 0x20));
            const float fa_a[4] = { z_hi, z_far, fk0, fk4 };
            const float fb_a[4] = { fa568, -fa56c, fa570, -fa574 };
            const float fr_a[4] = { rx * ak0 - af * fa568, rx * ak0 + af * fa56c,
                                    ry * ak4 - af * fa570, ry * ak4 + af * fa574 };
            const float32x4_t v_fa = vld1q_f32(fa_a);
            const float32x4_t v_fb = vld1q_f32(fb_a);
            const float32x4_t v_fr = vld1q_f32(fr_a);
            float *vp_out = ef_vis4;
            uint32_t i = 0;
            for (; i + 4u <= count; i += 4u, p += 48) {
                __builtin_prefetch(p + 144, 0, 0);
                const float32x4x3_t pt = vld3q_f32((const float *)(const void *)p);
                const float32x2_t r0l = vget_low_f32(row0), r0h = vget_high_f32(row0);
                const float32x2_t r1l = vget_low_f32(row1), r1h = vget_high_f32(row1);
                const float32x2_t r2l = vget_low_f32(row2), r2h = vget_high_f32(row2);
                const float32x4_t vx = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_lane_f32(pt.val[1], r0l, 1), vmulq_lane_f32(pt.val[0], r0l, 0)), vmulq_lane_f32(pt.val[2], r0h, 0)), vdupq_lane_f32(r0h, 1));
                const float32x4_t vy = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_lane_f32(pt.val[1], r1l, 1), vmulq_lane_f32(pt.val[0], r1l, 0)), vmulq_lane_f32(pt.val[2], r1h, 0)), vdupq_lane_f32(r1h, 1));
                const float32x4_t vz = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_lane_f32(pt.val[1], r2l, 1), vmulq_lane_f32(pt.val[0], r2l, 0)), vmulq_lane_f32(pt.val[2], r2h, 0)), vdupq_lane_f32(r2h, 1));
                okm = vandq_u32(okm, vandq_u32(vceqq_f32(vx, vx), vandq_u32(vceqq_f32(vy, vy), vceqq_f32(vz, vz))));
                const float32x2_t fal = vget_low_f32(v_fa), fah = vget_high_f32(v_fa);
                const float32x2_t fbl = vget_low_f32(v_fb), fbh = vget_high_f32(v_fb);
                const float32x2_t frl = vget_low_f32(v_fr), frh = vget_high_f32(v_fr);
                const float32x4_t tx = vmulq_lane_f32(vx, fah, 0);
                const float32x4_t ty = vmulq_lane_f32(vy, fah, 1);
                uint32x4_t cul = vorrq_u32(ef_gtq(vz, vdupq_lane_f32(fal, 0)), ef_gtq(vnegq_f32(vz), vdupq_lane_f32(fal, 1)));
                cul = vorrq_u32(cul, ef_gtq(vaddq_f32(tx, vmulq_lane_f32(vz, fbl, 0)), vdupq_lane_f32(frl, 0)));
                cul = vorrq_u32(cul, ef_gtq(vsubq_f32(vmulq_lane_f32(vz, fbl, 1), tx), vdupq_lane_f32(frl, 1)));
                cul = vorrq_u32(cul, ef_gtq(vaddq_f32(ty, vmulq_lane_f32(vz, fbh, 0)), vdupq_lane_f32(frh, 0)));
                cul = vorrq_u32(cul, ef_gtq(vsubq_f32(vmulq_lane_f32(vz, fbh, 1), ty), vdupq_lane_f32(frh, 1)));
                const uint64_t vm64 = vget_lane_u64(vreinterpret_u64_u16(vmovn_u32(vmvnq_u32(cul))), 0);
                if (vm64 == 0xFFFFFFFFFFFFFFFFull) {
                    float32x4x4_t vs4;
                    vs4.val[0] = vx; vs4.val[1] = vy; vs4.val[2] = vz; vs4.val[3] = vdupq_n_f32(0.0f);
                    vst4q_f32(vp_out, vs4);
                    vp_out += 16; j += 4u; lastvis = 1;
                } else if (vm64) {
                    float vxa[4], vya[4], vza[4];
                    vst1q_f32(vxa, vx); vst1q_f32(vya, vy); vst1q_f32(vza, vz);
                    for (unsigned ln = 0; ln < 4u; ln++) {
                        if ((vm64 >> (ln * 16u)) & 0xFFFFu) {
                            vp_out[0] = vxa[ln]; vp_out[1] = vya[ln]; vp_out[2] = vza[ln]; vp_out[3] = 0.0f;
                            vp_out += 4; j++; lastvis = 1;
                        } else lastvis = 0;
                    }
                } else lastvis = 0;
            }
            const float32x4_t fk = efv_set(fk0, -fk0, fk4, -fk4);
            const float32x4_t fz = efv_set(fa568, -fa56c, fa570, -fa574);
            const float32x4_t fr = efv_set(rx * ak0 - af * fa568, rx * ak0 + af * fa56c,
                                           ry * ak4 - af * fa570, ry * ak4 + af * fa574);
            const float fzb_a[2] = { z_hi, z_far };
            const float32x2_t fzb = vld1_f32(fzb_a);
            for (; i < count; i++, p += 12) {
                const float px = ldf(p), py = ldf(p + 4), pz = ldf(p + 8);
                acc = EFV_ADD(EFV_ADD(EFV_MULS(c1v, py), EFV_MULS(c0v, px)), EFV_MULS(c2v, pz));
                v = EFV_ADD(acc, tv);
                okm = EFM_AND(okm, EFV_EQ(v, v));
                const float32x2_t vlo = vget_low_f32(v), vhi = vget_high_f32(v);
                const float32x4_t vxy = vcombine_f32(vdup_lane_f32(vlo, 0), vdup_lane_f32(vlo, 1));
                const float32x4_t lhs = vaddq_f32(vmulq_f32(vxy, fk), vmulq_lane_f32(fz, vhi, 0));
                const uint32x4_t  ms  = ef_gtq(lhs, fr);
                const float32x2_t vz2 = vdup_lane_f32(vhi, 0);
                const float32x2_t vzz = vtrn_f32(vz2, vneg_f32(vz2)).val[0];
                const uint32x2_t  mz  = ef_gtd(vzz, fzb);
                const uint32x2_t  m2  = vorr_u32(vorr_u32(vget_low_u32(ms), vget_high_u32(ms)), mz);
                if (vget_lane_u32(vpmax_u32(m2, m2), 0) != 0u) { lastvis = 0; continue; }
                vp_out[0] = vget_lane_f32(vlo, 0); vp_out[1] = vget_lane_f32(vlo, 1); vp_out[2] = vget_lane_f32(vhi, 0); vp_out[3] = 0.0f;
                vp_out += 4; j++; lastvis = 1;
            }
            /* compute final point acc/v for ef_frame_out + FCOM SW parity */
            {
                const u8 *pl = g + pts + 12u * (count - 1u);
                acc = EFV_ADD(EFV_ADD(EFV_MULS(c1v, ldf(pl + 4)), EFV_MULS(c0v, ldf(pl))), EFV_MULS(c2v, ldf(pl + 8)));
                v = EFV_ADD(acc, tv);
                if (j) {
                    const efv vl = vld1q_f32(&ef_vis4[4u * (j - 1u)]);
                    lo4 = EFV_SEL(m3, colv, EFV_ADD(vl, d0v));
                    hi4 = EFV_SEL(m3, colv, EFV_ADD(vl, d3v));
                }
            }
            /* Check flags/NaN BEFORE touching GPU UP ring! */
            const uint32_t f1_pre = lean_csr();
            if (__builtin_expect((f1_pre & EF_FM) == 0 && efm_all(okm) && j > 0u, 1)) {
                extern uint8_t *sa2v_d3d9_chao_up_alloc(uint32_t prim3d, uint32_t stride, uint32_t bytes) __attribute__((weak));
                extern int sa2v_d3d9_chao_draw_up_inplace(uint32_t decl_addr, int set_decl, uint32_t prim3d, uint32_t prim_count, uint32_t nv, uint32_t stride, const void *src, uint32_t bytes) __attribute__((weak));
                int up_ready = 0; uint32_t h_w = 0, h_vd = 0, h_prim3d = 0;
                if (!nee_dry && &sa2v_d3d9_chao_up_alloc && &sa2v_d3d9_chao_draw_up_inplace) {
                    const uint32_t h_decl = rd32(g + 0x0174F7E8u), tbl = rd32(g + 0x0174C1D4u);
                    h_w = rd32(g + 0x01A557C0u);
                    if (h_decl >= 0x10000u && h_w >= 0x10000u && tbl >= 0x10000u &&
                        rd32(g + rd32(g + h_w) + 0x54u) == 0x867D60u && rd32(g + h_decl + 0x24u) == 24u) {
                        uint32_t kind = 0;
                        for (unsigned q = 0; q < 7u; q++) if (rd32(g + 0x0174BB60u + 8u * q) == 0x98u) { kind = rd32(g + 0x0174BB64u + 8u * q); break; }
                        if (kind == 4u || kind == 5u) { h_prim3d = rd32(g + tbl + 8u * kind + 4u); h_vd = rd32(g + h_decl + 0x1Cu); up_ready = 1; }
                    }
                }
                const uint32_t uv00_a[2] = { kb, kb }, uv01_a[2] = { kb, one }, uv10_a[2] = { one, kb }, uv11_a[2] = { one, one };
                const uint32x2_t uv00 = vld1_u32(uv00_a), uv01 = vld1_u32(uv01_a), uv10 = vld1_u32(uv10_a), uv11 = vld1_u32(uv11_a);
                const uint32_t chunk_cap = up_ready ? 2730u : cap;
                for (uint32_t q0 = 0; q0 < j; ) {
                    const uint32_t cn = (j - q0 > chunk_cap) ? chunk_cap : (j - q0);
                    const uint32_t nv = 6u * cn - 2u, bytes = 24u * nv;
                    uint8_t *dst = up_ready ? sa2v_d3d9_chao_up_alloc(h_prim3d, 24u, bytes) : NULL;
                    const int inplace = (dst != NULL);
                    if (!inplace) { dst = vbp + pos; ef_cst[nch] = pos; ef_cnv[nch++] = nv; pos += bytes; }
                    uint32_t *o32 = (uint32_t *)(void *)dst;
                    const float *vp = &ef_vis4[4u * q0];
                    uint32x4_t prev3 = vdupq_n_u32(0u);
                    for (uint32_t q = 0; q < cn; q++, vp += 4) {
                        const efv vc = vld1q_f32(vp);
                        const uint32x4_t v0 = vreinterpretq_u32_f32(EFV_SEL(m3, colv, EFV_ADD(vc, d0v)));
                        const uint32x4_t v1 = vreinterpretq_u32_f32(EFV_SEL(m3, colv, EFV_ADD(vc, d1v)));
                        const uint32x4_t v2 = vreinterpretq_u32_f32(EFV_SEL(m3, colv, EFV_ADD(vc, d2v)));
                        const uint32x4_t v3 = vreinterpretq_u32_f32(EFV_SEL(m3, colv, EFV_ADD(vc, d3v)));
                        if (q) {
                            vst1q_u32(o32 + 0,  prev3);
                            vst1q_u32(o32 + 4,  vcombine_u32(uv11, vget_low_u32(v0)));
                            vst1q_u32(o32 + 8,  vcombine_u32(vget_high_u32(v0), uv00));
                            o32 += 12;
                        }
                        prev3 = v3;
                        vst1q_u32(o32 + 0,  v0);
                        vst1q_u32(o32 + 4,  vcombine_u32(uv00, vget_low_u32(v1)));
                        vst1q_u32(o32 + 8,  vcombine_u32(vget_high_u32(v1), uv01));
                        vst1q_u32(o32 + 12, v2);
                        vst1q_u32(o32 + 16, vcombine_u32(uv10, vget_low_u32(v3)));
                        vst1q_u32(o32 + 20, vcombine_u32(vget_high_u32(v3), uv11));
                        o32 += 24;
                    }
                    if (inplace) {
                        const int setdecl = !(g[h_w + 0x374u] && rd32(g + h_w + 0x60u) == h_vd);
                        if (sa2v_d3d9_chao_draw_up_inplace(h_vd, setdecl, h_prim3d, nv - 2u, nv, 24u, dst, bytes)) {
                            wr32(g + h_w + 0x60u, h_vd); wr32(g + h_w + 0x64u, 0u);
                            NEE.draws++; if (nv > NEE.maxrun) NEE.maxrun = nv;
                            EF.strips++; ef_used_up = 1;
                        } else {
                            memcpy(vbp + pos, dst, bytes);
                            ef_cst[nch] = pos; ef_cnv[nch++] = nv; pos += bytes;
                        }
                    }
                    q0 += cn;
                }
            }
        } else {
        const float32x4_t fk = efv_set(fk0, -fk0, fk4, -fk4);
        const float32x4_t fz = efv_set(fa568, -fa56c, fa570, -fa574);
        const float32x4_t fr = efv_set(rx * ak0 - af * fa568, rx * ak0 + af * fa56c,
                                       ry * ak4 - af * fa570, ry * ak4 + af * fa574);
        const float fzb_a[2] = { z_hi, z_far };
        const float32x2_t fzb = vld1_f32(fzb_a);
        for (uint32_t i = 0; i < count; i++, p += 12) {
            const float px = ldf(p), py = ldf(p + 4), pz = ldf(p + 8);
            acc = EFV_ADD(EFV_ADD(EFV_MULS(c1v, py), EFV_MULS(c0v, px)), EFV_MULS(c2v, pz));
            v = EFV_ADD(acc, tv);
            okm = EFM_AND(okm, EFV_EQ(v, v));
            const float32x2_t vlo = vget_low_f32(v), vhi = vget_high_f32(v);
            const float32x4_t vxy = vcombine_f32(vdup_lane_f32(vlo, 0), vdup_lane_f32(vlo, 1));
            const float32x4_t lhs = vaddq_f32(vmulq_f32(vxy, fk), vmulq_lane_f32(fz, vhi, 0));
            const uint32x4_t  ms  = ef_gtq(lhs, fr);
            const float32x2_t vz2 = vdup_lane_f32(vhi, 0);
            const float32x2_t vzz = vtrn_f32(vz2, vneg_f32(vz2)).val[0];
            const uint32x2_t  mz  = ef_gtd(vzz, fzb);
            const uint32x2_t  m2  = vorr_u32(vorr_u32(vget_low_u32(ms), vget_high_u32(ms)), mz);
            if (vget_lane_u32(vpmax_u32(m2, m2), 0) != 0u) { lastvis = 0; continue; }
            const efv v0 = EFV_SEL(m3, colv, EFV_ADD(v, d0v));
            const efv v1 = EFV_SEL(m3, colv, EFV_ADD(v, d1v));
            const efv v2 = EFV_SEL(m3, colv, EFV_ADD(v, d2v));
            const efv v3 = EFV_SEL(m3, colv, EFV_ADD(v, d3v));
            lo4 = v0; hi4 = v3;
            u8 *o = vbp + pos;
            if (__builtin_expect(run == cap, 0)) { ef_cnv[nch++] = 6u * run - 2u; ef_cst[nch] = pos; run = 0; }
            if (run) {
                efv_st(o, ph);       wr32(o + 16, one); wr32(o + 20, one);
                efv_st(o + 24, v0);  wr32(o + 40, kb);  wr32(o + 44, kb);
                o += 48; pos += 48u;
            }
            ph = v3;
            efv_st(o,      v0); wr32(o + 16, kb);  wr32(o + 20, kb);
            efv_st(o + 24, v1); wr32(o + 40, kb);  wr32(o + 44, one);
            efv_st(o + 48, v2); wr32(o + 64, one); wr32(o + 68, kb);
            efv_st(o + 72, v3); wr32(o + 88, one); wr32(o + 92, one);
            pos += 96u; run++; j++; lastvis = 1;
        }
        }
#else
        (void)ef_vis; (void)use_2pass;
        const __m128 fk = _mm_set_ps(-fk4, fk4, -fk0, fk0);
        const __m128 fz = _mm_set_ps(-fa574, fa570, -fa56c, fa568);
        const __m128 fr = _mm_set_ps(ry * ak4 + af * fa574, ry * ak4 - af * fa570,
                                     rx * ak0 + af * fa56c, rx * ak0 - af * fa568);
        for (uint32_t i = 0; i < count; i++, p += 12) {
            const float px = ldf(p), py = ldf(p + 4), pz = ldf(p + 8);
            acc = EFV_ADD(EFV_ADD(EFV_MULS(c1v, py), EFV_MULS(c0v, px)), EFV_MULS(c2v, pz));
            v = EFV_ADD(acc, tv);
            okm = EFM_AND(okm, EFV_EQ(v, v));
            const float vz = EFV_LANE2(v);
            if (vz > z_hi || -vz > z_far) { lastvis = 0; continue; }
            const __m128 vxy = _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 1, 0, 0));
            const __m128 lhs = _mm_add_ps(_mm_mul_ps(vxy, fk), _mm_mul_ps(fz, _mm_set1_ps(vz)));
            if (_mm_movemask_ps(_mm_cmpgt_ps(lhs, fr)) != 0) { lastvis = 0; continue; }
            const efv v0 = EFV_SEL(m3, colv, EFV_ADD(v, d0v));
            const efv v1 = EFV_SEL(m3, colv, EFV_ADD(v, d1v));
            const efv v2 = EFV_SEL(m3, colv, EFV_ADD(v, d2v));
            const efv v3 = EFV_SEL(m3, colv, EFV_ADD(v, d3v));
            lo4 = v0; hi4 = v3;
            u8 *o = vbp + pos;
            if (__builtin_expect(run == cap, 0)) { ef_cnv[nch++] = 6u * run - 2u; ef_cst[nch] = pos; run = 0; }
            if (run) {
                efv_st(o, ph);       wr32(o + 16, one); wr32(o + 20, one);
                efv_st(o + 24, v0);  wr32(o + 40, kb);  wr32(o + 44, kb);
                o += 48; pos += 48u;
            }
            ph = v3;
            efv_st(o,      v0); wr32(o + 16, kb);  wr32(o + 20, kb);
            efv_st(o + 24, v1); wr32(o + 40, kb);  wr32(o + 44, one);
            efv_st(o + 48, v2); wr32(o + 64, one); wr32(o + 68, kb);
            efv_st(o + 72, v3); wr32(o + 88, one); wr32(o + 92, one);
            pos += 96u; run++; j++; lastvis = 1;
        }
#endif
    } else for (uint32_t i = 0; i < count; i++, p += 12) {
        const float px = ldf(p), py = ldf(p + 4), pz = ldf(p + 8);
        acc = EFV_ADD(EFV_ADD(EFV_MULS(c1v, py), EFV_MULS(c0v, px)), EFV_MULS(c2v, pz));
        v = EFV_ADD(acc, tv);
        okm = EFM_AND(okm, EFV_EQ(v, v));
        if (EFV_GT2(v, kv)) { lastvis = 0; continue; }   /* v.z > K: behind the plane, no quad */
        hi4 = EFV_SEL(m3, colv, EFV_ADD(pb, v));
        lo4 = EFV_SEL(m23, hi4, EFV_SUB(v, pb));
        u8 *o = vbp + pos;
        if (direct) {   /* env_fast=3: the stitched strip itself (ne_env's layout: the previous quad's last vertex and this quad's first one repeated between quads) */
            if (__builtin_expect(run == cap, 0)) { ef_cnv[nch++] = 6u * run - 2u; ef_cst[nch] = pos; run = 0; }   /* ne_env's run length: a new strip */
            if (run) {
                efv_st(o, ph);       wr32(o + 16, one); wr32(o + 20, one);
                efv_st(o + 24, lo4); wr32(o + 40, kb);  wr32(o + 44, kb);
                o += 48; pos += 48u;
            }
            ph = hi4;
        }
        efv_st(o, lo4);                        wr32(o + 16, kb);  wr32(o + 20, kb);
        efv_st(o + 24, EFV_SEL(m1, hi4, lo4)); wr32(o + 40, kb);  wr32(o + 44, one);
        efv_st(o + 48, EFV_SEL(m1, lo4, hi4)); wr32(o + 64, one); wr32(o + 68, kb);
        efv_st(o + 72, hi4);                   wr32(o + 88, one); wr32(o + 92, one);
#if !defined(__arm__)
        if (__builtin_expect(ef_mut == 1, 0) && j % 97u == 5u) wr32(o + 48, rd32(o + 48) ^ 1u);   /* mutant: one ulp in one x of every 97th quad */
        if (__builtin_expect(ef_mut == 5, 0) && direct && run && j % 97u == 5u) wr32(o - 48, rd32(o - 48) ^ 1u);   /* mutant: one ulp in a stitch vertex (direct) */
#endif
        pos += 96u;
        if (__builtin_expect(!direct && run == cap, 0)) {   /* ne_env's record is full when this quad's draw call arrives: the stitched strip goes behind this quad */
            ef_snap *sn = &ef_fl[nfl++]; sn->acc = acc; sn->v = v; sn->lo4 = lo4; sn->hi4 = hi4; sn->i = i;
            pos += strip; run = 0;
        }
        run++; j++; lastvis = 1;
    }
    const uint32_t f1 = lean_csr(); lean_setcsr((f1 & ~EF_FM) | (f0 & EF_FM));
    if (__builtin_expect((f1 & EF_FM) != 0, 0)) { EF.d_flags++; return 0; }
    if (__builtin_expect(!efm_all(okm), 0)) { EF.d_nan++; return 0; }
    /* ---- commit ---- */
    const uint32_t SELF = wj ? 0x491830u : 0x491600u; MARK(SELF);
    const uint32_t sw0 = rd16z(s + N_SW) & ~0x3800u, top0 = (rd16z(s + N_SW) >> 11) & 7u, F = E - (wj ? 0x78u : 0x70u), d = wj ? 5u : 4u;
    uint32_t ax = 0;
    const uint32_t endpos = pos;
    if (direct && run) ef_cnv[nch++] = 6u * run - 2u;
    pos = c0; run = 0; nfl = 0;
    for (uint32_t q = 0; !direct && q < j; q++) {
        const uint32_t st = pos; pos += 96u;
        if (__builtin_expect(run == cap, 0)) {   /* the flush inside this quad's draw call, with the guest state the x86c native has at that CALL */
            const ef_snap *sn = &ef_fl[nfl++];
            u8 t[16]; efv_st(t, sn->v); float vz; memcpy(&vz, t + 8, 4);
            wr32(g + 0x01933F0Cu, pos);
            wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 4u); wr32(g + 0x01933F08u, st); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
            ef_frame_out(wj, g, E, count - (sn->i + 1u), r0, kb, sn->acc, sn->v, 1, sn->lo4, sn->hi4);
            const uint32_t pn = pts + 12u * (sn->i + 1u), swb = ef_sw(s, sw0, vz < K ? 0x0100u : 0x4000u, d, &ax);
            wr32(s + N_EAX, vb + st + 88u); wr32(s + N_EDX, 0x10u); wr32(s + N_ESI, 0u); wr32(s + N_ESP, F - 4u);
            if (!wj) { wr32(s + N_ECX, F + 0x78u); wr32(s + N_EBX, pn); wr32(s + N_EBP, 0u); wr32(s + N_EDI, col); }
            else     { wr32(s + N_ECX, F + 0x80u); wr32(s + N_EBX, vb); wr32(s + N_EBP, pn); wr32(s + N_EDI, 0u); }
            wr16(s + N_SW, swb | (top0 << 11));
            nee_flush(s, g); MARK(SELF); EF.flushes++;
            pos += strip;
            if (__builtin_expect(rd32(g + 0x01933F0Cu) != pos, 0)) EF.poserr++;
            run = 0;
        }
        nee_p.start[nee_p.n++] = st; run++;
    }
    if (direct) pos = endpos;
    NEE.quads += j; EF.fast[wj]++; EF.quads[wj] += j; EF.culled[wj] += count - j;
    wr32(g + 0x01933F0Cu, pos);
    if (j) { wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u); wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u); }
    ef_frame_out(wj, g, E, 0u, r0, kb, acc, v, j != 0, lo4, hi4);
    const float vzl = EFV_LANE2(v);   /* the last point's FCOM image */
    const uint32_t swb = ef_sw(s, sw0, vzl > K ? 0u : vzl < K ? 0x0100u : 0x4000u, d, &ax);
    wr32(s + N_EAX, lastvis ? 0u : (((j ? 0u : r0[0]) & 0xFFFF0000u) | ax));
    wr32(s + N_ECX, wj ? (j ? F + 0x80u : r0[1]) : M);
    wr32(s + N_EDX, j ? 0x10u : r0[2]);
    wr32(s + N_EBX, r0[3]); wr32(s + N_EBP, r0[4]); wr32(s + N_ESI, r0[5]); wr32(s + N_EDI, r0[6]); wr32(s + N_ESP, E + 4u);
    wr16(s + N_SW, swb | (top0 << 11));
#if !defined(__arm__)
    if (__builtin_expect(ef_mut == 2, 0)) wr32(s + N_ECX, rd32(s + N_ECX) + 1u);            /* mutant: a wrong end register */
    if (__builtin_expect(ef_mut == 3, 0)) wr32(g + E - 0x5Cu, rd32(g + E - 0x5Cu) ^ 1u);    /* mutant: one ulp in a stack scratch slot */
    if (__builtin_expect(ef_mut == 4, 0) && j) wr32(g + 0x01933F0Cu, pos + 24u);            /* mutant: a wrong cursor */
#endif
    if (direct && nch) {   /* the strips: the draws ne_env's flushes issue, all at the end of the call (nothing changes device state inside a builder) */
        const int sc = ne_env_scope; ne_env_scope = 0;
        for (uint32_t k = 0; k < nch; k++) {
            wr32(g + 0x01933F08u, ef_cst[k]); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, ef_cnv[k]); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
            nee_draw(s, g); NEE.draws++; if (ef_cnv[k] > NEE.maxrun) NEE.maxrun = ef_cnv[k];
        }
        wr32(g + 0x01933EFCu, 0u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 0u); wr32(g + 0x01933F08u, 0u); wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        ne_env_scope = sc; MARK(SELF); EF.direct++; EF.strips += nch;
    } else if (ef_used_up) {
        EF.direct++;
    }
    return 1;
}

/* ---- verify (env_fast=2; env_fast=4 = verify of the direct stitch) ---- */
typedef struct { u8 s[PN_SBYTES], stk[EF_STK_N], glb[0x20], mtx[0x90]; uint32_t mptr, n, dryh, dryn, dryv, dryb, start[NEE_CAP]; u8 *vtx; } ef_rec;
static ef_rec *ef_r;   /* [0] entry snapshot, [1] fast, [2] x86c native: allocated at the first verified call */
static void ef_take(ef_rec *r, const u8 *s, const u8 *g, uint32_t E, uint32_t M, uint32_t vp) {
    memcpy(r->s, s, PN_SBYTES); memcpy(r->stk, g + (uint32_t)(E - EF_STK_LO), EF_STK_N); memcpy(r->glb, g + 0x01933EF8u, 0x20u);
    if (M) memcpy(r->mtx, g + (uint32_t)(M - 0x30u), 0x90u); else memset(r->mtx, 0, 0x90u);
    r->mptr = rd32(g + 0x01A557FCu); r->n = nee_p.n; memcpy(r->start, nee_p.start, sizeof r->start); r->dryh = nee_dryh; r->dryn = nee_dryn; r->dryv = nee_dryv; r->dryb = nee_dryb;
    if (vp) memcpy(r->vtx, g + vp, EF_VBN);
}
static void ef_put(const ef_rec *r, u8 *s, u8 *g, uint32_t E, uint32_t M, uint32_t vp) {
    memcpy(s, r->s, PN_SBYTES); memcpy(g + (uint32_t)(E - EF_STK_LO), r->stk, EF_STK_N); memcpy(g + 0x01933EF8u, r->glb, 0x20u);
    wr32(g + 0x01A557FCu, r->mptr); if (M) memcpy(g + (uint32_t)(M - 0x30u), r->mtx, 0x90u);
    if (vp) memcpy(g + vp, r->vtx, EF_VBN);
    nee_p.n = 0; nee_dryh = 2166136261u; nee_dryv = 2166136261u; nee_dryn = 0; nee_dryb = 0;
}
static void ef_note(int f, unsigned off) { EF.fields |= 1ull << f; if (EF.first < 0) { EF.first = f; EF.off = off; } }
static void *ef_verify(const int wj, const int direct, gfn *nat, void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!ef_r) { ef_r = (ef_rec *)calloc(3, sizeof *ef_r); if (ef_r) for (int i = 0; i < 3; i++) ef_r[i].vtx = (u8 *)malloc(EF_VBN); }
    if (!ef_r || !ef_r[0].vtx || !ef_r[1].vtx || !ef_r[2].vtx) return nat(state, pc, memory);
    const uint32_t E = rd32(s + N_ESP), M = rd32(g + 0x01A557FCu), vb = rd32(g + 0x01933EF8u), c0 = rd32(g + 0x01933F0Cu);
    const uint32_t vp = (vb && (uint64_t)c0 + EF_VBN <= 0x01400000u) ? vb + c0 : 0u;
    const __typeof__(NEE) nee0 = NEE; const uint64_t fl0 = EF.flushes, dir0 = EF.direct, str0 = EF.strips;
    nee_dryh = 2166136261u; nee_dryv = 2166136261u; nee_dryn = 0; nee_dryb = 0; nee_p.n = 0;
    ef_take(&ef_r[0], s, g, E, M, vp);
    nee_dry = 1;
    const int done = ef_run(wj, direct, s, g);
    if (!done) {   /* declined: only speculative vertex bytes were written; put them back and run the x86c native */
        nee_dry = 0; ef_put(&ef_r[0], s, g, E, M, vp); EF.vdecl++;
        return nat(state, pc, memory);
    }
    ef_take(&ef_r[1], s, g, E, M, vp);
    ef_put(&ef_r[0], s, g, E, M, vp);
    nat(state, pc, memory);
    if (direct) { ne_env_scope = 0; nee_flush(state, g); ne_env_scope = 1; }   /* direct: the comparison is after ne_env's end-of-call draw */
    ef_take(&ef_r[2], s, g, E, M, vp);
    nee_dry = 0;
    const ef_rec *a = &ef_r[1], *b = &ef_r[2]; int bad = 0;
    static const unsigned RF[8] = { N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP };
    for (int i = 0; i < 8; i++) if (rd32(a->s + RF[i]) != rd32(b->s + RF[i])) { bad = 1; ef_note(i, 0); }
    if (rd16z(a->s + N_SW) != rd16z(b->s + N_SW)) { bad = 1; ef_note(8, 0); }
    if (rd16z(a->s + N_CW) != rd16z(b->s + N_CW)) { bad = 1; ef_note(9, 0); }
    if (memcmp(a->s + N_SWF, b->s + N_SWF, 20)) { bad = 1; ef_note(10, 0); }
    if (!direct) {
        if (a->n != b->n || memcmp(a->start, b->start, 4u * (a->n <= NEE_CAP ? a->n : NEE_CAP))) { bad = 1; ef_note(11, a->n); }
        if (a->dryh != b->dryh || a->dryn != b->dryn) { bad = 1; ef_note(12, a->dryn); }
    } else {   /* direct: the same draws with the same vertex bytes; the cursor is expected to differ: it must be the entry cursor + exactly the drawn bytes */
        if (a->dryv != b->dryv || a->dryn != b->dryn) { bad = 1; ef_note(12, a->dryn); }
        if (rd32(a->glb + 0x14) != c0 + a->dryb || a->dryb != b->dryb || rd32(a->glb + 0x14) > rd32(b->glb + 0x14)) { bad = 1; ef_note(18, 0); }
        EF.vsaved += rd32(b->glb + 0x14) - rd32(a->glb + 0x14);
        memcpy(ef_r[1].glb + 0x14, b->glb + 0x14, 4);
    }
#define EF_CMPW(fld, n, k) do { unsigned o_ = 0; while (o_ < (n) && a->fld[o_] == b->fld[o_]) o_++; if (o_ < (n)) { bad = 1; ef_note(k, o_); } } while (0)
    EF_CMPW(stk, EF_STK_N, 13); EF_CMPW(glb, 0x20u, 14); EF_CMPW(mtx, 0x90u, 15);
    if (a->mptr != b->mptr) { bad = 1; ef_note(15, 0x90u); }
    if (vp && !direct) EF_CMPW(vtx, EF_VBN, 16);
    EF_CMPW(s, PN_SBYTES, 17);
#undef EF_CMPW
    ef_put(&ef_r[0], s, g, E, M, vp);
    NEE = nee0; EF.flushes = fl0; EF.direct = dir0; EF.strips = str0;
    EF.v++; EF.vbad += (uint64_t)bad;
    return nat(state, pc, memory);   /* the real run */
}
static void ef_dump(void (*out)(const char *)) {
    char b[700];
    if (sa2v_env_fast || EF.fast[0] || EF.fast[1]) {
    snprintf(b, sizeof b, "ENVFAST mode %d fast GF %llu WJ %llu quads GF %llu WJ %llu culled GF %llu WJ %llu flushes %llu poserr %llu declined cw %llu count %llu rot %llu room %llu alias %llu flags %llu nan %llu pend %llu "
             "direct calls %llu strips %llu verify %llu mism %llu declined %llu fields 0x%llx first %d+%u cursor bytes saved %llu",
             sa2v_env_fast, (unsigned long long)EF.fast[0], (unsigned long long)EF.fast[1], (unsigned long long)EF.quads[0], (unsigned long long)EF.quads[1],
             (unsigned long long)EF.culled[0], (unsigned long long)EF.culled[1], (unsigned long long)EF.flushes, (unsigned long long)EF.poserr,
             (unsigned long long)EF.d_cw, (unsigned long long)EF.d_cnt, (unsigned long long)EF.d_rot, (unsigned long long)EF.d_room, (unsigned long long)EF.d_alias,
             (unsigned long long)EF.d_flags, (unsigned long long)EF.d_nan, (unsigned long long)EF.d_pend,
             (unsigned long long)EF.direct, (unsigned long long)EF.strips, (unsigned long long)EF.v, (unsigned long long)EF.vbad, (unsigned long long)EF.vdecl, (unsigned long long)EF.fields, EF.first, EF.off, (unsigned long long)EF.vsaved);
    out(b);
    }
#if !defined(__arm__)
    for (int k = 0; k < 2; k++) if (EF.calls[k]) {
        snprintf(b, sizeof b, "ENVTIME %s builder calls %llu quads %llu body %.2f us/call %.1f ns/quad, end flush %.2f us/call (host)", k ? "WJ 491830" : "GF 491600",
                 (unsigned long long)EF.calls[k], (unsigned long long)EF.ns_quads[k], (double)EF.ns_body[k] / 1e3 / (double)EF.calls[k],
                 EF.ns_quads[k] ? (double)EF.ns_body[k] / (double)EF.ns_quads[k] : 0.0, (double)EF.ns_flush[k] / 1e3 / (double)EF.calls[k]);
        out(b);
    }
#endif
}
