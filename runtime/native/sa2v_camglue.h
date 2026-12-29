/* sa2v_camglue.h: cam_glue, the camera land query's hot callees without the guest call protocol (camglue helper 2026-10-31,
 * PERFORMANCE.md "cam_glue"). Included once, by sa2v_native_ninja2.c, after its x86c CALL macro.
 *
 * Why (host tree probe of the camera task 0x4EB8E0, tools/dlobj/build_tree.sh ROOTS=4eb8e0, work/camglue/tree25.log and
 * tree8.log, cam_nat=7): per camera tick the land query native 0x48CE40 (12 calls in Death Chamber, 20 in Security Hall;
 * 52-58 % of the camera inclusive) makes 76-99 guest calls of the TRANSLATED vector normaliser 0x77F3A0 (+ its _CIsqrt),
 * the biggest translated remainder of the camera (5.4 % self), and 240-268 calls of the native matrix leaf 0x426D50 plus
 * ~100 of the rotations 0x4274E0 / 0x4275B0 (the leaves 9-13 % self). Each guest call stores all eight registers and the
 * status word to the state, enters the callee, which loads them back, and reloads them all after the return.
 * Here, in the x86c natives of sa2v_native_ninja2.c only (0x48C290, 0x47D160, 0x48CE40, 0x492970; Sonic's collision uses
 * the same natives), the CALL macro's hook runs:
 *   0x77F3A0  cg_77f3a0: its x86c body (tools/x87sem/x86c, the ninja2 dialect: R = r24 at PC24, cmpcc / FNSTSW images as
 *             the other x86c natives) on the caller's register values, the inner _CIsqrt through the CALL macro's
 *             cis_direct path; guest stack frame (return address, saved EBP, the float temporary) written as before;
 *   leaves    sa2v_leafdirect.h's LFD_CALL (P4-C, proven by tools/x87sem/difftest/leaf_direct_diff.sh): 0x426CC0,
 *             0x426E40, 0x426D50, 0x4273B0, 0x427470, 0x4274E0, 0x4275B0, 0x427680.
 * Not reproduced (as in every x86c native): the x87 slots the callee pushed and popped below the result (dead), the tag word,
 * FOP/FIP, the integer flags. The result slot (TOP - 1 after 0x77F3A0) is written as the guest call leaves it.
 *
 * Key: run.cfg cam_glue= (host env SA2V_CAM_GLUE), default 0 = unchanged (one load and a branch at those call sites only;
 * the hook folds away at every other call site: va is a literal). 1 = both, 3 = 0x77F3A0 only, 4 = leaves only,
 * 2 = verify: every hooked call runs the direct path first on the real state (the guest windows it can write saved), then
 * the windows are restored and the guest call runs as before; registers, ESP, the status word base, the x87 result and
 * every window byte are compared; the guest call's results are kept. CAMGLUE line at stop (host: every 4096 calls).
 * Live A/B "cam_glue" 0/1/3/4 (pure: both paths leave the same state). */
#ifndef SA2V_CAMGLUE_H
#define SA2V_CAMGLUE_H
#ifndef CG_MUTANT
#define CG_MUTANT 0   /* host self-check only: 1 = 0x77F3A0 result lsb, 2 = no [esi+8] store, 3 = AX image, 4 = 0x426D50 ecx, 5 = no return address */
#endif
int sa2v_cam_glue;   /* run.cfg cam_glue= (poc/sa2v-vita/src/main.c) / host env SA2V_CAM_GLUE */
static uint32_t cg_n77, cg_nleaf, cg_ver, cg_mism, cg_mfield, cg_first_field = 0xFFFFFFFFu, cg_first_va;
void sa2v_camglue_dump(void (*out)(const char *));
#include <stdio.h>
#if !defined(__arm__)
#include <stdlib.h>
__attribute__((constructor)) static void cg_env(void) { const char *e = getenv("SA2V_CAM_GLUE"); if (e) sa2v_cam_glue = atoi(e); }
static void cg_host_line(const char *l) { fprintf(stderr, "%s\n", l); }
#define CG_HOST_TICK() do { if (((cg_n77 + cg_nleaf + cg_ver) & 4095u) == 0) sa2v_camglue_dump(cg_host_line); } while (0)   /* the harness ends with _exit */
#else
#define CG_HOST_TICK() ((void)0)
#endif
void sa2v_camglue_dump(void (*out)(const char *)) {
    if (!sa2v_cam_glue && !cg_ver && !cg_n77 && !cg_nleaf) return;
    char b[220];
    snprintf(b, sizeof b, "CAMGLUE mode %d direct 77f3a0 %u leaves %u verify %u mism %u fields 0x%x first %d va %06x",
             sa2v_cam_glue, (unsigned)cg_n77, (unsigned)cg_nleaf, (unsigned)cg_ver, (unsigned)cg_mism, (unsigned)cg_mfield,
             cg_first_field == 0xFFFFFFFFu ? -1 : (int)cg_first_field, (unsigned)cg_first_va);
    out(b);
}
#define CG_IS77(va) ((va) == 0x77f3a0u)
#define CG_VA(va) (CG_IS77(va) || LFD_VA(va))
struct cg_regs;
static inline __attribute__((always_inline)) void cg_direct(u8 *s, u8 *g, const uint32_t SELF, const int p24, const unsigned top0,
    const uint32_t va, const uint32_t ret, struct cg_regs *rg);
