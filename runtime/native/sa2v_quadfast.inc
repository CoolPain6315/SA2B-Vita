/* sa2v_quadfast.inc: run.cfg quad_fast= for the sprite-particle quad builder 0x4911E0 (see the comment above sa2v_quad_fast in
 * sa2v_partnat.c). Included inside body_4911e0 (tools/partnat/gen.sh) right after X86C_PROLOGUE, so every x86c register variable
 * (eax .. esp, swbase, top0, cw_, rc_host, ax_sw), s, g and p24 are in scope. On success it ends with the tail jump and
 * `goto out`; when it gives up it falls through to the generated body with every register as the prologue left it.
 *
 * Covered: the early-out (z > near plane) and the unrotated quad (low 16 bits of the angle zero). A rotated quad (matrix push, identity,
 * njTranslate, rotation, 4 points through the direct leaves) runs the generated body from its first instruction: nothing is written
 * before that decision.
 *
 * Frame, E = the entry ESP ([E] = return address, args [E+4] z offset, [E+8] half width, [E+0Ch] half height, [E+10h] angle,
 * [E+14h] colour, [E+18h] flags byte), B = E - 68h (the generated body's ESP after its pushes):
 *   E-60h ebx, E-64h ebp, E-68h esi (pushed), E-6Ch 0 (pushed ebx; the rotated path overwrites it with EDI), E-70h 4911FEh,
 *   E-5Ch .. E-54h the njCalcPoint result (x, y, z), B+18h .. B+34h the four u / four v floats, B+38h .. B+64h the four corners.
 * The generated body's x87 stack is empty at the tail jump. */
