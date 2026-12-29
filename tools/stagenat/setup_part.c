static int ref_slots;   /* x87 values the caller keeps below (compared after the call) */
/* guest addresses used by the cases (inside the loaded image's address range, away from the constants the functions read:
 * 0x8AF004, 0x904xxx / 0x905xxx / 0x906xxx doubles, the njSin table, 0x174B03C, 0x1A557FC, 0x2670588, 0x267053C) */
static const uint32_t STR = 0x00A10000u, VTX = 0x00A11000u, CHILD = 0x00A20000u, PAR = 0x00A21000u, GRP = 0x00A22000u, MSTK = 0x00C10000u;
static float coord(float base, float span) {   /* mostly ordinary, sometimes equal / near another value (the compares) */
    switch (rnd() % 6) {
    case 0: return base;
    case 1: return base + fr(-0.25f, 0.25f);
    case 2: return -base;
    default: return rf(-span, span);
    }
}
static float rdf(uint32_t a) { float v; memcpy(&v, g1 + a, 4); return v; }
static uint32_t setup(int f) {
    nrg = 0; oddcase = rnd() % 5 == 0;
    memset(s1, 0, sizeof s1);
    reg(HOST_ESP, E); put32(E, 0x401000);
    reg(HOST_EAX, rnd32()); reg(HOST_EBX, rnd32()); reg(HOST_EBP, rnd32()); reg(HOST_ESI, rnd32()); reg(HOST_EDI, rnd32());
    reg(HOST_EDX, rnd32()); reg(HOST_ECX, rnd32());
    reg(HOST_DSBASE - 16, 0x00B00000u);
    fill_random(E - 0x400, 0x400); fill_random(E + 4, 0x40);
#ifdef SN_REAL_LEAF
    /* real leaves: the compared stack is the bodies' own frames; below it are the leaves' frames, dead after the return. The direct
     * leaves (0x426E40 / 0x426CC0: the production hand natives' semantics, no frame written) do not write the translated leaves'
     * temporaries there (leaf_direct_diff.sh compares those frames leaf by leaf) */
    /* mtx_fuse (STAGENAT_MTXFUSE=1/2, 0x647CA0 only): the fused chain does not write the leaves' frames and the dead callee argument slots below the body's
     * saved registers (everything under ESP after the body's own pops); compared: [E - 0x10, E + 0x40) = the saved registers, the arguments, the caller's frame */
    { const uint32_t lo = f >= 7 && f <= 9 && getenv("STAGENAT_MTXFUSE") && atoi(getenv("STAGENAT_MTXFUSE")) ? 0x10 : f == 5 ? 0x50 : f == 1 ? 0x30 : 0x60; region(E - lo, lo + 0x40); }   /* the bodies' own frames: 0x6368B0 0x50, 0x4E69B0 0x30, the display roots 0x60 */
#else
    region(E - 0x400, 0x440);
#endif
    {
        const unsigned top = rnd() % 8;
        /* caller values kept below: none (MSVC's convention: the x87 stack is empty at a call; 0x4D55A0 reaches depth 6 at its end,
         * 0x7962B0 hands two values to atan2, so a kept value would overflow there on the x86 too) */
        ref_slots = 0;
        uint16_t sw = (uint16_t)((rnd() & 0x47FF & ~0x3800) | top << 11); memcpy(s1 + HOST_FPU_SW, &sw, 2);
        for (int i = 0; i < 20; i++) s1[HOST_FPU_CW - 32 + i] = (uint8_t)(rnd() % 4 == 0);
        if (rnd() % 8) s1[HOST_FPU_CW - 32 + 9] = 0;
        s1[HOST_EAX - 145] = (uint8_t)(rnd() & 1);
        for (int i = 0; i < 8; i++) { const double d = fr(-1000.0f, 1000.0f) * (1.0 + 0x1p-40 * (rnd() & 0xFF)); memcpy(s1 + HOST_ST0 + HOST_ST_STRIDE * i, &d, 8); }
    }
    switch (f) {
    case 0: {   /* 0x4D55A0: EBX -> {+4: list {+0 vertices, +8 count}, +8/+C/+10: offset}; out centre [arg0] (12), extents [arg1], [arg2] */
        const unsigned n = rnd() % 6 == 0 ? rnd() % 5 : rnd() % 3 == 0 ? 4 * (1 + rnd() % 12) : rnd() % 60;
        const float sc = rnd() % 2 ? 10.0f : 500.0f;
        put32(STR + 4, STR + 0x40); put32(STR + 0x40, VTX); put32(STR + 0x48, n); put32(STR + 0x44, rnd32());
        for (int i = 0; i < 3; i++) putf(STR + 8 + 4 * i, rf(-sc, sc));
        float prev[3] = {0, 0, 0};
        for (unsigned v = 0; v < n + 1; v++) for (int i = 0; i < 3; i++) { const float c = rnd() % 4 == 0 ? prev[i] : coord(prev[i], sc); putf(VTX + 12 * v + 4 * i, c); prev[i] = c; }
        reg(HOST_EBX, STR);
        put32(E + 4, OUT); put32(E + 8, OUT + 0x10); put32(E + 12, rnd() % 4 ? OUT + 0x20 : OUT + 0x10);   /* aliasing out pointers: the store order */
        fill_random(OUT, 0x30); region(OUT, 0x30);
        return 0x4d55a0;
    }
    case 1: {   /* 0x4E69B0(child): phase [C+4] + frame [0x174B03C]; speeds [C+24/28/2C]; parent [C+38] -> group [P+34] {+8 int, +14..1C, +20} */
        const uint32_t C = CHILD;
        fill_random(C, 0x40);
        put32(C + 4, rnd() % 4 ? rnd() % 0x10000 : rnd32()); put32(0x174b03c, rnd() % 4 ? rnd() % 0x100000 : rnd32());
        for (int i = 0; i < 3; i++) put32(C + 0x24 + 4 * i, rnd() % 5 == 0 ? 0 : rnd() % 3 ? rnd() % 0x800 : rnd32());
        for (int i = 0; i < 3; i++) putf(C + 8 + 4 * i, coord(0, 300.0f));
        put32(C + 0x38, PAR); fill_random(PAR, 0x40); put32(PAR + 0x34, GRP); fill_random(GRP, 0x40);
        put32(GRP + 8, rnd() % 6 == 0 ? (uint32_t)-(int)(rnd() % 50) : rnd() % 200);
        for (int i = 0; i < 3; i++) putf(GRP + 0x14 + 4 * i, coord(0, 1000.0f));
        putf(GRP + 0x20, rf(-50.0f, 50.0f));
        const uint32_t ms = MSTK + 0x30 * (rnd() % 4);
        put32(0x1a557fc, ms); put32(0x2670588, rnd() % 6 ? MSTK + 0x300 : ms); put32(0x267053c, rnd() % 6 ? MSTK : ms + 0x40);
        region(0x1a557f8, 8); fill_random(MSTK, 0x400); region(MSTK, 0x400);
        region(0x2670538, 8); region(0x2670584, 8);
        put32(E + 4, C); region(C, 0x40);
        return 0x4e69b0;
    }
    case 3: {   /* 0x647790(EAX = object): [obj+34] -> {+14 x, +18 y, +1C z, +20 r} against the player [0x1DEA6C0] {+14, +18, +1C} */
        const float sc = rnd() % 2 ? 20.0f : 300.0f;
        fill_random(CHILD, 0x40); put32(CHILD + 0x34, GRP); fill_random(GRP, 0x40); fill_random(PAR, 0x40);
        for (int i = 0; i < 3; i++) putf(GRP + 0x14 + 4 * i, coord(0, sc));
        putf(GRP + 0x20, rnd() % 4 ? fr(0, sc) : rf(-sc, sc));
        for (int i = 0; i < 3; i++) putf(PAR + 0x14 + 4 * i, rnd() % 3 ? coord(rdf(GRP + 0x14 + 4 * i), sc) : coord(0, sc));
        put32(0x1dea6c0, PAR); region(0x1dea6c0, 4);
        reg(HOST_EAX, CHILD);
        return 0x647790;
    }
    case 4: {   /* 0x46C730(EAX = point, [ESP+4] = range): players [0x1DEA6C0 + 4 i] -> +2C -> +C -> {+8, +C, +10} */
        const float sc = rnd() % 2 ? 20.0f : 300.0f;
        for (int i = 0; i < 3; i++) putf(STR + 4 * i, coord(0, sc));
        for (int p = 0; p < 2; p++) {
            const uint32_t pl = PAR + 0x100 * p, q = GRP + 0x100 * p, v = VTX + 0x100 * p;
            const int kind = rnd() % 6;   /* 0: no player, 1: no +2C, else a position */
            put32(0x1dea6c0 + 4 * p, kind == 0 ? 0 : pl); fill_random(pl, 0x40); put32(pl + 0x2c, kind == 1 ? 0 : q);
            fill_random(q, 0x20); put32(q + 0xc, v); fill_random(v, 0x20);
            for (int i = 0; i < 3; i++) putf(v + 8 + 4 * i, rnd() % 3 ? coord(rdf(STR + 4 * i), sc) : coord(0, sc));
        }
        region(0x1dea6c0, 8);
        putf(E + 4, rnd() % 4 ? fr(0, sc * sc) : rf(-sc, sc * sc));
        reg(HOST_EAX, STR);
        return 0x46c730;
    }
    case 5: {   /* 0x6368B0(obj): params [obj+34] {+8/+C/+10 angles, +14..1C position, +20, +24, +28 speed}, out block [obj+38] */
        const uint32_t O = CHILD, P = GRP, Q = PAR;
        fill_random(O, 0x80); put32(O + 0x34, P); put32(O + 0x38, Q); region(O, 0x80);
        fill_random(P, 0x40);
        for (int i = 0; i < 3; i++) put32(P + 8 + 4 * i, rnd() % 4 == 0 ? 0 : rnd() % 3 ? rnd() % 0x10000 : rnd32());
        for (int i = 0; i < 3; i++) putf(P + 0x14 + 4 * i, coord(0, 500.0f));
        putf(P + 0x20, rf(-50.0f, 50.0f)); putf(P + 0x24, rf(-50.0f, 50.0f));
        putf(P + 0x28, rnd() % 6 == 0 ? rf(-1e10f, 1e10f) : rf(-300.0f, 300.0f));   /* FISTP m64 of speed x 0x905528: some out of range */
        put32(0x174b03c, rnd() % 4 ? rnd() % 0x100000 : rnd32());
        fill_random(Q, 0x100); region(Q, 0x100);
        const uint32_t ms = MSTK + 0x30 * (rnd() % 4);
        put32(0x1a557fc, ms); put32(0x2670588, rnd() % 6 ? MSTK + 0x300 : ms); put32(0x267053c, rnd() % 6 ? MSTK : ms + 0x40);
        region(0x1a557f8, 8); fill_random(MSTK, 0x400); region(MSTK, 0x400);
        put32(E + 4, O);
        return 0x6368b0;
    }
    case 6: {   /* 0x82F6E0(this = ECX, [ESP+4] = out): CRI object; vtable targets are table fakes */
        const uint32_t T = 0x00A30000u, O1 = 0x00A40000u, O2 = 0x00A40100u, O3 = 0x00A40200u, N0 = 0x00A40400u, VT = 0x00A41000u;
        const uint32_t FA = 0x00D10010u, FGET = 0x00D10020u, FTEST = 0x00D10030u, FX = 0x00D10040u, FNODE = 0x00D10050u;
        fill_random(T, 0x800); region(T, 0x800); fill_random(O1, 0x800); region(O1, 0x800); fill_random(VT, 0x200);
        put32(T + 0x14, rnd() % 8 ? O1 : 0); put32(T + 0x78c, O3);
        put32(O1, VT); put32(VT + 0xc, FGET); put32(O2, VT + 0x40); put32(VT + 0x40 + 0x28, FTEST); put32(VT + 0x40 + 8, FX);
        put32(O3, VT + 0x80); put32(VT + 0x80 + 0x10, FA);
        const unsigned k = rnd() % 5;
        for (unsigned i = 0; i < k; i++) { const uint32_t nd = N0 + 0x20 * i; put32(nd, VT + 0xC0); put32(nd + 8, i + 1 < k ? N0 + 0x20 * (i + 1) + 4 : 0); }
        put32(VT + 0xC0 + 0x14, FNODE);
        put32(T + 0x7b0, k ? N0 + 4 : rnd() % 2 ? 0 : 4);
        ic_n = 5;
        ic_tab[0].va = FA; ic_tab[0].pops = 1; ic_tab[0].ret = rnd32();
        ic_tab[1].va = FGET; ic_tab[1].pops = 0; ic_tab[1].ret = O2;
        ic_tab[2].va = FTEST; ic_tab[2].pops = 0; ic_tab[2].ret = rnd() % 2 ? 0 : rnd32();
        ic_tab[3].va = FX; ic_tab[3].pops = 1; ic_tab[3].ret = rnd32();
        ic_tab[4].va = FNODE; ic_tab[4].pops = 1; ic_tab[4].ret = rnd32();
        put32(E + 4, OUT); fill_random(OUT, 0x10); region(OUT, 0x10);
        reg(HOST_ECX, T);
        return 0x82f6e0;
    }
    case 7: case 8: case 9: {   /* the Dry Lagoon display roots (obj = [ESP+4]): matrix push, translate / rotate leaves, scaled draw calls (fakes) */
        const uint32_t O = CHILD, P = GRP, P2 = PAR, TB = VTX;
        const int idx = rnd() % 4;
        fill_random(O, 0x80); fill_random(P, 0x40); fill_random(P2, 0x80); fill_random(TB, 0x400);
        put32(0x174b03c, rnd() % 4 ? rnd() % 0x100000 : rnd32());
        put32(0x1aee1f4, rnd() % 2 ? 0 : rnd32());   /* 0x647CA0: draw variant */
        put32(0x2670544, P2); region(0x2670540, 8); region(P2, 0x80);   /* [P2 + 0x20] is written */
        {   const uint32_t ms = MSTK + 0x30 * (rnd() % 4);
            put32(0x1a557fc, ms); put32(0x2670588, rnd() % 6 ? MSTK + 0x300 : ms); put32(0x267053c, rnd() % 6 ? MSTK : ms + 0x40);
            region(0x1a557f8, 8); fill_random(MSTK, 0x400); region(MSTK, 0x400);
            region(0x2670538, 8); region(0x2670584, 8); }
        if (f == 7) {   /* 0x647CA0(obj): +0 index, +4 phase, +8 +C +10 translation, +14 / +18 angles, +20 scale */
            put32(O, idx % 3); put32(O + 4, rnd() % 4 ? rnd() % 0x10000 : rnd32());
            for (int i = 0; i < 3; i++) putf(O + 8 + 4 * i, coord(0, 300.0f));
            for (int i = 0; i < 2; i++) put32(O + 0x14 + 4 * i, rnd() % 3 == 0 ? 0 : rnd() % 3 ? rnd() % 0x10000 : rnd32());
            putf(O + 0x20, rnd() % 5 ? rf(0.2f, 4.0f) : rf(-4.0f, 4.0f));
            for (int i = 0; i < 0x20; i++) put32(0xddacdc + 4 * i, rnd32());
            for (int i = 0; i < 4; i++) put32(0xddb670 + 4 * i, TB + 0x40 * i);   /* pointers to a dword array: [ptr + 4 * (0..2)] */
            for (int i = 0; i < 48; i++) put32(0xddb694 + 4 * i, rnd32());
            put32(E + 4, O);
            return 0x647ca0;
        }
        /* 0x6475A0 / 0x640730(obj): [obj+34] -> P {+8 +C +10 angles, +14 +18 +1C position, +20 and +28 floats}, [obj+4C] a flag; the
         * parity index of |[P+28]| (ftol & 0x80000001: -1 / 0 / 1) picks table cells (pointers for 0x6475A0's [cell + 4]) */
        put32(O + 0x34, P); put32(O + 0x4c, rnd() % 2 ? 0 : rnd32());
        for (int i = 0; i < 3; i++) put32(P + 8 + 4 * i, rnd() % 3 == 0 ? 0 : rnd() % 3 ? rnd() % 0x10000 : rnd32());
        for (int i = 0; i < 3; i++) putf(P + 0x14 + 4 * i, coord(0, 300.0f));
        putf(P + 0x20, rf(-6.0f, 6.0f));
        putf(P + 0x28, rnd() % 5 == 0 ? rf(-1e10f, 1e10f) : rnd() % 2 ? fr(0, 9.0f) : rf(-9.0f, 9.0f));
        if (f == 8) {
            for (int i = -4; i < 40; i++) put32(0xdee538 + 4 * i, TB + 0x40 * (rnd() % 8));   /* pointers: [cell + 4] is read */
            for (int i = -4; i < 8; i++) put32(0xdeb444 + 4 * i, rnd32());
        } else {
            for (int i = -4; i < 40; i++) put32(0xe34760 + 4 * i, rnd32());
            for (int i = -4; i < 8; i++) { put32(0xe26cf4 + 4 * i, rnd32()); put32(0xe34768 + 4 * i, rnd32()); }
        }
        put32(E + 4, O); region(O, 0x80);
        return f == 8 ? 0x6475a0 : 0x640730;
    }
    case 10: {   /* 0x41FDE0(idx = [ESP+4], ECX = 3x4 matrix or 0): 0x426BF0 copies it (4x4) into a stack temp, 16 dwords go to [0x1AF1160 + 64 * (idx / 3)] */
        const uint32_t M = GRP;
        fill_random(M, 0x40); fill_random(0x1af1160, 0x1400); region(0x1af1160, 0x1400);
        for (int i = 0; i < 12; i++) if (rnd() % 7 == 0) putf(M + 4 * i, rnd() % 2 ? NAN : INFINITY);
        put32(0x1a557bc, rnd32()); region(0x1a557b8, 8);
        put32(E + 4, rnd() % 12 == 0 ? rnd() % 240 : rnd() % 3 ? rnd() % 24 : rnd() % 240);
        reg(HOST_ECX, rnd() % 9 == 0 ? 0 : M);
        return 0x41fde0;
    }
    case 2: {  /* 0x7962B0(x, y, z, out) with ESI = second out: pitch / yaw in BAMS */
        const float sc = rnd() % 2 ? 1.0f : 300.0f;
        for (int i = 0; i < 3; i++) putf(E + 4 + 4 * i, rnd() % 6 == 0 ? (rnd() % 2 ? 0.0f : -0.0f) : coord(0, sc));
        put32(E + 0x10, OUT); reg(HOST_ESI, rnd() % 4 ? OUT + 0x10 : OUT);
        fill_random(OUT, 0x20); region(OUT, 0x20);
        return 0x7962b0;
    }
    }
    return 0;
}