static __attribute__((noinline, cold)) void cg_verify(u8 *s, u8 *g, const uint32_t SELF, const int p24, const unsigned top0,
    const uint32_t va, const uint32_t ret, gfn *fn, const unsigned d0, const unsigned d1, struct cg_regs *rg);
/* the CALL-macro hook (sa2v_native_ninja2.c): folds to nothing unless va is one of the hooked callees */
#define CG_HOOK(fn, va, ret, d0, d1) \
        if (CG_VA(va) && sa2v_cam_glue) { \
            const int m_ = sa2v_cam_glue; \
            if (m_ == 1 || (m_ == 3 && CG_IS77(va)) || (m_ == 4 && !CG_IS77(va))) { \
                struct cg_regs r_; CG_LOAD(r_); cg_direct(s, g, SELF, p24, top0, (va), (ret), &r_); CG_STORE(r_); \
                if (CG_IS77(va)) { x[0] = r_.x0; cg_n77++; } else cg_nleaf++; \
                CG_HOST_TICK(); break; \
            } \
            if (m_ == 2) { \
                struct cg_regs r_; CG_LOAD(r_); cg_verify(s, g, SELF, p24, top0, (va), (ret), fn, (d0), (d1), &r_); CG_STORE(r_); \
                if (d1) x[0] = r_.x0; break; \
            } \
        }
/* the caller's register variables, passed by pointer to the out-of-line paths */
struct cg_regs { uint32_t r[8]; uint32_t swbase; double x0; };   /* r: eax ecx edx ebx ebp esi edi esp */
#define CG_LOAD(R_) do { (R_).r[0] = eax; (R_).r[1] = ecx; (R_).r[2] = edx; (R_).r[3] = ebx; (R_).r[4] = ebp; (R_).r[5] = esi; \
        (R_).r[6] = edi; (R_).r[7] = esp; (R_).swbase = swbase; (R_).x0 = x[0]; } while (0)
#define CG_STORE(R_) do { eax = (R_).r[0]; ecx = (R_).r[1]; edx = (R_).r[2]; ebx = (R_).r[3]; ebp = (R_).r[4]; esi = (R_).r[5]; \
        edi = (R_).r[6]; esp = (R_).r[7]; swbase = (R_).swbase; } while (0)

/* 0x77F3A0 (ESI -> a float vector; result |v| in ST0, the vector normalised when |v| > [0x904E00]): x86c body, ninja2
 * dialect (work/camglue/x86c/77f3a0.c, X86C_DOUT=1). Entry: rg->r[7] = the callee's entry ESP (return address there). */