if (p24 && sa2v_quad_fast && (cw_ & 0xC00u) == 0u && rc_host == 0u) do {
#define QOV(a, al, b, bl) ((uint32_t)((a) - (b)) < (uint32_t)(bl) || (uint32_t)((b) - (a)) < (uint32_t)(al))
    const uint32_t qE = esp, qeax0 = eax, qedx0 = edx, qebx0 = ebx, qebp0 = ebp, qesi0 = esi;
    const uint32_t qM = rd32(g + 0x01A557FCu);
    const uint32_t qang = rd32(g + (uint32_t)(qE + 0x10u)), qcol = rd32(g + (uint32_t)(qE + 0x14u));
    const uint32_t qfl = g[(uint32_t)(qE + 0x18u)];
    if ((qang & 0xFFFFu) != 0u) { pn_qf_rotskip++; break; }   /* rotated quads: the generated body (host 2026-11-12: restating the matrix push / memset / rotation / 4 points is 5 % slower than the generated body, so it is left alone) */
    const uint32_t qvb = rd32(g + 0x01933EF8u), qW0 = rd32(g + 0x01933F0Cu);
    const uint32_t qO = qvb + qW0, qml = 0x30u, qF = qE - 0x200u;   /* qml: the matrix the one njCalcPoint reads */
    const float qN = ldf(g + 0x008AF004u), qA4 = ldf(g + (uint32_t)(qE + 4u)), qA8 = ldf(g + (uint32_t)(qE + 8u)), qAC = ldf(g + (uint32_t)(qE + 0xCu));
    if (!(qf_fin(qN) && qf_fin(qA4) && qf_fin(qA8) && qf_fin(qAC))) break;
    /* the output quad, the globals, the vector, the matrix and the frame are pairwise apart (the body re-reads the globals and
     * the matrix after it has written the frame; the sums below assume none of that aliases) */
    if (QOV(qO, 0x60, qF, 0x220) || QOV(0x01933EF8u, 0x20, qF, 0x220) || QOV(ecx, 12, qF, 0x220) || QOV(qM, qml, qF, 0x220) ||
        QOV(qO, 0x60, 0x01933EF8u, 0x20) || QOV(qO, 0x60, ecx, 12) || QOV(qO, 0x60, qM, qml) || QOV(0x01933EF8u, 0x20, qM, qml)) break;
    /* 4911e0 .. 4911f9: the pushes, ebp = colour, esi = matrix pointer, ebx = 0, njCalcPoint(esi, ecx) -> [E-5Ch] */
    wr32(g + (uint32_t)(qE - 0x60u), qebx0); wr32(g + (uint32_t)(qE - 0x64u), qebp0); wr32(g + (uint32_t)(qE - 0x68u), qesi0); wr32(g + (uint32_t)(qE - 0x6Cu), 0u);
    esp = qE - 0x6Cu; ebp = qcol; esi = qM; ebx = 0u; edx = qE - 0x5Cu; eax = qM;
    LEAF_426CC0(0x4911feu);
    const float qvx = ldf(g + (uint32_t)(qE - 0x5Cu)), qvy = ldf(g + (uint32_t)(qE - 0x58u)), qvz = ldf(g + (uint32_t)(qE - 0x54u));
    if (!(qf_fin(qvx) && qf_fin(qvy) && qf_fin(qvz))) { eax = qeax0; edx = qedx0; ebx = qebx0; ebp = qebp0; esi = qesi0; esp = qE; break; }
    if (qvz > qN) {   /* 49120d .. 491212: the early-out (4915EE): pops, ret */
        ax_sw = X86C_FNSTSW(0u, 2u);
        eax = (qM & 0xFFFF0000u) | ax_sw;
        PN_FMUT(37, eax ^= 0x10000u);
        ebx = qebx0; ebp = qebp0; esi = qesi0; esp = qE + 4u;
        pn_cnt.quad_early++; pn_qf_hit++; pn_qf_early++;
        goto out;
    }
    float pv[12];
    const float qu01 = (qfl & 0x10u) ? 1.0f : qN, qu23 = (qfl & 0x10u) ? qN : 1.0f;     /* u of vertices 0, 1 / 2, 3 */
    const float qa = (qfl & 0x20u) ? qN : 1.0f, qb = (qfl & 0x20u) ? 1.0f : qN;         /* v of vertices 0, 2 / 1, 3 */
    {   /* the quad in screen space: two sums, the corner z, two y values (flag 40h) */
        const float qd1 = qvx - qA8, qs1 = qvx + qA8, qzz = qvz + qA4;
        float qy0, qy1;
        if (qfl & 0x40u) { const float qh2 = qAC + qAC; qy0 = qvy; qy1 = qh2 + qvy; if (!qf_res(qh2, qAC == -qAC)) { eax = qeax0; edx = qedx0; ebx = qebx0; ebp = qebp0; esi = qesi0; esp = qE; break; } }
        else { qy0 = qvy - qAC; qy1 = qvy + qAC; }
        if (!(qf_res(qd1, qvx == qA8) && qf_res(qs1, qvx == -qA8) && qf_res(qzz, qvz == -qA4) &&
              ((qfl & 0x40u) ? qf_res(qy1, qAC + qAC == -qvy) : (qf_res(qy0, qvy == qAC) && qf_res(qy1, qvy == -qAC))))) {
            eax = qeax0; edx = qedx0; ebx = qebx0; ebp = qebp0; esi = qesi0; esp = qE; break;
        }
        PN_FMUT(34, if (qfl & 0x40u) qy1 = qvy + qAC);
        pv[0] = qd1; pv[1] = qy0; pv[2] = qzz; pv[3] = qd1; pv[4] = qy1; pv[5] = qzz;
        pv[6] = qs1; pv[7] = qy0; pv[8] = qzz; pv[9] = qs1; pv[10] = qy1; pv[11] = qzz;
    }
    /* committed from here on (no more give-up) */
    ax_sw = X86C_FNSTSW((qvz < qN) ? 0x0100u : 0x4000u, 2u);   /* fcom: z < N -> C0, z == N -> C3 (z > N was the early-out) */
    {
        const uint32_t qB = qE - 0x68u;
        stfin(g + (uint32_t)(qB + 0x18u), qu01); stfin(g + (uint32_t)(qB + 0x1Cu), qu01);
        stfin(g + (uint32_t)(qB + 0x20u), qu23); stfin(g + (uint32_t)(qB + 0x24u), qu23);
        stfin(g + (uint32_t)(qB + 0x28u), qa); stfin(g + (uint32_t)(qB + 0x30u), qa);
        stfin(g + (uint32_t)(qB + 0x2Cu), qb); stfin(g + (uint32_t)(qB + 0x34u), qb);
        PN_FMUT(30, wr32(g + (uint32_t)(qB + 0x24u), rd32(g + (uint32_t)(qB + 0x24u)) ^ 1u));
        {
            /* the corner cells as the generated body leaves them: x at 38h / 44h (x - w) and 50h / 5Ch (x + w), y at 3Ch / 54h and
             * 48h / 60h, z at 40h / 4Ch / 58h / 64h */
            stfin(g + (uint32_t)(qB + 0x38u), pv[0]); stfin(g + (uint32_t)(qB + 0x3Cu), pv[1]); stfin(g + (uint32_t)(qB + 0x40u), pv[2]);
            stfin(g + (uint32_t)(qB + 0x44u), pv[3]); stfin(g + (uint32_t)(qB + 0x48u), pv[4]); stfin(g + (uint32_t)(qB + 0x4Cu), pv[5]);
            stfin(g + (uint32_t)(qB + 0x50u), pv[6]); stfin(g + (uint32_t)(qB + 0x54u), pv[7]); stfin(g + (uint32_t)(qB + 0x58u), pv[8]);
            stfin(g + (uint32_t)(qB + 0x5Cu), pv[9]); stfin(g + (uint32_t)(qB + 0x60u), pv[10]); stfin(g + (uint32_t)(qB + 0x64u), pv[11]);
        }
    }
    /* 49140c ..: the quad into the vertex buffer (4 vertices of 18h bytes at qO), the write-pointer words, the pops, the tail jump */
    {
        u8 *q = g + qO;
        wr32(g + 0x01933F08u, qW0); wr32(g + 0x01933EFCu, 0x98u); wr32(g + 0x01933F00u, 0u); wr32(g + 0x01933F04u, 4u);
        wr32(g + 0x01933F10u, 0u); wr32(g + 0x01933F14u, 0u);
        const uint32_t cc = qcol;
        stfin(q, pv[0]); stfin(q + 4, pv[1]); stfin(q + 8, pv[2]); wr32(q + 0xC, cc);
        stfin(q + 0x10, qu01); stfin(q + 0x14, qa);
        stfin(q + 0x18, pv[3]); stfin(q + 0x1C, pv[4]); stfin(q + 0x20, pv[5]); wr32(q + 0x24, cc);
        stfin(q + 0x28, qu01); stfin(q + 0x2C, qb);
        stfin(q + 0x30, pv[6]); stfin(q + 0x34, pv[7]); stfin(q + 0x38, pv[8]); wr32(q + 0x3C, cc);
        stfin(q + 0x40, qu23); stfin(q + 0x44, qa);
        stfin(q + 0x48, pv[9]); stfin(q + 0x4C, pv[10]); stfin(q + 0x50, pv[11]); wr32(q + 0x54, cc);
        stfin(q + 0x58, qu23); stfin(q + 0x5C, qb);
        wr32(g + 0x01933F0Cu, (uint32_t)(qW0 + 0x60u));
        PN_FMUT(31, wr32(g + 0x01933F0Cu, (uint32_t)(qW0 + 0x68u)));
        esi = rd32(g + (uint32_t)(qE - 0x68u)); ebp = rd32(g + (uint32_t)(qE - 0x64u)); ebx = rd32(g + (uint32_t)(qE - 0x60u));
        edx = qvb; ecx = qvb; eax = (uint32_t)(qO + 0x58u); esp = qE;
        PN_FMUT(32, ecx += 4u);
        PN_FMUT(33, swbase ^= 0x0200u);
    }
    pn_qf_hit++;
    PN_FMUT(38, edi ^= 1u);
    PN_MUT_HOOK(2, g[(uint32_t)(rd32(g + 0x1933EF8u) + rd32(g + 0x1933F08u))] ^= 1u);
    TAILJMP(sub_41c070, 0x41c070u);
    goto out;
#undef QOV
} while (0);
if (p24 && sa2v_quad_fast) pn_qf_miss++;
