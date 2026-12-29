    L_510a00_0: COVX(0x510a00);
    /* 510a00 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 510a01 mov ebp, esp */
    ebp = esp;
    /* 510a03 and esp, 0xfffffff8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 510a06 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 510a0b mov ecx, dword ptr [eax + 0xc] */
    ecx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 510a0e sub esp, 0xa8 */
    const uint32_t t2 = (uint32_t)(esp - 0xa8u);
    const uint32_t t3 = esp;
    esp = t2;
    /* 510a14 push ebx */
    const uint32_t t4 = ebx;
    esp -= 4; wr32(g + esp, t4);
    /* 510a15 push ebp */
    const uint32_t t5 = ebp;
    esp -= 4; wr32(g + esp, t5);
    /* 510a16 and ecx, 0x3ffffff */
    const uint32_t t6 = (uint32_t)(ecx & 0x3ffffffu);
    ecx = t6;
    /* 510a1c or ecx, 0x84000000 */
    const uint32_t t7 = (uint32_t)(ecx | 0x84000000u);
    ecx = t7;
    /* 510a22 cmp dword ptr [0x1a55808], 0 */
    const uint32_t t8 = rd32(g + (uint32_t)(0x1a55808u));
    const uint32_t t9 = 0x0u;
    /* 510a29 push esi */
    const uint32_t t10 = esi;
    esp -= 4; wr32(g + esp, t10);
    /* 510a2a push edi */
    const uint32_t t11 = edi;
    esp -= 4; wr32(g + esp, t11);
    /* 510a2b mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    /* 510a2e mov dword ptr [eax + 0x20], 0x145f5dc */
    wr32(g + (uint32_t)(eax + 0x20u), 0x145f5dcu);
    /* 510a35 mov byte ptr [0x25effcc], 0 */
    wr8(g + (uint32_t)(0x25effccu), (u8)(0x0u));
    /* 510a3c jne 0x510a6a */
    if (t8 != t9) {
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    goto L_510a6a_0;
    }
    fl_z = (uint32_t)t8 == (uint32_t)t9; fl_s = ((int32_t)(uint32_t)(t8 - t9) < 0);
    fl_a = t8; fl_b = t9;
    goto L_510a3e_0;
    L_510a6a_0: COVX(0x510a6a);
    /* 510a6a cmp dword ptr [0x1a5ad90], 0 */
    const uint32_t t12 = rd32(g + (uint32_t)(0x1a5ad90u));
    const uint32_t t13 = 0x0u;
    /* 510a71 jbe 0x510d9e */
    if (t12 <= t13) {
    fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
    goto L_510d9e_0;
    }
    fl_z = (uint32_t)t12 == (uint32_t)t13; fl_s = ((int32_t)(uint32_t)(t12 - t13) < 0);
    fl_a = t12; fl_b = t13;
    goto L_510a77_0;
    L_510a3e_0: COVX(0x510a3e);
    /* 510a3e mov edx, dword ptr [0x19341c0] */
    edx = rd32(g + (uint32_t)(0x19341c0u));
    /* 510a44 fld dword ptr [0x19341c8] */
    const double t14 = (double)ldf(g + (uint32_t)(0x19341c8u));
    /* 510a4a push edx */
    const uint32_t t15 = edx;
    esp -= 4; wr32(g + esp, t15);
    /* 510a4b sub esp, 8 */
    const uint32_t t16 = (uint32_t)(esp - 0x8u);
    const uint32_t t17 = esp;
    esp = t16;
    /* 510a4e fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t14);
    /* 510a52 fld dword ptr [0x19341c4] */
    const double t18 = (double)ldf(g + (uint32_t)(0x19341c4u));
    /* 510a58 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t18);
    /* 510a5b push 0 */
    const uint32_t t19 = 0x0u;
    esp -= 4; wr32(g + esp, t19);
    /* 510a5d call 0x420510 */
    CALL(sub_420510, 0x420510u, 0x510a62u, 0, 0);
    /* 510a62 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 510a67 add esp, 0x10 */
    const uint32_t t20 = (uint32_t)(esp + 0x10u);
    esp = t20;
    fl_z = t20 == 0; fl_s = ((int32_t)t20 < 0);
    goto L_510a6a_0;
    L_510d9e_0: COVX(0x510d9e);
    /* 510d9e mov ecx, dword ptr [eax + 0xc] */
    ecx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 510da1 and ecx, 0x3ffffff */
    const uint32_t t21 = (uint32_t)(ecx & 0x3ffffffu);
    ecx = t21;
    /* 510da7 or ecx, 0x94000000 */
    const uint32_t t22 = (uint32_t)(ecx | 0x94000000u);
    ecx = t22;
    /* 510dad cmp dword ptr [0x1a55808], 0 */
    const uint32_t t23 = rd32(g + (uint32_t)(0x1a55808u));
    const uint32_t t24 = 0x0u;
    /* 510db4 mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    /* 510db7 mov byte ptr [0x25effcc], 1 */
    wr8(g + (uint32_t)(0x25effccu), (u8)(0x1u));
    /* 510dbe jne 0x510deb */
    if (t23 != t24) {
    fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
    goto L_510deb_0;
    }
    fl_z = (uint32_t)t23 == (uint32_t)t24; fl_s = ((int32_t)(uint32_t)(t23 - t24) < 0);
    fl_a = t23; fl_b = t24;
    goto L_510dc0_0;
    L_510a77_0: COVX(0x510a77);
    /* 510a77 fld dword ptr [0xb087cc] */
    const double t25 = (double)ldf(g + (uint32_t)(0xb087ccu));
    /* 510a7d mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 510a83 fld1  */
    /* 510a85 mov ebp, 0x19f3ea0 */
    ebp = 0x19f3ea0u;
    /* 510a8a fld dword ptr [0x8af004] */
    const double t26 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 510a90 fld dword ptr [0x907570] */
    const double t27 = (double)ldf(g + (uint32_t)(0x907570u));
    /* 510a96 jmp 0x510abc */
    { const double n0_ = t27; const double n1_ = t26; const double n2_ = 1.0; const double n3_ = t25; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_510abc_0;
    L_510deb_0: COVX(0x510deb);
    /* 510deb pop edi */
    const uint32_t t28 = rd32(g + esp);
    esp += 4;
    edi = t28;
    /* 510dec pop esi */
    const uint32_t t29 = rd32(g + esp);
    esp += 4;
    esi = t29;
    /* 510ded pop ebp */
    const uint32_t t30 = rd32(g + esp);
    esp += 4;
    ebp = t30;
    /* 510dee pop ebx */
    const uint32_t t31 = rd32(g + esp);
    esp += 4;
    ebx = t31;
    /* 510def mov esp, ebp */
    esp = ebp;
    /* 510df1 pop ebp */
    const uint32_t t32 = rd32(g + esp);
    esp += 4;
    ebp = t32;
    /* 510df2 ret  */
    esp += 4;
    goto out;
    L_510dc0_0: COVX(0x510dc0);
    /* 510dc0 mov edx, dword ptr [0x19341c0] */
    edx = rd32(g + (uint32_t)(0x19341c0u));
    /* 510dc6 fld dword ptr [0x19341c8] */
    const double t33 = (double)ldf(g + (uint32_t)(0x19341c8u));
    /* 510dcc mov eax, dword ptr [0x193411c] */
    eax = rd32(g + (uint32_t)(0x193411cu));
    /* 510dd1 push edx */
    const uint32_t t34 = edx;
    esp -= 4; wr32(g + esp, t34);
    /* 510dd2 sub esp, 8 */
    const uint32_t t35 = (uint32_t)(esp - 0x8u);
    const uint32_t t36 = esp;
    esp = t35;
    /* 510dd5 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t33);
    /* 510dd9 fld dword ptr [0x19341c4] */
    const double t37 = (double)ldf(g + (uint32_t)(0x19341c4u));
    /* 510ddf fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t37);
    /* 510de2 push eax */
    const uint32_t t38 = eax;
    esp -= 4; wr32(g + esp, t38);
    /* 510de3 call 0x420510 */
    CALL(sub_420510, 0x420510u, 0x510de8u, 0, 0);
    /* 510de8 add esp, 0x10 */
    const uint32_t t39 = (uint32_t)(esp + 0x10u);
    esp = t39;
    fl_z = t39 == 0; fl_s = ((int32_t)t39 < 0);
    goto L_510deb_0;
    L_510abc_0: COVX(0x510abc);
    /* 510abc mov ebx, dword ptr [ebp - 8] */
    ebx = rd32(g + (uint32_t)(ebp + 0xfffffff8u));
    /* 510abf fxch st(3) */
    /* 510ac1 fst dword ptr [esp + 0x58] */
    stf(g + (uint32_t)(esp + 0x58u), (float)x[3]);
    /* 510ac5 movzx ecx, bl */
    ecx = ((ebx >> 0) & 0xFFu);
    /* 510ac8 fst dword ptr [esp + 0x70] */
    stf(g + (uint32_t)(esp + 0x70u), (float)x[3]);
    /* 510acc dec ecx */
    const uint32_t t40 = (uint32_t)(ecx - 1u);
    ecx = t40;
    /* 510acd fst dword ptr [esp + 0x74] */
    stf(g + (uint32_t)(esp + 0x74u), (float)x[3]);
    /* 510ad1 mov dword ptr [esp + 0x10], ebx */
    wr32(g + (uint32_t)(esp + 0x10u), ebx);
    /* 510ad5 fstp dword ptr [esp + 0xa4] */
    stf(g + (uint32_t)(esp + 0xa4u), (float)x[3]);
    /* 510adc fxch st(1) */
    /* 510ade fst dword ptr [esp + 0x5c] */
    stf(g + (uint32_t)(esp + 0x5cu), (float)x[2]);
    /* 510ae2 fst dword ptr [esp + 0x80] */
    stf(g + (uint32_t)(esp + 0x80u), (float)x[2]);
    /* 510ae9 fst dword ptr [esp + 0x88] */
    stf(g + (uint32_t)(esp + 0x88u), (float)x[2]);
    /* 510af0 fst dword ptr [esp + 0x8c] */
    stf(g + (uint32_t)(esp + 0x8cu), (float)x[2]);
    /* 510af7 fst dword ptr [esp + 0x94] */
    stf(g + (uint32_t)(esp + 0x94u), (float)x[2]);
    /* 510afe fst dword ptr [esp + 0xa0] */
    stf(g + (uint32_t)(esp + 0xa0u), (float)x[2]);
    /* 510b05 fst dword ptr [esp + 0xac] */
    stf(g + (uint32_t)(esp + 0xacu), (float)x[2]);
    /* 510b0c fstp dword ptr [esp + 0xb0] */
    stf(g + (uint32_t)(esp + 0xb0u), (float)x[2]);
    /* 510b13 fst dword ptr [esp + 0x60] */
    stf(g + (uint32_t)(esp + 0x60u), (float)x[1]);
    /* 510b17 fst dword ptr [esp + 0x64] */
    stf(g + (uint32_t)(esp + 0x64u), (float)x[1]);
    /* 510b1b fst dword ptr [esp + 0x68] */
    stf(g + (uint32_t)(esp + 0x68u), (float)x[1]);
    /* 510b1f fst dword ptr [esp + 0x78] */
    stf(g + (uint32_t)(esp + 0x78u), (float)x[1]);
    /* 510b23 fst dword ptr [esp + 0x7c] */
    stf(g + (uint32_t)(esp + 0x7cu), (float)x[1]);
    /* 510b27 fst dword ptr [esp + 0x90] */
    stf(g + (uint32_t)(esp + 0x90u), (float)x[1]);
    /* 510b2e fst dword ptr [esp + 0x98] */
    stf(g + (uint32_t)(esp + 0x98u), (float)x[1]);
    /* 510b35 fstp dword ptr [esp + 0xa8] */
    stf(g + (uint32_t)(esp + 0xa8u), (float)x[1]);
    /* 510b3c cmp ecx, 3 */
    const uint32_t t41 = ecx;
    const uint32_t t42 = 0x3u;
    /* 510b3f ja 0x510b5c */
    if (t41 > t42) {
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    fl_a = t41; fl_b = t42;
    goto L_510b5c_0;
    }
    fl_z = (uint32_t)t41 == (uint32_t)t42; fl_s = ((int32_t)(uint32_t)(t41 - t42) < 0);
    fl_a = t41; fl_b = t42;
    goto L_510b41_0;
    L_510b5c_0: COVX(0x510b5c);
    /* 510b5c fstp st(0) */
    /* 510b5e fld dword ptr [0x90610c] */
    const double t43 = (double)ldf(g + (uint32_t)(0x90610cu));
    { const double n0_ = t43; x[0] = n0_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_510b64_0;
    L_510b41_0: COVX(0x510b41);
    /* 510b41 jmp dword ptr [ecx*4 + 0x510df4] */
    switch (ecx) {
    case 0u:
    goto L_510b64_0;
    case 1u:
    goto L_510b64_0;
    case 2u:
    goto L_510b48_0;
    case 3u:
    goto L_510b52_0;
    default: __builtin_unreachable();
    }
    L_510b64_0: COVX(0x510b64);
    /* 510b64 mov ecx, dword ptr [eax + 0x20] */
    ecx = rd32(g + (uint32_t)(eax + 0x20u));
    /* 510b67 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 510b6b mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 510b6d mov ecx, dword ptr [edx + 8] */
    ecx = rd32(g + (uint32_t)(edx + 0x8u));
    /* 510b70 mov edx, dword ptr [ecx + 0xc] */
    edx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 510b73 add edx, 4 */
    const uint32_t t44 = (uint32_t)(edx + 0x4u);
    edx = t44;
    /* 510b76 mov dword ptr [eax + 8], edx */
    wr32(g + (uint32_t)(eax + 0x8u), edx);
    /* 510b79 mov dword ptr [eax + 0x28], 0 */
    wr32(g + (uint32_t)(eax + 0x28u), 0x0u);
    /* 510b80 mov ecx, dword ptr [ecx + 0xc] */
    ecx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 510b83 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 510b85 mov dword ptr [eax + 0x14], edx */
    wr32(g + (uint32_t)(eax + 0x14u), edx);
    /* 510b88 lea eax, [esi + 0x30] */
    eax = (uint32_t)(esi + 0x30u);
    /* 510b8b cmp eax, dword ptr [0x2670588] */
    const uint32_t t45 = eax;
    const uint32_t t46 = rd32(g + (uint32_t)(0x2670588u));
    /* 510b91 ja 0x510ba4 */
    if (t45 > t46) {
    fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
    goto L_510ba4_0;
    }
    fl_z = (uint32_t)t45 == (uint32_t)t46; fl_s = ((int32_t)(uint32_t)(t45 - t46) < 0);
    fl_a = t45; fl_b = t46;
    goto L_510b93_0;
    L_510b48_0: COVX(0x510b48);
    /* 510b48 fstp st(0) */
    /* 510b4a fld dword ptr [0x12b9f34] */
    const double t47 = (double)ldf(g + (uint32_t)(0x12b9f34u));
    /* 510b50 jmp 0x510b64 */
    { const double n0_ = t47; x[0] = n0_; }
    goto L_510b64_0;
    L_510b52_0: COVX(0x510b52);
    /* 510b52 fstp st(0) */
    /* 510b54 fld dword ptr [0x127b274] */
    const double t48 = (double)ldf(g + (uint32_t)(0x127b274u));
    /* 510b5a jmp 0x510b64 */
    { const double n0_ = t48; x[0] = n0_; }
    goto L_510b64_0;
    L_510ba4_0: COVX(0x510ba4);
    /* 510ba4 fld dword ptr [ebp + 4] */
    const double t49 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 510ba7 sub esp, 0xc */
    const uint32_t t50 = (uint32_t)(esp - 0xcu);
    const uint32_t t51 = esp;
    esp = t50;
    /* 510baa fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t49);
    /* 510bae mov eax, esi */
    eax = esi;
    /* 510bb0 fld dword ptr [ebp] */
    const double t52 = (double)ldf(g + (uint32_t)(ebp));
    /* 510bb3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t52);
    /* 510bb7 fld dword ptr [ebp - 4] */
    const double t53 = (double)ldf(g + (uint32_t)(ebp + 0xfffffffcu));
    /* 510bba fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t53);
    /* 510bbd call 0x427470 */
    CALL(sub_427470, 0x427470u, 0x510bc2u, 0, 0);
    /* 510bc2 fld dword ptr [esp + 0x20] */
    const double t54 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 510bc6 add esp, 0xc */
    const uint32_t t55 = (uint32_t)(esp + 0xcu);
    esp = t55;
    /* 510bc9 fst dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t54);
    /* 510bcd mov edx, esi */
    edx = esi;
    /* 510bcf fld dword ptr [0x8af004] */
    const double t56 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 510bd5 lea ecx, [esp + 0x18] */
    ecx = (uint32_t)(esp + 0x18u);
    /* 510bd9 fst dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t56);
    /* 510bdd fst dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t56);
    /* 510be1 fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t56);
    /* 510be5 fst dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t56);
    /* 510be9 fst dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t56);
    /* 510bed fst dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t56);
    /* 510bf1 fst dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t56);
    /* 510bf5 fst dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t56);
    /* 510bf9 fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t56);
    /* 510bfd fst dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t54);
    /* 510c01 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t54);
    /* 510c05 call 0x426e40 */
    CALL(sub_426e40, 0x426e40u, 0x510c0au, 0, 0);
    /* 510c0a mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 510c0f mov edi, dword ptr [eax*4 + 0x1dd92b0] */
    edi = rd32(g + (uint32_t)(4*eax + 0x1dd92b0u));
    /* 510c16 mov eax, dword ptr [edi + 0x14] */
    eax = rd32(g + (uint32_t)(edi + 0x14u));
    /* 510c19 add edi, 0xc */
    const uint32_t t57 = (uint32_t)(edi + 0xcu);
    edi = t57;
    /* 510c1c test eax, eax */
    const uint32_t t58 = (eax & eax);
    /* 510c1e je 0x510c2f */
    if (t58 == 0) {
    fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
    fl_r = t58;
    goto L_510c2f_0;
    }
    fl_z = t58 == 0; fl_s = ((int32_t)t58 < 0);
    fl_r = t58;
    goto L_510c20_0;
    L_510b93_0: COVX(0x510b93);
    /* 510b93 mov ecx, 0xc */
    ecx = 0xcu;
    /* 510b98 mov edi, eax */
    edi = eax;
    /* 510b9a rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 510b9c mov esi, eax */
    esi = eax;
    /* 510b9e mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_510ba4_0;
    L_510c2f_0: COVX(0x510c2f);
    /* 510c2f mov eax, dword ptr [edi + 4] */
    eax = rd32(g + (uint32_t)(edi + 0x4u));
    /* 510c32 test eax, eax */
    const uint32_t t59 = (eax & eax);
    /* 510c34 je 0x510c45 */
    if (t59 == 0) {
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    fl_r = t59;
    goto L_510c45_0;
    }
    fl_z = t59 == 0; fl_s = ((int32_t)t59 < 0);
    fl_r = t59;
    goto L_510c36_0;
    L_510c20_0: COVX(0x510c20);
    /* 510c20 push eax */
    const uint32_t t60 = eax;
    esp -= 4; wr32(g + esp, t60);
    /* 510c21 mov ebx, esi */
    ebx = esi;
    /* 510c23 call 0x427680 */
    CALL(sub_427680, 0x427680u, 0x510c28u, 0, 0);
    /* 510c28 mov ebx, dword ptr [esp + 0x14] */
    ebx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 510c2c add esp, 4 */
    const uint32_t t61 = (uint32_t)(esp + 0x4u);
    esp = t61;
    fl_z = t61 == 0; fl_s = ((int32_t)t61 < 0);
    fl_r = t61;
    goto L_510c2f_0;
    L_510c45_0: COVX(0x510c45);
    /* 510c45 mov edi, dword ptr [edi] */
    edi = rd32(g + (uint32_t)(edi));
    /* 510c47 test edi, edi */
    const uint32_t t62 = (edi & edi);
    /* 510c49 je 0x510c5a */
    if (t62 == 0) {
    fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
    fl_r = t62;
    goto L_510c5a_0;
    }
    fl_z = t62 == 0; fl_s = ((int32_t)t62 < 0);
    fl_r = t62;
    goto L_510c4b_0;
    L_510c36_0: COVX(0x510c36);
    /* 510c36 push eax */
    const uint32_t t63 = eax;
    esp -= 4; wr32(g + esp, t63);
    /* 510c37 mov ebx, esi */
    ebx = esi;
    /* 510c39 call 0x4275b0 */
    CALL(sub_4275b0, 0x4275b0u, 0x510c3eu, 0, 0);
    /* 510c3e mov ebx, dword ptr [esp + 0x14] */
    ebx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 510c42 add esp, 4 */
    const uint32_t t64 = (uint32_t)(esp + 0x4u);
    esp = t64;
    fl_z = t64 == 0; fl_s = ((int32_t)t64 < 0);
    fl_r = t64;
    goto L_510c45_0;
    L_510c5a_0: COVX(0x510c5a);
    /* 510c5a or ebx, 0xffffff */
    const uint32_t t65 = (uint32_t)(ebx | 0xffffffu);
    ebx = t65;
    /* 510c60 mov eax, ebx */
    eax = ebx;
    /* 510c62 mov dword ptr [esp + 0x6c], eax */
    wr32(g + (uint32_t)(esp + 0x6cu), eax);
    /* 510c66 mov dword ptr [esp + 0x84], eax */
    wr32(g + (uint32_t)(esp + 0x84u), eax);
    /* 510c6d mov dword ptr [esp + 0x9c], eax */
    wr32(g + (uint32_t)(esp + 0x9cu), eax);
    /* 510c74 mov dword ptr [esp + 0xb4], eax */
    wr32(g + (uint32_t)(esp + 0xb4u), eax);
    /* 510c7b test esi, esi */
    const uint32_t t66 = (esi & esi);
    /* 510c7d je 0x510cea */
    if (t66 == 0) {
    fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
    goto L_510cea_0;
    }
    fl_z = t66 == 0; fl_s = ((int32_t)t66 < 0);
    fl_r = t66;
    goto L_510c7f_0;
    L_510c4b_0: COVX(0x510c4b);
    /* 510c4b push edi */
    const uint32_t t67 = edi;
    esp -= 4; wr32(g + esp, t67);
    /* 510c4c mov ebx, esi */
    ebx = esi;
    /* 510c4e call 0x4274e0 */
    CALL(sub_4274e0, 0x4274e0u, 0x510c53u, 0, 0);
    /* 510c53 mov ebx, dword ptr [esp + 0x14] */
    ebx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 510c57 add esp, 4 */
    const uint32_t t68 = (uint32_t)(esp + 0x4u);
    esp = t68;
    fl_z = t68 == 0; fl_s = ((int32_t)t68 < 0);
    fl_r = t68;
    goto L_510c5a_0;
    L_510cea_0: COVX(0x510cea);
    /* 510cea mov ecx, 0x10 */
    ecx = 0x10u;
    /* 510cef lea esi, [esp + 0x18] */
    esi = (uint32_t)(esp + 0x18u);
    /* 510cf3 mov edi, 0x1af1160 */
    edi = 0x1af1160u;
    /* 510cf8 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 510cfa mov ecx, dword ptr [0x1a557bc] */
    ecx = rd32(g + (uint32_t)(0x1a557bcu));
    /* 510d00 push ecx */
    const uint32_t t69 = ecx;
    esp -= 4; wr32(g + esp, t69);
    /* 510d01 lea eax, [esp + 0x1c] */
    eax = (uint32_t)(esp + 0x1cu);
    /* 510d05 call 0x424350 */
    CALL(sub_424350, 0x424350u, 0x510d0au, 0, 0);
    ELRUN_PRE();
    /* 510d0a mov eax, 1 */
    eax = 0x1u;
    /* 510d0f call 0x41b1f0 */
    CALL(sub_41b1f0, 0x41b1f0u, 0x510d14u, 0, 0);
    /* 510d14 call 0x4293b0 */
    esp -= 4; wr32(g + esp, 0x510d19u);
    goto L_4293b0_0;
    L_510c7f_0: COVX(0x510c7f);
    /* 510c7f fld dword ptr [esi] */
    const double t70 = (double)ldf(g + (uint32_t)(esi));
    /* 510c81 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t70);
    /* 510c85 fld dword ptr [esi + 4] */
    const double t71 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 510c88 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t71);
    /* 510c8c fld dword ptr [esi + 8] */
    const double t72 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 510c8f fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t72);
    /* 510c93 fld dword ptr [esi + 0xc] */
    const double t73 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 510c96 fstp dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t73);
    /* 510c9a fld dword ptr [esi + 0x10] */
    const double t74 = (double)ldf(g + (uint32_t)(esi + 0x10u));
    /* 510c9d fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t74);
    /* 510ca1 fld dword ptr [esi + 0x14] */
    const double t75 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 510ca4 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t75);
    /* 510ca8 fld dword ptr [esi + 0x18] */
    const double t76 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 510cab fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t76);
    /* 510caf fld dword ptr [esi + 0x1c] */
    const double t77 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 510cb2 fstp dword ptr [esp + 0x4c] */
    stf(g + (uint32_t)(esp + 0x4cu), (float)t77);
    /* 510cb6 fld dword ptr [esi + 0x20] */
    const double t78 = (double)ldf(g + (uint32_t)(esi + 0x20u));
    /* 510cb9 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t78);
    /* 510cbd fld dword ptr [esi + 0x24] */
    const double t79 = (double)ldf(g + (uint32_t)(esi + 0x24u));
    /* 510cc0 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t79);
    /* 510cc4 fld dword ptr [esi + 0x28] */
    const double t80 = (double)ldf(g + (uint32_t)(esi + 0x28u));
    /* 510cc7 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t80);
    /* 510ccb fld dword ptr [esi + 0x2c] */
    const double t81 = (double)ldf(g + (uint32_t)(esi + 0x2cu));
    /* 510cce fstp dword ptr [esp + 0x50] */
    stf(g + (uint32_t)(esp + 0x50u), (float)t81);
    /* 510cd2 fld dword ptr [0x8af004] */
    const double t82 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 510cd8 fst dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t82);
    /* 510cdc fst dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t82);
    /* 510ce0 fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t82);
    /* 510ce4 fld1  */
    /* 510ce6 fstp dword ptr [esp + 0x54] */
    stf(g + (uint32_t)(esp + 0x54u), (float)1.0);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_510cea_0;
    L_4293b0_0: COVX(0x4293b0);
    /* 4293b0 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 4293b5 push ebx */
    const uint32_t t83 = ebx;
    esp -= 4; wr32(g + esp, t83);
    /* 4293b6 mov ebx, dword ptr [eax + 8] */
    ebx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4293b9 mov eax, dword ptr [eax + 0xc] */
    eax = rd32(g + (uint32_t)(eax + 0xcu));
    /* 4293bc mov ecx, eax */
    ecx = eax;
    /* 4293be push esi */
    const uint32_t t84 = esi;
    esp -= 4; wr32(g + esp, t84);
    /* 4293bf shr ecx, 0x1a */
    const uint32_t t85 = (uint32_t)(ecx >> 26);
    ecx = t85;
    /* 4293c2 push edi */
    const uint32_t t86 = edi;
    esp -= 4; wr32(g + esp, t86);
    /* 4293c3 and ecx, 7 */
    const uint32_t t87 = (uint32_t)(ecx & 0x7u);
    ecx = t87;
    /* 4293c6 mov edi, dword ptr [ecx*4 + 0x8adf8c] */
    edi = rd32(g + (uint32_t)(4*ecx + 0x8adf8cu));
    /* 4293cd shr eax, 0x1d */
    const uint32_t t88 = (uint32_t)(eax >> 29);
    eax = t88;
    /* 4293d0 mov esi, dword ptr [eax*4 + 0x8adf8c] */
    esi = rd32(g + (uint32_t)(4*eax + 0x8adf8cu));
    /* 4293d7 push 1 */
    const uint32_t t89 = 0x1u;
    esp -= 4; wr32(g + esp, t89);
    /* 4293d9 call 0x420480 */
    CALL(sub_420480, 0x420480u, 0x4293deu, 0, 0);
    /* 4293de mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 4293e4 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 4293e6 mov eax, dword ptr [edx + 0x5c] */
    eax = rd32(g + (uint32_t)(edx + 0x5cu));
    /* 4293e9 add esp, 4 */
    const uint32_t t90 = (uint32_t)(esp + 0x4u);
    esp = t90;
    /* 4293ec push 0 */
    const uint32_t t91 = 0x0u;
    esp -= 4; wr32(g + esp, t91);
    /* 4293ee push 6 */
    const uint32_t t92 = 0x6u;
    esp -= 4; wr32(g + esp, t92);
    /* 4293f0 call eax */
    const uint32_t t93 = eax;
    CALLI(t93, 0x4293f2u, 0, 0);
    /* 4293f2 mov ecx, dword ptr [0x2670544] */
    ecx = rd32(g + (uint32_t)(0x2670544u));
    /* 4293f8 test dword ptr [ecx + 0xc], 0x4000000 */
    const uint32_t t94 = (rd32(g + (uint32_t)(ecx + 0xcu)) & 0x4000000u);
    /* 4293ff jne 0x429412 */
    if (t94 != 0) {
    fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
    goto L_429412_0;
    }
    fl_z = t94 == 0; fl_s = ((int32_t)t94 < 0);
    fl_r = t94;
    goto L_429401_0;
    L_510d19_0: COVX(0x510d19);
    /* 510d19 mov edx, dword ptr [0x174f7fc] */
    edx = rd32(g + (uint32_t)(0x174f7fcu));
    /* 510d1f mov dword ptr [0x174f7e8], edx */
    wr32(g + (uint32_t)(0x174f7e8u), edx);
    /* 510d25 call 0x429330 */
    esp -= 4; wr32(g + esp, 0x510d2au);
    goto L_429330_0;
    L_429412_0: COVX(0x429412);
    /* 429412 pop edi */
    const uint32_t t95 = rd32(g + esp);
    esp += 4;
    edi = t95;
    /* 429413 pop esi */
    const uint32_t t96 = rd32(g + esp);
    esp += 4;
    esi = t96;
    /* 429414 pop ebx */
    const uint32_t t97 = rd32(g + esp);
    esp += 4;
    ebx = t97;
    /* 429415 jmp 0x42c170 */
    ra_ = rd32(g + esp); esp += 4;
    CALL(sub_42c170, 0x42c170u, ra_, 0, 0);
    goto ret_dispatch;
    L_429401_0: COVX(0x429401);
    /* 429401 test ebx, ebx */
    const uint32_t t98 = (ebx & ebx);
    /* 429403 je 0x429412 */
    if (t98 == 0) {
    fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
    goto L_429412_0;
    }
    fl_z = t98 == 0; fl_s = ((int32_t)t98 < 0);
    fl_r = t98;
    goto L_429405_0;
    L_429330_0: COVX(0x429330);
    /* 429330 sub esp, 0x10 */
    const uint32_t t99 = (uint32_t)(esp - 0x10u);
    const uint32_t t100 = esp;
    esp = t99;
    /* 429333 fld dword ptr [0x8af004] */
    const double t101 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 429339 sub esp, 8 */
    const uint32_t t102 = (uint32_t)(esp - 0x8u);
    const uint32_t t103 = esp;
    esp = t102;
    /* 42933c fst dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t101);
    /* 429340 lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 429344 fst dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t101);
    /* 429348 fst dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t101);
    /* 42934c fst dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t101);
    /* 429350 fld1  */
    /* 429352 fst dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 429356 fxch st(1) */
    /* 429358 fst dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t101);
    /* 42935b push eax */
    const uint32_t t104 = eax;
    esp -= 4; wr32(g + esp, t104);
    /* 42935c sub esp, 0xc */
    const uint32_t t105 = (uint32_t)(esp - 0xcu);
    const uint32_t t106 = esp;
    esp = t105;
    /* 42935f fst dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t101);
    /* 429363 xor eax, eax */
    eax = 0u;
    /* 429365 fxch st(1) */
    /* 429367 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 42936b fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t101);
    /* 42936e call 0x4241e0 */
    CALL(sub_4241e0, 0x4241e0u, 0x429373u, 0, 0);
    /* 429373 fld1  */
    /* 429375 sub esp, 8 */
    const uint32_t t107 = (uint32_t)(esp - 0x8u);
    const uint32_t t108 = esp;
    esp = t107;
    /* 429378 fst dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 42937c lea ecx, [esp + 8] */
    ecx = (uint32_t)(esp + 0x8u);
    /* 429380 fld dword ptr [0x8af004] */
    const double t109 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 429386 mov eax, 2 */
    eax = 0x2u;
    /* 42938b fst dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t109);
    /* 42938e push ecx */
    const uint32_t t110 = ecx;
    esp -= 4; wr32(g + esp, t110);
    /* 42938f sub esp, 0xc */
    const uint32_t t111 = (uint32_t)(esp - 0xcu);
    const uint32_t t112 = esp;
    esp = t111;
    /* 429392 fst dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t109);
    /* 429396 fxch st(1) */
    /* 429398 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 42939c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t109);
    /* 42939f call 0x4241e0 */
    CALL(sub_4241e0, 0x4241e0u, 0x4293a4u, 0, 0);
    /* 4293a4 add esp, 0x10 */
    const uint32_t t113 = (uint32_t)(esp + 0x10u);
    esp = t113;
    /* 4293a7 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_510d2a_0: COVX(0x510d2a);
    /* 510d2a call 0x429420 */
    esp -= 4; wr32(g + esp, 0x510d2fu);
    goto L_429420_0;
    L_429405_0: COVX(0x429405);
    /* 429405 cmp dword ptr [ebx], 0xe */
    const uint32_t t114 = rd32(g + (uint32_t)(ebx));
    const uint32_t t115 = 0xeu;
    /* 429408 jne 0x429412 */
    if (t114 != t115) {
    fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
    goto L_429412_0;
    }
    fl_z = (uint32_t)t114 == (uint32_t)t115; fl_s = ((int32_t)(uint32_t)(t114 - t115) < 0);
    fl_a = t114; fl_b = t115;
    goto L_42940a_0;
    L_429420_0: COVX(0x429420);
    /* 429420 push ecx */
    const uint32_t t116 = ecx;
    esp -= 4; wr32(g + esp, t116);
    /* 429421 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 429427 fld dword ptr [0x8af004] */
    const double t117 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 42942d mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 42942f fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t117);
    /* 429432 mov eax, dword ptr [eax + 0xf8] */
    eax = rd32(g + (uint32_t)(eax + 0xf8u));
    /* 429438 push 1 */
    const uint32_t t118 = 0x1u;
    esp -= 4; wr32(g + esp, t118);
    /* 42943a lea edx, [esp + 4] */
    edx = (uint32_t)(esp + 0x4u);
    /* 42943e push edx */
    const uint32_t t119 = edx;
    esp -= 4; wr32(g + esp, t119);
    /* 42943f push 0 */
    const uint32_t t120 = 0x0u;
    esp -= 4; wr32(g + esp, t120);
    /* 429441 push 1 */
    const uint32_t t121 = 0x1u;
    esp -= 4; wr32(g + esp, t121);
    /* 429443 call eax */
    const uint32_t t122 = eax;
    CALLI(t122, 0x429445u, 0, 0);
    /* 429445 mov eax, dword ptr [0x1a557bc] */
    eax = rd32(g + (uint32_t)(0x1a557bcu));
    /* 42944a mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 429450 mov dword ptr [eax + 0x5e8], 0 */
    wr32(g + (uint32_t)(eax + 0x5e8u), 0x0u);
    /* 42945a mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 42945c add eax, 0x3e8 */
    const uint32_t t123 = (uint32_t)(eax + 0x3e8u);
    eax = t123;
    /* 429461 push eax */
    const uint32_t t124 = eax;
    esp -= 4; wr32(g + esp, t124);
    /* 429462 mov eax, dword ptr [edx + 0xf0] */
    eax = rd32(g + (uint32_t)(edx + 0xf0u));
    /* 429468 push 0xa0 */
    const uint32_t t125 = 0xa0u;
    esp -= 4; wr32(g + esp, t125);
    /* 42946d push 0 */
    const uint32_t t126 = 0x0u;
    esp -= 4; wr32(g + esp, t126);
    /* 42946f call eax */
    const uint32_t t127 = eax;
    CALLI(t127, 0x429471u, 0, 0);
    /* 429471 add esp, 4 */
    const uint32_t t128 = (uint32_t)(esp + 0x4u);
    esp = t128;
    /* 429474 jmp 0x4291b0 */
    goto L_4291b0_0;
    L_510d2f_0: COVX(0x510d2f);
    /* 510d2f fld1  */
    /* 510d31 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 510d37 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)1.0);
    /* 510d3b mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 510d3d mov eax, dword ptr [eax + 0xf8] */
    eax = rd32(g + (uint32_t)(eax + 0xf8u));
    /* 510d43 push 1 */
    const uint32_t t129 = 0x1u;
    esp -= 4; wr32(g + esp, t129);
    /* 510d45 lea edx, [esp + 0x14] */
    edx = (uint32_t)(esp + 0x14u);
    /* 510d49 push edx */
    const uint32_t t130 = edx;
    esp -= 4; wr32(g + esp, t130);
    /* 510d4a push 0x9b */
    const uint32_t t131 = 0x9bu;
    esp -= 4; wr32(g + esp, t131);
    /* 510d4f push 0 */
    const uint32_t t132 = 0x0u;
    esp -= 4; wr32(g + esp, t132);
    /* 510d51 call eax */
    const uint32_t t133 = eax;
    CALLI(t133, 0x510d53u, 0, 0);
    /* 510d53 mov ecx, 0x3c */
    ecx = 0x3cu;
    /* 510d58 lea eax, [ecx - 0x38] */
    eax = (uint32_t)(ecx + 0xffffffc8u);
    /* 510d5b xor edx, edx */
    edx = 0u;
    /* 510d5d call 0x41fc30 */
    esp -= 4; wr32(g + esp, 0x510d62u);
    goto L_41fc30_0;
    L_42940a_0: COVX(0x42940a);
    /* 42940a pop edi */
    const uint32_t t134 = rd32(g + esp);
    esp += 4;
    edi = t134;
    /* 42940b pop esi */
    const uint32_t t135 = rd32(g + esp);
    esp += 4;
    esi = t135;
    /* 42940c pop ebx */
    const uint32_t t136 = rd32(g + esp);
    esp += 4;
    ebx = t136;
    /* 42940d jmp 0x42c0a0 */
    ra_ = rd32(g + esp); esp += 4;
    CALL(sub_42c0a0, 0x42c0a0u, ra_, 0, 0);
    goto ret_dispatch;
    L_4291b0_0: COVX(0x4291b0);
    /* 4291b0 push ecx */
    const uint32_t t137 = ecx;
    esp -= 4; wr32(g + esp, t137);
    /* 4291b1 push ebx */
    const uint32_t t138 = ebx;
    esp -= 4; wr32(g + esp, t138);
    /* 4291b2 mov ebx, dword ptr [0x2670544] */
    ebx = rd32(g + (uint32_t)(0x2670544u));
    /* 4291b8 mov ecx, dword ptr [ebx + 8] */
    ecx = rd32(g + (uint32_t)(ebx + 0x8u));
    /* 4291bb push ebp */
    const uint32_t t139 = ebp;
    esp -= 4; wr32(g + esp, t139);
    /* 4291bc mov ebp, dword ptr [ecx + 0x18] */
    ebp = rd32(g + (uint32_t)(ecx + 0x18u));
    /* 4291bf push esi */
    const uint32_t t140 = esi;
    esp -= 4; wr32(g + esp, t140);
    /* 4291c0 push edi */
    const uint32_t t141 = edi;
    esp -= 4; wr32(g + esp, t141);
    /* 4291c1 mov edi, dword ptr [ebx + 0xc] */
    edi = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 4291c4 mov eax, ebp */
    eax = ebp;
    /* 4291c6 shr eax, 0x1f */
    const uint32_t t142 = (uint32_t)(eax >> 31);
    eax = t142;
    /* 4291c9 mov edx, 1 */
    edx = 0x1u;
    /* 4291ce mov esi, edx */
    esi = edx;
    /* 4291d0 test edi, 0x10000 */
    const uint32_t t143 = (edi & 0x10000u);
    /* 4291d6 je 0x4291dc */
    if (t143 == 0) {
    fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
    fl_r = t143;
    goto L_4291dc_0;
    }
    fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
    fl_r = t143;
    goto L_4291d8_0;
    L_41fc30_0: COVX(0x41fc30);
    /* 41fc30 push ebp */
    const uint32_t t144 = ebp;
    esp -= 4; wr32(g + esp, t144);
    /* 41fc31 mov ebp, esp */
    ebp = esp;
    /* 41fc33 and esp, 0xfffffff8 */
    const uint32_t t145 = (uint32_t)(esp & 0xfffffff8u);
    esp = t145;
    /* 41fc36 sub esp, 0x44 */
    const uint32_t t146 = (uint32_t)(esp - 0x44u);
    const uint32_t t147 = esp;
    esp = t146;
    /* 41fc39 push ebx */
    const uint32_t t148 = ebx;
    esp -= 4; wr32(g + esp, t148);
    /* 41fc3a push esi */
    const uint32_t t149 = esi;
    esp -= 4; wr32(g + esp, t149);
    /* 41fc3b push edi */
    const uint32_t t150 = edi;
    esp -= 4; wr32(g + esp, t150);
    /* 41fc3c mov ebx, edx */
    ebx = edx;
    /* 41fc3e cmp eax, 4 */
    const uint32_t t151 = eax;
    const uint32_t t152 = 0x4u;
    /* 41fc41 jne 0x41fc5b */
    if (t151 != t152) {
    fl_z = (uint32_t)t151 == (uint32_t)t152; fl_s = ((int32_t)(uint32_t)(t151 - t152) < 0);
    fl_a = t151; fl_b = t152;
    goto L_41fc5b_0;
    }
    fl_z = (uint32_t)t151 == (uint32_t)t152; fl_s = ((int32_t)(uint32_t)(t151 - t152) < 0);
    fl_a = t151; fl_b = t152;
    goto L_41fc43_0;
    L_510d62_0: COVX(0x510d62);
    ELRUN_POST();
    /* 510d62 mov ecx, 4 */
    ecx = 0x4u;
    /* 510d67 lea eax, [esp + 0x58] */
    eax = (uint32_t)(esp + 0x58u);
    /* 510d6b call 0x781370 */
    esp -= 4; wr32(g + esp, 0x510d70u);
    goto L_781370_0;
    L_4291dc_0: COVX(0x4291dc);
    /* 4291dc test edi, 0x40000 */
    const uint32_t t153 = (edi & 0x40000u);
    /* 4291e2 je 0x4291e9 */
    if (t153 == 0) {
    fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
    goto L_4291e9_0;
    }
    fl_z = t153 == 0; fl_s = ((int32_t)t153 < 0);
    fl_r = t153;
    goto L_4291e4_0;
    L_4291d8_0: COVX(0x4291d8);
    /* 4291d8 xor esi, esi */
    esi = 0u;
    /* 4291da jmp 0x4291e9 */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4291e9_0;
    L_41fc5b_0: COVX(0x41fc5b);
    /* 41fc5b cmp eax, 1 */
    const uint32_t t154 = eax;
    const uint32_t t155 = 0x1u;
    /* 41fc5e jne 0x41fc63 */
    if (t154 != t155) {
    fl_z = (uint32_t)t154 == (uint32_t)t155; fl_s = ((int32_t)(uint32_t)(t154 - t155) < 0);
    fl_a = t154; fl_b = t155;
    goto L_41fc63_0;
    }
    fl_z = (uint32_t)t154 == (uint32_t)t155; fl_s = ((int32_t)(uint32_t)(t154 - t155) < 0);
    fl_a = t154; fl_b = t155;
    goto L_41fc60_0;
    L_41fc43_0: COVX(0x41fc43);
    /* 41fc43 push 2 */
    const uint32_t t156 = 0x2u;
    esp -= 4; wr32(g + esp, t156);
    /* 41fc45 cmp ecx, 0x3c */
    const uint32_t t157 = ecx;
    const uint32_t t158 = 0x3cu;
    /* 41fc48 jne 0x41fc68 */
    if (t157 != t158) {
    fl_z = (uint32_t)t157 == (uint32_t)t158; fl_s = ((int32_t)(uint32_t)(t157 - t158) < 0);
    goto L_41fc68_0;
    }
    fl_z = (uint32_t)t157 == (uint32_t)t158; fl_s = ((int32_t)(uint32_t)(t157 - t158) < 0);
    fl_a = t157; fl_b = t158;
    goto L_41fc4a_0;
    L_781370_0: COVX(0x781370);
    /* 781370 sub esp, 8 */
    const uint32_t t159 = (uint32_t)(esp - 0x8u);
    const uint32_t t160 = esp;
    esp = t159;
    /* 781373 push ebx */
    const uint32_t t161 = ebx;
    esp -= 4; wr32(g + esp, t161);
    /* 781374 push esi */
    const uint32_t t162 = esi;
    esp -= 4; wr32(g + esp, t162);
    /* 781375 mov esi, ecx */
    esi = ecx;
    /* 781377 movzx edx, si */
    edx = (esi & 0xFFFFu);
    /* 78137a xor ecx, ecx */
    ecx = 0u;
    /* 78137c push edi */
    const uint32_t t163 = edi;
    esp -= 4; wr32(g + esp, t163);
    /* 78137d mov dword ptr [0x1933f04], edx */
    wr32(g + (uint32_t)(0x1933f04u), edx);
    /* 781383 mov edx, dword ptr [0x1933f0c] */
    edx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781389 xor edi, edi */
    edi = 0u;
    /* 78138b cmp esi, 4 */
    const uint32_t t164 = esi;
    const uint32_t t165 = 0x4u;
    /* 78138e mov dword ptr [0x1933efc], 0x98 */
    wr32(g + (uint32_t)(0x1933efcu), 0x98u);
    /* 781398 mov dword ptr [0x1933f00], ecx */
    wr32(g + (uint32_t)(0x1933f00u), ecx);
    /* 78139e mov dword ptr [0x1933f08], edx */
    wr32(g + (uint32_t)(0x1933f08u), edx);
    /* 7813a4 mov dword ptr [0x1933f10], ecx */
    wr32(g + (uint32_t)(0x1933f10u), ecx);
    /* 7813aa mov dword ptr [0x1933f14], ecx */
    wr32(g + (uint32_t)(0x1933f14u), ecx);
    /* 7813b0 lea ebx, [ecx + 8] */
    ebx = (uint32_t)(ecx + 0x8u);
    /* 7813b3 jl 0x7815f6 */
    if ((int32_t)t164 < (int32_t)t165) {
    fl_z = (uint32_t)t164 == (uint32_t)t165; fl_s = ((int32_t)(uint32_t)(t164 - t165) < 0);
    goto L_7815f6_0;
    }
    fl_z = (uint32_t)t164 == (uint32_t)t165; fl_s = ((int32_t)(uint32_t)(t164 - t165) < 0);
    fl_a = t164; fl_b = t165;
    goto L_7813b9_0;
    L_510d70_0: COVX(0x510d70);
    /* 510d70 mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 510d76 lea eax, [esi - 0x30] */
    eax = (uint32_t)(esi + 0xffffffd0u);
    /* 510d79 cmp eax, dword ptr [0x267053c] */
    const uint32_t t166 = eax;
    const uint32_t t167 = rd32(g + (uint32_t)(0x267053cu));
    /* 510d7f jb 0x510d89 */
    if (t166 < t167) {
    fl_z = (uint32_t)t166 == (uint32_t)t167; fl_s = ((int32_t)(uint32_t)(t166 - t167) < 0);
    goto L_510d89_0;
    }
    fl_z = (uint32_t)t166 == (uint32_t)t167; fl_s = ((int32_t)(uint32_t)(t166 - t167) < 0);
    fl_a = t166; fl_b = t167;
    goto L_510d81_0;
    L_4291e9_0: COVX(0x4291e9);
    /* 4291e9 test edi, 0x8000 */
    const uint32_t t168 = (edi & 0x8000u);
    /* 4291ef je 0x4291f5 */
    if (t168 == 0) {
    fl_z = t168 == 0; fl_s = ((int32_t)t168 < 0);
    fl_r = t168;
    goto L_4291f5_0;
    }
    fl_z = t168 == 0; fl_s = ((int32_t)t168 < 0);
    fl_r = t168;
    goto L_4291f1_0;
    L_4291e4_0: COVX(0x4291e4);
    /* 4291e4 mov esi, 2 */
    esi = 0x2u;
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4291e9_0;
    L_41fc63_0: COVX(0x41fc63);
    /* 41fc63 test eax, eax */
    const uint32_t t169 = (eax & eax);
    /* 41fc65 jne 0x41fc8e */
    if (t169 != 0) {
    fl_z = t169 == 0; fl_s = ((int32_t)t169 < 0);
    goto L_41fc8e_0;
    }
    fl_z = t169 == 0; fl_s = ((int32_t)t169 < 0);
    fl_r = t169;
    goto L_41fc67_0;
    L_41fc60_0: COVX(0x41fc60);
    /* 41fc60 push eax */
    const uint32_t t170 = eax;
    esp -= 4; wr32(g + esp, t170);
    /* 41fc61 jmp 0x41fc68 */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_41fc68_0;
    L_41fc68_0: COVX(0x41fc68);
    /* 41fc68 mov eax, 0xaaaaaaab */
    eax = 0xaaaaaaabu;
    /* 41fc6d mul ecx */
    const uint64_t t171 = (uint64_t)eax * ecx;
    eax = (uint32_t)t171; edx = (uint32_t)((uint64_t)t171 >> 32);
    /* 41fc6f mov esi, edx */
    esi = edx;
    /* 41fc71 shr esi, 1 */
    const uint32_t t172 = (uint32_t)(esi >> 1);
    esi = t172;
    /* 41fc73 shl esi, 6 */
    const uint32_t t173 = (uint32_t)(esi << 6);
    esi = t173;
    /* 41fc76 lea edi, [esp + 0x14] */
    edi = (uint32_t)(esp + 0x14u);
    /* 41fc7a add esi, 0x1af1160 */
    const uint32_t t174 = (uint32_t)(esi + 0x1af1160u);
    esi = t174;
    /* 41fc80 mov ecx, 0x10 */
    ecx = 0x10u;
    /* 41fc85 mov edx, edi */
    edx = edi;
    /* 41fc87 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 41fc89 call 0x424480 */
    CALL(sub_424480, 0x424480u, 0x41fc8eu, 0, 0);
    goto L_41fc8e_0;
    L_41fc4a_0: COVX(0x41fc4a);
    /* 41fc4a mov edx, 0x1af1a10 */
    edx = 0x1af1a10u;
    /* 41fc4f call 0x424480 */
    CALL(sub_424480, 0x424480u, 0x41fc54u, 0, 0);
    /* 41fc54 pop edi */
    const uint32_t t175 = rd32(g + esp);
    esp += 4;
    edi = t175;
    /* 41fc55 pop esi */
    const uint32_t t176 = rd32(g + esp);
    esp += 4;
    esi = t176;
    /* 41fc56 pop ebx */
    const uint32_t t177 = rd32(g + esp);
    esp += 4;
    ebx = t177;
    /* 41fc57 mov esp, ebp */
    esp = ebp;
    /* 41fc59 pop ebp */
    const uint32_t t178 = rd32(g + esp);
    esp += 4;
    ebp = t178;
    /* 41fc5a ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_7815f6_0: COVX(0x7815f6);
    /* 7815f6 cmp edi, esi */
    const uint32_t t179 = edi;
    const uint32_t t180 = esi;
    /* 7815f8 jge 0x78169e */
    if ((int32_t)t179 >= (int32_t)t180) {
    fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
    goto L_78169e_0;
    }
    fl_z = (uint32_t)t179 == (uint32_t)t180; fl_s = ((int32_t)(uint32_t)(t179 - t180) < 0);
    fl_a = t179; fl_b = t180;
    goto L_7815fe_0;
    L_7813b9_0: COVX(0x7813b9);
    /* 7813b9 lea edx, [esi - 4] */
    edx = (uint32_t)(esi + 0xfffffffcu);
    /* 7813bc shr edx, 2 */
    const uint32_t t181 = (uint32_t)(edx >> 2);
    edx = t181;
    /* 7813bf inc edx */
    const uint32_t t182 = (uint32_t)(edx + 1u);
    edx = t182;
    /* 7813c0 lea edi, [edx*4] */
    edi = (uint32_t)(4*edx);
    /* 7813c7 push ebp */
    const uint32_t t183 = ebp;
    esp -= 4; wr32(g + esp, t183);
    /* 7813c8 jmp 0x7813d0 */
    fl_z = t182 == 0; fl_s = ((int32_t)t182 < 0);
    goto L_7813d0_0;
    L_510d89_0: COVX(0x510d89);
    /* 510d89 mov eax, dword ptr [0x2670544] */
    eax = rd32(g + (uint32_t)(0x2670544u));
    /* 510d8e add ebp, 0x10 */
    const uint32_t t184 = (uint32_t)(ebp + 0x10u);
    ebp = t184;
    /* 510d91 sub dword ptr [0x1a5ad90], 1 */
    const uint32_t t185 = (uint32_t)(rd32(g + (uint32_t)(0x1a5ad90u)) - 0x1u);
    const uint32_t t186 = rd32(g + (uint32_t)(0x1a5ad90u));
    wr32(g + (uint32_t)(0x1a5ad90u), t185);
    /* 510d98 jne 0x510aa0 */
    if (t185 != 0) {
    fl_z = t185 == 0; fl_s = ((int32_t)t185 < 0);
    fl_a = t186; fl_b = 0x1u; fl_r = t185;
    goto L_510aa0_0;
    }
    fl_z = t185 == 0; fl_s = ((int32_t)t185 < 0);
    goto L_510d9e_0;
    L_510d81_0: COVX(0x510d81);
    /* 510d81 mov esi, eax */
    esi = eax;
    /* 510d83 mov dword ptr [0x1a557fc], esi */
    wr32(g + (uint32_t)(0x1a557fcu), esi);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_510d89_0;
    L_4291f5_0: COVX(0x4291f5);
    /* 4291f5 test edi, 0x20000 */
    const uint32_t t187 = (edi & 0x20000u);
    /* 4291fb je 0x429202 */
    if (t187 == 0) {
    fl_z = t187 == 0; fl_s = ((int32_t)t187 < 0);
    goto L_429202_0;
    }
    fl_z = t187 == 0; fl_s = ((int32_t)t187 < 0);
    fl_r = t187;
    goto L_4291fd_0;
    L_4291f1_0: COVX(0x4291f1);
    /* 4291f1 xor edx, edx */
    edx = 0u;
    /* 4291f3 jmp 0x429202 */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_429202_0;
    L_41fc8e_0: COVX(0x41fc8e);
    /* 41fc8e pop edi */
    const uint32_t t188 = rd32(g + esp);
    esp += 4;
    edi = t188;
    /* 41fc8f pop esi */
    const uint32_t t189 = rd32(g + esp);
    esp += 4;
    esi = t189;
    /* 41fc90 pop ebx */
    const uint32_t t190 = rd32(g + esp);
    esp += 4;
    ebx = t190;
    /* 41fc91 mov esp, ebp */
    esp = ebp;
    /* 41fc93 pop ebp */
    const uint32_t t191 = rd32(g + esp);
    esp += 4;
    ebp = t191;
    /* 41fc94 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41fc67_0: COVX(0x41fc67);
    /* 41fc67 push eax */
    const uint32_t t192 = eax;
    esp -= 4; wr32(g + esp, t192);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_41fc68_0;
    L_78169e_0: COVX(0x78169e);
    /* 78169e pop edi */
    const uint32_t t193 = rd32(g + esp);
    esp += 4;
    edi = t193;
    /* 78169f pop esi */
    const uint32_t t194 = rd32(g + esp);
    esp += 4;
    esi = t194;
    /* 7816a0 pop ebx */
    const uint32_t t195 = rd32(g + esp);
    esp += 4;
    ebx = t195;
    /* 7816a1 add esp, 8 */
    const uint32_t t196 = (uint32_t)(esp + 0x8u);
    esp = t196;
    /* 7816a4 jmp 0x41c070 */
    ra_ = rd32(g + esp); esp += 4;
    CALL(sub_41c070, 0x41c070u, ra_, 0, 0);
    goto ret_dispatch;
    L_7815fe_0: COVX(0x7815fe);
    /* 7815fe sub esi, edi */
    const uint32_t t197 = (uint32_t)(esi - edi);
    const uint32_t t198 = esi;
    esi = t197;
    /* 781600 mov edx, esi */
    edx = esi;
    /* 781602 jmp 0x781610 */
    fl_z = t197 == 0; fl_s = ((int32_t)t197 < 0);
    fl_a = t198; fl_b = edi; fl_r = t197;
    goto L_781610_0;
    L_7813d0_0: COVX(0x7813d0);
    /* 7813d0 fld dword ptr [eax + 4] */
    const double t199 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 7813d3 mov ebx, dword ptr [0x1933f0c] */
    ebx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 7813d9 mov ecx, dword ptr [0x1933ef8] */
    ecx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 7813df fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t199);
    /* 7813e3 fld dword ptr [eax + 8] */
    const double t200 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 7813e6 add ecx, ebx */
    const uint32_t t201 = (uint32_t)(ecx + ebx);
    ecx = t201;
    /* 7813e8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t200);
    /* 7813ec add ecx, 4 */
    const uint32_t t202 = (uint32_t)(ecx + 0x4u);
    ecx = t202;
    /* 7813ef fld dword ptr [eax] */
    const double t203 = (double)ldf(g + (uint32_t)(eax));
    /* 7813f1 fstp dword ptr [ecx - 4] */
    stf(g + (uint32_t)(ecx + 0xfffffffcu), (float)t203);
    /* 7813f4 fld dword ptr [esp + 0x10] */
    const double t204 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 7813f8 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t204);
    /* 7813fa fld dword ptr [esp + 0x14] */
    const double t205 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 7813fe fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t205);
    /* 781401 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781407 mov ebp, dword ptr [0x1933ef8] */
    ebp = rd32(g + (uint32_t)(0x1933ef8u));
    /* 78140d add ecx, 0xc */
    const uint32_t t206 = (uint32_t)(ecx + 0xcu);
    ecx = t206;
    /* 781410 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781416 mov ebx, dword ptr [eax + 0x14] */
    ebx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 781419 rol ebx, 8 */
    const uint32_t t207 = (uint32_t)(((ebx << 8) | (ebx >> 24)) & 0xffffffffu);
    ebx = t207;
    /* 78141c ror ebx, 8 */
    const uint32_t t208 = (uint32_t)(((ebx << 24) | (ebx >> 8)) & 0xffffffffu);
    ebx = t208;
    /* 78141f mov dword ptr [ecx + ebp], ebx */
    wr32(g + (uint32_t)(ecx + ebp), ebx);
    /* 781422 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781428 mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 78142e add ecx, 4 */
    const uint32_t t209 = (uint32_t)(ecx + 0x4u);
    ecx = t209;
    /* 781431 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781437 fld dword ptr [eax + 0x10] */
    const double t210 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 78143a fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t210);
    /* 78143e add ecx, ebx */
    const uint32_t t211 = (uint32_t)(ecx + ebx);
    ecx = t211;
    /* 781440 fld dword ptr [eax + 0xc] */
    const double t212 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 781443 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t212);
    /* 781445 fld dword ptr [esp + 0x14] */
    const double t213 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 781449 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t213);
    /* 78144c mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781452 mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 781458 add ecx, 8 */
    const uint32_t t214 = (uint32_t)(ecx + 0x8u);
    ecx = t214;
    /* 78145b mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781461 fld dword ptr [eax + 0x1c] */
    const double t215 = (double)ldf(g + (uint32_t)(eax + 0x1cu));
    /* 781464 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t215);
    /* 781468 add ecx, ebx */
    const uint32_t t216 = (uint32_t)(ecx + ebx);
    ecx = t216;
    /* 78146a fld dword ptr [eax + 0x20] */
    const double t217 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 78146d add ecx, 4 */
    const uint32_t t218 = (uint32_t)(ecx + 0x4u);
    ecx = t218;
    /* 781470 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t217);
    /* 781474 fld dword ptr [eax + 0x18] */
    const double t219 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 781477 fstp dword ptr [ecx - 4] */
    stf(g + (uint32_t)(ecx + 0xfffffffcu), (float)t219);
    /* 78147a fld dword ptr [esp + 0x10] */
    const double t220 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 78147e fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t220);
    /* 781480 fld dword ptr [esp + 0x14] */
    const double t221 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 781484 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t221);
    /* 781487 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 78148d mov ebp, dword ptr [0x1933ef8] */
    ebp = rd32(g + (uint32_t)(0x1933ef8u));
    /* 781493 add ecx, 0xc */
    const uint32_t t222 = (uint32_t)(ecx + 0xcu);
    ecx = t222;
    /* 781496 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 78149c mov ebx, dword ptr [eax + 0x2c] */
    ebx = rd32(g + (uint32_t)(eax + 0x2cu));
    /* 78149f rol ebx, 8 */
    const uint32_t t223 = (uint32_t)(((ebx << 8) | (ebx >> 24)) & 0xffffffffu);
    ebx = t223;
    /* 7814a2 ror ebx, 8 */
    const uint32_t t224 = (uint32_t)(((ebx << 24) | (ebx >> 8)) & 0xffffffffu);
    ebx = t224;
    /* 7814a5 mov dword ptr [ecx + ebp], ebx */
    wr32(g + (uint32_t)(ecx + ebp), ebx);
    /* 7814a8 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 7814ae mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 7814b4 add ecx, 4 */
    const uint32_t t225 = (uint32_t)(ecx + 0x4u);
    ecx = t225;
    /* 7814b7 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 7814bd fld dword ptr [eax + 0x28] */
    const double t226 = (double)ldf(g + (uint32_t)(eax + 0x28u));
    /* 7814c0 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t226);
    /* 7814c4 add ecx, ebx */
    const uint32_t t227 = (uint32_t)(ecx + ebx);
    ecx = t227;
    /* 7814c6 fld dword ptr [eax + 0x24] */
    const double t228 = (double)ldf(g + (uint32_t)(eax + 0x24u));
    /* 7814c9 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t228);
    /* 7814cb fld dword ptr [esp + 0x14] */
    const double t229 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 7814cf fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t229);
    /* 7814d2 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 7814d8 mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 7814de add ecx, 8 */
    const uint32_t t230 = (uint32_t)(ecx + 0x8u);
    ecx = t230;
    /* 7814e1 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 7814e7 fld dword ptr [eax + 0x34] */
    const double t231 = (double)ldf(g + (uint32_t)(eax + 0x34u));
    /* 7814ea fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t231);
    /* 7814ee add ecx, ebx */
    const uint32_t t232 = (uint32_t)(ecx + ebx);
    ecx = t232;
    /* 7814f0 fld dword ptr [eax + 0x38] */
    const double t233 = (double)ldf(g + (uint32_t)(eax + 0x38u));
    /* 7814f3 add ecx, 4 */
    const uint32_t t234 = (uint32_t)(ecx + 0x4u);
    ecx = t234;
    /* 7814f6 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t233);
    /* 7814fa fld dword ptr [eax + 0x30] */
    const double t235 = (double)ldf(g + (uint32_t)(eax + 0x30u));
    /* 7814fd fstp dword ptr [ecx - 4] */
    stf(g + (uint32_t)(ecx + 0xfffffffcu), (float)t235);
    /* 781500 fld dword ptr [esp + 0x10] */
    const double t236 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 781504 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t236);
    /* 781506 add eax, 0x60 */
    const uint32_t t237 = (uint32_t)(eax + 0x60u);
    eax = t237;
    /* 781509 fld dword ptr [esp + 0x14] */
    const double t238 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 78150d fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t238);
    /* 781510 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781516 mov ebp, dword ptr [0x1933ef8] */
    ebp = rd32(g + (uint32_t)(0x1933ef8u));
    /* 78151c add ecx, 0xc */
    const uint32_t t239 = (uint32_t)(ecx + 0xcu);
    ecx = t239;
    /* 78151f mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781525 mov ebx, dword ptr [eax - 0x1c] */
    ebx = rd32(g + (uint32_t)(eax + 0xffffffe4u));
    /* 781528 rol ebx, 8 */
    const uint32_t t240 = (uint32_t)(((ebx << 8) | (ebx >> 24)) & 0xffffffffu);
    ebx = t240;
    /* 78152b ror ebx, 8 */
    const uint32_t t241 = (uint32_t)(((ebx << 24) | (ebx >> 8)) & 0xffffffffu);
    ebx = t241;
    /* 78152e mov dword ptr [ecx + ebp], ebx */
    wr32(g + (uint32_t)(ecx + ebp), ebx);
    /* 781531 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781537 mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 78153d add ecx, 4 */
    const uint32_t t242 = (uint32_t)(ecx + 0x4u);
    ecx = t242;
    /* 781540 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781546 fld dword ptr [eax - 0x20] */
    const double t243 = (double)ldf(g + (uint32_t)(eax + 0xffffffe0u));
    /* 781549 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t243);
    /* 78154d add ecx, ebx */
    const uint32_t t244 = (uint32_t)(ecx + ebx);
    ecx = t244;
    /* 78154f fld dword ptr [eax - 0x24] */
    const double t245 = (double)ldf(g + (uint32_t)(eax + 0xffffffdcu));
    /* 781552 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t245);
    /* 781554 fld dword ptr [esp + 0x14] */
    const double t246 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 781558 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t246);
    /* 78155b mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781561 mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 781567 add ecx, 8 */
    const uint32_t t247 = (uint32_t)(ecx + 0x8u);
    ecx = t247;
    /* 78156a mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781570 fld dword ptr [eax - 0x14] */
    const double t248 = (double)ldf(g + (uint32_t)(eax + 0xffffffecu));
    /* 781573 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t248);
    /* 781577 add ecx, ebx */
    const uint32_t t249 = (uint32_t)(ecx + ebx);
    ecx = t249;
    /* 781579 fld dword ptr [eax - 0x10] */
    const double t250 = (double)ldf(g + (uint32_t)(eax + 0xfffffff0u));
    /* 78157c add ecx, 4 */
    const uint32_t t251 = (uint32_t)(ecx + 0x4u);
    ecx = t251;
    /* 78157f fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t250);
    /* 781583 fld dword ptr [eax - 0x18] */
    const double t252 = (double)ldf(g + (uint32_t)(eax + 0xffffffe8u));
    /* 781586 fstp dword ptr [ecx - 4] */
    stf(g + (uint32_t)(ecx + 0xfffffffcu), (float)t252);
    /* 781589 fld dword ptr [esp + 0x10] */
    const double t253 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 78158d fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t253);
    /* 78158f fld dword ptr [esp + 0x14] */
    const double t254 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 781593 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t254);
    /* 781596 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 78159c mov ebp, dword ptr [0x1933ef8] */
    ebp = rd32(g + (uint32_t)(0x1933ef8u));
    /* 7815a2 add ecx, 0xc */
    const uint32_t t255 = (uint32_t)(ecx + 0xcu);
    ecx = t255;
    /* 7815a5 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 7815ab mov ebx, dword ptr [eax - 4] */
    ebx = rd32(g + (uint32_t)(eax + 0xfffffffcu));
    /* 7815ae rol ebx, 8 */
    const uint32_t t256 = (uint32_t)(((ebx << 8) | (ebx >> 24)) & 0xffffffffu);
    ebx = t256;
    /* 7815b1 ror ebx, 8 */
    const uint32_t t257 = (uint32_t)(((ebx << 24) | (ebx >> 8)) & 0xffffffffu);
    ebx = t257;
    /* 7815b4 mov dword ptr [ecx + ebp], ebx */
    wr32(g + (uint32_t)(ecx + ebp), ebx);
    /* 7815b7 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 7815bd mov ebx, dword ptr [0x1933ef8] */
    ebx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 7815c3 add ecx, 4 */
    const uint32_t t258 = (uint32_t)(ecx + 0x4u);
    ecx = t258;
    /* 7815c6 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 7815cc fld dword ptr [eax - 8] */
    const double t259 = (double)ldf(g + (uint32_t)(eax + 0xfffffff8u));
    /* 7815cf fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t259);
    /* 7815d3 add ecx, ebx */
    const uint32_t t260 = (uint32_t)(ecx + ebx);
    ecx = t260;
    /* 7815d5 fld dword ptr [eax - 0xc] */
    const double t261 = (double)ldf(g + (uint32_t)(eax + 0xfffffff4u));
    /* 7815d8 mov ebx, 8 */
    ebx = 0x8u;
    /* 7815dd fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t261);
    /* 7815df fld dword ptr [esp + 0x14] */
    const double t262 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 7815e3 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t262);
    /* 7815e6 add dword ptr [0x1933f0c], ebx */
    const uint32_t t263 = (uint32_t)(rd32(g + (uint32_t)(0x1933f0cu)) + ebx);
    wr32(g + (uint32_t)(0x1933f0cu), t263);
    /* 7815ec sub edx, 1 */
    const uint32_t t264 = (uint32_t)(edx - 0x1u);
    const uint32_t t265 = edx;
    edx = t264;
    /* 7815ef jne 0x7813d0 */
    if (t264 != 0) {
    fl_z = t264 == 0; fl_s = ((int32_t)t264 < 0);
    goto L_7813d0_0;
    }
    fl_z = t264 == 0; fl_s = ((int32_t)t264 < 0);
    fl_a = t265; fl_b = 0x1u; fl_r = t264;
    goto L_7815f5_0;
    L_510aa0_0: COVX(0x510aa0);
    /* 510aa0 fld dword ptr [0x907570] */
    const double t266 = (double)ldf(g + (uint32_t)(0x907570u));
    /* 510aa6 fld dword ptr [0x8af004] */
    const double t267 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 510aac fld1  */
    /* 510aae fld dword ptr [0xb087cc] */
    const double t268 = (double)ldf(g + (uint32_t)(0xb087ccu));
    /* 510ab4 fxch st(3) */
    /* 510ab6 fxch st(1) */
    /* 510ab8 fxch st(2) */
    /* 510aba fxch st(1) */
    { const double n0_ = t266; const double n1_ = t267; const double n2_ = 1.0; const double n3_ = t268; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_510abc_0;
    L_429202_0: COVX(0x429202);
    /* 429202 mov ecx, dword ptr [ecx + 0x1c] */
    ecx = rd32(g + (uint32_t)(ecx + 0x1cu));
    /* 429205 test ebp, 0x8000 */
    const uint32_t t269 = (ebp & 0x8000u);
    /* 42920b je 0x429218 */
    if (t269 == 0) {
    fl_z = t269 == 0; fl_s = ((int32_t)t269 < 0);
    fl_r = t269;
    goto L_429218_0;
    }
    fl_z = t269 == 0; fl_s = ((int32_t)t269 < 0);
    fl_r = t269;
    goto L_42920d_0;
    L_4291fd_0: COVX(0x4291fd);
    /* 4291fd mov edx, 2 */
    edx = 0x2u;
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_429202_0;
    L_781610_0: COVX(0x781610);
    /* 781610 fld dword ptr [eax + 4] */
    const double t270 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 781613 mov esi, dword ptr [0x1933f0c] */
    esi = rd32(g + (uint32_t)(0x1933f0cu));
    /* 781619 mov ecx, dword ptr [0x1933ef8] */
    ecx = rd32(g + (uint32_t)(0x1933ef8u));
    /* 78161f fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t270);
    /* 781623 fld dword ptr [eax + 8] */
    const double t271 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 781626 add ecx, esi */
    const uint32_t t272 = (uint32_t)(ecx + esi);
    ecx = t272;
    /* 781628 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t271);
    /* 78162c add ecx, 4 */
    const uint32_t t273 = (uint32_t)(ecx + 0x4u);
    ecx = t273;
    /* 78162f fld dword ptr [eax] */
    const double t274 = (double)ldf(g + (uint32_t)(eax));
    /* 781631 add eax, 0x18 */
    const uint32_t t275 = (uint32_t)(eax + 0x18u);
    eax = t275;
    /* 781634 fstp dword ptr [ecx - 4] */
    stf(g + (uint32_t)(ecx + 0xfffffffcu), (float)t274);
    /* 781637 fld dword ptr [esp + 0xc] */
    const double t276 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 78163b fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t276);
    /* 78163d fld dword ptr [esp + 0x10] */
    const double t277 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 781641 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t277);
    /* 781644 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 78164a mov edi, dword ptr [0x1933ef8] */
    edi = rd32(g + (uint32_t)(0x1933ef8u));
    /* 781650 add ecx, 0xc */
    const uint32_t t278 = (uint32_t)(ecx + 0xcu);
    ecx = t278;
    /* 781653 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 781659 mov esi, dword ptr [eax - 4] */
    esi = rd32(g + (uint32_t)(eax + 0xfffffffcu));
    /* 78165c rol esi, 8 */
    const uint32_t t279 = (uint32_t)(((esi << 8) | (esi >> 24)) & 0xffffffffu);
    esi = t279;
    /* 78165f ror esi, 8 */
    const uint32_t t280 = (uint32_t)(((esi << 24) | (esi >> 8)) & 0xffffffffu);
    esi = t280;
    /* 781662 mov dword ptr [edi + ecx], esi */
    wr32(g + (uint32_t)(edi + ecx), esi);
    /* 781665 mov ecx, dword ptr [0x1933f0c] */
    ecx = rd32(g + (uint32_t)(0x1933f0cu));
    /* 78166b mov esi, dword ptr [0x1933ef8] */
    esi = rd32(g + (uint32_t)(0x1933ef8u));
    /* 781671 add ecx, 4 */
    const uint32_t t281 = (uint32_t)(ecx + 0x4u);
    ecx = t281;
    /* 781674 mov dword ptr [0x1933f0c], ecx */
    wr32(g + (uint32_t)(0x1933f0cu), ecx);
    /* 78167a fld dword ptr [eax - 8] */
    const double t282 = (double)ldf(g + (uint32_t)(eax + 0xfffffff8u));
    /* 78167d fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t282);
    /* 781681 add ecx, esi */
    const uint32_t t283 = (uint32_t)(ecx + esi);
    ecx = t283;
    /* 781683 fld dword ptr [eax - 0xc] */
    const double t284 = (double)ldf(g + (uint32_t)(eax + 0xfffffff4u));
    /* 781686 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t284);
    /* 781688 fld dword ptr [esp + 0x10] */
    const double t285 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 78168c fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t285);
    /* 78168f add dword ptr [0x1933f0c], ebx */
    const uint32_t t286 = (uint32_t)(rd32(g + (uint32_t)(0x1933f0cu)) + ebx);
    wr32(g + (uint32_t)(0x1933f0cu), t286);
    /* 781695 sub edx, 1 */
    const uint32_t t287 = (uint32_t)(edx - 0x1u);
    const uint32_t t288 = edx;
    edx = t287;
    /* 781698 jne 0x781610 */
    if (t287 != 0) {
    fl_z = t287 == 0; fl_s = ((int32_t)t287 < 0);
    fl_a = t288; fl_b = 0x1u; fl_r = t287;
    goto L_781610_0;
    }
    fl_z = t287 == 0; fl_s = ((int32_t)t287 < 0);
    goto L_78169e_0;
    L_7815f5_0: COVX(0x7815f5);
    /* 7815f5 pop ebp */
    const uint32_t t289 = rd32(g + esp);
    esp += 4;
    ebp = t289;
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_7815f6_0;
    L_429218_0: COVX(0x429218);
    /* 429218 mov dword ptr [0x19341b8], 0xffffffff */
    wr32(g + (uint32_t)(0x19341b8u), 0xffffffffu);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_429222_0;
    L_42920d_0: COVX(0x42920d);
    /* 42920d mov ebx, dword ptr [ebx + 0x18] */
    ebx = rd32(g + (uint32_t)(ebx + 0x18u));
    /* 429210 mov dword ptr [0x19341b8], ebx */
    wr32(g + (uint32_t)(0x19341b8u), ebx);
    /* 429216 jmp 0x429222 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_429222_0;
    L_429222_0: COVX(0x429222);
    /* 429222 mov dword ptr [0x19341a8], edx */
    wr32(g + (uint32_t)(0x19341a8u), edx);
    /* 429228 xor edx, edx */
    edx = 0u;
    /* 42922a test eax, eax */
    const uint32_t t290 = (eax & eax);
    /* 42922c setne dl */
    edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)!(t290 == 0)) & 0xFFu) << 0);
    /* 42922f mov dword ptr [0x19341a0], ecx */
    wr32(g + (uint32_t)(0x19341a0u), ecx);
    /* 429235 mov ecx, 1 */
    ecx = 0x1u;
    /* 42923a push 0 */
    const uint32_t t291 = 0x0u;
    esp -= 4; wr32(g + esp, t291);
    /* 42923c mov edi, 0x19341a0 */
    edi = 0x19341a0u;
    /* 429241 mov dword ptr [0x19341b0], ecx */
    wr32(g + (uint32_t)(0x19341b0u), ecx);
    /* 429247 mov dword ptr [0x19341ac], ecx */
    wr32(g + (uint32_t)(0x19341acu), ecx);
    /* 42924d mov dword ptr [0x19341b4], edx */
    wr32(g + (uint32_t)(0x19341b4u), edx);
    /* 429253 mov dword ptr [0x19341a4], esi */
    wr32(g + (uint32_t)(0x19341a4u), esi);
    /* 429259 call 0x41fa60 */
    CALL(sub_41fa60, 0x41fa60u, 0x42925eu, 0, 0);
    /* 42925e add esp, 4 */
    const uint32_t t292 = (uint32_t)(esp + 0x4u);
    esp = t292;
    /* 429261 pop edi */
    const uint32_t t293 = rd32(g + esp);
    esp += 4;
    edi = t293;
    /* 429262 pop esi */
    const uint32_t t294 = rd32(g + esp);
    esp += 4;
    esi = t294;
    /* 429263 pop ebp */
    const uint32_t t295 = rd32(g + esp);
    esp += 4;
    ebp = t295;
    /* 429264 pop ebx */
    const uint32_t t296 = rd32(g + esp);
    esp += 4;
    ebx = t296;
    /* 429265 pop ecx */
    const uint32_t t297 = rd32(g + esp);
    esp += 4;
    ecx = t297;
    /* 429266 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    ret_dispatch:
    switch (ra_) {
    case 0x510d19u: goto L_510d19_0;
    case 0x510d2au: goto L_510d2a_0;
    case 0x510d2fu: goto L_510d2f_0;
    case 0x510d62u: goto L_510d62_0;
    case 0x510d70u: goto L_510d70_0;
    default: X86I_BADRET(ra_);
    }