static __attribute__((noinline)) void cg_77f3a0(u8 *s, u8 *g, const uint32_t SELF, const int p24, const unsigned top0, struct cg_regs *rg) {
    uint32_t eax = rg->r[0], ecx = rg->r[1], edx = rg->r[2], ebx = rg->r[3], ebp = rg->r[4], esi = rg->r[5], edi = rg->r[6], esp = rg->r[7];
    uint32_t swbase = rg->swbase, ax_sw = 0; double x[8]; int fl_z = 0, fl_s = 0; (void)fl_z; (void)fl_s; (void)ax_sw;
    L_77f3a0: COVX(0x77f3a0);
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    ebp = esp;
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    const double t2 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    const uint32_t t3 = (uint32_t)(esp - 0x8u);
    esp = t3;
    const double t5 = (double)ldf(g + (uint32_t)(esi));
    const double t6 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    const double t7 = R(t5 * t5);
    const double t8 = R(t2 * t2);
    const double t9 = R(t8 + t7);
    const double t10 = R(t6 * t6);
    const double t11 = R(t9 + t10);
    const unsigned t12 = cmpcc(0.0, t11);
    ax_sw = swbase | t12 | (((top0 - 2u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    if (!par8(((ax_sw >> 8) & 0x5u))) {   /* 77f3ca jp taken (sum <= 0 or unordered: C0 = C2) -> 77f3d0 fstp st(1): keeps the 0 */
        x[0] = 0.0;
    } else {                               /* not taken -> 77f3cc fstp st(0): keeps the sum */
        x[0] = t11;
    }
    L_77f3d2: COVX(0x77f3d2);
    CALL(sub_8290a0, 0x8290a0u, 0x77f3d7u, 1, 1);
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    const double t13 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    stf(g + (uint32_t)(esp + 0x4u), (float)t13);
    const double t14 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    const unsigned t15 = cmpcc(t14, ldd(g + (uint32_t)(0x904e00u)));
    ax_sw = swbase | t15 | (((top0 - 1u) & 7u) << 11);
    eax = (eax & 0xFFFF0000u) | (CG_MUTANT == 3 ? ax_sw ^ 0x100u : ax_sw);
    x[0] = t14;
    if (((ax_sw >> 8) & 0x41u) == 0) {    /* 77f3f4: |v| > the threshold: scale by 1 / |v| (as float) */
        const double t17 = R(1.0 / x[0]);
        stf(g + (uint32_t)(esp + 0x4u), (float)t17);
        const double t18 = (double)ldf(g + (uint32_t)(esi));
        const double t19 = (double)ldf(g + (uint32_t)(esp + 0x4u));
        const double t20 = R(t18 * t19);
        stf(g + (uint32_t)(esi), (float)t20);
        const double t21 = R(t19 * (double)ldf(g + (uint32_t)(esi + 0x4u)));
        stf(g + (uint32_t)(esi + 0x4u), (float)t21);
        const double t22 = R(t19 * (double)ldf(g + (uint32_t)(esi + 0x8u)));
        if (CG_MUTANT != 2) stf(g + (uint32_t)(esi + 0x8u), (float)t22);
    }
    L_77f41a: COVX(0x77f41a);
    esp = ebp;
    const uint32_t t16 = rd32(g + esp);
    esp += 4;
    ebp = t16;
    esp += 4;   /* ret */
    if (CG_MUTANT == 1) { uint64_t u; memcpy(&u, &x[0], 8); u ^= 1u; memcpy(&x[0], &u, 8); }
    memcpy(s + N_ST0 + N_STS * ((top0 - 1u) & 7u), &x[0], 8);   /* the result slot, as the guest call leaves it */
    rg->r[0] = eax; rg->r[1] = ecx; rg->r[2] = edx; rg->r[3] = ebx; rg->r[4] = ebp; rg->r[5] = esi; rg->r[6] = edi; rg->r[7] = esp;
    rg->swbase = swbase; rg->x0 = x[0];
}
/* a leaf at the call site (the caller's variables; E = esp - 4, return address written by the hook) */
static __attribute__((noinline)) void cg_leaf(u8 *g, const int p24, const uint32_t va, struct cg_regs *rg) {
    uint32_t eax = rg->r[0], ecx = rg->r[1], edx = rg->r[2], ebx = rg->r[3], ebp = rg->r[4], esi = rg->r[5], edi = rg->r[6], esp = rg->r[7];
    LFD_CALL(va);
    if (CG_MUTANT == 4 && va == 0x426d50u) ecx ^= 4u;
    rg->r[0] = eax; rg->r[1] = ecx; rg->r[2] = edx;
}
/* direct path on rg (entry: the caller's ESP; the return address written here, as the guest call does) */
static inline __attribute__((always_inline)) void cg_direct(u8 *s, u8 *g, const uint32_t SELF, const int p24, const unsigned top0,
                                                            const uint32_t va, const uint32_t ret, struct cg_regs *rg) {
    if (CG_MUTANT != 5) wr32(g + (uint32_t)(rg->r[7] - 4u), ret);
    if (CG_IS77(va)) { rg->r[7] -= 4u; cg_77f3a0(s, g, SELF, p24, top0, rg); }
    else cg_leaf(g, p24, va, rg);
}
/* verify windows: the stack around the caller's ESP (the frames, njSin / njCos frames) and the callee's output (below) */
#define CG_WS 0x200u
static int cg_wok(uint32_t a, uint32_t n) { return a >= 0x10000u && a <= 0xFFFFFFFFu - n; }
static __attribute__((noinline, cold)) void cg_verify(u8 *s, u8 *g, const uint32_t SELF, const int p24, const unsigned top0,
                                                      const uint32_t va, const uint32_t ret, gfn *fn, const unsigned d0, const unsigned d1,
                                                      struct cg_regs *rg) {
    static u8 sv[6][CG_WS], dv[6][CG_WS]; static u8 stsv[8][16];
    uint32_t wa[6], wn[6];
    wa[0] = rg->r[7] - (CG_WS - 0x10u); wn[0] = CG_WS;   /* [ESP - 1F0h, ESP + 10h) */
    for (int k = 1; k < 6; k++) wn[k] = 0;
    /* the callee's own output (a pointer it dereferences anyway): 0x77F3A0 [ESI, +12); 0x426CC0 / 0x426D50 / 0x4273B0 [EDX, +12);
     * 0x426E40 [EDX, +30h); 0x427470 [EAX, +30h); the rotations [EBX, +30h) */
    if (CG_IS77(va)) { wa[1] = rg->r[5]; wn[1] = 12; }
    else if (va == 0x426cc0u || va == 0x426d50u || va == 0x4273b0u) { wa[1] = rg->r[2]; wn[1] = 12; }
    else if (va == 0x426e40u) { wa[1] = rg->r[2]; wn[1] = 0x30; }
    else if (va == 0x427470u) { wa[1] = rg->r[0]; wn[1] = 0x30; }
    else { wa[1] = rg->r[3]; wn[1] = rg->r[3] ? 0x30 : 0; }
    for (int k = 0; k < 6; k++) { if (!cg_wok(wa[k], wn[k])) wn[k] = 0; if (wn[k]) memcpy(sv[k], g + wa[k], wn[k]); }
    for (int k = 0; k < 8; k++) memcpy(stsv[k], s + N_ST0 + N_STS * k, 8);
    uint16_t swsv; memcpy(&swsv, s + N_SW, 2);
    struct cg_regs dr = *rg;
    cg_direct(s, g, SELF, p24, top0, va, ret, &dr);
    for (int k = 0; k < 6; k++) if (wn[k]) { memcpy(dv[k], g + wa[k], wn[k]); }
    for (int k = 0; k < 6; k++) if (wn[k]) memcpy(g + wa[k], sv[k], wn[k]);   /* restore (later windows win on overlap: same bytes) */
    for (int k = 0; k < 6; k++) if (wn[k]) memcpy(g + wa[k], sv[k], wn[k]);
    for (int k = 0; k < 8; k++) memcpy(s + N_ST0 + N_STS * k, stsv[k], 8);
    memcpy(s + N_SW, &swsv, 2);
    /* the guest call, as the CALL macro does it */
    uint32_t eax = rg->r[0], ecx = rg->r[1], edx = rg->r[2], ebx = rg->r[3], ebp = rg->r[4], esi = rg->r[5], edi = rg->r[6], esp = rg->r[7];
    double x[8]; x[0] = rg->x0;
    uint32_t swbase = rg->swbase;
    for (unsigned i_ = 0; i_ < d0; i_++) memcpy(s + N_ST0 + N_STS * ((top0 - d0 + i_) & 7u), &x[i_], 8);
    { const uint16_t sw_ = (uint16_t)(swbase | (((top0 - d0) & 7u) << 11)); memcpy(s + N_SW, &sw_, 2); }
    wr32(g + esp - 4, ret);
    wr32(s + N_EAX, eax); wr32(s + N_ECX, ecx); wr32(s + N_EDX, edx); wr32(s + N_EBX, ebx);
    wr32(s + N_EBP, ebp); wr32(s + N_ESI, esi); wr32(s + N_EDI, edi); wr32(s + N_ESP, esp - 4);
    fn(s, va, g); MARK(SELF);
    eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX);
    ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP);
    { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x7D00u; }
    for (unsigned i_ = 0; i_ < d1; i_++) memcpy(&x[i_], s + N_ST0 + N_STS * ((top0 - d1 + i_) & 7u), 8);
    /* compare: fields 0-7 registers, 8 status word base, 9 x87 result, 10 + k window k */
    const uint32_t tr[8] = {eax, ecx, edx, ebx, ebp, esi, edi, esp};
    uint32_t bad = 0, first = 0xFFFFFFFFu;
    for (int k = 0; k < 8; k++) if (tr[k] != dr.r[k]) { bad |= 1u << k; if (first == 0xFFFFFFFFu) first = (uint32_t)k; }
    if (swbase != dr.swbase) { bad |= 1u << 8; if (first == 0xFFFFFFFFu) first = 8; }
    if (d1 && memcmp(&x[0], &dr.x0, 8)) { bad |= 1u << 9; if (first == 0xFFFFFFFFu) first = 9; }
    for (int k = 0; k < 6; k++) if (wn[k] && memcmp(g + wa[k], dv[k], wn[k])) { bad |= 1u << (10 + k); if (first == 0xFFFFFFFFu) first = 10u + (uint32_t)k; }
    cg_ver++;
    if (bad) { cg_mism++; cg_mfield |= bad; if (cg_first_field == 0xFFFFFFFFu) { cg_first_field = first; cg_first_va = va; } }
    rg->r[0] = eax; rg->r[1] = ecx; rg->r[2] = edx; rg->r[3] = ebx; rg->r[4] = ebp; rg->r[5] = esi; rg->r[6] = edi; rg->r[7] = esp;
    rg->swbase = swbase; rg->x0 = x[0];
    CG_HOST_TICK();
}
#endif
