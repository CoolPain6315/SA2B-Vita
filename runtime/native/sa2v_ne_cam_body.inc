    L_4eb8e0_0: COVX(0x4eb8e0);
    /* 4eb8e0 push ebp */
    const uint32_t t0 = ebp;
    esp -= 4; wr32(g + esp, t0);
    /* 4eb8e1 mov ebp, esp */
    ebp = esp;
    /* 4eb8e3 and esp, 0xfffffff8 */
    const uint32_t t1 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1;
    /* 4eb8e6 cmp dword ptr [0x19ef36c], 0 */
    const uint32_t t2 = rd32(g + (uint32_t)(0x19ef36cu));
    const uint32_t t3 = 0x0u;
    /* 4eb8ed push esi */
    const uint32_t t4 = esi;
    esp -= 4; wr32(g + esp, t4);
    /* 4eb8ee push edi */
    const uint32_t t5 = edi;
    esp -= 4; wr32(g + esp, t5);
    /* 4eb8ef jne 0x4eba2d */
    if (t2 != t3) {
    fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
    fl_a = t2; fl_b = t3;
    goto L_4eba2d_0;
    }
    fl_z = (uint32_t)t2 == (uint32_t)t3; fl_s = ((int32_t)(uint32_t)(t2 - t3) < 0);
    fl_a = t2; fl_b = t3;
    goto L_4eb8f5_0;
    L_4eba2d_0: COVX(0x4eba2d);
    /* 4eba2d pop edi */
    const uint32_t t6 = rd32(g + esp);
    esp += 4;
    edi = t6;
    /* 4eba2e pop esi */
    const uint32_t t7 = rd32(g + esp);
    esp += 4;
    esi = t7;
    /* 4eba2f mov esp, ebp */
    esp = ebp;
    /* 4eba31 pop ebp */
    const uint32_t t8 = rd32(g + esp);
    esp += 4;
    ebp = t8;
    /* 4eba32 ret  */
    esp += 4;
    goto out;
    L_4eb8f5_0: COVX(0x4eb8f5);
    /* 4eb8f5 call 0x4ecdf0 */
    esp -= 4; wr32(g + esp, 0x4eb8fau);
    goto L_4ecdf0_0;
    L_4ecdf0_0: COVX(0x4ecdf0);
    /* 4ecdf0 mov ecx, dword ptr [0x1dea6c0] */
    ecx = rd32(g + (uint32_t)(0x1dea6c0u));
    /* 4ecdf6 mov dl, 1 */
    edx = (edx & ~(0xFFu << 0)) | (((0x1u) & 0xFFu) << 0);
    /* 4ecdf8 add byte ptr [0x19f173c], dl */
    const uint32_t t9 = (uint32_t)(int32_t)(int8_t)((uint32_t)g[(uint32_t)(0x19f173cu)] + ((edx >> 0) & 0xFFu));
    wr8(g + (uint32_t)(0x19f173cu), (u8)(t9));
    /* 4ecdfe test ecx, ecx */
    const uint32_t t10 = (ecx & ecx);
    /* 4ece00 je 0x4ece48 */
    if (t10 == 0) {
    fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
    fl_r = t10;
    goto L_4ece48_0;
    }
    fl_z = t10 == 0; fl_s = ((int32_t)t10 < 0);
    fl_r = t10;
    goto L_4ece02_0;
    L_4eb8fa_0: COVX(0x4eb8fa);
    /* 4eb8fa xor edi, edi */
    edi = 0u;
    /* 4eb8fc cmp dword ptr [0x1dd946c], edi */
    const uint32_t t11 = rd32(g + (uint32_t)(0x1dd946cu));
    const uint32_t t12 = edi;
    /* 4eb902 mov dword ptr [0x1dd92a0], edi */
    wr32(g + (uint32_t)(0x1dd92a0u), edi);
    /* 4eb908 jle 0x4eb9ca */
    if ((int32_t)t11 <= (int32_t)t12) {
    fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
    fl_a = t11; fl_b = t12;
    goto L_4eb9ca_0;
    }
    fl_z = (uint32_t)t11 == (uint32_t)t12; fl_s = ((int32_t)(uint32_t)(t11 - t12) < 0);
    fl_a = t11; fl_b = t12;
    goto L_4eb90e_0;
    L_4ece48_0: COVX(0x4ece48);
    /* 4ece48 mov ecx, dword ptr [0x1dea6c4] */
    ecx = rd32(g + (uint32_t)(0x1dea6c4u));
    /* 4ece4e add byte ptr [0x19f173d], dl */
    const uint32_t t13 = (uint32_t)(int32_t)(int8_t)((uint32_t)g[(uint32_t)(0x19f173du)] + ((edx >> 0) & 0xFFu));
    wr8(g + (uint32_t)(0x19f173du), (u8)(t13));
    /* 4ece54 test ecx, ecx */
    const uint32_t t14 = (ecx & ecx);
    /* 4ece56 je 0x4ece9c */
    if (t14 == 0) {
    fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
    fl_r = t14;
    goto L_4ece9c_0;
    }
    fl_z = t14 == 0; fl_s = ((int32_t)t14 < 0);
    fl_r = t14;
    goto L_4ece58_0;
    L_4ece02_0: COVX(0x4ece02);
    /* 4ece02 movzx eax, byte ptr [0x19f173c] */
    eax = (uint32_t)g[(uint32_t)(0x19f173cu)];
    /* 4ece09 push esi */
    const uint32_t t15 = esi;
    esp -= 4; wr32(g + esp, t15);
    /* 4ece0a mov esi, dword ptr [ecx + 0x14] */
    esi = rd32(g + (uint32_t)(ecx + 0x14u));
    /* 4ece0d lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4ece10 add eax, eax */
    const uint32_t t16 = (uint32_t)(eax + eax);
    eax = t16;
    /* 4ece12 mov dword ptr [eax + eax + 0x19f1740], esi */
    wr32(g + (uint32_t)(eax + eax + 0x19f1740u), esi);
    /* 4ece19 mov esi, dword ptr [ecx + 0x18] */
    esi = rd32(g + (uint32_t)(ecx + 0x18u));
    /* 4ece1c add eax, eax */
    const uint32_t t17 = (uint32_t)(eax + eax);
    eax = t17;
    /* 4ece1e mov dword ptr [eax + 0x19f1744], esi */
    wr32(g + (uint32_t)(eax + 0x19f1744u), esi);
    /* 4ece24 mov esi, dword ptr [ecx + 0x1c] */
    esi = rd32(g + (uint32_t)(ecx + 0x1cu));
    /* 4ece27 mov dword ptr [eax + 0x19f1748], esi */
    wr32(g + (uint32_t)(eax + 0x19f1748u), esi);
    /* 4ece2d mov esi, dword ptr [ecx + 8] */
    esi = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4ece30 add ecx, 8 */
    const uint32_t t18 = (uint32_t)(ecx + 0x8u);
    ecx = t18;
    /* 4ece33 lea eax, [eax + 0x19eff38] */
    eax = (uint32_t)(eax + 0x19eff38u);
    /* 4ece39 mov dword ptr [eax], esi */
    wr32(g + (uint32_t)(eax), esi);
    /* 4ece3b mov esi, dword ptr [ecx + 4] */
    esi = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4ece3e mov dword ptr [eax + 4], esi */
    wr32(g + (uint32_t)(eax + 0x4u), esi);
    /* 4ece41 mov ecx, dword ptr [ecx + 8] */
    ecx = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4ece44 mov dword ptr [eax + 8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 4ece47 pop esi */
    const uint32_t t19 = rd32(g + esp);
    esp += 4;
    esi = t19;
    fl_z = t18 == 0; fl_s = ((int32_t)t18 < 0);
    fl_r = t18;
    goto L_4ece48_0;
    L_4eb9ca_0: COVX(0x4eb9ca);
    /* 4eb9ca mov ecx, dword ptr [0x1dd00d4] */
    ecx = rd32(g + (uint32_t)(0x1dd00d4u));
    /* 4eb9d0 fld1  */
    /* 4eb9d2 mov eax, dword ptr [ebp + 8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 4eb9d5 mov eax, dword ptr [eax + 0x34] */
    eax = rd32(g + (uint32_t)(eax + 0x34u));
    /* 4eb9d8 inc dword ptr [0x1dd94ac] */
    const uint32_t t20 = (uint32_t)(rd32(g + (uint32_t)(0x1dd94acu)) + 1u);
    wr32(g + (uint32_t)(0x1dd94acu), t20);
    /* 4eb9de mov dword ptr [eax + 0x14], ecx */
    wr32(g + (uint32_t)(eax + 0x14u), ecx);
    /* 4eb9e1 mov edx, dword ptr [0x1dd00d8] */
    edx = rd32(g + (uint32_t)(0x1dd00d8u));
    /* 4eb9e7 mov dword ptr [eax + 0x18], edx */
    wr32(g + (uint32_t)(eax + 0x18u), edx);
    /* 4eb9ea mov ecx, dword ptr [0x1dd00dc] */
    ecx = rd32(g + (uint32_t)(0x1dd00dcu));
    /* 4eb9f0 mov dword ptr [eax + 0x1c], ecx */
    wr32(g + (uint32_t)(eax + 0x1cu), ecx);
    /* 4eb9f3 mov edx, dword ptr [0x1dd00e0] */
    edx = rd32(g + (uint32_t)(0x1dd00e0u));
    /* 4eb9f9 mov dword ptr [eax + 8], edx */
    wr32(g + (uint32_t)(eax + 0x8u), edx);
    /* 4eb9fc mov ecx, dword ptr [0x1dd00e4] */
    ecx = rd32(g + (uint32_t)(0x1dd00e4u));
    /* 4eba02 mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    /* 4eba05 mov edx, dword ptr [0x1dd00e8] */
    edx = rd32(g + (uint32_t)(0x1dd00e8u));
    /* 4eba0b fst dword ptr [eax + 0x20] */
    stf(g + (uint32_t)(eax + 0x20u), (float)1.0);
    /* 4eba0e fst dword ptr [eax + 0x24] */
    stf(g + (uint32_t)(eax + 0x24u), (float)1.0);
    /* 4eba11 xor esi, esi */
    esi = 0u;
    /* 4eba13 fstp dword ptr [eax + 0x28] */
    stf(g + (uint32_t)(eax + 0x28u), (float)1.0);
    /* 4eba16 mov dword ptr [0x1a5a784], eax */
    wr32(g + (uint32_t)(0x1a5a784u), eax);
    /* 4eba1b mov dword ptr [eax + 0x10], edx */
    wr32(g + (uint32_t)(eax + 0x10u), edx);
    /* 4eba1e mov dword ptr [0x1dd92a0], 0 */
    wr32(g + (uint32_t)(0x1dd92a0u), 0x0u);
    /* 4eba28 call 0x4eb550 */
    esp -= 4; wr32(g + esp, 0x4eba2du);
    goto L_4eb550_0;
    L_4eb90e_0: COVX(0x4eb90e);
    /* 4eb90e mov eax, edi */
    eax = edi;
    /* 4eb910 call 0x4eca50 */
    esp -= 4; wr32(g + esp, 0x4eb915u);
    goto L_4eca50_0;
    L_4ece9c_0: COVX(0x4ece9c);
    /* 4ece9c ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ece58_0: COVX(0x4ece58);
    /* 4ece58 movzx eax, byte ptr [0x19f173d] */
    eax = (uint32_t)g[(uint32_t)(0x19f173du)];
    /* 4ece5f mov edx, dword ptr [ecx + 0x14] */
    edx = rd32(g + (uint32_t)(ecx + 0x14u));
    /* 4ece62 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4ece65 add eax, eax */
    const uint32_t t21 = (uint32_t)(eax + eax);
    eax = t21;
    /* 4ece67 mov dword ptr [eax + eax + 0x19f2340], edx */
    wr32(g + (uint32_t)(eax + eax + 0x19f2340u), edx);
    /* 4ece6e mov edx, dword ptr [ecx + 0x18] */
    edx = rd32(g + (uint32_t)(ecx + 0x18u));
    /* 4ece71 add eax, eax */
    const uint32_t t22 = (uint32_t)(eax + eax);
    eax = t22;
    /* 4ece73 mov dword ptr [eax + 0x19f2344], edx */
    wr32(g + (uint32_t)(eax + 0x19f2344u), edx);
    /* 4ece79 mov edx, dword ptr [ecx + 0x1c] */
    edx = rd32(g + (uint32_t)(ecx + 0x1cu));
    /* 4ece7c mov dword ptr [eax + 0x19f2348], edx */
    wr32(g + (uint32_t)(eax + 0x19f2348u), edx);
    /* 4ece82 mov edx, dword ptr [ecx + 8] */
    edx = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4ece85 add ecx, 8 */
    const uint32_t t23 = (uint32_t)(ecx + 0x8u);
    ecx = t23;
    /* 4ece88 lea eax, [eax + 0x19f0b38] */
    eax = (uint32_t)(eax + 0x19f0b38u);
    /* 4ece8e mov dword ptr [eax], edx */
    wr32(g + (uint32_t)(eax), edx);
    /* 4ece90 mov edx, dword ptr [ecx + 4] */
    edx = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4ece93 mov dword ptr [eax + 4], edx */
    wr32(g + (uint32_t)(eax + 0x4u), edx);
    /* 4ece96 mov ecx, dword ptr [ecx + 8] */
    ecx = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4ece99 mov dword ptr [eax + 8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    fl_z = t23 == 0; fl_s = ((int32_t)t23 < 0);
    fl_r = t23;
    goto L_4ece9c_0;
    L_4eb550_0: COVX(0x4eb550);
    /* 4eb550 sub esp, 8 */
    const uint32_t t24 = (uint32_t)(esp - 0x8u);
    const uint32_t t25 = esp;
    esp = t24;
    /* 4eb553 push ebx */
    const uint32_t t26 = ebx;
    esp -= 4; wr32(g + esp, t26);
    /* 4eb554 mov eax, esi */
    eax = esi;
    /* 4eb556 call 0x4ee360 */
    esp -= 4; wr32(g + esp, 0x4eb55bu);
    goto L_4ee360_0;
    L_4eca50_0: COVX(0x4eca50);
    /* 4eca50 sub esp, 0xc */
    const uint32_t t27 = (uint32_t)(esp - 0xcu);
    const uint32_t t28 = esp;
    esp = t27;
    /* 4eca53 push esi */
    const uint32_t t29 = esi;
    esp -= 4; wr32(g + esp, t29);
    /* 4eca54 push edi */
    const uint32_t t30 = edi;
    esp -= 4; wr32(g + esp, t30);
    /* 4eca55 mov edi, eax */
    edi = eax;
    /* 4eca57 mov esi, dword ptr [edi*4 + 0x1dea6c0] */
    esi = rd32(g + (uint32_t)(4*edi + 0x1dea6c0u));
    /* 4eca5e test esi, esi */
    const uint32_t t31 = (esi & esi);
    /* 4eca60 je 0x4ecb0e */
    if (t31 == 0) {
    fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
    goto L_4ecb0e_0;
    }
    fl_z = t31 == 0; fl_s = ((int32_t)t31 < 0);
    fl_r = t31;
    goto L_4eca66_0;
    L_4eb915_0: COVX(0x4eb915);
    /* 4eb915 call 0x4eb650 */
    esp -= 4; wr32(g + esp, 0x4eb91au);
    goto L_4eb650_0;
    L_4ee360_0: COVX(0x4ee360);
    /* 4ee360 push ecx */
    const uint32_t t32 = ecx;
    esp -= 4; wr32(g + esp, t32);
    /* 4ee361 cmp byte ptr [0x174afe2], 0 */
    const uint32_t t33 = (uint32_t)g[(uint32_t)(0x174afe2u)];
    const uint32_t t34 = 0x0u;
    /* 4ee368 jne 0x4ee375 */
    if ((uint8_t)t33 != (uint8_t)t34) {
    fl_z = (uint8_t)t33 == (uint8_t)t34; fl_s = ((int8_t)(uint8_t)(t33 - t34) < 0);
    goto L_4ee375_0;
    }
    fl_z = (uint8_t)t33 == (uint8_t)t34; fl_s = ((int8_t)(uint8_t)(t33 - t34) < 0);
    fl_a = t33; fl_b = t34;
    goto L_4ee36a_0;
    L_4eb55b_0: COVX(0x4eb55b);
    /* 4eb55b mov ecx, esi */
    ecx = esi;
    /* 4eb55d imul ecx, ecx, 0x24d8 */
    const uint32_t t35 = (uint32_t)(ecx * 0x24d8u);
    ecx = t35;
    /* 4eb563 lea ebx, [ecx + 0x1dd00ac] */
    ebx = (uint32_t)(ecx + 0x1dd00acu);
    /* 4eb569 fld dword ptr [ecx + 0x1dd0094] */
    const double t36 = (double)ldf(g + (uint32_t)(ecx + 0x1dd0094u));
    /* 4eb56f fadd dword ptr [ecx + 0x1dd00d4] */
    const double t37 = R(t36 + (double)ldf(g + (uint32_t)(ecx + 0x1dd00d4u)));
    /* 4eb575 fstp dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t37);
    /* 4eb577 fld dword ptr [ecx + 0x1dd0098] */
    const double t38 = (double)ldf(g + (uint32_t)(ecx + 0x1dd0098u));
    /* 4eb57d fadd dword ptr [ecx + 0x1dd00d8] */
    const double t39 = R(t38 + (double)ldf(g + (uint32_t)(ecx + 0x1dd00d8u)));
    /* 4eb583 fstp dword ptr [ecx + 0x1dd00b0] */
    stf(g + (uint32_t)(ecx + 0x1dd00b0u), (float)t39);
    /* 4eb589 fld dword ptr [ecx + 0x1dd009c] */
    const double t40 = (double)ldf(g + (uint32_t)(ecx + 0x1dd009cu));
    /* 4eb58f fadd dword ptr [ecx + 0x1dd00dc] */
    const double t41 = R(t40 + (double)ldf(g + (uint32_t)(ecx + 0x1dd00dcu)));
    /* 4eb595 fstp dword ptr [ecx + 0x1dd00b4] */
    stf(g + (uint32_t)(ecx + 0x1dd00b4u), (float)t41);
    /* 4eb59b fld dword ptr [ecx + 0x1dd00ec] */
    const double t42 = (double)ldf(g + (uint32_t)(ecx + 0x1dd00ecu));
    /* 4eb5a1 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t42);
    /* 4eb5a5 fld dword ptr [esp + 8] */
    const double t43 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eb5a9 fst dword ptr [ecx + 0x1dd00b8] */
    stf(g + (uint32_t)(ecx + 0x1dd00b8u), (float)t43);
    /* 4eb5af fld dword ptr [ecx + 0x1dd00f0] */
    const double t44 = (double)ldf(g + (uint32_t)(ecx + 0x1dd00f0u));
    /* 4eb5b5 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t44);
    /* 4eb5b9 fld dword ptr [esp + 8] */
    const double t45 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eb5bd fst dword ptr [ecx + 0x1dd00bc] */
    stf(g + (uint32_t)(ecx + 0x1dd00bcu), (float)t45);
    /* 4eb5c3 fld dword ptr [ecx + 0x1dd00f4] */
    const double t46 = (double)ldf(g + (uint32_t)(ecx + 0x1dd00f4u));
    /* 4eb5c9 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t46);
    /* 4eb5cd fld dword ptr [esp + 8] */
    const double t47 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eb5d1 fst dword ptr [ecx + 0x1dd00c0] */
    stf(g + (uint32_t)(ecx + 0x1dd00c0u), (float)t47);
    /* 4eb5d7 fld dword ptr [0x8af004] */
    const double t48 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4eb5dd fld st(0) */
    /* 4eb5df fucomp st(4) */
    fccv = cmpcc(t48, t43);
    /* 4eb5e1 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eb5e3 fstp st(3) */
    /* 4eb5e5 test ah, 0x44 */
    /* 4eb5e8 jp 0x4eb60e */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t47; const double n1_ = t45; const double n2_ = t48; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_4eb60e_0;
    }
    { const double n0_ = t47; const double n1_ = t45; const double n2_ = t48; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_4eb5ea_0;
    L_4ecb0e_0: COVX(0x4ecb0e);
    /* 4ecb0e pop edi */
    const uint32_t t49 = rd32(g + esp);
    esp += 4;
    edi = t49;
    /* 4ecb0f pop esi */
    const uint32_t t50 = rd32(g + esp);
    esp += 4;
    esi = t50;
    /* 4ecb10 add esp, 0xc */
    const uint32_t t51 = (uint32_t)(esp + 0xcu);
    esp = t51;
    /* 4ecb13 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eca66_0: COVX(0x4eca66);
    /* 4eca66 movsx eax, word ptr [0x1934b70] */
    eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1934b70u));
    /* 4eca6d add eax, -0x46 */
    const uint32_t t52 = (uint32_t)(eax + 0xffffffbau);
    eax = t52;
    /* 4eca70 cmp eax, 1 */
    const uint32_t t53 = eax;
    const uint32_t t54 = 0x1u;
    /* 4eca73 jbe 0x4ecb0e */
    if (t53 <= t54) {
    fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
    goto L_4ecb0e_0;
    }
    fl_z = (uint32_t)t53 == (uint32_t)t54; fl_s = ((int32_t)(uint32_t)(t53 - t54) < 0);
    fl_a = t53; fl_b = t54;
    goto L_4eca79_0;
    L_4eb650_0: COVX(0x4eb650);
    /* 4eb650 mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4eb655 imul eax, eax, 0x24d8 */
    const uint32_t t55 = (uint32_t)(eax * 0x24d8u);
    eax = t55;
    /* 4eb65b add eax, 0x1dd00d4 */
    const uint32_t t56 = (uint32_t)(eax + 0x1dd00d4u);
    eax = t56;
    /* 4eb660 mov ecx, dword ptr [eax] */
    ecx = rd32(g + (uint32_t)(eax));
    /* 4eb662 mov edx, dword ptr [eax + 4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4eb665 fld dword ptr [eax + 0x3c] */
    const double t57 = (double)ldf(g + (uint32_t)(eax + 0x3cu));
    /* 4eb668 mov dword ptr [0x1dcff0c], ecx */
    wr32(g + (uint32_t)(0x1dcff0cu), ecx);
    /* 4eb66e mov ecx, dword ptr [eax + 8] */
    ecx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4eb671 fstp dword ptr [0x1dcff3c] */
    stf(g + (uint32_t)(0x1dcff3cu), (float)t57);
    /* 4eb677 mov dword ptr [0x1dcff10], edx */
    wr32(g + (uint32_t)(0x1dcff10u), edx);
    /* 4eb67d mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 4eb680 mov dword ptr [0x1dcff14], ecx */
    wr32(g + (uint32_t)(0x1dcff14u), ecx);
    /* 4eb686 mov ecx, dword ptr [eax + 0x10] */
    ecx = rd32(g + (uint32_t)(eax + 0x10u));
    /* 4eb689 mov dword ptr [0x1dcff18], edx */
    wr32(g + (uint32_t)(0x1dcff18u), edx);
    /* 4eb68f mov edx, dword ptr [eax + 0x14] */
    edx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 4eb692 mov dword ptr [0x1dcff1c], ecx */
    wr32(g + (uint32_t)(0x1dcff1cu), ecx);
    /* 4eb698 mov ecx, dword ptr [eax + 0x18] */
    ecx = rd32(g + (uint32_t)(eax + 0x18u));
    /* 4eb69b mov dword ptr [0x1dcff20], edx */
    wr32(g + (uint32_t)(0x1dcff20u), edx);
    /* 4eb6a1 mov edx, dword ptr [eax + 0x1c] */
    edx = rd32(g + (uint32_t)(eax + 0x1cu));
    /* 4eb6a4 mov dword ptr [0x1dcff24], ecx */
    wr32(g + (uint32_t)(0x1dcff24u), ecx);
    /* 4eb6aa mov ecx, dword ptr [eax + 0x20] */
    ecx = rd32(g + (uint32_t)(eax + 0x20u));
    /* 4eb6ad mov dword ptr [0x1dcff28], edx */
    wr32(g + (uint32_t)(0x1dcff28u), edx);
    /* 4eb6b3 mov edx, dword ptr [eax + 0x24] */
    edx = rd32(g + (uint32_t)(eax + 0x24u));
    /* 4eb6b6 mov dword ptr [0x1dcff2c], ecx */
    wr32(g + (uint32_t)(0x1dcff2cu), ecx);
    /* 4eb6bc mov ecx, dword ptr [eax + 0x28] */
    ecx = rd32(g + (uint32_t)(eax + 0x28u));
    /* 4eb6bf mov dword ptr [0x1dcff30], edx */
    wr32(g + (uint32_t)(0x1dcff30u), edx);
    /* 4eb6c5 mov edx, dword ptr [eax + 0x2c] */
    edx = rd32(g + (uint32_t)(eax + 0x2cu));
    /* 4eb6c8 mov dword ptr [0x1dcff34], ecx */
    wr32(g + (uint32_t)(0x1dcff34u), ecx);
    /* 4eb6ce mov dword ptr [0x1dcff38], edx */
    wr32(g + (uint32_t)(0x1dcff38u), edx);
    /* 4eb6d4 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eb91a_0: COVX(0x4eb91a);
    /* 4eb91a cmp edi, 2 */
    const uint32_t t58 = edi;
    const uint32_t t59 = 0x2u;
    /* 4eb91d jge 0x4eb929 */
    if ((int32_t)t58 >= (int32_t)t59) {
    fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
    fl_a = t58; fl_b = t59;
    goto L_4eb929_0;
    }
    fl_z = (uint32_t)t58 == (uint32_t)t59; fl_s = ((int32_t)(uint32_t)(t58 - t59) < 0);
    fl_a = t58; fl_b = t59;
    goto L_4eb91f_0;
    L_4ee375_0: COVX(0x4ee375);
    /* 4ee375 mov eax, 0x173a128 */
    eax = 0x173a128u;
    /* 4ee37a call 0x458bb0 */
    esp -= 4; wr32(g + esp, 0x4ee37fu);
    goto L_458bb0_0;
    L_4ee36a_0: COVX(0x4ee36a);
    /* 4ee36a mov ecx, dword ptr [0x1dd946c] */
    ecx = rd32(g + (uint32_t)(0x1dd946cu));
    /* 4ee370 cmp ecx, 1 */
    const uint32_t t60 = ecx;
    const uint32_t t61 = 0x1u;
    /* 4ee373 jne 0x4ee388 */
    if (t60 != t61) {
    fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
    fl_a = t60; fl_b = t61;
    goto L_4ee388_0;
    }
    fl_z = (uint32_t)t60 == (uint32_t)t61; fl_s = ((int32_t)(uint32_t)(t60 - t61) < 0);
    goto L_4ee375_0;
    L_4eb60e_0: COVX(0x4eb60e);
    /* 4eb60e fstp st(2) */
    /* 4eb610 fstp st(0) */
    /* 4eb612 jmp 0x4eb616 */
    goto L_4eb616_0;
    L_4eb5ea_0: COVX(0x4eb5ea);
    /* 4eb5ea fld st(2) */
    /* 4eb5ec fucomp st(2) */
    fccv = cmpcc(x[2], x[1]);
    /* 4eb5ee fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eb5f0 fstp st(1) */
    /* 4eb5f2 test ah, 0x44 */
    /* 4eb5f5 jp 0x4eb614 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    { const double n1_ = x[2]; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_4eb614_0;
    }
    { const double n1_ = x[2]; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_4eb5f7_0;
    L_4eca79_0: COVX(0x4eca79);
    /* 4eca79 mov cl, byte ptr [edi + 0x1945910] */
    ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(edi + 0x1945910u)]) & 0xFFu) << 0);
    /* 4eca7f dec cl */
    const uint32_t t62 = (uint32_t)(((ecx >> 0) & 0xFFu) - 1u);
    ecx = (ecx & ~(0xFFu << 0)) | (((t62) & 0xFFu) << 0);
    /* 4eca81 movzx ecx, cl */
    ecx = ((ecx >> 0) & 0xFFu);
    /* 4eca84 mov eax, edi */
    eax = edi;
    /* 4eca86 shl eax, 8 */
    const uint32_t t63 = (uint32_t)(eax << 8);
    eax = t63;
    /* 4eca89 add eax, ecx */
    const uint32_t t64 = (uint32_t)(eax + ecx);
    eax = t64;
    /* 4eca8b lea edx, [eax + eax*2] */
    edx = (uint32_t)(eax + 2*eax);
    /* 4eca8e mov eax, dword ptr [0x1a5a234] */
    eax = rd32(g + (uint32_t)(0x1a5a234u));
    /* 4eca93 mov ecx, dword ptr [eax + edx*4] */
    ecx = rd32(g + (uint32_t)(eax + 4*edx));
    /* 4eca96 lea eax, [eax + edx*4] */
    eax = (uint32_t)(eax + 4*edx);
    /* 4eca99 mov edx, dword ptr [eax + 4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4eca9c mov eax, dword ptr [eax + 8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4eca9f mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4ecaa3 mov dword ptr [esp + 0xc], edx */
    wr32(g + (uint32_t)(esp + 0xcu), edx);
    /* 4ecaa7 fld dword ptr [esp + 8] */
    const double t65 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4ecaab mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 4ecaaf fsub dword ptr [esi + 0x14] */
    const double t66 = R(t65 - (double)ldf(g + (uint32_t)(esi + 0x14u)));
    /* 4ecab2 lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 4ecab6 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t66);
    /* 4ecaba fld dword ptr [esp + 0xc] */
    const double t67 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ecabe fsub dword ptr [esi + 0x18] */
    const double t68 = R(t67 - (double)ldf(g + (uint32_t)(esi + 0x18u)));
    /* 4ecac1 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t68);
    /* 4ecac5 fld dword ptr [esp + 0x10] */
    const double t69 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ecac9 fsub dword ptr [esi + 0x1c] */
    const double t70 = R(t69 - (double)ldf(g + (uint32_t)(esi + 0x1cu)));
    /* 4ecacc fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t70);
    /* 4ecad0 call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4ecad5u);
    goto L_77fc30_0;
    L_4eb929_0: COVX(0x4eb929);
    /* 4eb929 call 0x4ee490 */
    esp -= 4; wr32(g + esp, 0x4eb92eu);
    goto L_4ee490_0;
    L_4eb91f_0: COVX(0x4eb91f);
    /* 4eb91f call 0x4f0680 */
    esp -= 4; wr32(g + esp, 0x4eb924u);
    goto L_4f0680_0;
    L_458bb0_0: COVX(0x458bb0);
    /* 458bb0 fld dword ptr [eax + 8] */
    const double t71 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 458bb3 fsub dword ptr [eax] */
    const double t72 = R(t71 - (double)ldf(g + (uint32_t)(eax)));
    /* 458bb5 fstp dword ptr [0x1945830] */
    stf(g + (uint32_t)(0x1945830u), (float)t72);
    /* 458bbb fld dword ptr [eax + 0xc] */
    const double t73 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 458bbe fsub dword ptr [eax + 4] */
    const double t74 = R(t73 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 458bc1 fstp dword ptr [0x1945834] */
    stf(g + (uint32_t)(0x1945834u), (float)t74);
    /* 458bc7 fld dword ptr [eax + 0x10] */
    const double t75 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 458bca fstp dword ptr [0x1945838] */
    stf(g + (uint32_t)(0x1945838u), (float)t75);
    /* 458bd0 fld dword ptr [eax + 0x14] */
    const double t76 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 458bd3 fstp dword ptr [0x194583c] */
    stf(g + (uint32_t)(0x194583cu), (float)t76);
    /* 458bd9 fld dword ptr [eax + 0x18] */
    const double t77 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 458bdc fstp dword ptr [0x1945840] */
    stf(g + (uint32_t)(0x1945840u), (float)t77);
    /* 458be2 fld dword ptr [eax + 0x1c] */
    const double t78 = (double)ldf(g + (uint32_t)(eax + 0x1cu));
    /* 458be5 fstp dword ptr [0x1945844] */
    stf(g + (uint32_t)(0x1945844u), (float)t78);
    /* 458beb fld dword ptr [eax] */
    const double t79 = (double)ldf(g + (uint32_t)(eax));
    /* 458bed fld qword ptr [0x905770] */
    const double t80 = ldd(g + (uint32_t)(0x905770u));
    /* 458bf3 fmul st(1), st(0) */
    const double t81 = R(t79 * t80);
    /* 458bf5 fxch st(1) */
    /* 458bf7 fstp dword ptr [0x1945848] */
    stf(g + (uint32_t)(0x1945848u), (float)t81);
    /* 458bfd fld dword ptr [eax + 4] */
    const double t82 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 458c00 fmul st(1) */
    const double t83 = R(t82 * t80);
    /* 458c02 fstp dword ptr [0x194584c] */
    stf(g + (uint32_t)(0x194584cu), (float)t83);
    /* 458c08 fld dword ptr [eax + 8] */
    const double t84 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 458c0b fld1  */
    /* 458c0d fsub st(1), st(0) */
    const double t85 = R(t84 - 1.0);
    /* 458c0f fxch st(1) */
    /* 458c11 fmul st(2) */
    const double t86 = R(t85 * t80);
    /* 458c13 fstp dword ptr [0x1945850] */
    stf(g + (uint32_t)(0x1945850u), (float)t86);
    /* 458c19 fsubr dword ptr [eax + 0xc] */
    const double t87 = R((double)ldf(g + (uint32_t)(eax + 0xcu)) - 1.0);
    /* 458c1c fmulp st(1) */
    const double t88 = R(t80 * t87);
    /* 458c1e fstp dword ptr [0x1945854] */
    stf(g + (uint32_t)(0x1945854u), (float)t88);
    /* 458c24 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee37f_0: COVX(0x4ee37f);
    /* 4ee37f xor eax, eax */
    eax = 0u;
    /* 4ee381 call 0x458c30 */
    esp -= 4; wr32(g + esp, 0x4ee386u);
    goto L_458c30_0;
    L_4ee388_0: COVX(0x4ee388);
    /* 4ee388 cmp ecx, 4 */
    const uint32_t t89 = ecx;
    const uint32_t t90 = 0x4u;
    /* 4ee38b jne 0x4ee394 */
    if (t89 != t90) {
    fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
    fl_a = t89; fl_b = t90;
    goto L_4ee394_0;
    }
    fl_z = (uint32_t)t89 == (uint32_t)t90; fl_s = ((int32_t)(uint32_t)(t89 - t90) < 0);
    fl_a = t89; fl_b = t90;
    goto L_4ee38d_0;
    L_4eb616_0: COVX(0x4eb616);
    /* 4eb616 fstp st(0) */
    goto L_4eb618_0;
    L_4eb614_0: COVX(0x4eb614);
    /* 4eb614 fstp st(1) */
    goto L_4eb616_0;
    L_4eb5f7_0: COVX(0x4eb5f7);
    /* 4eb5f7 fucompp  */
    fccv = cmpcc(x[0], x[1]);
    /* 4eb5f9 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eb5fb test ah, 0x44 */
    /* 4eb5fe jp 0x4eb618 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    goto L_4eb618_0;
    }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_4eb600_0;
    L_77fc30_0: COVX(0x77fc30);
    /* 77fc30 push ebp */
    const uint32_t t91 = ebp;
    esp -= 4; wr32(g + esp, t91);
    /* 77fc31 mov ebp, esp */
    ebp = esp;
    /* 77fc33 and esp, 0xfffffff8 */
    const uint32_t t92 = (uint32_t)(esp & 0xfffffff8u);
    esp = t92;
    /* 77fc36 sub esp, 0x10 */
    const uint32_t t93 = (uint32_t)(esp - 0x10u);
    const uint32_t t94 = esp;
    esp = t93;
    /* 77fc39 fld dword ptr [eax] */
    const double t95 = (double)ldf(g + (uint32_t)(eax));
    /* 77fc3b fmul st(0), st(0) */
    const double t96 = R(t95 * t95);
    /* 77fc3d fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t96);
    /* 77fc41 fld dword ptr [eax + 4] */
    const double t97 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 77fc44 fmul st(0), st(0) */
    const double t98 = R(t97 * t97);
    /* 77fc46 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t98);
    /* 77fc4a fld dword ptr [eax + 8] */
    const double t99 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 77fc4d fmul st(0), st(0) */
    const double t100 = R(t99 * t99);
    /* 77fc4f fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t100);
    /* 77fc53 fld dword ptr [esp + 4] */
    const double t101 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 77fc57 fadd dword ptr [esp + 8] */
    const double t102 = R(t101 + (double)ldf(g + (uint32_t)(esp + 0x8u)));
    /* 77fc5b fadd dword ptr [esp + 0xc] */
    const double t103 = R(t102 + (double)ldf(g + (uint32_t)(esp + 0xcu)));
    /* 77fc5f fldz  */
    /* 77fc61 fcom st(1) */
    fccv = cmpcc(0.0, t103);
    /* 77fc63 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77fc65 test ah, 5 */
    /* 77fc68 jp 0x77fc7d */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = 0.0; const double n1_ = t103; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_77fc7d_0;
    }
    { const double n0_ = 0.0; const double n1_ = t103; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_77fc6a_0;
    L_4ecad5_0: COVX(0x4ecad5);
    /* 4ecad5 fcomp qword ptr [0x905030] */
    fccv = cmpcc(x[0], ldd(g + (uint32_t)(0x905030u)));
    /* 4ecadb fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ecadd test ah, 5 */
    /* 4ecae0 jp 0x4ecafe */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ecafe_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ecae2_0;
    L_4ee490_0: COVX(0x4ee490);
    /* 4ee490 push ecx */
    const uint32_t t104 = ecx;
    esp -= 4; wr32(g + esp, t104);
    /* 4ee491 push ebx */
    const uint32_t t105 = ebx;
    esp -= 4; wr32(g + esp, t105);
    /* 4ee492 mov ebx, dword ptr [0x1dd92a0] */
    ebx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ee498 push esi */
    const uint32_t t106 = esi;
    esp -= 4; wr32(g + esp, t106);
    /* 4ee499 mov esi, ebx */
    esi = ebx;
    /* 4ee49b imul esi, esi, 0x24d8 */
    const uint32_t t107 = (uint32_t)(esi * 0x24d8u);
    esi = t107;
    /* 4ee4a1 mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee4a7 imul eax, eax, 0x114 */
    const uint32_t t108 = (uint32_t)(eax * 0x114u);
    eax = t108;
    /* 4ee4ad mov eax, dword ptr [eax + esi + 0x1dd0198] */
    eax = rd32(g + (uint32_t)(eax + esi + 0x1dd0198u));
    /* 4ee4b4 add eax, -3 */
    const uint32_t t109 = (uint32_t)(eax + 0xfffffffdu);
    eax = t109;
    /* 4ee4b7 push edi */
    const uint32_t t110 = edi;
    esp -= 4; wr32(g + esp, t110);
    /* 4ee4b8 cmp eax, 0xa */
    const uint32_t t111 = eax;
    const uint32_t t112 = 0xau;
    /* 4ee4bb ja 0x4ee51c */
    if (t111 > t112) {
    fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
    goto L_4ee51c_0;
    }
    fl_z = (uint32_t)t111 == (uint32_t)t112; fl_s = ((int32_t)(uint32_t)(t111 - t112) < 0);
    fl_a = t111; fl_b = t112;
    goto L_4ee4bd_0;
    L_4eb92e_0: COVX(0x4eb92e);
    /* 4eb92e call 0x4ec520 */
    esp -= 4; wr32(g + esp, 0x4eb933u);
    goto L_4ec520_0;
    L_4f0680_0: COVX(0x4f0680);
    /* 4f0680 sub esp, 0x14 */
    const uint32_t t113 = (uint32_t)(esp - 0x14u);
    const uint32_t t114 = esp;
    esp = t113;
    /* 4f0683 push ebx */
    const uint32_t t115 = ebx;
    esp -= 4; wr32(g + esp, t115);
    /* 4f0684 mov ebx, edi */
    ebx = edi;
    /* 4f0686 push esi */
    const uint32_t t116 = esi;
    esp -= 4; wr32(g + esp, t116);
    /* 4f0687 imul ebx, ebx, 0x24d8 */
    const uint32_t t117 = (uint32_t)(ebx * 0x24d8u);
    ebx = t117;
    /* 4f068d lea ecx, [ecx] */
    ecx = (uint32_t)(ecx);
    fl_z = t117 == 0; fl_s = ((int32_t)t117 < 0);
    goto L_4f0690_0;
    L_4eb924_0: COVX(0x4eb924);
    /* 4eb924 call 0x4f0730 */
    esp -= 4; wr32(g + esp, 0x4eb929u);
    goto L_4f0730_0;
    L_458c30_0: COVX(0x458c30);
    /* 458c30 push ebp */
    const uint32_t t118 = ebp;
    esp -= 4; wr32(g + esp, t118);
    /* 458c31 mov ebp, esp */
    ebp = esp;
    /* 458c33 and esp, 0xfffffff8 */
    const uint32_t t119 = (uint32_t)(esp & 0xfffffff8u);
    esp = t119;
    /* 458c36 fld dword ptr [0x8af004] */
    const double t120 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 458c3c sub esp, 0x38 */
    const uint32_t t121 = (uint32_t)(esp - 0x38u);
    const uint32_t t122 = esp;
    esp = t121;
    /* 458c3f sub eax, 0 */
    const uint32_t t123 = (uint32_t)(eax - 0x0u);
    const uint32_t t124 = eax;
    eax = t123;
    /* 458c42 je 0x458d8c */
    if (t123 == 0) {
    { const double n0_ = t120; x[0] = n0_; }
    fl_z = t123 == 0; fl_s = ((int32_t)t123 < 0);
    fl_a = t124; fl_b = 0x0u; fl_r = t123;
    goto L_458d8c_0;
    }
    { const double n0_ = t120; x[0] = n0_; }
    fl_z = t123 == 0; fl_s = ((int32_t)t123 < 0);
    fl_a = t124; fl_b = 0x0u; fl_r = t123;
    goto L_458c48_0;
    L_4ee386_0: COVX(0x4ee386);
    /* 4ee386 pop ecx */
    const uint32_t t125 = rd32(g + esp);
    esp += 4;
    ecx = t125;
    /* 4ee387 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee394_0: COVX(0x4ee394);
    /* 4ee394 movsx ecx, byte ptr [0x174afea] */
    ecx = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x174afeau)];
    /* 4ee39b lea eax, [eax + ecx*2] */
    eax = (uint32_t)(eax + 2*ecx);
    /* 4ee39e lea eax, [eax + eax*8] */
    eax = (uint32_t)(eax + 8*eax);
    /* 4ee3a1 lea eax, [eax*4 + 0x1522218] */
    eax = (uint32_t)(4*eax + 0x1522218u);
    /* 4ee3a8 call 0x458bb0 */
    esp -= 4; wr32(g + esp, 0x4ee3adu);
    goto L_458bb0_0;
    L_4ee38d_0: COVX(0x4ee38d);
    /* 4ee38d call 0x4ee240 */
    esp -= 4; wr32(g + esp, 0x4ee392u);
    goto L_4ee240_0;
    L_4eb618_0: COVX(0x4eb618);
    /* 4eb618 mov eax, dword ptr [ecx + 0x1dd00e8] */
    eax = rd32(g + (uint32_t)(ecx + 0x1dd00e8u));
    /* 4eb61e mov edx, dword ptr [ecx + 0x1dcff40] */
    edx = rd32(g + (uint32_t)(ecx + 0x1dcff40u));
    /* 4eb624 mov dword ptr [ecx + 0x1dd00c4], eax */
    wr32(g + (uint32_t)(ecx + 0x1dd00c4u), eax);
    /* 4eb62a mov dword ptr [ecx + 0x1dd00c8], edx */
    wr32(g + (uint32_t)(ecx + 0x1dd00c8u), edx);
    /* 4eb630 call 0x77e0c0 */
    esp -= 4; wr32(g + esp, 0x4eb635u);
    goto L_77e0c0_0;
    L_4eb600_0: COVX(0x4eb600);
    /* 4eb600 fld dword ptr [0x109e000] */
    const double t126 = (double)ldf(g + (uint32_t)(0x109e000u));
    /* 4eb606 fstp dword ptr [ecx + 0x1dd00b8] */
    stf(g + (uint32_t)(ecx + 0x1dd00b8u), (float)t126);
    /* 4eb60c jmp 0x4eb618 */
    goto L_4eb618_0;
    L_77fc7d_0: COVX(0x77fc7d);
    /* 77fc7d fstp st(1) */
    /* 77fc7f call 0x8290a0 */
    CALL(sub_8290a0, 0x8290a0u, 0x77fc84u, 1, 1);
    /* 77fc84 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 77fc88 fld dword ptr [esp + 0xc] */
    const double t127 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 77fc8c mov esp, ebp */
    esp = ebp;
    /* 77fc8e pop ebp */
    const uint32_t t128 = rd32(g + esp);
    esp += 4;
    ebp = t128;
    /* 77fc8f ret  */
    { const double n0_ = t127; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_77fc6a_0: COVX(0x77fc6a);
    /* 77fc6a fstp st(0) */
    /* 77fc6c call 0x8290a0 */
    { const double n0_ = x[1]; x[0] = n0_; }
    CALL(sub_8290a0, 0x8290a0u, 0x77fc71u, 1, 1);
    /* 77fc71 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 77fc75 fld dword ptr [esp + 0xc] */
    const double t129 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 77fc79 mov esp, ebp */
    esp = ebp;
    /* 77fc7b pop ebp */
    const uint32_t t130 = rd32(g + esp);
    esp += 4;
    ebp = t130;
    /* 77fc7c ret  */
    { const double n0_ = t129; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ecafe_0: COVX(0x4ecafe);
    /* 4ecafe imul edi, edi, 0x24d8 */
    const uint32_t t131 = (uint32_t)(edi * 0x24d8u);
    edi = t131;
    /* 4ecb04 mov dword ptr [edi + 0x1dcff50], 0 */
    wr32(g + (uint32_t)(edi + 0x1dcff50u), 0x0u);
    fl_z = t131 == 0; fl_s = ((int32_t)t131 < 0);
    goto L_4ecb0e_0;
    L_4ecae2_0: COVX(0x4ecae2);
    /* 4ecae2 test byte ptr [esi + 4], 1 */
    const uint32_t t132 = ((uint32_t)g[(uint32_t)(esi + 0x4u)] & 0x1u);
    /* 4ecae6 je 0x4ecafe */
    if (t132 == 0) {
    fl_z = t132 == 0; fl_s = ((int8_t)t132 < 0);
    goto L_4ecafe_0;
    }
    fl_z = t132 == 0; fl_s = ((int8_t)t132 < 0);
    fl_r = t132;
    goto L_4ecae8_0;
    L_4ee51c_0: COVX(0x4ee51c);
    /* 4ee51c mov ecx, dword ptr [esi + 0x1dd0194] */
    ecx = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee522 imul ecx, ecx, 0x114 */
    const uint32_t t133 = (uint32_t)(ecx * 0x114u);
    ecx = t133;
    /* 4ee528 mov eax, dword ptr [ecx + esi + 0x1dd01a4] */
    eax = rd32(g + (uint32_t)(ecx + esi + 0x1dd01a4u));
    /* 4ee52f lea edi, [ecx + esi + 0x1dd0198] */
    edi = (uint32_t)(ecx + esi + 0x1dd0198u);
    /* 4ee536 test eax, eax */
    const uint32_t t134 = (eax & eax);
    /* 4ee538 je 0x4ee5db */
    if (t134 == 0) {
    fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
    goto L_4ee5db_0;
    }
    fl_z = t134 == 0; fl_s = ((int32_t)t134 < 0);
    fl_r = t134;
    goto L_4ee53e_0;
    L_4ee4bd_0: COVX(0x4ee4bd);
    /* 4ee4bd movzx ecx, byte ptr [eax + 0x4ee5f0] */
    ecx = (uint32_t)g[(uint32_t)(eax + 0x4ee5f0u)];
    /* 4ee4c4 jmp dword ptr [ecx*4 + 0x4ee5e8] */
    switch (ecx) {
    case 0u:
    goto L_4ee4cb_0;
    case 1u:
    goto L_4ee51c_0;
    default: __builtin_unreachable();
    }
    L_4ec520_0: COVX(0x4ec520);
    /* 4ec520 push ebp */
    const uint32_t t135 = ebp;
    esp -= 4; wr32(g + esp, t135);
    /* 4ec521 mov ebp, esp */
    ebp = esp;
    /* 4ec523 and esp, 0xfffffff8 */
    const uint32_t t136 = (uint32_t)(esp & 0xfffffff8u);
    esp = t136;
    /* 4ec526 mov eax, dword ptr [0x1dcff00] */
    eax = rd32(g + (uint32_t)(0x1dcff00u));
    /* 4ec52b push esi */
    const uint32_t t137 = esi;
    esp -= 4; wr32(g + esp, t137);
    /* 4ec52c push edi */
    const uint32_t t138 = edi;
    esp -= 4; wr32(g + esp, t138);
    /* 4ec52d cmp eax, 4 */
    const uint32_t t139 = eax;
    const uint32_t t140 = 0x4u;
    /* 4ec530 ja 0x4ec74f */
    if (t139 > t140) {
    fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
    goto L_4ec74f_0;
    }
    fl_z = (uint32_t)t139 == (uint32_t)t140; fl_s = ((int32_t)(uint32_t)(t139 - t140) < 0);
    fl_a = t139; fl_b = t140;
    goto L_4ec536_0;
    L_4eb933_0: COVX(0x4eb933);
    /* 4eb933 cmp dword ptr [0x1dd94ac], 0 */
    const uint32_t t141 = rd32(g + (uint32_t)(0x1dd94acu));
    const uint32_t t142 = 0x0u;
    /* 4eb93a je 0x4eb997 */
    if (t141 == t142) {
    fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
    goto L_4eb997_0;
    }
    fl_z = (uint32_t)t141 == (uint32_t)t142; fl_s = ((int32_t)(uint32_t)(t141 - t142) < 0);
    fl_a = t141; fl_b = t142;
    goto L_4eb93c_0;
    L_4f0690_0: COVX(0x4f0690);
    /* 4f0690 mov esi, dword ptr [ebx + 0x1dd0194] */
    esi = rd32(g + (uint32_t)(ebx + 0x1dd0194u));
    /* 4f0696 test esi, esi */
    const uint32_t t143 = (esi & esi);
    /* 4f0698 je 0x4f072a */
    if (t143 == 0) {
    fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
    goto L_4f072a_0;
    }
    fl_z = t143 == 0; fl_s = ((int32_t)t143 < 0);
    fl_r = t143;
    goto L_4f069e_0;
    L_4f0730_0: COVX(0x4f0730);
    /* 4f0730 push ecx */
    const uint32_t t144 = ecx;
    esp -= 4; wr32(g + esp, t144);
    /* 4f0731 push ebx */
    const uint32_t t145 = ebx;
    esp -= 4; wr32(g + esp, t145);
    /* 4f0732 xor ebx, ebx */
    ebx = 0u;
    /* 4f0734 cmp dword ptr [0x1dd946c], ebx */
    const uint32_t t146 = rd32(g + (uint32_t)(0x1dd946cu));
    const uint32_t t147 = ebx;
    /* 4f073a push esi */
    const uint32_t t148 = esi;
    esp -= 4; wr32(g + esp, t148);
    /* 4f073b jle 0x4f075b */
    if ((int32_t)t146 <= (int32_t)t147) {
    fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
    fl_a = t146; fl_b = t147;
    goto L_4f075b_0;
    }
    fl_z = (uint32_t)t146 == (uint32_t)t147; fl_s = ((int32_t)(uint32_t)(t146 - t147) < 0);
    fl_a = t146; fl_b = t147;
    goto L_4f073d_0;
    L_458d8c_0: COVX(0x458d8c);
    /* 458d8c fstp st(0) */
    /* 458d8e fld dword ptr [0x2670318] */
    const double t149 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 458d94 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t149);
    /* 458d98 fld dword ptr [0xc773a0] */
    const double t150 = (double)ldf(g + (uint32_t)(0xc773a0u));
    /* 458d9e fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t150);
    /* 458da2 fld dword ptr [0xc773a4] */
    const double t151 = (double)ldf(g + (uint32_t)(0xc773a4u));
    /* 458da8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t151);
    /* 458dac fld dword ptr [0x905914] */
    const double t152 = (double)ldf(g + (uint32_t)(0x905914u));
    /* 458db2 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t152);
    /* 458db6 fld dword ptr [0x905928] */
    const double t153 = (double)ldf(g + (uint32_t)(0x905928u));
    /* 458dbc fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t153);
    /* 458dc0 jmp 0x458dc4 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_458dc4_0;
    L_458c48_0: COVX(0x458c48);
    /* 458c48 sub eax, 1 */
    const uint32_t t154 = (uint32_t)(eax - 0x1u);
    const uint32_t t155 = eax;
    eax = t154;
    /* 458c4b je 0x458d56 */
    if (t154 == 0) {
    fl_z = t154 == 0; fl_s = ((int32_t)t154 < 0);
    fl_a = t155; fl_b = 0x1u; fl_r = t154;
    goto L_458d56_0;
    }
    fl_z = t154 == 0; fl_s = ((int32_t)t154 < 0);
    fl_a = t155; fl_b = 0x1u; fl_r = t154;
    goto L_458c51_0;
    L_4ee3ad_0: COVX(0x4ee3ad);
    /* 4ee3ad call 0x4ee130 */
    esp -= 4; wr32(g + esp, 0x4ee3b2u);
    goto L_4ee130_0;
    L_4ee240_0: COVX(0x4ee240);
    /* 4ee240 push ebp */
    const uint32_t t156 = ebp;
    esp -= 4; wr32(g + esp, t156);
    /* 4ee241 mov ebp, esp */
    ebp = esp;
    /* 4ee243 and esp, 0xfffffff8 */
    const uint32_t t157 = (uint32_t)(esp & 0xfffffff8u);
    esp = t157;
    /* 4ee246 sub esp, 0x38 */
    const uint32_t t158 = (uint32_t)(esp - 0x38u);
    const uint32_t t159 = esp;
    esp = t158;
    /* 4ee249 lea eax, [eax + eax*8] */
    eax = (uint32_t)(eax + 8*eax);
    /* 4ee24c lea eax, [eax*4 + 0x1522458] */
    eax = (uint32_t)(4*eax + 0x1522458u);
    /* 4ee253 call 0x458bb0 */
    esp -= 4; wr32(g + esp, 0x4ee258u);
    goto L_458bb0_0;
    L_4ee392_0: COVX(0x4ee392);
    /* 4ee392 pop ecx */
    const uint32_t t160 = rd32(g + esp);
    esp += 4;
    ecx = t160;
    /* 4ee393 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_77e0c0_0: COVX(0x77e0c0);
    /* 77e0c0 sub esp, 0x4c */
    const uint32_t t161 = (uint32_t)(esp - 0x4cu);
    const uint32_t t162 = esp;
    esp = t161;
    /* 77e0c3 fld dword ptr [0x8af004] */
    const double t163 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 77e0c9 push esi */
    const uint32_t t164 = esi;
    esp -= 4; wr32(g + esp, t164);
    /* 77e0ca fst dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t163);
    /* 77e0ce push edi */
    const uint32_t t165 = edi;
    esp -= 4; wr32(g + esp, t165);
    /* 77e0cf fld1  */
    /* 77e0d1 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)1.0);
    /* 77e0d5 fst dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t163);
    /* 77e0d9 fld dword ptr [ebx] */
    const double t166 = (double)ldf(g + (uint32_t)(ebx));
    /* 77e0db fadd dword ptr [ebx + 0xc] */
    const double t167 = R(t166 + (double)ldf(g + (uint32_t)(ebx + 0xcu)));
    /* 77e0de fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t167);
    /* 77e0e2 fld dword ptr [ebx + 0x10] */
    const double t168 = (double)ldf(g + (uint32_t)(ebx + 0x10u));
    /* 77e0e5 fadd dword ptr [ebx + 4] */
    const double t169 = R(t168 + (double)ldf(g + (uint32_t)(ebx + 0x4u)));
    /* 77e0e8 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t169);
    /* 77e0ec fld dword ptr [ebx + 8] */
    const double t170 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 77e0ef fadd dword ptr [ebx + 0x14] */
    const double t171 = R(t170 + (double)ldf(g + (uint32_t)(ebx + 0x14u)));
    /* 77e0f2 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t171);
    /* 77e0f6 fcom dword ptr [ebx + 0xc] */
    fccv = cmpcc(t163, (double)ldf(g + (uint32_t)(ebx + 0xcu)));
    /* 77e0f9 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77e0fb test ah, 0x44 */
    /* 77e0fe jp 0x77e116 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t163; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e116_0;
    }
    { const double n0_ = t163; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e100_0;
    L_4eb635_0: COVX(0x4eb635);
    /* 4eb635 movsx eax, byte ptr [0x1de4660] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4660u)];
    /* 4eb63c pop ebx */
    const uint32_t t172 = rd32(g + esp);
    esp += 4;
    ebx = t172;
    /* 4eb63d add esp, 8 */
    const uint32_t t173 = (uint32_t)(esp + 0x8u);
    esp = t173;
    /* 4eb640 jmp 0x487060 */
    fl_z = t173 == 0; fl_s = ((int32_t)t173 < 0);
    fl_r = t173;
    goto L_487060_0;
    L_4ecae8_0: COVX(0x4ecae8);
    /* 4ecae8 imul edi, edi, 0x24d8 */
    const uint32_t t174 = (uint32_t)(edi * 0x24d8u);
    edi = t174;
    /* 4ecaee mov dword ptr [edi + 0x1dcff50], 1 */
    wr32(g + (uint32_t)(edi + 0x1dcff50u), 0x1u);
    /* 4ecaf8 pop edi */
    const uint32_t t175 = rd32(g + esp);
    esp += 4;
    edi = t175;
    /* 4ecaf9 pop esi */
    const uint32_t t176 = rd32(g + esp);
    esp += 4;
    esi = t176;
    /* 4ecafa add esp, 0xc */
    const uint32_t t177 = (uint32_t)(esp + 0xcu);
    esp = t177;
    /* 4ecafd ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee5db_0: COVX(0x4ee5db);
    /* 4ee5db pop edi */
    const uint32_t t178 = rd32(g + esp);
    esp += 4;
    edi = t178;
    /* 4ee5dc pop esi */
    const uint32_t t179 = rd32(g + esp);
    esp += 4;
    esi = t179;
    /* 4ee5dd pop ebx */
    const uint32_t t180 = rd32(g + esp);
    esp += 4;
    ebx = t180;
    /* 4ee5de add esp, 4 */
    const uint32_t t181 = (uint32_t)(esp + 0x4u);
    esp = t181;
    /* 4ee5e1 jmp 0x4ee3c0 */
    goto L_4ee3c0_0;
    L_4ee53e_0: COVX(0x4ee53e);
    /* 4ee53e lea edx, [esi + 0x1dcff40] */
    edx = (uint32_t)(esi + 0x1dcff40u);
    /* 4ee544 push edi */
    const uint32_t t182 = edi;
    esp -= 4; wr32(g + esp, t182);
    /* 4ee545 push edx */
    const uint32_t t183 = edx;
    esp -= 4; wr32(g + esp, t183);
    /* 4ee546 call eax */
    const uint32_t t184 = eax;
    CALLI(t184, 0x4ee548u, 0, 0);
    /* 4ee548 inc dword ptr [edi + 8] */
    const uint32_t t185 = (uint32_t)(rd32(g + (uint32_t)(edi + 0x8u)) + 1u);
    wr32(g + (uint32_t)(edi + 0x8u), t185);
    /* 4ee54b add esp, 8 */
    const uint32_t t186 = (uint32_t)(esp + 0x8u);
    esp = t186;
    /* 4ee54e cmp byte ptr [0x174afe2], 0 */
    const uint32_t t187 = (uint32_t)g[(uint32_t)(0x174afe2u)];
    const uint32_t t188 = 0x0u;
    /* 4ee555 jne 0x4ee5b1 */
    if ((uint8_t)t187 != (uint8_t)t188) {
    fl_z = (uint8_t)t187 == (uint8_t)t188; fl_s = ((int8_t)(uint8_t)(t187 - t188) < 0);
    goto L_4ee5b1_0;
    }
    fl_z = (uint8_t)t187 == (uint8_t)t188; fl_s = ((int8_t)(uint8_t)(t187 - t188) < 0);
    fl_a = t187; fl_b = t188;
    goto L_4ee557_0;
    L_4ee4cb_0: COVX(0x4ee4cb);
    /* 4ee4cb cmp word ptr [0x1934b70], 0x3c */
    const uint32_t t189 = rd16z(g + (uint32_t)(0x1934b70u));
    const uint32_t t190 = 0x3cu;
    /* 4ee4d3 jge 0x4ee51c */
    if ((int16_t)(uint16_t)t189 >= (int16_t)(uint16_t)t190) {
    fl_z = (uint16_t)t189 == (uint16_t)t190; fl_s = ((int16_t)(uint16_t)(t189 - t190) < 0);
    goto L_4ee51c_0;
    }
    fl_z = (uint16_t)t189 == (uint16_t)t190; fl_s = ((int16_t)(uint16_t)(t189 - t190) < 0);
    fl_a = t189; fl_b = t190;
    goto L_4ee4d5_0;
    L_4ec74f_0: COVX(0x4ec74f);
    /* 4ec74f pop edi */
    const uint32_t t191 = rd32(g + esp);
    esp += 4;
    edi = t191;
    /* 4ec750 pop esi */
    const uint32_t t192 = rd32(g + esp);
    esp += 4;
    esi = t192;
    /* 4ec751 mov esp, ebp */
    esp = ebp;
    /* 4ec753 pop ebp */
    const uint32_t t193 = rd32(g + esp);
    esp += 4;
    ebp = t193;
    /* 4ec754 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ec536_0: COVX(0x4ec536);
    /* 4ec536 jmp dword ptr [eax*4 + 0x4ec758] */
    switch (eax) {
    case 0u:
    goto L_4ec53d_0;
    case 1u:
    goto L_4ec5c2_0;
    case 2u:
    goto L_4ec664_0;
    case 3u:
    goto L_4ec68d_0;
    case 4u:
    goto L_4ec6d3_0;
    default: __builtin_unreachable();
    }
    L_4eb997_0: COVX(0x4eb997);
    /* 4eb997 mov ecx, dword ptr [0x1dd92a0] */
    ecx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4eb99d call 0x4ec770 */
    esp -= 4; wr32(g + esp, 0x4eb9a2u);
    goto L_4ec770_0;
    L_4eb93c_0: COVX(0x4eb93c);
    /* 4eb93c mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4eb941 imul eax, eax, 0x24d8 */
    const uint32_t t194 = (uint32_t)(eax * 0x24d8u);
    eax = t194;
    /* 4eb947 mov ecx, dword ptr [eax + 0x1dd0194] */
    ecx = rd32(g + (uint32_t)(eax + 0x1dd0194u));
    /* 4eb94d imul ecx, ecx, 0x114 */
    const uint32_t t195 = (uint32_t)(ecx * 0x114u);
    ecx = t195;
    /* 4eb953 lea esi, [ecx + eax + 0x1dd12d8] */
    esi = (uint32_t)(ecx + eax + 0x1dd12d8u);
    /* 4eb95a mov ecx, dword ptr [esi + 0xc] */
    ecx = rd32(g + (uint32_t)(esi + 0xcu));
    /* 4eb95d test ecx, ecx */
    const uint32_t t196 = (ecx & ecx);
    /* 4eb95f je 0x4eb971 */
    if (t196 == 0) {
    fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
    goto L_4eb971_0;
    }
    fl_z = t196 == 0; fl_s = ((int32_t)t196 < 0);
    fl_r = t196;
    goto L_4eb961_0;
    L_4f072a_0: COVX(0x4f072a);
    /* 4f072a pop esi */
    const uint32_t t197 = rd32(g + esp);
    esp += 4;
    esi = t197;
    /* 4f072b pop ebx */
    const uint32_t t198 = rd32(g + esp);
    esp += 4;
    ebx = t198;
    /* 4f072c add esp, 0x14 */
    const uint32_t t199 = (uint32_t)(esp + 0x14u);
    esp = t199;
    /* 4f072f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f069e_0: COVX(0x4f069e);
    /* 4f069e mov eax, esi */
    eax = esi;
    /* 4f06a0 imul eax, eax, 0x114 */
    const uint32_t t200 = (uint32_t)(eax * 0x114u);
    eax = t200;
    /* 4f06a6 mov ecx, dword ptr [eax + ebx + 0x1dd019c] */
    ecx = rd32(g + (uint32_t)(eax + ebx + 0x1dd019cu));
    /* 4f06ad add eax, ebx */
    const uint32_t t201 = (uint32_t)(eax + ebx);
    eax = t201;
    /* 4f06af sub ecx, 1 */
    const uint32_t t202 = (uint32_t)(ecx - 0x1u);
    const uint32_t t203 = ecx;
    ecx = t202;
    /* 4f06b2 je 0x4f06ed */
    if (t202 == 0) {
    fl_z = t202 == 0; fl_s = ((int32_t)t202 < 0);
    fl_a = t203; fl_b = 0x1u; fl_r = t202;
    goto L_4f06ed_0;
    }
    fl_z = t202 == 0; fl_s = ((int32_t)t202 < 0);
    fl_a = t203; fl_b = 0x1u; fl_r = t202;
    goto L_4f06b4_0;
    L_4f075b_0: COVX(0x4f075b);
    /* 4f075b pop esi */
    const uint32_t t204 = rd32(g + esp);
    esp += 4;
    esi = t204;
    /* 4f075c pop ebx */
    const uint32_t t205 = rd32(g + esp);
    esp += 4;
    ebx = t205;
    /* 4f075d pop ecx */
    const uint32_t t206 = rd32(g + esp);
    esp += 4;
    ecx = t206;
    /* 4f075e ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f073d_0: COVX(0x4f073d);
    /* 4f073d lea ecx, [ecx] */
    ecx = (uint32_t)(ecx);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4f0740_0;
    L_458dc4_0: COVX(0x458dc4);
    /* 458dc4 lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 458dc8 call 0x77e980 */
    esp -= 4; wr32(g + esp, 0x458dcdu);
    goto L_77e980_0;
    L_458d56_0: COVX(0x458d56);
    /* 458d56 fstp st(0) */
    /* 458d58 fld dword ptr [0x2670318] */
    const double t207 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 458d5e fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t207);
    /* 458d62 fld dword ptr [0x1945838] */
    const double t208 = (double)ldf(g + (uint32_t)(0x1945838u));
    /* 458d68 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t208);
    /* 458d6c fld dword ptr [0x194583c] */
    const double t209 = (double)ldf(g + (uint32_t)(0x194583cu));
    /* 458d72 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t209);
    /* 458d76 fld dword ptr [0x1945830] */
    const double t210 = (double)ldf(g + (uint32_t)(0x1945830u));
    /* 458d7c fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t210);
    /* 458d80 fld dword ptr [0x1945834] */
    const double t211 = (double)ldf(g + (uint32_t)(0x1945834u));
    /* 458d86 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t211);
    /* 458d8a jmp 0x458dc4 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_458dc4_0;
    L_458c51_0: COVX(0x458c51);
    /* 458c51 sub eax, 1 */
    const uint32_t t212 = (uint32_t)(eax - 0x1u);
    const uint32_t t213 = eax;
    eax = t212;
    /* 458c54 jne 0x458dc2 */
    if (t212 != 0) {
    fl_z = t212 == 0; fl_s = ((int32_t)t212 < 0);
    fl_a = t213; fl_b = 0x1u; fl_r = t212;
    goto L_458dc2_0;
    }
    fl_z = t212 == 0; fl_s = ((int32_t)t212 < 0);
    fl_a = t213; fl_b = 0x1u; fl_r = t212;
    goto L_458c5a_0;
    L_4ee130_0: COVX(0x4ee130);
    /* 4ee130 push ebp */
    const uint32_t t214 = ebp;
    esp -= 4; wr32(g + esp, t214);
    /* 4ee131 mov ebp, esp */
    ebp = esp;
    /* 4ee133 and esp, 0xfffffff8 */
    const uint32_t t215 = (uint32_t)(esp & 0xfffffff8u);
    esp = t215;
    /* 4ee136 sub esp, 0x38 */
    const uint32_t t216 = (uint32_t)(esp - 0x38u);
    const uint32_t t217 = esp;
    esp = t216;
    /* 4ee139 fld dword ptr [0x2670318] */
    const double t218 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 4ee13f lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 4ee143 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t218);
    /* 4ee147 fld dword ptr [0x1945838] */
    const double t219 = (double)ldf(g + (uint32_t)(0x1945838u));
    /* 4ee14d fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t219);
    /* 4ee151 fld dword ptr [0x194583c] */
    const double t220 = (double)ldf(g + (uint32_t)(0x194583cu));
    /* 4ee157 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t220);
    /* 4ee15b fld dword ptr [0x1945830] */
    const double t221 = (double)ldf(g + (uint32_t)(0x1945830u));
    /* 4ee161 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t221);
    /* 4ee165 fld dword ptr [0x1945834] */
    const double t222 = (double)ldf(g + (uint32_t)(0x1945834u));
    /* 4ee16b fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t222);
    /* 4ee16f call 0x77e980 */
    esp -= 4; wr32(g + esp, 0x4ee174u);
    goto L_77e980_0;
    L_4ee3b2_0: COVX(0x4ee3b2);
    /* 4ee3b2 pop ecx */
    const uint32_t t223 = rd32(g + esp);
    esp += 4;
    ecx = t223;
    /* 4ee3b3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee258_0: COVX(0x4ee258);
    /* 4ee258 fld dword ptr [0x2670318] */
    const double t224 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 4ee25e fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t224);
    /* 4ee262 lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 4ee266 fld dword ptr [0x1945838] */
    const double t225 = (double)ldf(g + (uint32_t)(0x1945838u));
    /* 4ee26c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t225);
    /* 4ee270 fld dword ptr [0x194583c] */
    const double t226 = (double)ldf(g + (uint32_t)(0x194583cu));
    /* 4ee276 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t226);
    /* 4ee27a fld dword ptr [0x1945830] */
    const double t227 = (double)ldf(g + (uint32_t)(0x1945830u));
    /* 4ee280 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t227);
    /* 4ee284 fld dword ptr [0x1945834] */
    const double t228 = (double)ldf(g + (uint32_t)(0x1945834u));
    /* 4ee28a fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t228);
    /* 4ee28e call 0x77e980 */
    esp -= 4; wr32(g + esp, 0x4ee293u);
    goto L_77e980_0;
    L_77e116_0: COVX(0x77e116);
    /* 77e116 fstp st(0) */
    goto L_77e118_0;
    L_77e100_0: COVX(0x77e100);
    /* 77e100 fcomp dword ptr [ebx + 0x14] */
    fccv = cmpcc(x[0], (double)ldf(g + (uint32_t)(ebx + 0x14u)));
    /* 77e103 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77e105 test ah, 0x44 */
    /* 77e108 jp 0x77e118 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    goto L_77e118_0;
    }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e10a_0;
    L_487060_0: COVX(0x487060);
    /* 487060 sub esp, 0x1c */
    const uint32_t t229 = (uint32_t)(esp - 0x1cu);
    const uint32_t t230 = esp;
    esp = t229;
    /* 487063 push esi */
    const uint32_t t231 = esi;
    esp -= 4; wr32(g + esp, t231);
    /* 487064 push edi */
    const uint32_t t232 = edi;
    esp -= 4; wr32(g + esp, t232);
    /* 487065 lea edi, [eax + eax*2] */
    edi = (uint32_t)(eax + 2*eax);
    /* 487068 mov esi, eax */
    esi = eax;
    /* 48706a shl edi, 4 */
    const uint32_t t233 = (uint32_t)(edi << 4);
    edi = t233;
    /* 48706d shl esi, 5 */
    const uint32_t t234 = (uint32_t)(esi << 5);
    esi = t234;
    /* 487070 add edi, 0x1de4420 */
    const uint32_t t235 = (uint32_t)(edi + 0x1de4420u);
    edi = t235;
    /* 487076 add esi, 0x1de4280 */
    const uint32_t t236 = (uint32_t)(esi + 0x1de4280u);
    esi = t236;
    /* 48707c sub esp, 0xc */
    const uint32_t t237 = (uint32_t)(esp - 0xcu);
    const uint32_t t238 = esp;
    esp = t237;
    /* 48707f test byte ptr [edi + 0x24], 1 */
    const uint32_t t239 = ((uint32_t)g[(uint32_t)(edi + 0x24u)] & 0x1u);
    /* 487083 je 0x4870c8 */
    if (t239 == 0) {
    fl_z = t239 == 0; fl_s = ((int8_t)t239 < 0);
    fl_r = t239;
    goto L_4870c8_0;
    }
    fl_z = t239 == 0; fl_s = ((int8_t)t239 < 0);
    fl_r = t239;
    goto L_487085_0;
    L_4ee3c0_0: COVX(0x4ee3c0);
    /* 4ee3c0 push ebx */
    const uint32_t t240 = ebx;
    esp -= 4; wr32(g + esp, t240);
    /* 4ee3c1 mov ebx, dword ptr [0x1dd92a0] */
    ebx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ee3c7 push esi */
    const uint32_t t241 = esi;
    esp -= 4; wr32(g + esp, t241);
    /* 4ee3c8 mov esi, ebx */
    esi = ebx;
    /* 4ee3ca imul esi, esi, 0x24d8 */
    const uint32_t t242 = (uint32_t)(esi * 0x24d8u);
    esi = t242;
    /* 4ee3d0 cmp dword ptr [esi + 0x1dcff4c], 0 */
    const uint32_t t243 = rd32(g + (uint32_t)(esi + 0x1dcff4cu));
    const uint32_t t244 = 0x0u;
    /* 4ee3d7 push edi */
    const uint32_t t245 = edi;
    esp -= 4; wr32(g + esp, t245);
    /* 4ee3d8 je 0x4ee414 */
    if (t243 == t244) {
    fl_z = (uint32_t)t243 == (uint32_t)t244; fl_s = ((int32_t)(uint32_t)(t243 - t244) < 0);
    fl_a = t243; fl_b = t244;
    goto L_4ee414_0;
    }
    fl_z = (uint32_t)t243 == (uint32_t)t244; fl_s = ((int32_t)(uint32_t)(t243 - t244) < 0);
    fl_a = t243; fl_b = t244;
    goto L_4ee3da_0;
    L_4ee5b1_0: COVX(0x4ee5b1);
    /* 4ee5b1 mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee5b7 imul eax, eax, 0x114 */
    const uint32_t t246 = (uint32_t)(eax * 0x114u);
    eax = t246;
    /* 4ee5bd cmp dword ptr [eax + esi + 0x1dd0198], 9 */
    const uint32_t t247 = rd32(g + (uint32_t)(eax + esi + 0x1dd0198u));
    const uint32_t t248 = 0x9u;
    /* 4ee5c5 je 0x4ee5db */
    if (t247 == t248) {
    fl_z = (uint32_t)t247 == (uint32_t)t248; fl_s = ((int32_t)(uint32_t)(t247 - t248) < 0);
    goto L_4ee5db_0;
    }
    fl_z = (uint32_t)t247 == (uint32_t)t248; fl_s = ((int32_t)(uint32_t)(t247 - t248) < 0);
    fl_a = t247; fl_b = t248;
    goto L_4ee5c7_0;
    L_4ee557_0: COVX(0x4ee557);
    /* 4ee557 cmp dword ptr [0x1dd946c], 2 */
    const uint32_t t249 = rd32(g + (uint32_t)(0x1dd946cu));
    const uint32_t t250 = 0x2u;
    /* 4ee55e jne 0x4ee5b1 */
    if (t249 != t250) {
    fl_z = (uint32_t)t249 == (uint32_t)t250; fl_s = ((int32_t)(uint32_t)(t249 - t250) < 0);
    goto L_4ee5b1_0;
    }
    fl_z = (uint32_t)t249 == (uint32_t)t250; fl_s = ((int32_t)(uint32_t)(t249 - t250) < 0);
    fl_a = t249; fl_b = t250;
    goto L_4ee560_0;
    L_4ee4d5_0: COVX(0x4ee4d5);
    /* 4ee4d5 mov eax, ebx */
    eax = ebx;
    /* 4ee4d7 imul eax, eax, 0x34 */
    const uint32_t t251 = (uint32_t)(eax * 0x34u);
    eax = t251;
    /* 4ee4da movzx edx, word ptr [eax + 0x1defc1a] */
    edx = rd16z(g + (uint32_t)(eax + 0x1defc1au));
    /* 4ee4e1 sub edx, 0x1e */
    const uint32_t t252 = (uint32_t)(edx - 0x1eu);
    const uint32_t t253 = edx;
    edx = t252;
    /* 4ee4e4 test edx, edx */
    const uint32_t t254 = (edx & edx);
    /* 4ee4e6 jg 0x4ee51c */
    if ((int32_t)t254 > 0) {
    fl_z = t254 == 0; fl_s = ((int32_t)t254 < 0);
    goto L_4ee51c_0;
    }
    fl_z = t254 == 0; fl_s = ((int32_t)t254 < 0);
    fl_r = t254;
    goto L_4ee4e8_0;
    L_4ec53d_0: COVX(0x4ec53d);
    /* 4ec53d fld dword ptr [0x1dcff30] */
    const double t255 = (double)ldf(g + (uint32_t)(0x1dcff30u));
    /* 4ec543 mov eax, dword ptr [0x1dcff30] */
    eax = rd32(g + (uint32_t)(0x1dcff30u));
    /* 4ec548 fsub dword ptr [0x1dcff0c] */
    const double t256 = R(t255 - (double)ldf(g + (uint32_t)(0x1dcff0cu)));
    /* 4ec54e mov ecx, dword ptr [0x1dcff34] */
    ecx = rd32(g + (uint32_t)(0x1dcff34u));
    /* 4ec554 mov edx, dword ptr [0x1dcff38] */
    edx = rd32(g + (uint32_t)(0x1dcff38u));
    /* 4ec55a mov dword ptr [0x1dcff24], eax */
    wr32(g + (uint32_t)(0x1dcff24u), eax);
    /* 4ec55f fstp dword ptr [0x1dcff24] */
    stf(g + (uint32_t)(0x1dcff24u), (float)t256);
    /* 4ec565 mov dword ptr [0x1dcff28], ecx */
    wr32(g + (uint32_t)(0x1dcff28u), ecx);
    /* 4ec56b fld dword ptr [0x1dcff28] */
    const double t257 = (double)ldf(g + (uint32_t)(0x1dcff28u));
    /* 4ec571 mov dword ptr [0x1dcff2c], edx */
    wr32(g + (uint32_t)(0x1dcff2cu), edx);
    /* 4ec577 fsub dword ptr [0x1dcff10] */
    const double t258 = R(t257 - (double)ldf(g + (uint32_t)(0x1dcff10u)));
    /* 4ec57d mov eax, 0x1dcff24 */
    eax = 0x1dcff24u;
    /* 4ec582 fstp dword ptr [0x1dcff28] */
    stf(g + (uint32_t)(0x1dcff28u), (float)t258);
    /* 4ec588 fld dword ptr [0x1dcff2c] */
    const double t259 = (double)ldf(g + (uint32_t)(0x1dcff2cu));
    /* 4ec58e fsub dword ptr [0x1dcff14] */
    const double t260 = R(t259 - (double)ldf(g + (uint32_t)(0x1dcff14u)));
    /* 4ec594 fstp dword ptr [0x1dcff2c] */
    stf(g + (uint32_t)(0x1dcff2cu), (float)t260);
    /* 4ec59a call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4ec59fu);
    goto L_77fc30_0;
    L_4ec5c2_0: COVX(0x4ec5c2);
    /* 4ec5c2 push 0x1dcff18 */
    const uint32_t t261 = 0x1dcff18u;
    esp -= 4; wr32(g + esp, t261);
    /* 4ec5c7 mov edi, 0x1dcff24 */
    edi = 0x1dcff24u;
    /* 4ec5cc call 0x4f0900 */
    esp -= 4; wr32(g + esp, 0x4ec5d1u);
    goto L_4f0900_0;
    L_4ec664_0: COVX(0x4ec664);
    /* 4ec664 push 0x1dcff1c */
    const uint32_t t262 = 0x1dcff1cu;
    esp -= 4; wr32(g + esp, t262);
    /* 4ec669 push 0x1dcff18 */
    const uint32_t t263 = 0x1dcff18u;
    esp -= 4; wr32(g + esp, t263);
    /* 4ec66e mov esi, 0x1dcff24 */
    esi = 0x1dcff24u;
    /* 4ec673 call 0x4f07c0 */
    esp -= 4; wr32(g + esp, 0x4ec678u);
    goto L_4f07c0_0;
    L_4ec68d_0: COVX(0x4ec68d);
    /* 4ec68d push 0x1dcff18 */
    const uint32_t t264 = 0x1dcff18u;
    esp -= 4; wr32(g + esp, t264);
    /* 4ec692 mov edi, 0x1dcff24 */
    edi = 0x1dcff24u;
    /* 4ec697 call 0x4f0900 */
    esp -= 4; wr32(g + esp, 0x4ec69cu);
    goto L_4f0900_0;
    L_4ec6d3_0: COVX(0x4ec6d3);
    /* 4ec6d3 push 0x1dcff1c */
    const uint32_t t265 = 0x1dcff1cu;
    esp -= 4; wr32(g + esp, t265);
    /* 4ec6d8 push 0x1dcff18 */
    const uint32_t t266 = 0x1dcff18u;
    esp -= 4; wr32(g + esp, t266);
    /* 4ec6dd mov esi, 0x1dcff24 */
    esi = 0x1dcff24u;
    /* 4ec6e2 call 0x4f07c0 */
    esp -= 4; wr32(g + esp, 0x4ec6e7u);
    goto L_4f07c0_0;
    L_4ec770_0: COVX(0x4ec770);
    /* 4ec770 imul ecx, ecx, 0x24d8 */
    const uint32_t t267 = (uint32_t)(ecx * 0x24d8u);
    ecx = t267;
    /* 4ec776 fld dword ptr [0x1dcff3c] */
    const double t268 = (double)ldf(g + (uint32_t)(0x1dcff3cu));
    /* 4ec77c lea eax, [ecx + 0x1dd00d4] */
    eax = (uint32_t)(ecx + 0x1dd00d4u);
    /* 4ec782 lea edx, [ecx + 0x1dd0114] */
    edx = (uint32_t)(ecx + 0x1dd0114u);
    /* 4ec788 push esi */
    const uint32_t t269 = esi;
    esp -= 4; wr32(g + esp, t269);
    /* 4ec789 push edi */
    const uint32_t t270 = edi;
    esp -= 4; wr32(g + esp, t270);
    /* 4ec78a mov ecx, 0x10 */
    ecx = 0x10u;
    /* 4ec78f mov esi, eax */
    esi = eax;
    /* 4ec791 mov edi, edx */
    edi = edx;
    /* 4ec793 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 4ec795 fstp dword ptr [eax + 0x3c] */
    stf(g + (uint32_t)(eax + 0x3cu), (float)t268);
    /* 4ec798 mov ecx, dword ptr [0x1dcff0c] */
    ecx = rd32(g + (uint32_t)(0x1dcff0cu));
    /* 4ec79e mov dword ptr [eax], ecx */
    wr32(g + (uint32_t)(eax), ecx);
    /* 4ec7a0 mov ecx, dword ptr [0x1dcff10] */
    ecx = rd32(g + (uint32_t)(0x1dcff10u));
    /* 4ec7a6 mov dword ptr [eax + 4], ecx */
    wr32(g + (uint32_t)(eax + 0x4u), ecx);
    /* 4ec7a9 mov ecx, dword ptr [0x1dcff14] */
    ecx = rd32(g + (uint32_t)(0x1dcff14u));
    /* 4ec7af mov dword ptr [eax + 8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 4ec7b2 mov ecx, dword ptr [0x1dcff18] */
    ecx = rd32(g + (uint32_t)(0x1dcff18u));
    /* 4ec7b8 mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    /* 4ec7bb mov ecx, dword ptr [0x1dcff1c] */
    ecx = rd32(g + (uint32_t)(0x1dcff1cu));
    /* 4ec7c1 mov dword ptr [eax + 0x10], ecx */
    wr32(g + (uint32_t)(eax + 0x10u), ecx);
    /* 4ec7c4 mov ecx, dword ptr [0x1dcff20] */
    ecx = rd32(g + (uint32_t)(0x1dcff20u));
    /* 4ec7ca mov dword ptr [eax + 0x14], ecx */
    wr32(g + (uint32_t)(eax + 0x14u), ecx);
    /* 4ec7cd mov ecx, dword ptr [0x1dcff24] */
    ecx = rd32(g + (uint32_t)(0x1dcff24u));
    /* 4ec7d3 mov dword ptr [eax + 0x18], ecx */
    wr32(g + (uint32_t)(eax + 0x18u), ecx);
    /* 4ec7d6 mov ecx, dword ptr [0x1dcff28] */
    ecx = rd32(g + (uint32_t)(0x1dcff28u));
    /* 4ec7dc mov dword ptr [eax + 0x1c], ecx */
    wr32(g + (uint32_t)(eax + 0x1cu), ecx);
    /* 4ec7df mov ecx, dword ptr [0x1dcff2c] */
    ecx = rd32(g + (uint32_t)(0x1dcff2cu));
    /* 4ec7e5 mov dword ptr [eax + 0x20], ecx */
    wr32(g + (uint32_t)(eax + 0x20u), ecx);
    /* 4ec7e8 mov ecx, dword ptr [0x1dcff30] */
    ecx = rd32(g + (uint32_t)(0x1dcff30u));
    /* 4ec7ee mov dword ptr [eax + 0x24], ecx */
    wr32(g + (uint32_t)(eax + 0x24u), ecx);
    /* 4ec7f1 mov ecx, dword ptr [0x1dcff34] */
    ecx = rd32(g + (uint32_t)(0x1dcff34u));
    /* 4ec7f7 mov dword ptr [eax + 0x28], ecx */
    wr32(g + (uint32_t)(eax + 0x28u), ecx);
    /* 4ec7fa mov ecx, dword ptr [0x1dcff38] */
    ecx = rd32(g + (uint32_t)(0x1dcff38u));
    /* 4ec800 mov dword ptr [eax + 0x2c], ecx */
    wr32(g + (uint32_t)(eax + 0x2cu), ecx);
    /* 4ec803 mov ecx, dword ptr [eax] */
    ecx = rd32(g + (uint32_t)(eax));
    /* 4ec805 mov dword ptr [eax + 0x30], ecx */
    wr32(g + (uint32_t)(eax + 0x30u), ecx);
    /* 4ec808 mov ecx, dword ptr [eax + 4] */
    ecx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4ec80b mov dword ptr [eax + 0x34], ecx */
    wr32(g + (uint32_t)(eax + 0x34u), ecx);
    /* 4ec80e mov ecx, dword ptr [eax + 8] */
    ecx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4ec811 mov dword ptr [eax + 0x38], ecx */
    wr32(g + (uint32_t)(eax + 0x38u), ecx);
    /* 4ec814 pop edi */
    const uint32_t t271 = rd32(g + esp);
    esp += 4;
    edi = t271;
    /* 4ec815 fld dword ptr [eax + 0x30] */
    const double t272 = (double)ldf(g + (uint32_t)(eax + 0x30u));
    /* 4ec818 pop esi */
    const uint32_t t273 = rd32(g + esp);
    esp += 4;
    esi = t273;
    /* 4ec819 fsub dword ptr [edx] */
    const double t274 = R(t272 - (double)ldf(g + (uint32_t)(edx)));
    /* 4ec81b fstp dword ptr [eax + 0x30] */
    stf(g + (uint32_t)(eax + 0x30u), (float)t274);
    /* 4ec81e fld dword ptr [eax + 0x34] */
    const double t275 = (double)ldf(g + (uint32_t)(eax + 0x34u));
    /* 4ec821 fsub dword ptr [edx + 4] */
    const double t276 = R(t275 - (double)ldf(g + (uint32_t)(edx + 0x4u)));
    /* 4ec824 fstp dword ptr [eax + 0x34] */
    stf(g + (uint32_t)(eax + 0x34u), (float)t276);
    /* 4ec827 fld dword ptr [eax + 0x38] */
    const double t277 = (double)ldf(g + (uint32_t)(eax + 0x38u));
    /* 4ec82a fsub dword ptr [edx + 8] */
    const double t278 = R(t277 - (double)ldf(g + (uint32_t)(edx + 0x8u)));
    /* 4ec82d fstp dword ptr [eax + 0x38] */
    stf(g + (uint32_t)(eax + 0x38u), (float)t278);
    /* 4ec830 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eb9a2_0: COVX(0x4eb9a2);
    /* 4eb9a2 call 0x4ecc30 */
    esp -= 4; wr32(g + esp, 0x4eb9a7u);
    goto L_4ecc30_0;
    L_4eb971_0: COVX(0x4eb971);
    /* 4eb971 call 0x4ec520 */
    esp -= 4; wr32(g + esp, 0x4eb976u);
    goto L_4ec520_0;
    L_4eb961_0: COVX(0x4eb961);
    /* 4eb961 lea edx, [eax + 0x1dcff40] */
    edx = (uint32_t)(eax + 0x1dcff40u);
    /* 4eb967 push esi */
    const uint32_t t279 = esi;
    esp -= 4; wr32(g + esp, t279);
    /* 4eb968 push edx */
    const uint32_t t280 = edx;
    esp -= 4; wr32(g + esp, t280);
    /* 4eb969 call ecx */
    const uint32_t t281 = ecx;
    CALLI(t281, 0x4eb96bu, 0, 0);
    /* 4eb96b add esp, 8 */
    const uint32_t t282 = (uint32_t)(esp + 0x8u);
    esp = t282;
    /* 4eb96e inc dword ptr [esi + 8] */
    const uint32_t t283 = (uint32_t)(rd32(g + (uint32_t)(esi + 0x8u)) + 1u);
    wr32(g + (uint32_t)(esi + 0x8u), t283);
    fl_z = t283 == 0; fl_s = ((int32_t)t283 < 0);
    goto L_4eb971_0;
    L_4f06ed_0: COVX(0x4f06ed);
    /* 4f06ed mov eax, dword ptr [eax + 0x1dd01a8] */
    eax = rd32(g + (uint32_t)(eax + 0x1dd01a8u));
    /* 4f06f3 mov edx, dword ptr [edi*4 + 0x1dea6c0] */
    edx = rd32(g + (uint32_t)(4*edi + 0x1dea6c0u));
    /* 4f06fa add edx, 0x14 */
    const uint32_t t284 = (uint32_t)(edx + 0x14u);
    edx = t284;
    /* 4f06fd lea ecx, [eax + 0x10] */
    ecx = (uint32_t)(eax + 0x10u);
    /* 4f0700 add eax, 0x28 */
    const uint32_t t285 = (uint32_t)(eax + 0x28u);
    eax = t285;
    /* 4f0703 mov dword ptr [esp + 0x14], edx */
    wr32(g + (uint32_t)(esp + 0x14u), edx);
    /* 4f0707 lea edx, [esp + 8] */
    edx = (uint32_t)(esp + 0x8u);
    /* 4f070b mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4f070f mov dword ptr [esp + 0xc], eax */
    wr32(g + (uint32_t)(esp + 0xcu), eax);
    /* 4f0713 call 0x4f0000 */
    esp -= 4; wr32(g + esp, 0x4f0718u);
    goto L_4f0000_0;
    L_4f06b4_0: COVX(0x4f06b4);
    /* 4f06b4 sub ecx, 2 */
    const uint32_t t286 = (uint32_t)(ecx - 0x2u);
    const uint32_t t287 = ecx;
    ecx = t286;
    /* 4f06b7 jne 0x4f072a */
    if (t286 != 0) {
    fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
    goto L_4f072a_0;
    }
    fl_z = t286 == 0; fl_s = ((int32_t)t286 < 0);
    fl_a = t287; fl_b = 0x2u; fl_r = t286;
    goto L_4f06b9_0;
    L_4f0740_0: COVX(0x4f0740);
    /* 4f0740 xor eax, eax */
    eax = 0u;
    /* 4f0742 call 0x4f04b0 */
    CALL(sub_4f04b0, 0x4f04b0u, 0x4f0747u, 0, 0);
    /* 4f0747 lea esi, [ebx + 1] */
    esi = (uint32_t)(ebx + 0x1u);
    /* 4f074a mov eax, esi */
    eax = esi;
    /* 4f074c call 0x4f04b0 */
    CALL(sub_4f04b0, 0x4f04b0u, 0x4f0751u, 0, 0);
    /* 4f0751 mov ebx, esi */
    ebx = esi;
    /* 4f0753 cmp ebx, dword ptr [0x1dd946c] */
    const uint32_t t288 = ebx;
    const uint32_t t289 = rd32(g + (uint32_t)(0x1dd946cu));
    /* 4f0759 jl 0x4f0740 */
    if ((int32_t)t288 < (int32_t)t289) {
    fl_z = (uint32_t)t288 == (uint32_t)t289; fl_s = ((int32_t)(uint32_t)(t288 - t289) < 0);
    goto L_4f0740_0;
    }
    fl_z = (uint32_t)t288 == (uint32_t)t289; fl_s = ((int32_t)(uint32_t)(t288 - t289) < 0);
    fl_a = t288; fl_b = t289;
    goto L_4f075b_0;
    L_77e980_0: COVX(0x77e980);
    /* 77e980 fld dword ptr [eax + 8] */
    const double t290 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 77e983 fstp dword ptr [0x2670308] */
    stf(g + (uint32_t)(0x2670308u), (float)t290);
    /* 77e989 fld dword ptr [eax + 0xc] */
    const double t291 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 77e98c fstp dword ptr [0x267030c] */
    stf(g + (uint32_t)(0x267030cu), (float)t291);
    /* 77e992 fld dword ptr [eax + 0x18] */
    const double t292 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 77e995 fstp dword ptr [0x2670318] */
    stf(g + (uint32_t)(0x2670318u), (float)t292);
    /* 77e99b fld dword ptr [0x267031c] */
    const double t293 = (double)ldf(g + (uint32_t)(0x267031cu));
    /* 77e9a1 fld dword ptr [0x2670318] */
    const double t294 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 77e9a7 fld st(0) */
    /* 77e9a9 fmulp st(2) */
    const double t295 = R(t293 * t294);
    /* 77e9ab fxch st(1) */
    /* 77e9ad fstp dword ptr [0x2670300] */
    stf(g + (uint32_t)(0x2670300u), (float)t295);
    /* 77e9b3 fmul dword ptr [0x2670320] */
    const double t296 = R(t294 * (double)ldf(g + (uint32_t)(0x2670320u)));
    /* 77e9b9 fchs  */
    const double t297 = -t296;
    /* 77e9bb fstp dword ptr [0x2670304] */
    stf(g + (uint32_t)(0x2670304u), (float)t297);
    /* 77e9c1 fld dword ptr [0x2670300] */
    const double t298 = (double)ldf(g + (uint32_t)(0x2670300u));
    /* 77e9c7 fld1  */
    /* 77e9c9 fld st(0) */
    /* 77e9cb fdivrp st(2) */
    const double t299 = R(1.0 / t298);
    /* 77e9cd fxch st(1) */
    /* 77e9cf fstp dword ptr [0x2670310] */
    stf(g + (uint32_t)(0x2670310u), (float)t299);
    /* 77e9d5 fld dword ptr [0x2670304] */
    const double t300 = (double)ldf(g + (uint32_t)(0x2670304u));
    /* 77e9db fdivr st(1) */
    const double t301 = R(1.0 / t300);
    /* 77e9dd fstp dword ptr [0x2670314] */
    stf(g + (uint32_t)(0x2670314u), (float)t301);
    /* 77e9e3 fld dword ptr [eax + 0x28] */
    const double t302 = (double)ldf(g + (uint32_t)(eax + 0x28u));
    /* 77e9e6 fstp dword ptr [0x2670328] */
    stf(g + (uint32_t)(0x2670328u), (float)t302);
    /* 77e9ec fld dword ptr [eax + 0x2c] */
    const double t303 = (double)ldf(g + (uint32_t)(eax + 0x2cu));
    /* 77e9ef fstp dword ptr [0x267032c] */
    stf(g + (uint32_t)(0x267032cu), (float)t303);
    /* 77e9f5 fld dword ptr [0x2670328] */
    const double t304 = (double)ldf(g + (uint32_t)(0x2670328u));
    /* 77e9fb fld qword ptr [0x904e98] */
    const double t305 = ldd(g + (uint32_t)(0x904e98u));
    /* 77ea01 fmul st(1), st(0) */
    const double t306 = R(t304 * t305);
    /* 77ea03 fld dword ptr [0x2670308] */
    const double t307 = (double)ldf(g + (uint32_t)(0x2670308u));
    /* 77ea09 fld st(0) */
    /* 77ea0b fsub st(3) */
    const double t308 = R(t307 - t306);
    /* 77ea0d fstp dword ptr [0x2670578] */
    stf(g + (uint32_t)(0x2670578u), (float)t308);
    /* 77ea13 fld dword ptr [0x267032c] */
    const double t309 = (double)ldf(g + (uint32_t)(0x267032cu));
    /* 77ea19 fmulp st(2) */
    const double t310 = R(t305 * t309);
    /* 77ea1b fld dword ptr [0x267030c] */
    const double t311 = (double)ldf(g + (uint32_t)(0x267030cu));
    /* 77ea21 fld st(0) */
    /* 77ea23 fsub st(3) */
    const double t312 = R(t311 - t310);
    /* 77ea25 fstp dword ptr [0x267057c] */
    stf(g + (uint32_t)(0x267057cu), (float)t312);
    /* 77ea2b fld st(1) */
    /* 77ea2d faddp st(4) */
    const double t313 = R(t306 + t307);
    /* 77ea2f fxch st(3) */
    /* 77ea31 fsub st(4) */
    const double t314 = R(t313 - 1.0);
    /* 77ea33 fstp dword ptr [0x2670580] */
    stf(g + (uint32_t)(0x2670580u), (float)t314);
    /* 77ea39 fld st(2) */
    /* 77ea3b faddp st(2) */
    const double t315 = R(t310 + t311);
    /* 77ea3d fxch st(1) */
    /* 77ea3f fsubrp st(3) */
    const double t316 = R(t315 - 1.0);
    /* 77ea41 fxch st(2) */
    /* 77ea43 fstp dword ptr [0x2670584] */
    stf(g + (uint32_t)(0x2670584u), (float)t316);
    /* 77ea49 fld dword ptr [0x2670580] */
    const double t317 = (double)ldf(g + (uint32_t)(0x2670580u));
    /* 77ea4f fsub st(2) */
    const double t318 = R(t317 - t307);
    /* 77ea51 fstp dword ptr [0x2670568] */
    stf(g + (uint32_t)(0x2670568u), (float)t318);
    /* 77ea57 fld dword ptr [0x2670578] */
    const double t319 = (double)ldf(g + (uint32_t)(0x2670578u));
    /* 77ea5d fsubrp st(2) */
    const double t320 = R(t319 - t307);
    /* 77ea5f fxch st(1) */
    /* 77ea61 fstp dword ptr [0x267056c] */
    stf(g + (uint32_t)(0x267056cu), (float)t320);
    /* 77ea67 fld dword ptr [0x2670584] */
    const double t321 = (double)ldf(g + (uint32_t)(0x2670584u));
    /* 77ea6d fsub st(1) */
    const double t322 = R(t321 - t311);
    /* 77ea6f fstp dword ptr [0x2670570] */
    stf(g + (uint32_t)(0x2670570u), (float)t322);
    /* 77ea75 fsubr dword ptr [0x267057c] */
    const double t323 = R((double)ldf(g + (uint32_t)(0x267057cu)) - t311);
    /* 77ea7b fstp dword ptr [0x2670574] */
    stf(g + (uint32_t)(0x2670574u), (float)t323);
    /* 77ea81 fld dword ptr [0x174ba64] */
    const double t324 = (double)ldf(g + (uint32_t)(0x174ba64u));
    /* 77ea87 fdiv qword ptr [0x9057b8] */
    const double t325 = R(t324 / ldd(g + (uint32_t)(0x9057b8u)));
    /* 77ea8d fld dword ptr [0x174ba68] */
    const double t326 = (double)ldf(g + (uint32_t)(0x174ba68u));
    /* 77ea93 fdiv qword ptr [0x9057b0] */
    const double t327 = R(t326 / ldd(g + (uint32_t)(0x9057b0u)));
    /* 77ea99 fdivp st(1) */
    const double t328 = R(t325 / t327);
    /* 77ea9b fld dword ptr [0x2670568] */
    const double t329 = (double)ldf(g + (uint32_t)(0x2670568u));
    /* 77eaa1 fmul st(1) */
    const double t330 = R(t329 * t328);
    /* 77eaa3 fstp dword ptr [0x2670568] */
    stf(g + (uint32_t)(0x2670568u), (float)t330);
    /* 77eaa9 fmul dword ptr [0x267056c] */
    const double t331 = R(t328 * (double)ldf(g + (uint32_t)(0x267056cu)));
    /* 77eaaf fstp dword ptr [0x267056c] */
    stf(g + (uint32_t)(0x267056cu), (float)t331);
    /* 77eab5 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_458dcd_0: COVX(0x458dcd);
    /* 458dcd movsx eax, byte ptr [0x1de4660] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4660u)];
    /* 458dd4 call 0x487060 */
    esp -= 4; wr32(g + esp, 0x458dd9u);
    goto L_487060_0;
    L_458dc2_0: COVX(0x458dc2);
    /* 458dc2 fstp st(0) */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_458dc4_0;
    L_458c5a_0: COVX(0x458c5a);
    /* 458c5a fld dword ptr [0x2670318] */
    const double t332 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 458c60 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t332);
    /* 458c64 fld dword ptr [0x1945840] */
    const double t333 = (double)ldf(g + (uint32_t)(0x1945840u));
    /* 458c6a fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t333);
    /* 458c6e fld dword ptr [0x1945844] */
    const double t334 = (double)ldf(g + (uint32_t)(0x1945844u));
    /* 458c74 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t334);
    /* 458c78 fld dword ptr [0x905914] */
    const double t335 = (double)ldf(g + (uint32_t)(0x905914u));
    /* 458c7e fcom dword ptr [0x1945830] */
    fccv = cmpcc(t335, (double)ldf(g + (uint32_t)(0x1945830u)));
    /* 458c84 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458c86 fld qword ptr [0x9052c8] */
    const double t336 = ldd(g + (uint32_t)(0x9052c8u));
    /* 458c8c test ah, 0x44 */
    /* 458c8f jnp 0x458cd3 */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t336; const double n1_ = t335; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_458cd3_0;
    }
    { const double n0_ = t336; const double n1_ = t335; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458c91_0;
    L_4ee174_0: COVX(0x4ee174);
    /* 4ee174 movsx eax, byte ptr [0x1de4660] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4660u)];
    /* 4ee17b call 0x487060 */
    esp -= 4; wr32(g + esp, 0x4ee180u);
    goto L_487060_0;
    L_4ee293_0: COVX(0x4ee293);
    /* 4ee293 movsx eax, byte ptr [0x1de4660] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(0x1de4660u)];
    /* 4ee29a call 0x487060 */
    esp -= 4; wr32(g + esp, 0x4ee29fu);
    goto L_487060_0;
    L_77e118_0: COVX(0x77e118);
    /* 77e118 lea eax, [esp + 0x14] */
    eax = (uint32_t)(esp + 0x14u);
    /* 77e11c lea ecx, [esp + 8] */
    ecx = (uint32_t)(esp + 0x8u);
    /* 77e120 mov edx, ebx */
    edx = ebx;
    /* 77e122 call 0x427330 */
    esp -= 4; wr32(g + esp, 0x77e127u);
    goto L_427330_0;
    L_77e10a_0: COVX(0x77e10a);
    /* 77e10a fld dword ptr [0x89e8b4] */
    const double t337 = (double)ldf(g + (uint32_t)(0x89e8b4u));
    /* 77e110 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t337);
    /* 77e114 jmp 0x77e118 */
    goto L_77e118_0;
    L_4870c8_0: COVX(0x4870c8);
    /* 4870c8 fld dword ptr [esi] */
    const double t338 = (double)ldf(g + (uint32_t)(esi));
    /* 4870ca fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t338);
    /* 4870ce fld dword ptr [esi + 4] */
    const double t339 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4870d1 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t339);
    /* 4870d5 fld dword ptr [esi + 8] */
    const double t340 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4870d8 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t340);
    /* 4870dc fld dword ptr [esi + 0x1c] */
    const double t341 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 4870df fmul dword ptr [esi + 0x10] */
    const double t342 = R(t341 * (double)ldf(g + (uint32_t)(esi + 0x10u)));
    /* 4870e2 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t342);
    /* 4870e6 fld dword ptr [esp + 0x14] */
    const double t343 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4870ea fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t343);
    /* 4870ee fld dword ptr [esi + 0x10] */
    const double t344 = (double)ldf(g + (uint32_t)(esi + 0x10u));
    /* 4870f1 fmul dword ptr [esi + 0x18] */
    const double t345 = R(t344 * (double)ldf(g + (uint32_t)(esi + 0x18u)));
    /* 4870f4 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t345);
    /* 4870f8 fld dword ptr [esp + 0x14] */
    const double t346 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4870fc fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t346);
    /* 487100 fld dword ptr [esi + 0x14] */
    const double t347 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 487103 fmul dword ptr [esi + 0x10] */
    const double t348 = R(t347 * (double)ldf(g + (uint32_t)(esi + 0x10u)));
    /* 487106 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t348);
    /* 48710a fld dword ptr [esp + 0x14] */
    const double t349 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48710e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t349);
    /* 487111 call 0x42a8b0 */
    esp -= 4; wr32(g + esp, 0x487116u);
    goto L_42a8b0_0;
    L_487085_0: COVX(0x487085);
    /* 487085 fld dword ptr [edi] */
    const double t350 = (double)ldf(g + (uint32_t)(edi));
    /* 487087 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t350);
    /* 48708b fld dword ptr [edi + 4] */
    const double t351 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 48708e fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t351);
    /* 487092 fld dword ptr [edi + 8] */
    const double t352 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 487095 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t352);
    /* 487099 fld dword ptr [edi + 0x20] */
    const double t353 = (double)ldf(g + (uint32_t)(edi + 0x20u));
    /* 48709c fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t353);
    /* 4870a0 fld dword ptr [edi + 0x1c] */
    const double t354 = (double)ldf(g + (uint32_t)(edi + 0x1cu));
    /* 4870a3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t354);
    /* 4870a7 fld dword ptr [edi + 0x18] */
    const double t355 = (double)ldf(g + (uint32_t)(edi + 0x18u));
    /* 4870aa fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t355);
    /* 4870ad call 0x42a8b0 */
    esp -= 4; wr32(g + esp, 0x4870b2u);
    goto L_42a8b0_0;
    L_4ee414_0: COVX(0x4ee414);
    /* 4ee414 cmp dword ptr [0x1dcff08], 0 */
    const uint32_t t356 = rd32(g + (uint32_t)(0x1dcff08u));
    const uint32_t t357 = 0x0u;
    /* 4ee41b je 0x4ee484 */
    if (t356 == t357) {
    fl_z = (uint32_t)t356 == (uint32_t)t357; fl_s = ((int32_t)(uint32_t)(t356 - t357) < 0);
    goto L_4ee484_0;
    }
    fl_z = (uint32_t)t356 == (uint32_t)t357; fl_s = ((int32_t)(uint32_t)(t356 - t357) < 0);
    fl_a = t356; fl_b = t357;
    goto L_4ee41d_0;
    L_4ee3da_0: COVX(0x4ee3da);
    /* 4ee3da cmp dword ptr [esi + 0x1dcff50], 0 */
    const uint32_t t358 = rd32(g + (uint32_t)(esi + 0x1dcff50u));
    const uint32_t t359 = 0x0u;
    /* 4ee3e1 jne 0x4ee484 */
    if (t358 != t359) {
    fl_z = (uint32_t)t358 == (uint32_t)t359; fl_s = ((int32_t)(uint32_t)(t358 - t359) < 0);
    goto L_4ee484_0;
    }
    fl_z = (uint32_t)t358 == (uint32_t)t359; fl_s = ((int32_t)(uint32_t)(t358 - t359) < 0);
    fl_a = t358; fl_b = t359;
    goto L_4ee3e7_0;
    L_4ee5c7_0: COVX(0x4ee5c7);
    /* 4ee5c7 mov dword ptr [esi + 0x1dcff44], 0x31c7 */
    wr32(g + (uint32_t)(esi + 0x1dcff44u), 0x31c7u);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4ee5d1_0;
    L_4ee560_0: COVX(0x4ee560);
    /* 4ee560 cmp byte ptr [0x174afea], 0 */
    const uint32_t t360 = (uint32_t)g[(uint32_t)(0x174afeau)];
    const uint32_t t361 = 0x0u;
    /* 4ee567 jne 0x4ee5b1 */
    if ((uint8_t)t360 != (uint8_t)t361) {
    fl_z = (uint8_t)t360 == (uint8_t)t361; fl_s = ((int8_t)(uint8_t)(t360 - t361) < 0);
    goto L_4ee5b1_0;
    }
    fl_z = (uint8_t)t360 == (uint8_t)t361; fl_s = ((int8_t)(uint8_t)(t360 - t361) < 0);
    fl_a = t360; fl_b = t361;
    goto L_4ee569_0;
    L_4ee4e8_0: COVX(0x4ee4e8);
    /* 4ee4e8 movzx eax, word ptr [eax + 0x1defc18] */
    eax = rd16z(g + (uint32_t)(eax + 0x1defc18u));
    /* 4ee4ef sub eax, 0x1e */
    const uint32_t t362 = (uint32_t)(eax - 0x1eu);
    const uint32_t t363 = eax;
    eax = t362;
    /* 4ee4f2 test eax, eax */
    const uint32_t t364 = (eax & eax);
    /* 4ee4f4 jg 0x4ee51c */
    if ((int32_t)t364 > 0) {
    fl_z = t364 == 0; fl_s = ((int32_t)t364 < 0);
    goto L_4ee51c_0;
    }
    fl_z = t364 == 0; fl_s = ((int32_t)t364 < 0);
    fl_r = t364;
    goto L_4ee4f6_0;
    L_4ec59f_0: COVX(0x4ec59f);
    /* 4ec59f push 0x1dcff1c */
    const uint32_t t365 = 0x1dcff1cu;
    esp -= 4; wr32(g + esp, t365);
    /* 4ec5a4 fstp dword ptr [0x1dcff3c] */
    stf(g + (uint32_t)(0x1dcff3cu), (float)x[0]);
    /* 4ec5aa push 0x1dcff18 */
    const uint32_t t366 = 0x1dcff18u;
    esp -= 4; wr32(g + esp, t366);
    /* 4ec5af mov esi, 0x1dcff24 */
    esi = 0x1dcff24u;
    /* 4ec5b4 call 0x4f07c0 */
    esp -= 4; wr32(g + esp, 0x4ec5b9u);
    goto L_4f07c0_0;
    L_4f0900_0: COVX(0x4f0900);
    /* 4f0900 fld dword ptr [0x8af004] */
    const double t367 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4f0906 push ebx */
    const uint32_t t368 = ebx;
    esp -= 4; wr32(g + esp, t368);
    /* 4f0907 mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 4f090d fst dword ptr [edi] */
    stf(g + (uint32_t)(edi), (float)t367);
    /* 4f090f push ebp */
    const uint32_t t369 = ebp;
    esp -= 4; wr32(g + esp, t369);
    /* 4f0910 fstp dword ptr [edi + 4] */
    stf(g + (uint32_t)(edi + 0x4u), (float)t367);
    /* 4f0913 fld dword ptr [0xb087cc] */
    const double t370 = (double)ldf(g + (uint32_t)(0xb087ccu));
    /* 4f0919 mov ebp, dword ptr [esp + 0xc] */
    ebp = rd32(g + (uint32_t)(esp + 0xcu));
    /* 4f091d push esi */
    const uint32_t t371 = esi;
    esp -= 4; wr32(g + esp, t371);
    /* 4f091e fstp dword ptr [edi + 8] */
    stf(g + (uint32_t)(edi + 0x8u), (float)t370);
    /* 4f0921 lea esi, [ebx + 0x30] */
    esi = (uint32_t)(ebx + 0x30u);
    /* 4f0924 cmp esi, dword ptr [0x2670588] */
    const uint32_t t372 = esi;
    const uint32_t t373 = rd32(g + (uint32_t)(0x2670588u));
    /* 4f092a ja 0x4f0940 */
    if (t372 > t373) {
    fl_z = (uint32_t)t372 == (uint32_t)t373; fl_s = ((int32_t)(uint32_t)(t372 - t373) < 0);
    goto L_4f0940_0;
    }
    fl_z = (uint32_t)t372 == (uint32_t)t373; fl_s = ((int32_t)(uint32_t)(t372 - t373) < 0);
    fl_a = t372; fl_b = t373;
    goto L_4f092c_0;
    L_4ec5d1_0: COVX(0x4ec5d1);
    /* 4ec5d1 fld dword ptr [0x1dcff24] */
    const double t374 = (double)ldf(g + (uint32_t)(0x1dcff24u));
    /* 4ec5d7 fld dword ptr [0x1dcff3c] */
    const double t375 = (double)ldf(g + (uint32_t)(0x1dcff3cu));
    /* 4ec5dd add esp, 4 */
    const uint32_t t376 = (uint32_t)(esp + 0x4u);
    esp = t376;
    /* 4ec5e0 fld st(0) */
    /* 4ec5e2 fmulp st(2) */
    const double t377 = R(t374 * t375);
    /* 4ec5e4 fxch st(1) */
    /* 4ec5e6 fstp dword ptr [0x1dcff24] */
    stf(g + (uint32_t)(0x1dcff24u), (float)t377);
    /* 4ec5ec fld dword ptr [0x1dcff28] */
    const double t378 = (double)ldf(g + (uint32_t)(0x1dcff28u));
    /* 4ec5f2 fmul st(1) */
    const double t379 = R(t378 * t375);
    /* 4ec5f4 fstp dword ptr [0x1dcff28] */
    stf(g + (uint32_t)(0x1dcff28u), (float)t379);
    /* 4ec5fa fmul dword ptr [0x1dcff2c] */
    const double t380 = R(t375 * (double)ldf(g + (uint32_t)(0x1dcff2cu)));
    /* 4ec600 fstp dword ptr [0x1dcff2c] */
    stf(g + (uint32_t)(0x1dcff2cu), (float)t380);
    fl_z = t376 == 0; fl_s = ((int32_t)t376 < 0);
    goto L_4ec606_0;
    L_4f07c0_0: COVX(0x4f07c0);
    /* 4f07c0 sub esp, 0xc */
    const uint32_t t381 = (uint32_t)(esp - 0xcu);
    const uint32_t t382 = esp;
    esp = t381;
    /* 4f07c3 fld dword ptr [esi] */
    const double t383 = (double)ldf(g + (uint32_t)(esi));
    /* 4f07c5 fchs  */
    const double t384 = -t383;
    /* 4f07c7 fld dword ptr [esi + 8] */
    const double t385 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4f07ca fchs  */
    const double t386 = -t385;
    /* 4f07cc call 0x859b6a */
    { const double n0_ = t386; const double n1_ = t384; x[0] = n0_; x[1] = n1_; }
    CALL(sub_859b6a, 0x859b6au, 0x4f07d1u, 2, 1);
    /* 4f07d1 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 4f07d4 fld dword ptr [esp] */
    const double t387 = (double)ldf(g + (uint32_t)(esp));
    /* 4f07d7 fmul qword ptr [0x904db8] */
    const double t388 = R(t387 * ldd(g + (uint32_t)(0x904db8u)));
    /* 4f07dd call 0x8287c0 */
    { const double n0_ = t388; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x4f07e2u, 1, 0);
    /* 4f07e2 mov ecx, dword ptr [esp + 0x14] */
    ecx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4f07e6 mov dword ptr [ecx], eax */
    wr32(g + (uint32_t)(ecx), eax);
    /* 4f07e8 fld dword ptr [esi + 8] */
    const double t389 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4f07eb fld dword ptr [esi] */
    const double t390 = (double)ldf(g + (uint32_t)(esi));
    /* 4f07ed fmul st(0), st(0) */
    const double t391 = R(t390 * t390);
    /* 4f07ef fld st(1) */
    /* 4f07f1 fmulp st(2) */
    const double t392 = R(t389 * t389);
    /* 4f07f3 fadd st(1), st(0) */
    const double t393 = R(t392 + t391);
    /* 4f07f5 fldz  */
    /* 4f07f7 fcom st(2) */
    fccv = cmpcc(0.0, t393);
    /* 4f07f9 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f07fb fstp st(2) */
    /* 4f07fd test ah, 5 */
    /* 4f0800 jp 0x4f080d */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t391; const double n1_ = 0.0; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f080d_0;
    }
    { const double n0_ = t391; const double n1_ = 0.0; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f0802_0;
    L_4ec678_0: COVX(0x4ec678);
    /* 4ec678 add esp, 8 */
    const uint32_t t394 = (uint32_t)(esp + 0x8u);
    esp = t394;
    /* 4ec67b mov eax, esi */
    eax = esi;
    /* 4ec67d call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4ec682u);
    goto L_77fc30_0;
    L_4ec69c_0: COVX(0x4ec69c);
    /* 4ec69c fld dword ptr [0x1dcff24] */
    const double t395 = (double)ldf(g + (uint32_t)(0x1dcff24u));
    /* 4ec6a2 fld dword ptr [0x1dcff3c] */
    const double t396 = (double)ldf(g + (uint32_t)(0x1dcff3cu));
    /* 4ec6a8 add esp, 4 */
    const uint32_t t397 = (uint32_t)(esp + 0x4u);
    esp = t397;
    /* 4ec6ab fld st(0) */
    /* 4ec6ad fmulp st(2) */
    const double t398 = R(t395 * t396);
    /* 4ec6af fxch st(1) */
    /* 4ec6b1 fstp dword ptr [0x1dcff24] */
    stf(g + (uint32_t)(0x1dcff24u), (float)t398);
    /* 4ec6b7 fld dword ptr [0x1dcff28] */
    const double t399 = (double)ldf(g + (uint32_t)(0x1dcff28u));
    /* 4ec6bd fmul st(1) */
    const double t400 = R(t399 * t396);
    /* 4ec6bf fstp dword ptr [0x1dcff28] */
    stf(g + (uint32_t)(0x1dcff28u), (float)t400);
    /* 4ec6c5 fmul dword ptr [0x1dcff2c] */
    const double t401 = R(t396 * (double)ldf(g + (uint32_t)(0x1dcff2cu)));
    /* 4ec6cb fstp dword ptr [0x1dcff2c] */
    stf(g + (uint32_t)(0x1dcff2cu), (float)t401);
    /* 4ec6d1 jmp 0x4ec6f7 */
    fl_z = t397 == 0; fl_s = ((int32_t)t397 < 0);
    goto L_4ec6f7_0;
    L_4ec6e7_0: COVX(0x4ec6e7);
    /* 4ec6e7 add esp, 8 */
    const uint32_t t402 = (uint32_t)(esp + 0x8u);
    esp = t402;
    /* 4ec6ea mov eax, esi */
    eax = esi;
    /* 4ec6ec call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4ec6f1u);
    goto L_77fc30_0;
    L_4ecc30_0: COVX(0x4ecc30);
    /* 4ecc30 sub esp, 0x14 */
    const uint32_t t403 = (uint32_t)(esp - 0x14u);
    const uint32_t t404 = esp;
    esp = t403;
    /* 4ecc33 mov ecx, dword ptr [0x1dd92a0] */
    ecx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ecc39 push ebx */
    const uint32_t t405 = ebx;
    esp -= 4; wr32(g + esp, t405);
    /* 4ecc3a push ebp */
    const uint32_t t406 = ebp;
    esp -= 4; wr32(g + esp, t406);
    /* 4ecc3b push esi */
    const uint32_t t407 = esi;
    esp -= 4; wr32(g + esp, t407);
    /* 4ecc3c mov esi, dword ptr [ecx*4 + 0x1dea6c0] */
    esi = rd32(g + (uint32_t)(4*ecx + 0x1dea6c0u));
    /* 4ecc43 push edi */
    const uint32_t t408 = edi;
    esp -= 4; wr32(g + esp, t408);
    /* 4ecc44 mov dword ptr [esp + 0x14], ecx */
    wr32(g + (uint32_t)(esp + 0x14u), ecx);
    /* 4ecc48 test esi, esi */
    const uint32_t t409 = (esi & esi);
    /* 4ecc4a je 0x4ecd35 */
    if (t409 == 0) {
    fl_z = t409 == 0; fl_s = ((int32_t)t409 < 0);
    goto L_4ecd35_0;
    }
    fl_z = t409 == 0; fl_s = ((int32_t)t409 < 0);
    fl_r = t409;
    goto L_4ecc50_0;
    L_4eb9a7_0: COVX(0x4eb9a7);
    /* 4eb9a7 call 0x4ec920 */
    esp -= 4; wr32(g + esp, 0x4eb9acu);
    goto L_4ec920_0;
    L_4eb976_0: COVX(0x4eb976);
    /* 4eb976 call 0x4ec840 */
    esp -= 4; wr32(g + esp, 0x4eb97bu);
    goto L_4ec840_0;
    L_4f0000_0: COVX(0x4f0000);
    /* 4f0000 sub esp, 0x10 */
    const uint32_t t410 = (uint32_t)(esp - 0x10u);
    const uint32_t t411 = esp;
    esp = t410;
    /* 4f0003 mov ecx, dword ptr [edx + 0xc] */
    ecx = rd32(g + (uint32_t)(edx + 0xcu));
    /* 4f0006 mov eax, dword ptr [edx] */
    eax = rd32(g + (uint32_t)(edx));
    /* 4f0008 push esi */
    const uint32_t t412 = esi;
    esp -= 4; wr32(g + esp, t412);
    /* 4f0009 mov esi, dword ptr [ecx] */
    esi = rd32(g + (uint32_t)(ecx));
    /* 4f000b mov dword ptr [esp + 8], esi */
    wr32(g + (uint32_t)(esp + 0x8u), esi);
    /* 4f000f fld dword ptr [esp + 8] */
    const double t413 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4f0013 fsub dword ptr [eax] */
    const double t414 = R(t413 - (double)ldf(g + (uint32_t)(eax)));
    /* 4f0015 mov esi, dword ptr [ecx + 4] */
    esi = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4f0018 mov ecx, dword ptr [ecx + 8] */
    ecx = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4f001b mov dword ptr [esp + 0xc], esi */
    wr32(g + (uint32_t)(esp + 0xcu), esi);
    /* 4f001f fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t414);
    /* 4f0023 mov dword ptr [esp + 0x10], ecx */
    wr32(g + (uint32_t)(esp + 0x10u), ecx);
    /* 4f0027 fld dword ptr [esp + 0xc] */
    const double t415 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4f002b mov edx, dword ptr [edx + 4] */
    edx = rd32(g + (uint32_t)(edx + 0x4u));
    /* 4f002e fsub dword ptr [eax + 4] */
    const double t416 = R(t415 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4f0031 pop esi */
    const uint32_t t417 = rd32(g + esp);
    esp += 4;
    esi = t417;
    /* 4f0032 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t416);
    /* 4f0036 fld dword ptr [esp + 0xc] */
    const double t418 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4f003a fsub dword ptr [eax + 8] */
    const double t419 = R(t418 - (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4f003d fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t419);
    /* 4f0041 fld dword ptr [esp + 4] */
    const double t420 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 4f0045 fld dword ptr [esp + 8] */
    const double t421 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4f0049 fld dword ptr [esp + 0xc] */
    const double t422 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4f004d fld st(1) */
    /* 4f004f fmulp st(2) */
    const double t423 = R(t421 * t421);
    /* 4f0051 fxch st(1) */
    /* 4f0053 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t423);
    /* 4f0056 fld dword ptr [esp] */
    const double t424 = (double)ldf(g + (uint32_t)(esp));
    /* 4f0059 fld st(2) */
    /* 4f005b fmulp st(3) */
    const double t425 = R(t420 * t420);
    /* 4f005d fxch st(2) */
    /* 4f005f fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t425);
    /* 4f0062 fld dword ptr [esp] */
    const double t426 = (double)ldf(g + (uint32_t)(esp));
    /* 4f0065 faddp st(2) */
    const double t427 = R(t424 + t426);
    /* 4f0067 fmul st(0), st(0) */
    const double t428 = R(t422 * t422);
    /* 4f0069 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t428);
    /* 4f006c fadd dword ptr [esp] */
    const double t429 = R(t427 + (double)ldf(g + (uint32_t)(esp)));
    /* 4f006f fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t429);
    /* 4f0072 fld dword ptr [esp] */
    const double t430 = (double)ldf(g + (uint32_t)(esp));
    /* 4f0075 fld dword ptr [edx + 8] */
    const double t431 = (double)ldf(g + (uint32_t)(edx + 0x8u));
    /* 4f0078 fcompp  */
    fccv = cmpcc(t431, t430);
    /* 4f007a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f007c test ah, 0x41 */
    /* 4f007f jne 0x4f008a */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4f008a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4f0081_0;
    L_4f0718_0: COVX(0x4f0718);
    /* 4f0718 test eax, eax */
    const uint32_t t432 = (eax & eax);
    /* 4f071a jne 0x4f072a */
    if (t432 != 0) {
    fl_z = t432 == 0; fl_s = ((int32_t)t432 < 0);
    goto L_4f072a_0;
    }
    fl_z = t432 == 0; fl_s = ((int32_t)t432 < 0);
    fl_r = t432;
    goto L_4f071c_0;
    L_4f06b9_0: COVX(0x4f06b9);
    /* 4f06b9 mov eax, dword ptr [eax + 0x1dd01a8] */
    eax = rd32(g + (uint32_t)(eax + 0x1dd01a8u));
    /* 4f06bf lea ecx, [eax + 0x10] */
    ecx = (uint32_t)(eax + 0x10u);
    /* 4f06c2 lea edx, [eax + 0x28] */
    edx = (uint32_t)(eax + 0x28u);
    /* 4f06c5 add eax, 0x1c */
    const uint32_t t433 = (uint32_t)(eax + 0x1cu);
    eax = t433;
    /* 4f06c8 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 4f06cc mov eax, dword ptr [edi*4 + 0x1dea6c0] */
    eax = rd32(g + (uint32_t)(4*edi + 0x1dea6c0u));
    /* 4f06d3 add eax, 0x14 */
    const uint32_t t434 = (uint32_t)(eax + 0x14u);
    eax = t434;
    /* 4f06d6 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 4f06da lea eax, [esp + 8] */
    eax = (uint32_t)(esp + 0x8u);
    /* 4f06de mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4f06e2 mov dword ptr [esp + 0xc], edx */
    wr32(g + (uint32_t)(esp + 0xcu), edx);
    /* 4f06e6 call 0x4f02f0 */
    esp -= 4; wr32(g + esp, 0x4f06ebu);
    goto L_4f02f0_0;
    L_458dd9_0: COVX(0x458dd9);
    /* 458dd9 sub esp, 0x18 */
    const uint32_t t435 = (uint32_t)(esp - 0x18u);
    const uint32_t t436 = esp;
    esp = t435;
    /* 458ddc fld dword ptr [esp + 0x4c] */
    const double t437 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 458de0 fld st(0) */
    /* 458de2 fld qword ptr [0x904e98] */
    const double t438 = ldd(g + (uint32_t)(0x904e98u));
    /* 458de8 fmul st(1), st(0) */
    const double t439 = R(t437 * t438);
    /* 458dea fxch st(1) */
    /* 458dec fsubr dword ptr [esp + 0x2c] */
    const double t440 = R((double)ldf(g + (uint32_t)(esp + 0x2cu)) - t439);
    /* 458df0 fxch st(1) */
    /* 458df2 fxch st(2) */
    /* 458df4 fxch st(1) */
    /* 458df6 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t440);
    /* 458dfa fld dword ptr [esp + 0x28] */
    const double t441 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 458dfe fld dword ptr [esp + 0x48] */
    const double t442 = (double)ldf(g + (uint32_t)(esp + 0x48u));
    /* 458e02 fld st(0) */
    /* 458e04 fmulp st(4) */
    const double t443 = R(t438 * t442);
    /* 458e06 fxch st(1) */
    /* 458e08 fsubrp st(3) */
    const double t444 = R(t441 - t443);
    /* 458e0a fxch st(2) */
    /* 458e0c fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t444);
    /* 458e10 fld1  */
    /* 458e12 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)1.0);
    /* 458e16 fld dword ptr [0x8af004] */
    const double t445 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 458e1c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t445);
    /* 458e20 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t437);
    /* 458e24 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t442);
    /* 458e28 fld dword ptr [esp + 0x18] */
    const double t446 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 458e2c fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t446);
    /* 458e30 fld dword ptr [esp + 0x1c] */
    const double t447 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 458e34 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t447);
    /* 458e37 call 0x420210 */
    esp -= 4; wr32(g + esp, 0x458e3cu);
    goto L_420210_0;
    L_458cd3_0: COVX(0x458cd3);
    /* 458cd3 fxch st(1) */
    { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_458cd5_0;
    L_458c91_0: COVX(0x458c91);
    /* 458c91 fld st(2) */
    /* 458c93 fld dword ptr [0x1945848] */
    const double t448 = (double)ldf(g + (uint32_t)(0x1945848u));
    /* 458c99 fucom st(1) */
    fccv = cmpcc(t448, x[2]);
    /* 458c9b fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458c9d fstp st(1) */
    /* 458c9f test ah, 0x44 */
    /* 458ca2 jnp 0x458cbd */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t448; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458cbd_0;
    }
    { const double n0_ = t448; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458ca4_0;
    L_4ee180_0: COVX(0x4ee180);
    /* 4ee180 sub esp, 0x18 */
    const uint32_t t449 = (uint32_t)(esp - 0x18u);
    const uint32_t t450 = esp;
    esp = t449;
    /* 4ee183 fld dword ptr [esp + 0x4c] */
    const double t451 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 4ee187 fld st(0) */
    /* 4ee189 fld qword ptr [0x904e98] */
    const double t452 = ldd(g + (uint32_t)(0x904e98u));
    /* 4ee18f fmul st(1), st(0) */
    const double t453 = R(t451 * t452);
    /* 4ee191 fxch st(1) */
    /* 4ee193 fsubr dword ptr [esp + 0x2c] */
    const double t454 = R((double)ldf(g + (uint32_t)(esp + 0x2cu)) - t453);
    /* 4ee197 fxch st(1) */
    /* 4ee199 fxch st(2) */
    /* 4ee19b fxch st(1) */
    /* 4ee19d fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t454);
    /* 4ee1a1 fld dword ptr [esp + 0x28] */
    const double t455 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 4ee1a5 fld dword ptr [esp + 0x48] */
    const double t456 = (double)ldf(g + (uint32_t)(esp + 0x48u));
    /* 4ee1a9 fld st(0) */
    /* 4ee1ab fmulp st(4) */
    const double t457 = R(t452 * t456);
    /* 4ee1ad fxch st(1) */
    /* 4ee1af fsubrp st(3) */
    const double t458 = R(t455 - t457);
    /* 4ee1b1 fxch st(2) */
    /* 4ee1b3 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t458);
    /* 4ee1b7 fld1  */
    /* 4ee1b9 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)1.0);
    /* 4ee1bd fld dword ptr [0x8af004] */
    const double t459 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4ee1c3 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t459);
    /* 4ee1c7 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t451);
    /* 4ee1cb fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t456);
    /* 4ee1cf fld dword ptr [esp + 0x18] */
    const double t460 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ee1d3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t460);
    /* 4ee1d7 fld dword ptr [esp + 0x1c] */
    const double t461 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ee1db fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t461);
    /* 4ee1de call 0x420210 */
    esp -= 4; wr32(g + esp, 0x4ee1e3u);
    goto L_420210_0;
    L_4ee29f_0: COVX(0x4ee29f);
    /* 4ee29f sub esp, 0x18 */
    const uint32_t t462 = (uint32_t)(esp - 0x18u);
    const uint32_t t463 = esp;
    esp = t462;
    /* 4ee2a2 fld dword ptr [esp + 0x4c] */
    const double t464 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 4ee2a6 fld st(0) */
    /* 4ee2a8 fld qword ptr [0x904e98] */
    const double t465 = ldd(g + (uint32_t)(0x904e98u));
    /* 4ee2ae fmul st(1), st(0) */
    const double t466 = R(t464 * t465);
    /* 4ee2b0 fxch st(1) */
    /* 4ee2b2 fsubr dword ptr [esp + 0x2c] */
    const double t467 = R((double)ldf(g + (uint32_t)(esp + 0x2cu)) - t466);
    /* 4ee2b6 fxch st(1) */
    /* 4ee2b8 fxch st(2) */
    /* 4ee2ba fxch st(1) */
    /* 4ee2bc fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t467);
    /* 4ee2c0 fld dword ptr [esp + 0x28] */
    const double t468 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 4ee2c4 fld dword ptr [esp + 0x48] */
    const double t469 = (double)ldf(g + (uint32_t)(esp + 0x48u));
    /* 4ee2c8 fld st(0) */
    /* 4ee2ca fmulp st(4) */
    const double t470 = R(t465 * t469);
    /* 4ee2cc fxch st(1) */
    /* 4ee2ce fsubrp st(3) */
    const double t471 = R(t468 - t470);
    /* 4ee2d0 fxch st(2) */
    /* 4ee2d2 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t471);
    /* 4ee2d6 fld1  */
    /* 4ee2d8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)1.0);
    /* 4ee2dc fld dword ptr [0x8af004] */
    const double t472 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4ee2e2 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t472);
    /* 4ee2e6 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t464);
    /* 4ee2ea fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t469);
    /* 4ee2ee fld dword ptr [esp + 0x18] */
    const double t473 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ee2f2 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t473);
    /* 4ee2f6 fld dword ptr [esp + 0x1c] */
    const double t474 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ee2fa fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t474);
    /* 4ee2fd call 0x420210 */
    esp -= 4; wr32(g + esp, 0x4ee302u);
    goto L_420210_0;
    L_427330_0: COVX(0x427330);
    /* 427330 push ebp */
    const uint32_t t475 = ebp;
    esp -= 4; wr32(g + esp, t475);
    /* 427331 mov ebp, esp */
    ebp = esp;
    /* 427333 and esp, 0xfffffff8 */
    const uint32_t t476 = (uint32_t)(esp & 0xfffffff8u);
    esp = t476;
    /* 427336 sub esp, 0x64 */
    const uint32_t t477 = (uint32_t)(esp - 0x64u);
    const uint32_t t478 = esp;
    esp = t477;
    /* 427339 fld dword ptr [edx] */
    const double t479 = (double)ldf(g + (uint32_t)(edx));
    /* 42733b push ebx */
    const uint32_t t480 = ebx;
    esp -= 4; wr32(g + esp, t480);
    /* 42733c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t479);
    /* 427340 lea ebx, [esp + 0x28] */
    ebx = (uint32_t)(esp + 0x28u);
    /* 427344 fld dword ptr [edx + 4] */
    const double t481 = (double)ldf(g + (uint32_t)(edx + 0x4u));
    /* 427347 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t481);
    /* 42734b fld dword ptr [edx + 8] */
    const double t482 = (double)ldf(g + (uint32_t)(edx + 0x8u));
    /* 42734e fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t482);
    /* 427352 fld dword ptr [ecx] */
    const double t483 = (double)ldf(g + (uint32_t)(ecx));
    /* 427354 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t483);
    /* 427358 fld dword ptr [ecx + 4] */
    const double t484 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 42735b fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t484);
    /* 42735f fld dword ptr [ecx + 8] */
    const double t485 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 427362 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 427366 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t485);
    /* 42736a fld dword ptr [eax] */
    const double t486 = (double)ldf(g + (uint32_t)(eax));
    /* 42736c fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t486);
    /* 427370 fld dword ptr [eax + 4] */
    const double t487 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 427373 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t487);
    /* 427377 fld dword ptr [eax + 8] */
    const double t488 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 42737a lea eax, [esp + 4] */
    eax = (uint32_t)(esp + 0x4u);
    /* 42737e push eax */
    const uint32_t t489 = eax;
    esp -= 4; wr32(g + esp, t489);
    /* 42737f fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t488);
    /* 427383 push ecx */
    const uint32_t t490 = ecx;
    esp -= 4; wr32(g + esp, t490);
    /* 427384 lea eax, [esp + 0x24] */
    eax = (uint32_t)(esp + 0x24u);
    /* 427388 call 0x427aa0 */
    esp -= 4; wr32(g + esp, 0x42738du);
    goto L_427aa0_0;
    L_77e127_0: COVX(0x77e127);
    /* 77e127 mov edi, dword ptr [ebx + 0x18] */
    edi = rd32(g + (uint32_t)(ebx + 0x18u));
    /* 77e12a neg edi */
    const uint32_t t491 = (uint32_t)(0u - edi);
    edi = t491;
    /* 77e12c lea esi, [esp + 0x20] */
    esi = (uint32_t)(esp + 0x20u);
    /* 77e130 call 0x426de0 */
    esp -= 4; wr32(g + esp, 0x77e135u);
    goto L_426de0_0;
    L_42a8b0_0: COVX(0x42a8b0);
    /* 42a8b0 push ecx */
    const uint32_t t492 = ecx;
    esp -= 4; wr32(g + esp, t492);
    /* 42a8b1 fld dword ptr [esp + 8] */
    const double t493 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42a8b5 fld qword ptr [0x905028] */
    const double t494 = ldd(g + (uint32_t)(0x905028u));
    /* 42a8bb fnstcw word ptr [esp + 8] */
    wr16(g + (uint32_t)(esp + 0x8u), X86C_FNSTCW());
    /* 42a8bf movzx eax, word ptr [esp + 8] */
    eax = rd16z(g + (uint32_t)(esp + 0x8u));
    /* 42a8c4 fmul st(1), st(0) */
    const double t495 = R(t493 * t494);
    /* 42a8c6 or eax, 0xc00 */
    const uint32_t t496 = (uint32_t)(eax | 0xc00u);
    eax = t496;
    /* 42a8cb fxch st(1) */
    /* 42a8cd mov dword ptr [esp], eax */
    wr32(g + (uint32_t)(esp), eax);
    /* 42a8d0 fldcw word ptr [esp] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp)));
    /* 42a8d3 fistp dword ptr [esp] */
    wr32(g + (uint32_t)(esp), X86C_FIST32(t495));
    /* 42a8d6 mov al, byte ptr [esp] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp)]) & 0xFFu) << 0);
    /* 42a8d9 mov byte ptr [esp], al */
    wr8(g + (uint32_t)(esp), (u8)(((eax >> 0) & 0xFFu)));
    /* 42a8dc mov byte ptr [esp + 3], 0xff */
    wr8(g + (uint32_t)(esp + 0x3u), (u8)(0xffu));
    /* 42a8e1 fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 42a8e5 fld dword ptr [esp + 0xc] */
    const double t497 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 42a8e9 fnstcw word ptr [esp + 8] */
    wr16(g + (uint32_t)(esp + 0x8u), X86C_FNSTCW());
    /* 42a8ed fmul st(1) */
    X86C_RCSYNC();
    const double t498 = R(t497 * t494);
    /* 42a8ef movzx eax, word ptr [esp + 8] */
    eax = rd16z(g + (uint32_t)(esp + 0x8u));
    /* 42a8f4 or eax, 0xc00 */
    const uint32_t t499 = (uint32_t)(eax | 0xc00u);
    eax = t499;
    /* 42a8f9 mov dword ptr [esp + 0xc], eax */
    wr32(g + (uint32_t)(esp + 0xcu), eax);
    /* 42a8fd fldcw word ptr [esp + 0xc] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0xcu)));
    /* 42a901 fistp dword ptr [esp + 0xc] */
    wr32(g + (uint32_t)(esp + 0xcu), X86C_FIST32(t498));
    /* 42a905 mov cl, byte ptr [esp + 0xc] */
    ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0xcu)]) & 0xFFu) << 0);
    /* 42a909 mov byte ptr [esp + 1], cl */
    wr8(g + (uint32_t)(esp + 0x1u), (u8)(((ecx >> 0) & 0xFFu)));
    /* 42a90d fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 42a911 fmul dword ptr [esp + 0x10] */
    X86C_RCSYNC();
    const double t500 = R(t494 * (double)ldf(g + (uint32_t)(esp + 0x10u)));
    /* 42a915 fnstcw word ptr [esp + 8] */
    wr16(g + (uint32_t)(esp + 0x8u), X86C_FNSTCW());
    /* 42a919 movzx eax, word ptr [esp + 8] */
    eax = rd16z(g + (uint32_t)(esp + 0x8u));
    /* 42a91e or eax, 0xc00 */
    const uint32_t t501 = (uint32_t)(eax | 0xc00u);
    eax = t501;
    /* 42a923 mov dword ptr [esp + 0xc], eax */
    wr32(g + (uint32_t)(esp + 0xcu), eax);
    /* 42a927 fldcw word ptr [esp + 0xc] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0xcu)));
    /* 42a92b fistp dword ptr [esp + 0xc] */
    wr32(g + (uint32_t)(esp + 0xcu), X86C_FIST32(t500));
    /* 42a92f mov dl, byte ptr [esp + 0xc] */
    edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0xcu)]) & 0xFFu) << 0);
    /* 42a933 mov byte ptr [esp + 2], dl */
    wr8(g + (uint32_t)(esp + 0x2u), (u8)(((edx >> 0) & 0xFFu)));
    /* 42a937 mov eax, dword ptr [esp] */
    eax = rd32(g + (uint32_t)(esp));
    /* 42a93a fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 42a93e push eax */
    const uint32_t t502 = eax;
    esp -= 4; wr32(g + esp, t502);
    /* 42a93f call 0x41f5c0 */
    X86C_RCSYNC();
    esp -= 4; wr32(g + esp, 0x42a944u);
    goto L_41f5c0_0;
    L_487116_0: COVX(0x487116);
    /* 487116 fld dword ptr [esi + 0x1c] */
    const double t503 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 487119 fmul dword ptr [esi + 0xc] */
    const double t504 = R(t503 * (double)ldf(g + (uint32_t)(esi + 0xcu)));
    /* 48711c fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t504);
    /* 487120 fld dword ptr [esp + 0x14] */
    const double t505 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 487124 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t505);
    /* 487128 fld dword ptr [esi + 0x18] */
    const double t506 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 48712b fmul dword ptr [esi + 0xc] */
    const double t507 = R(t506 * (double)ldf(g + (uint32_t)(esi + 0xcu)));
    /* 48712e fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t507);
    /* 487132 fld dword ptr [esp + 0x14] */
    const double t508 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 487136 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t508);
    /* 48713a fld dword ptr [esi + 0x14] */
    const double t509 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 48713d fmul dword ptr [esi + 0xc] */
    const double t510 = R(t509 * (double)ldf(g + (uint32_t)(esi + 0xcu)));
    /* 487140 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t510);
    /* 487144 fld dword ptr [esp + 0x14] */
    const double t511 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    { const double n0_ = t511; x[0] = n0_; }
    goto L_487148_0;
    L_4870b2_0: COVX(0x4870b2);
    /* 4870b2 fld dword ptr [edi + 0x14] */
    const double t512 = (double)ldf(g + (uint32_t)(edi + 0x14u));
    /* 4870b5 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t512);
    /* 4870b9 fld dword ptr [edi + 0x10] */
    const double t513 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 4870bc fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t513);
    /* 4870c0 fld dword ptr [edi + 0xc] */
    const double t514 = (double)ldf(g + (uint32_t)(edi + 0xcu));
    /* 4870c3 jmp 0x487148 */
    { const double n0_ = t514; x[0] = n0_; }
    goto L_487148_0;
    L_4ee484_0: COVX(0x4ee484);
    /* 4ee484 pop edi */
    const uint32_t t515 = rd32(g + esp);
    esp += 4;
    edi = t515;
    /* 4ee485 pop esi */
    const uint32_t t516 = rd32(g + esp);
    esp += 4;
    esi = t516;
    /* 4ee486 pop ebx */
    const uint32_t t517 = rd32(g + esp);
    esp += 4;
    ebx = t517;
    /* 4ee487 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee41d_0: COVX(0x4ee41d);
    /* 4ee41d cmp byte ptr [ebx + 0x174afff], 0 */
    const uint32_t t518 = (uint32_t)g[(uint32_t)(ebx + 0x174afffu)];
    const uint32_t t519 = 0x0u;
    /* 4ee424 je 0x4ee484 */
    if ((uint8_t)t518 == (uint8_t)t519) {
    fl_z = (uint8_t)t518 == (uint8_t)t519; fl_s = ((int8_t)(uint8_t)(t518 - t519) < 0);
    goto L_4ee484_0;
    }
    fl_z = (uint8_t)t518 == (uint8_t)t519; fl_s = ((int8_t)(uint8_t)(t518 - t519) < 0);
    fl_a = t518; fl_b = t519;
    goto L_4ee426_0;
    L_4ee3e7_0: COVX(0x4ee3e7);
    /* 4ee3e7 mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee3ed mov ecx, ebx */
    ecx = ebx;
    /* 4ee3ef call 0x4ebd30 */
    esp -= 4; wr32(g + esp, 0x4ee3f4u);
    goto L_4ebd30_0;
    L_4ee5d1_0: COVX(0x4ee5d1);
    /* 4ee5d1 mov dword ptr [esi + 0x1dcff48], 0x4000 */
    wr32(g + (uint32_t)(esi + 0x1dcff48u), 0x4000u);
    goto L_4ee5db_0;
    L_4ee569_0: COVX(0x4ee569);
    /* 4ee569 fld qword ptr [0x906188] */
    const double t520 = ldd(g + (uint32_t)(0x906188u));
    /* 4ee56f call 0x859a70 */
    { const double n0_ = t520; x[0] = n0_; }
    CALL(sub_859a70, 0x859a70u, 0x4ee574u, 1, 1);
    /* 4ee574 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 4ee578 fld dword ptr [esp + 0xc] */
    const double t521 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ee57c fmul qword ptr [0x904e98] */
    const double t522 = R(t521 * ldd(g + (uint32_t)(0x904e98u)));
    /* 4ee582 call 0x86c060 */
    { const double n0_ = t522; x[0] = n0_; }
    CALL(sub_86c060, 0x86c060u, 0x4ee587u, 1, 1);
    /* 4ee587 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 4ee58b fld dword ptr [esp + 0xc] */
    const double t523 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ee58f fmul qword ptr [0x904db8] */
    const double t524 = R(t523 * ldd(g + (uint32_t)(0x904db8u)));
    /* 4ee595 call 0x8287c0 */
    { const double n0_ = t524; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x4ee59au, 1, 0);
    /* 4ee59a mov dword ptr [esp + 0xc], eax */
    wr32(g + (uint32_t)(esp + 0xcu), eax);
    /* 4ee59e fild dword ptr [esp + 0xc] */
    const double t525 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0xcu));
    /* 4ee5a2 fadd st(0), st(0) */
    const double t526 = R(t525 + t525);
    /* 4ee5a4 call 0x8287c0 */
    { const double n0_ = t526; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x4ee5a9u, 1, 0);
    /* 4ee5a9 mov dword ptr [esi + 0x1dcff44], eax */
    wr32(g + (uint32_t)(esi + 0x1dcff44u), eax);
    /* 4ee5af jmp 0x4ee5d1 */
    goto L_4ee5d1_0;
    L_4ee4f6_0: COVX(0x4ee4f6);
    /* 4ee4f6 mov ecx, ebx */
    ecx = ebx;
    /* 4ee4f8 call 0x4edc60 */
    esp -= 4; wr32(g + esp, 0x4ee4fdu);
    goto L_4edc60_0;
    L_4ec5b9_0: COVX(0x4ec5b9);
    /* 4ec5b9 add esp, 8 */
    const uint32_t t527 = (uint32_t)(esp + 0x8u);
    esp = t527;
    /* 4ec5bc pop edi */
    const uint32_t t528 = rd32(g + esp);
    esp += 4;
    edi = t528;
    /* 4ec5bd pop esi */
    const uint32_t t529 = rd32(g + esp);
    esp += 4;
    esi = t529;
    /* 4ec5be mov esp, ebp */
    esp = ebp;
    /* 4ec5c0 pop ebp */
    const uint32_t t530 = rd32(g + esp);
    esp += 4;
    ebp = t530;
    /* 4ec5c1 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0940_0: COVX(0x4f0940);
    /* 4f0940 test ebx, ebx */
    const uint32_t t531 = (ebx & ebx);
    /* 4f0942 je 0x4f095b */
    if (t531 == 0) {
    fl_z = t531 == 0; fl_s = ((int32_t)t531 < 0);
    fl_r = t531;
    goto L_4f095b_0;
    }
    fl_z = t531 == 0; fl_s = ((int32_t)t531 < 0);
    fl_r = t531;
    goto L_4f0944_0;
    L_4f092c_0: COVX(0x4f092c);
    /* 4f092c push 0x30 */
    const uint32_t t532 = 0x30u;
    esp -= 4; wr32(g + esp, t532);
    /* 4f092e push ebx */
    const uint32_t t533 = ebx;
    esp -= 4; wr32(g + esp, t533);
    /* 4f092f push esi */
    const uint32_t t534 = esi;
    esp -= 4; wr32(g + esp, t534);
    /* 4f0930 call 0x7a62f0 */
    CALL(sub_7a62f0, 0x7a62f0u, 0x4f0935u, 0, 0);
    /* 4f0935 mov ebx, esi */
    ebx = esi;
    /* 4f0937 add esp, 0xc */
    const uint32_t t535 = (uint32_t)(esp + 0xcu);
    esp = t535;
    /* 4f093a mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    fl_z = t535 == 0; fl_s = ((int32_t)t535 < 0);
    goto L_4f0940_0;
    L_4ec606_0: COVX(0x4ec606);
    /* 4ec606 fld dword ptr [0x1dcff0c] */
    const double t536 = (double)ldf(g + (uint32_t)(0x1dcff0cu));
    /* 4ec60c mov eax, dword ptr [0x1dcff0c] */
    eax = rd32(g + (uint32_t)(0x1dcff0cu));
    /* 4ec611 fadd dword ptr [0x1dcff24] */
    const double t537 = R(t536 + (double)ldf(g + (uint32_t)(0x1dcff24u)));
    /* 4ec617 mov ecx, dword ptr [0x1dcff10] */
    ecx = rd32(g + (uint32_t)(0x1dcff10u));
    /* 4ec61d mov edx, dword ptr [0x1dcff14] */
    edx = rd32(g + (uint32_t)(0x1dcff14u));
    /* 4ec623 mov dword ptr [0x1dcff30], eax */
    wr32(g + (uint32_t)(0x1dcff30u), eax);
    /* 4ec628 fstp dword ptr [0x1dcff30] */
    stf(g + (uint32_t)(0x1dcff30u), (float)t537);
    /* 4ec62e mov dword ptr [0x1dcff34], ecx */
    wr32(g + (uint32_t)(0x1dcff34u), ecx);
    /* 4ec634 fld dword ptr [0x1dcff34] */
    const double t538 = (double)ldf(g + (uint32_t)(0x1dcff34u));
    /* 4ec63a mov dword ptr [0x1dcff38], edx */
    wr32(g + (uint32_t)(0x1dcff38u), edx);
    /* 4ec640 fadd dword ptr [0x1dcff28] */
    const double t539 = R(t538 + (double)ldf(g + (uint32_t)(0x1dcff28u)));
    /* 4ec646 fstp dword ptr [0x1dcff34] */
    stf(g + (uint32_t)(0x1dcff34u), (float)t539);
    /* 4ec64c fld dword ptr [0x1dcff38] */
    const double t540 = (double)ldf(g + (uint32_t)(0x1dcff38u));
    /* 4ec652 fadd dword ptr [0x1dcff2c] */
    const double t541 = R(t540 + (double)ldf(g + (uint32_t)(0x1dcff2cu)));
    /* 4ec658 fstp dword ptr [0x1dcff38] */
    stf(g + (uint32_t)(0x1dcff38u), (float)t541);
    /* 4ec65e pop edi */
    const uint32_t t542 = rd32(g + esp);
    esp += 4;
    edi = t542;
    /* 4ec65f pop esi */
    const uint32_t t543 = rd32(g + esp);
    esp += 4;
    esi = t543;
    /* 4ec660 mov esp, ebp */
    esp = ebp;
    /* 4ec662 pop ebp */
    const uint32_t t544 = rd32(g + esp);
    esp += 4;
    ebp = t544;
    /* 4ec663 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f080d_0: COVX(0x4f080d);
    /* 4f080d fstp st(0) */
    { const double n0_ = x[1]; x[0] = n0_; }
    goto L_4f080f_0;
    L_4f0802_0: COVX(0x4f0802);
    /* 4f0802 fstp st(1) */
    /* 4f0804 fld dword ptr [esi + 8] */
    const double t545 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4f0807 fmul st(0), st(0) */
    const double t546 = R(t545 * t545);
    /* 4f0809 faddp st(1) */
    const double t547 = R(x[0] + t546);
    /* 4f080b jmp 0x4f080f */
    { const double n0_ = t547; x[0] = n0_; }
    goto L_4f080f_0;
    L_4ec682_0: COVX(0x4ec682);
    /* 4ec682 fstp dword ptr [0x1dcff3c] */
    stf(g + (uint32_t)(0x1dcff3cu), (float)x[0]);
    /* 4ec688 jmp 0x4ec606 */
    goto L_4ec606_0;
    L_4ec6f7_0: COVX(0x4ec6f7);
    /* 4ec6f7 fld dword ptr [0x1dcff30] */
    const double t548 = (double)ldf(g + (uint32_t)(0x1dcff30u));
    /* 4ec6fd mov eax, dword ptr [0x1dcff30] */
    eax = rd32(g + (uint32_t)(0x1dcff30u));
    /* 4ec702 fsub dword ptr [0x1dcff24] */
    const double t549 = R(t548 - (double)ldf(g + (uint32_t)(0x1dcff24u)));
    /* 4ec708 mov ecx, dword ptr [0x1dcff34] */
    ecx = rd32(g + (uint32_t)(0x1dcff34u));
    /* 4ec70e mov edx, dword ptr [0x1dcff38] */
    edx = rd32(g + (uint32_t)(0x1dcff38u));
    /* 4ec714 mov dword ptr [0x1dcff0c], eax */
    wr32(g + (uint32_t)(0x1dcff0cu), eax);
    /* 4ec719 fstp dword ptr [0x1dcff0c] */
    stf(g + (uint32_t)(0x1dcff0cu), (float)t549);
    /* 4ec71f mov dword ptr [0x1dcff10], ecx */
    wr32(g + (uint32_t)(0x1dcff10u), ecx);
    /* 4ec725 fld dword ptr [0x1dcff10] */
    const double t550 = (double)ldf(g + (uint32_t)(0x1dcff10u));
    /* 4ec72b mov dword ptr [0x1dcff14], edx */
    wr32(g + (uint32_t)(0x1dcff14u), edx);
    /* 4ec731 fsub dword ptr [0x1dcff28] */
    const double t551 = R(t550 - (double)ldf(g + (uint32_t)(0x1dcff28u)));
    /* 4ec737 fstp dword ptr [0x1dcff10] */
    stf(g + (uint32_t)(0x1dcff10u), (float)t551);
    /* 4ec73d fld dword ptr [0x1dcff14] */
    const double t552 = (double)ldf(g + (uint32_t)(0x1dcff14u));
    /* 4ec743 fsub dword ptr [0x1dcff2c] */
    const double t553 = R(t552 - (double)ldf(g + (uint32_t)(0x1dcff2cu)));
    /* 4ec749 fstp dword ptr [0x1dcff14] */
    stf(g + (uint32_t)(0x1dcff14u), (float)t553);
    goto L_4ec74f_0;
    L_4ec6f1_0: COVX(0x4ec6f1);
    /* 4ec6f1 fstp dword ptr [0x1dcff3c] */
    stf(g + (uint32_t)(0x1dcff3cu), (float)x[0]);
    goto L_4ec6f7_0;
    L_4ecd35_0: COVX(0x4ecd35);
    /* 4ecd35 pop edi */
    const uint32_t t554 = rd32(g + esp);
    esp += 4;
    edi = t554;
    /* 4ecd36 pop esi */
    const uint32_t t555 = rd32(g + esp);
    esp += 4;
    esi = t555;
    /* 4ecd37 pop ebp */
    const uint32_t t556 = rd32(g + esp);
    esp += 4;
    ebp = t556;
    /* 4ecd38 pop ebx */
    const uint32_t t557 = rd32(g + esp);
    esp += 4;
    ebx = t557;
    /* 4ecd39 add esp, 0x14 */
    const uint32_t t558 = (uint32_t)(esp + 0x14u);
    esp = t558;
    /* 4ecd3c ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ecc50_0: COVX(0x4ecc50);
    /* 4ecc50 movsx eax, word ptr [0x1934b70] */
    eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1934b70u));
    /* 4ecc57 add eax, -0x46 */
    const uint32_t t559 = (uint32_t)(eax + 0xffffffbau);
    eax = t559;
    /* 4ecc5a cmp eax, 1 */
    const uint32_t t560 = eax;
    const uint32_t t561 = 0x1u;
    /* 4ecc5d jbe 0x4ecd35 */
    if (t560 <= t561) {
    fl_z = (uint32_t)t560 == (uint32_t)t561; fl_s = ((int32_t)(uint32_t)(t560 - t561) < 0);
    goto L_4ecd35_0;
    }
    fl_z = (uint32_t)t560 == (uint32_t)t561; fl_s = ((int32_t)(uint32_t)(t560 - t561) < 0);
    fl_a = t560; fl_b = t561;
    goto L_4ecc63_0;
    L_4ec920_0: COVX(0x4ec920);
    /* 4ec920 mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ec925 imul eax, eax, 0x24d8 */
    const uint32_t t562 = (uint32_t)(eax * 0x24d8u);
    eax = t562;
    /* 4ec92b mov edx, dword ptr [eax + 0x1dcff44] */
    edx = rd32(g + (uint32_t)(eax + 0x1dcff44u));
    /* 4ec931 mov ecx, dword ptr [eax + 0x1dcff40] */
    ecx = rd32(g + (uint32_t)(eax + 0x1dcff40u));
    /* 4ec937 push ebx */
    const uint32_t t563 = ebx;
    esp -= 4; wr32(g + esp, t563);
    /* 4ec938 push esi */
    const uint32_t t564 = esi;
    esp -= 4; wr32(g + esp, t564);
    /* 4ec939 mov esi, dword ptr [eax + 0x1dcff48] */
    esi = rd32(g + (uint32_t)(eax + 0x1dcff48u));
    /* 4ec93f push edi */
    const uint32_t t565 = edi;
    esp -= 4; wr32(g + esp, t565);
    /* 4ec940 and edx, 0xffff */
    const uint32_t t566 = (uint32_t)(edx & 0xffffu);
    edx = t566;
    /* 4ec946 and ecx, 0xffff */
    const uint32_t t567 = (uint32_t)(ecx & 0xffffu);
    ecx = t567;
    /* 4ec94c mov edi, edx */
    edi = edx;
    /* 4ec94e sub edi, ecx */
    const uint32_t t568 = (uint32_t)(edi - ecx);
    const uint32_t t569 = edi;
    edi = t568;
    /* 4ec950 movzx ebx, di */
    ebx = (edi & 0xFFFFu);
    /* 4ec953 movsx edi, bx */
    edi = (uint32_t)(int32_t)(int16_t)(ebx & 0xFFFFu);
    /* 4ec956 cmp edi, esi */
    const uint32_t t570 = edi;
    const uint32_t t571 = esi;
    /* 4ec958 jg 0x4ec96e */
    if ((int32_t)t570 > (int32_t)t571) {
    fl_z = (uint32_t)t570 == (uint32_t)t571; fl_s = ((int32_t)(uint32_t)(t570 - t571) < 0);
    fl_a = t570; fl_b = t571;
    goto L_4ec96e_0;
    }
    fl_z = (uint32_t)t570 == (uint32_t)t571; fl_s = ((int32_t)(uint32_t)(t570 - t571) < 0);
    fl_a = t570; fl_b = t571;
    goto L_4ec95a_0;
    L_4eb9ac_0: COVX(0x4eb9ac);
    /* 4eb9ac call 0x4eb6e0 */
    esp -= 4; wr32(g + esp, 0x4eb9b1u);
    goto L_4eb6e0_0;
    L_4ec840_0: COVX(0x4ec840);
    /* 4ec840 sub esp, 0xc */
    const uint32_t t572 = (uint32_t)(esp - 0xcu);
    const uint32_t t573 = esp;
    esp = t572;
    /* 4ec843 mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ec848 fld dword ptr [0x1dcff3c] */
    const double t574 = (double)ldf(g + (uint32_t)(0x1dcff3cu));
    /* 4ec84e imul eax, eax, 0x24d8 */
    const uint32_t t575 = (uint32_t)(eax * 0x24d8u);
    eax = t575;
    /* 4ec854 mov ecx, dword ptr [eax + 0x1dd0154] */
    ecx = rd32(g + (uint32_t)(eax + 0x1dd0154u));
    /* 4ec85a mov edx, dword ptr [eax + 0x1dd0158] */
    edx = rd32(g + (uint32_t)(eax + 0x1dd0158u));
    /* 4ec860 lea eax, [eax + 0x1dd0154] */
    eax = (uint32_t)(eax + 0x1dd0154u);
    /* 4ec866 mov dword ptr [esp], ecx */
    wr32(g + (uint32_t)(esp), ecx);
    /* 4ec869 mov ecx, dword ptr [eax + 8] */
    ecx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4ec86c mov dword ptr [esp + 4], edx */
    wr32(g + (uint32_t)(esp + 0x4u), edx);
    /* 4ec870 mov edx, dword ptr [0x1dcff0c] */
    edx = rd32(g + (uint32_t)(0x1dcff0cu));
    /* 4ec876 fstp dword ptr [eax + 0x3c] */
    stf(g + (uint32_t)(eax + 0x3cu), (float)t574);
    /* 4ec879 mov dword ptr [eax], edx */
    wr32(g + (uint32_t)(eax), edx);
    /* 4ec87b mov edx, dword ptr [0x1dcff14] */
    edx = rd32(g + (uint32_t)(0x1dcff14u));
    /* 4ec881 mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4ec885 mov ecx, dword ptr [0x1dcff10] */
    ecx = rd32(g + (uint32_t)(0x1dcff10u));
    /* 4ec88b mov dword ptr [eax + 4], ecx */
    wr32(g + (uint32_t)(eax + 0x4u), ecx);
    /* 4ec88e mov ecx, dword ptr [0x1dcff18] */
    ecx = rd32(g + (uint32_t)(0x1dcff18u));
    /* 4ec894 mov dword ptr [eax + 8], edx */
    wr32(g + (uint32_t)(eax + 0x8u), edx);
    /* 4ec897 mov edx, dword ptr [0x1dcff1c] */
    edx = rd32(g + (uint32_t)(0x1dcff1cu));
    /* 4ec89d mov dword ptr [eax + 0xc], ecx */
    wr32(g + (uint32_t)(eax + 0xcu), ecx);
    /* 4ec8a0 mov ecx, dword ptr [0x1dcff20] */
    ecx = rd32(g + (uint32_t)(0x1dcff20u));
    /* 4ec8a6 mov dword ptr [eax + 0x10], edx */
    wr32(g + (uint32_t)(eax + 0x10u), edx);
    /* 4ec8a9 mov edx, dword ptr [0x1dcff24] */
    edx = rd32(g + (uint32_t)(0x1dcff24u));
    /* 4ec8af mov dword ptr [eax + 0x18], edx */
    wr32(g + (uint32_t)(eax + 0x18u), edx);
    /* 4ec8b2 mov edx, dword ptr [0x1dcff2c] */
    edx = rd32(g + (uint32_t)(0x1dcff2cu));
    /* 4ec8b8 mov dword ptr [eax + 0x14], ecx */
    wr32(g + (uint32_t)(eax + 0x14u), ecx);
    /* 4ec8bb mov ecx, dword ptr [0x1dcff28] */
    ecx = rd32(g + (uint32_t)(0x1dcff28u));
    /* 4ec8c1 mov dword ptr [eax + 0x1c], ecx */
    wr32(g + (uint32_t)(eax + 0x1cu), ecx);
    /* 4ec8c4 mov ecx, dword ptr [0x1dcff30] */
    ecx = rd32(g + (uint32_t)(0x1dcff30u));
    /* 4ec8ca mov dword ptr [eax + 0x20], edx */
    wr32(g + (uint32_t)(eax + 0x20u), edx);
    /* 4ec8cd mov edx, dword ptr [0x1dcff34] */
    edx = rd32(g + (uint32_t)(0x1dcff34u));
    /* 4ec8d3 mov dword ptr [eax + 0x24], ecx */
    wr32(g + (uint32_t)(eax + 0x24u), ecx);
    /* 4ec8d6 mov ecx, dword ptr [0x1dcff38] */
    ecx = rd32(g + (uint32_t)(0x1dcff38u));
    /* 4ec8dc mov dword ptr [eax + 0x28], edx */
    wr32(g + (uint32_t)(eax + 0x28u), edx);
    /* 4ec8df mov edx, dword ptr [eax] */
    edx = rd32(g + (uint32_t)(eax));
    /* 4ec8e1 mov dword ptr [eax + 0x2c], ecx */
    wr32(g + (uint32_t)(eax + 0x2cu), ecx);
    /* 4ec8e4 mov dword ptr [eax + 0x30], edx */
    wr32(g + (uint32_t)(eax + 0x30u), edx);
    /* 4ec8e7 mov ecx, dword ptr [eax + 4] */
    ecx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4ec8ea mov dword ptr [eax + 0x34], ecx */
    wr32(g + (uint32_t)(eax + 0x34u), ecx);
    /* 4ec8ed mov edx, dword ptr [eax + 8] */
    edx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4ec8f0 mov dword ptr [eax + 0x38], edx */
    wr32(g + (uint32_t)(eax + 0x38u), edx);
    /* 4ec8f3 fld dword ptr [eax + 0x30] */
    const double t576 = (double)ldf(g + (uint32_t)(eax + 0x30u));
    /* 4ec8f6 fsub dword ptr [esp] */
    const double t577 = R(t576 - (double)ldf(g + (uint32_t)(esp)));
    /* 4ec8f9 fstp dword ptr [eax + 0x30] */
    stf(g + (uint32_t)(eax + 0x30u), (float)t577);
    /* 4ec8fc fld dword ptr [eax + 0x34] */
    const double t578 = (double)ldf(g + (uint32_t)(eax + 0x34u));
    /* 4ec8ff fsub dword ptr [esp + 4] */
    const double t579 = R(t578 - (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 4ec903 fstp dword ptr [eax + 0x34] */
    stf(g + (uint32_t)(eax + 0x34u), (float)t579);
    /* 4ec906 fld dword ptr [eax + 0x38] */
    const double t580 = (double)ldf(g + (uint32_t)(eax + 0x38u));
    /* 4ec909 fsub dword ptr [esp + 8] */
    const double t581 = R(t580 - (double)ldf(g + (uint32_t)(esp + 0x8u)));
    /* 4ec90d fstp dword ptr [eax + 0x38] */
    stf(g + (uint32_t)(eax + 0x38u), (float)t581);
    /* 4ec910 add esp, 0xc */
    const uint32_t t582 = (uint32_t)(esp + 0xcu);
    esp = t582;
    /* 4ec913 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eb97b_0: COVX(0x4eb97b);
    /* 4eb97b cmp byte ptr [0x174afeb], 0 */
    const uint32_t t583 = (uint32_t)g[(uint32_t)(0x174afebu)];
    const uint32_t t584 = 0x0u;
    /* 4eb982 jne 0x4eb997 */
    if ((uint8_t)t583 != (uint8_t)t584) {
    fl_z = (uint8_t)t583 == (uint8_t)t584; fl_s = ((int8_t)(uint8_t)(t583 - t584) < 0);
    goto L_4eb997_0;
    }
    fl_z = (uint8_t)t583 == (uint8_t)t584; fl_s = ((int8_t)(uint8_t)(t583 - t584) < 0);
    fl_a = t583; fl_b = t584;
    goto L_4eb984_0;
    L_4f008a_0: COVX(0x4f008a);
    /* 4f008a xor eax, eax */
    eax = 0u;
    /* 4f008c add esp, 0x10 */
    const uint32_t t585 = (uint32_t)(esp + 0x10u);
    esp = t585;
    /* 4f008f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0081_0: COVX(0x4f0081);
    /* 4f0081 mov eax, 1 */
    eax = 0x1u;
    /* 4f0086 add esp, 0x10 */
    const uint32_t t586 = (uint32_t)(esp + 0x10u);
    esp = t586;
    /* 4f0089 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f071c_0: COVX(0x4f071c);
    /* 4f071c mov eax, esi */
    eax = esi;
    /* 4f071e mov ecx, edi */
    ecx = edi;
    /* 4f0720 call 0x4ebd30 */
    esp -= 4; wr32(g + esp, 0x4f0725u);
    goto L_4ebd30_0;
    L_4f02f0_0: COVX(0x4f02f0);
    /* 4f02f0 sub esp, 0x10 */
    const uint32_t t587 = (uint32_t)(esp - 0x10u);
    const uint32_t t588 = esp;
    esp = t587;
    /* 4f02f3 push ebx */
    const uint32_t t589 = ebx;
    esp -= 4; wr32(g + esp, t589);
    /* 4f02f4 push esi */
    const uint32_t t590 = esi;
    esp -= 4; wr32(g + esp, t590);
    /* 4f02f5 mov esi, eax */
    esi = eax;
    /* 4f02f7 mov eax, dword ptr [esi] */
    eax = rd32(g + (uint32_t)(esi));
    /* 4f02f9 mov ecx, dword ptr [esi + 0xc] */
    ecx = rd32(g + (uint32_t)(esi + 0xcu));
    /* 4f02fc fld dword ptr [eax] */
    const double t591 = (double)ldf(g + (uint32_t)(eax));
    /* 4f02fe fsub dword ptr [ecx] */
    const double t592 = R(t591 - (double)ldf(g + (uint32_t)(ecx)));
    /* 4f0300 push edi */
    const uint32_t t593 = edi;
    esp -= 4; wr32(g + esp, t593);
    /* 4f0301 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t592);
    /* 4f0305 fld dword ptr [eax + 4] */
    const double t594 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4f0308 fsub dword ptr [ecx + 4] */
    const double t595 = R(t594 - (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 4f030b fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t595);
    /* 4f030f fld dword ptr [eax + 8] */
    const double t596 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4f0312 mov eax, dword ptr [esi + 4] */
    eax = rd32(g + (uint32_t)(esi + 0x4u));
    /* 4f0315 fsub dword ptr [ecx + 8] */
    const double t597 = R(t596 - (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4f0318 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t597);
    /* 4f031c fld dword ptr [esp + 0x14] */
    const double t598 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4f0320 fld dword ptr [esp + 0x10] */
    const double t599 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4f0324 fld dword ptr [esp + 0x18] */
    const double t600 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4f0328 fld dword ptr [eax + 4] */
    const double t601 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4f032b fld dword ptr [eax] */
    const double t602 = (double)ldf(g + (uint32_t)(eax));
    /* 4f032d fld dword ptr [eax + 8] */
    const double t603 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4f0330 fld st(4) */
    /* 4f0332 fmulp st(5) */
    const double t604 = R(t599 * t599);
    /* 4f0334 fld st(5) */
    /* 4f0336 fmulp st(6) */
    const double t605 = R(t598 * t598);
    /* 4f0338 fxch st(4) */
    /* 4f033a faddp st(5) */
    const double t606 = R(t605 + t604);
    /* 4f033c fld st(2) */
    /* 4f033e fmulp st(3) */
    const double t607 = R(t600 * t600);
    /* 4f0340 fxch st(4) */
    /* 4f0342 faddp st(2) */
    const double t608 = R(t607 + t606);
    /* 4f0344 fxch st(1) */
    /* 4f0346 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t608);
    /* 4f034a fld dword ptr [esp + 0xc] */
    const double t609 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4f034e fld st(3) */
    /* 4f0350 fmulp st(4) */
    const double t610 = R(t602 * t602);
    /* 4f0352 fld st(1) */
    /* 4f0354 fmulp st(2) */
    const double t611 = R(t601 * t601);
    /* 4f0356 fxch st(3) */
    /* 4f0358 faddp st(1) */
    const double t612 = R(t611 + t610);
    /* 4f035a fld st(1) */
    /* 4f035c fmulp st(2) */
    const double t613 = R(t603 * t603);
    /* 4f035e faddp st(1) */
    const double t614 = R(t613 + t612);
    /* 4f0360 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t614);
    /* 4f0364 fld dword ptr [esp + 0xc] */
    const double t615 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4f0368 fcompp  */
    fccv = cmpcc(t615, t609);
    /* 4f036a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f036c test ah, 5 */
    /* 4f036f jnp 0x4f0451 */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4f0451_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f0375_0;
    L_4f06eb_0: COVX(0x4f06eb);
    /* 4f06eb jmp 0x4f0718 */
    goto L_4f0718_0;
    L_420210_0: COVX(0x420210);
    /* 420210 push ebp */
    const uint32_t t616 = ebp;
    esp -= 4; wr32(g + esp, t616);
    /* 420211 mov ebp, esp */
    ebp = esp;
    /* 420213 and esp, 0xfffffff8 */
    const uint32_t t617 = (uint32_t)(esp & 0xfffffff8u);
    esp = t617;
    /* 420216 sub esp, 0x28 */
    const uint32_t t618 = (uint32_t)(esp - 0x28u);
    const uint32_t t619 = esp;
    esp = t618;
    /* 420219 fld dword ptr [0x174ba64] */
    const double t620 = (double)ldf(g + (uint32_t)(0x174ba64u));
    /* 42021f fdiv qword ptr [0x9057b8] */
    const double t621 = R(t620 / ldd(g + (uint32_t)(0x9057b8u)));
    /* 420225 fld dword ptr [ebp + 8] */
    const double t622 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 420228 fmul st(1) */
    const double t623 = R(t622 * t621);
    /* 42022a fld qword ptr [0x905030] */
    const double t624 = ldd(g + (uint32_t)(0x905030u));
    /* 420230 fnstcw word ptr [esp + 6] */
    wr16(g + (uint32_t)(esp + 0x6u), X86C_FNSTCW());
    /* 420234 fadd st(1), st(0) */
    const double t625 = R(t623 + t624);
    /* 420236 movzx eax, word ptr [esp + 6] */
    eax = rd16z(g + (uint32_t)(esp + 0x6u));
    /* 42023b fxch st(1) */
    /* 42023d or eax, 0xc00 */
    const uint32_t t626 = (uint32_t)(eax | 0xc00u);
    eax = t626;
    /* 420242 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 420246 fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 42024a fistp qword ptr [esp + 8] */
    wr64(g + (uint32_t)(esp + 0x8u), X86C_FIST64(t625));
    /* 42024e mov eax, dword ptr [esp + 8] */
    eax = rd32(g + (uint32_t)(esp + 0x8u));
    /* 420252 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 420256 fldcw word ptr [esp + 6] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x6u)));
    /* 42025a fld dword ptr [0x174ba68] */
    const double t627 = (double)ldf(g + (uint32_t)(0x174ba68u));
    /* 420260 fdiv qword ptr [0x9057b0] */
    X86C_RCSYNC();
    const double t628 = R(t627 / ldd(g + (uint32_t)(0x9057b0u)));
    /* 420266 fld dword ptr [ebp + 0xc] */
    const double t629 = (double)ldf(g + (uint32_t)(ebp + 0xcu));
    /* 420269 fmul st(1) */
    const double t630 = R(t629 * t628);
    /* 42026b fnstcw word ptr [esp + 6] */
    wr16(g + (uint32_t)(esp + 0x6u), X86C_FNSTCW());
    /* 42026f fadd st(2) */
    const double t631 = R(t630 + t624);
    /* 420271 movzx eax, word ptr [esp + 6] */
    eax = rd16z(g + (uint32_t)(esp + 0x6u));
    /* 420276 or eax, 0xc00 */
    const uint32_t t632 = (uint32_t)(eax | 0xc00u);
    eax = t632;
    /* 42027b mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 42027f fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 420283 fistp qword ptr [esp + 8] */
    wr64(g + (uint32_t)(esp + 0x8u), X86C_FIST64(t631));
    /* 420287 mov ecx, dword ptr [esp + 8] */
    ecx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 42028b mov dword ptr [esp + 0x14], ecx */
    wr32(g + (uint32_t)(esp + 0x14u), ecx);
    /* 42028f fldcw word ptr [esp + 6] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x6u)));
    /* 420293 fld dword ptr [ebp + 0x10] */
    const double t633 = (double)ldf(g + (uint32_t)(ebp + 0x10u));
    /* 420296 fmulp st(3) */
    X86C_RCSYNC();
    const double t634 = R(t621 * t633);
    /* 420298 fnstcw word ptr [esp + 6] */
    wr16(g + (uint32_t)(esp + 0x6u), X86C_FNSTCW());
    /* 42029c fxch st(2) */
    /* 42029e movzx eax, word ptr [esp + 6] */
    eax = rd16z(g + (uint32_t)(esp + 0x6u));
    /* 4202a3 fadd st(1) */
    const double t635 = R(t634 + t624);
    /* 4202a5 or eax, 0xc00 */
    const uint32_t t636 = (uint32_t)(eax | 0xc00u);
    eax = t636;
    /* 4202aa mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4202ae fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 4202b2 fistp qword ptr [esp + 8] */
    wr64(g + (uint32_t)(esp + 0x8u), X86C_FIST64(t635));
    /* 4202b6 mov edx, dword ptr [esp + 8] */
    edx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 4202ba mov dword ptr [esp + 0x18], edx */
    wr32(g + (uint32_t)(esp + 0x18u), edx);
    /* 4202be fldcw word ptr [esp + 6] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x6u)));
    /* 4202c2 fld dword ptr [ebp + 0x14] */
    const double t637 = (double)ldf(g + (uint32_t)(ebp + 0x14u));
    /* 4202c5 fnstcw word ptr [esp + 6] */
    wr16(g + (uint32_t)(esp + 0x6u), X86C_FNSTCW());
    /* 4202c9 fmulp st(2) */
    X86C_RCSYNC();
    const double t638 = R(t628 * t637);
    /* 4202cb movzx eax, word ptr [esp + 6] */
    eax = rd16z(g + (uint32_t)(esp + 0x6u));
    /* 4202d0 or eax, 0xc00 */
    const uint32_t t639 = (uint32_t)(eax | 0xc00u);
    eax = t639;
    /* 4202d5 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4202d9 faddp st(1) */
    const double t640 = R(t638 + t624);
    /* 4202db fldcw word ptr [esp + 8] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x8u)));
    /* 4202df fistp qword ptr [esp + 8] */
    wr64(g + (uint32_t)(esp + 0x8u), X86C_FIST64(t640));
    /* 4202e3 mov eax, dword ptr [esp + 8] */
    eax = rd32(g + (uint32_t)(esp + 0x8u));
    /* 4202e7 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 4202eb lea eax, [esp + 0x10] */
    eax = (uint32_t)(esp + 0x10u);
    /* 4202ef fldcw word ptr [esp + 6] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x6u)));
    /* 4202f3 fld dword ptr [ebp + 0x18] */
    const double t641 = (double)ldf(g + (uint32_t)(ebp + 0x18u));
    /* 4202f6 fstp dword ptr [esp + 0x20] */
    X86C_RCSYNC();
    stf(g + (uint32_t)(esp + 0x20u), (float)t641);
    /* 4202fa fld dword ptr [ebp + 0x1c] */
    const double t642 = (double)ldf(g + (uint32_t)(ebp + 0x1cu));
    /* 4202fd fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t642);
    /* 420301 call 0x424600 */
    esp -= 4; wr32(g + esp, 0x420306u);
    goto L_424600_0;
    L_458e3c_0: COVX(0x458e3c);
    /* 458e3c fld dword ptr [esp + 0x4c] */
    const double t643 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 458e40 add esp, 8 */
    const uint32_t t644 = (uint32_t)(esp + 0x8u);
    esp = t644;
    /* 458e43 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t643);
    /* 458e47 fld dword ptr [esp + 0x40] */
    const double t645 = (double)ldf(g + (uint32_t)(esp + 0x40u));
    /* 458e4b fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t645);
    /* 458e4f fld dword ptr [esp + 0x10] */
    const double t646 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 458e53 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t646);
    /* 458e57 fld dword ptr [esp + 0x14] */
    const double t647 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 458e5b fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t647);
    /* 458e5e call 0x420390 */
    esp -= 4; wr32(g + esp, 0x458e63u);
    goto L_420390_0;
    L_458cd5_0: COVX(0x458cd5);
    /* 458cd5 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)x[0]);
    /* 458cd9 fld dword ptr [0x1945834] */
    const double t648 = (double)ldf(g + (uint32_t)(0x1945834u));
    /* 458cdf fld qword ptr [0x9057b0] */
    const double t649 = ldd(g + (uint32_t)(0x9057b0u));
    /* 458ce5 fucom st(1) */
    fccv = cmpcc(t649, t648);
    /* 458ce7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458ce9 fstp st(1) */
    /* 458ceb test ah, 0x44 */
    /* 458cee jnp 0x458d34 */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t649; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458d34_0;
    }
    { const double n0_ = t649; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458cf0_0;
    L_458cbd_0: COVX(0x458cbd);
    /* 458cbd fstp st(0) */
    /* 458cbf fstp st(1) */
    /* 458cc1 fld dword ptr [0x1945850] */
    const double t650 = (double)ldf(g + (uint32_t)(0x1945850u));
    /* 458cc7 fmul st(1) */
    const double t651 = R(t650 * x[1]);
    /* 458cc9 fsubr qword ptr [0x9057b8] */
    const double t652 = R(ldd(g + (uint32_t)(0x9057b8u)) - t651);
    /* 458ccf jmp 0x458cd5 */
    { const double n0_ = t652; const double n2_ = x[3]; x[0] = n0_; x[2] = n2_; }
    goto L_458cd5_0;
    L_458ca4_0: COVX(0x458ca4);
    /* 458ca4 fld dword ptr [0x8ae6c4] */
    const double t653 = (double)ldf(g + (uint32_t)(0x8ae6c4u));
    /* 458caa fcomp dword ptr [0x1945850] */
    fccv = cmpcc(t653, (double)ldf(g + (uint32_t)(0x1945850u)));
    /* 458cb0 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458cb2 test ah, 0x44 */
    /* 458cb5 jp 0x458cd1 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458cd1_0;
    }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458cb7_0;
    L_4ee1e3_0: COVX(0x4ee1e3);
    /* 4ee1e3 fld dword ptr [esp + 0x4c] */
    const double t654 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 4ee1e7 add esp, 8 */
    const uint32_t t655 = (uint32_t)(esp + 0x8u);
    esp = t655;
    /* 4ee1ea fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t654);
    /* 4ee1ee fld dword ptr [esp + 0x40] */
    const double t656 = (double)ldf(g + (uint32_t)(esp + 0x40u));
    /* 4ee1f2 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t656);
    /* 4ee1f6 fld dword ptr [esp + 0x10] */
    const double t657 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee1fa fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t657);
    /* 4ee1fe fld dword ptr [esp + 0x14] */
    const double t658 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ee202 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t658);
    /* 4ee205 call 0x420390 */
    esp -= 4; wr32(g + esp, 0x4ee20au);
    goto L_420390_0;
    L_4ee302_0: COVX(0x4ee302);
    /* 4ee302 fld dword ptr [esp + 0x4c] */
    const double t659 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 4ee306 add esp, 8 */
    const uint32_t t660 = (uint32_t)(esp + 0x8u);
    esp = t660;
    /* 4ee309 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t659);
    /* 4ee30d fld dword ptr [esp + 0x40] */
    const double t661 = (double)ldf(g + (uint32_t)(esp + 0x40u));
    /* 4ee311 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t661);
    /* 4ee315 fld dword ptr [esp + 0x10] */
    const double t662 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee319 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t662);
    /* 4ee31d fld dword ptr [esp + 0x14] */
    const double t663 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ee321 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t663);
    /* 4ee324 call 0x420390 */
    esp -= 4; wr32(g + esp, 0x4ee329u);
    goto L_420390_0;
    L_427aa0_0: COVX(0x427aa0);
    /* 427aa0 sub esp, 0x24 */
    const uint32_t t664 = (uint32_t)(esp - 0x24u);
    const uint32_t t665 = esp;
    esp = t664;
    /* 427aa3 push ebp */
    const uint32_t t666 = ebp;
    esp -= 4; wr32(g + esp, t666);
    /* 427aa4 mov ebp, dword ptr [esp + 0x2c] */
    ebp = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 427aa8 fld dword ptr [ebp] */
    const double t667 = (double)ldf(g + (uint32_t)(ebp));
    /* 427aab push esi */
    const uint32_t t668 = esi;
    esp -= 4; wr32(g + esp, t668);
    /* 427aac fsub dword ptr [eax] */
    const double t669 = R(t667 - (double)ldf(g + (uint32_t)(eax)));
    /* 427aae push edi */
    const uint32_t t670 = edi;
    esp -= 4; wr32(g + esp, t670);
    /* 427aaf lea edi, [esp + 0x24] */
    edi = (uint32_t)(esp + 0x24u);
    /* 427ab3 lea esi, [esp + 0x18] */
    esi = (uint32_t)(esp + 0x18u);
    /* 427ab7 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t669);
    /* 427abb fld dword ptr [ebp + 4] */
    const double t671 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 427abe fsub dword ptr [eax + 4] */
    const double t672 = R(t671 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 427ac1 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t672);
    /* 427ac5 fld dword ptr [ebp + 8] */
    const double t673 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427ac8 fsub dword ptr [eax + 8] */
    const double t674 = R(t673 - (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 427acb fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t674);
    /* 427acf call 0x427cc0 */
    esp -= 4; wr32(g + esp, 0x427ad4u);
    goto L_427cc0_0;
    L_42738d_0: COVX(0x42738d);
    /* 42738d mov eax, dword ptr [0x1a557fc] */
    eax = rd32(g + (uint32_t)(0x1a557fcu));
    /* 427392 add esp, 8 */
    const uint32_t t675 = (uint32_t)(esp + 0x8u);
    esp = t675;
    /* 427395 mov ecx, ebx */
    ecx = ebx;
    /* 427397 call 0x426ba0 */
    esp -= 4; wr32(g + esp, 0x42739cu);
    goto L_426ba0_0;
    L_426de0_0: COVX(0x426de0);
    /* 426de0 sub esp, 8 */
    const uint32_t t676 = (uint32_t)(esp - 0x8u);
    const uint32_t t677 = esp;
    esp = t676;
    /* 426de3 mov ecx, edi */
    ecx = edi;
    /* 426de5 call 0x42aab0 */
    esp -= 4; wr32(g + esp, 0x426deau);
    goto L_42aab0_0;
    L_77e135_0: COVX(0x77e135);
    /* 77e135 mov ecx, dword ptr [0x1a557fc] */
    ecx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 77e13b mov edx, ecx */
    edx = ecx;
    /* 77e13d mov eax, esi */
    eax = esi;
    /* 77e13f call 0x426e40 */
    esp -= 4; wr32(g + esp, 0x77e144u);
    goto L_426e40_0;
    L_41f5c0_0: COVX(0x41f5c0);
    /* 41f5c0 push ebp */
    const uint32_t t678 = ebp;
    esp -= 4; wr32(g + esp, t678);
    /* 41f5c1 mov ebp, esp */
    ebp = esp;
    /* 41f5c3 and esp, 0xfffffff8 */
    const uint32_t t679 = (uint32_t)(esp & 0xfffffff8u);
    esp = t679;
    /* 41f5c6 mov eax, dword ptr [ebp + 8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 41f5c9 sub esp, 0x10 */
    const uint32_t t680 = (uint32_t)(esp - 0x10u);
    const uint32_t t681 = esp;
    esp = t680;
    /* 41f5cc push eax */
    const uint32_t t682 = eax;
    esp -= 4; wr32(g + esp, t682);
    /* 41f5cd lea eax, [esp + 4] */
    eax = (uint32_t)(esp + 0x4u);
    /* 41f5d1 call 0x41ae60 */
    esp -= 4; wr32(g + esp, 0x41f5d6u);
    goto L_41ae60_0;
    L_42a944_0: COVX(0x42a944);
    /* 42a944 add esp, 8 */
    const uint32_t t683 = (uint32_t)(esp + 0x8u);
    esp = t683;
    /* 42a947 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_487148_0: COVX(0x487148);
    /* 487148 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 48714b push 0 */
    const uint32_t t684 = 0x0u;
    esp -= 4; wr32(g + esp, t684);
    /* 48714d call 0x42a950 */
    esp -= 4; wr32(g + esp, 0x487152u);
    goto L_42a950_0;
    L_4ee426_0: COVX(0x4ee426);
    /* 4ee426 cmp dword ptr [0x1dd94ac], 0x12c */
    const uint32_t t685 = rd32(g + (uint32_t)(0x1dd94acu));
    const uint32_t t686 = 0x12cu;
    /* 4ee430 jle 0x4ee484 */
    if ((int32_t)t685 <= (int32_t)t686) {
    fl_z = (uint32_t)t685 == (uint32_t)t686; fl_s = ((int32_t)(uint32_t)(t685 - t686) < 0);
    goto L_4ee484_0;
    }
    fl_z = (uint32_t)t685 == (uint32_t)t686; fl_s = ((int32_t)(uint32_t)(t685 - t686) < 0);
    fl_a = t685; fl_b = t686;
    goto L_4ee432_0;
    L_4ebd30_0: COVX(0x4ebd30);
    /* 4ebd30 test eax, eax */
    const uint32_t t687 = (eax & eax);
    /* 4ebd32 je 0x4ebd84 */
    if (t687 == 0) {
    fl_z = t687 == 0; fl_s = ((int32_t)t687 < 0);
    goto L_4ebd84_0;
    }
    fl_z = t687 == 0; fl_s = ((int32_t)t687 < 0);
    fl_r = t687;
    goto L_4ebd34_0;
    L_4ee3f4_0: COVX(0x4ee3f4);
    /* 4ee3f4 mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee3fa mov edi, 8 */
    edi = 0x8u;
    /* 4ee3ff mov ecx, ebx */
    ecx = ebx;
    /* 4ee401 call 0x4ebcd0 */
    esp -= 4; wr32(g + esp, 0x4ee406u);
    goto L_4ebcd0_0;
    L_4edc60_0: COVX(0x4edc60);
    /* 4edc60 sub esp, 0x18 */
    const uint32_t t688 = (uint32_t)(esp - 0x18u);
    const uint32_t t689 = esp;
    esp = t688;
    /* 4edc63 push esi */
    const uint32_t t690 = esi;
    esp -= 4; wr32(g + esp, t690);
    /* 4edc64 mov esi, dword ptr [ecx*4 + 0x19f2f74] */
    esi = rd32(g + (uint32_t)(4*ecx + 0x19f2f74u));
    /* 4edc6b mov eax, esi */
    eax = esi;
    /* 4edc6d push edi */
    const uint32_t t691 = edi;
    esp -= 4; wr32(g + esp, t691);
    /* 4edc6e cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 4edc6f mov edi, 0xa */
    edi = 0xau;
    /* 4edc74 idiv edi */
    const uint32_t t692 = edi;
    const uint64_t t693 = ((uint64_t)edx << 32) | eax;
    if ((int32_t)t692 == 0 || ((int32_t)t692 == -1 && t693 == 0x8000000000000000ull) || (int64_t)t693 / (int32_t)t692 != (int32_t)((int64_t)t693 / (int32_t)t692)) { X86C_DIVERR(0x4edc76u); }
    eax = (uint32_t)(int32_t)((int64_t)t693 / (int32_t)t692); edx = (uint32_t)(int32_t)((int64_t)t693 % (int32_t)t692);
    /* 4edc76 cmp byte ptr [0x174afec], 0 */
    const uint32_t t694 = (uint32_t)g[(uint32_t)(0x174afecu)];
    const uint32_t t695 = 0x0u;
    /* 4edc7d jne 0x4edca7 */
    if ((uint8_t)t694 != (uint8_t)t695) {
    fl_z = (uint8_t)t694 == (uint8_t)t695; fl_s = ((int8_t)(uint8_t)(t694 - t695) < 0);
    goto L_4edca7_0;
    }
    fl_z = (uint8_t)t694 == (uint8_t)t695; fl_s = ((int8_t)(uint8_t)(t694 - t695) < 0);
    fl_a = t694; fl_b = t695;
    goto L_4edc7f_0;
    L_4ee4fd_0: COVX(0x4ee4fd);
    /* 4ee4fd test eax, eax */
    const uint32_t t696 = (eax & eax);
    /* 4ee4ff je 0x4ee51c */
    if (t696 == 0) {
    fl_z = t696 == 0; fl_s = ((int32_t)t696 < 0);
    goto L_4ee51c_0;
    }
    fl_z = t696 == 0; fl_s = ((int32_t)t696 < 0);
    fl_r = t696;
    goto L_4ee501_0;
    L_4f095b_0: COVX(0x4f095b);
    /* 4f095b mov eax, dword ptr [ebp + 4] */
    eax = rd32(g + (uint32_t)(ebp + 0x4u));
    /* 4f095e test eax, eax */
    const uint32_t t697 = (eax & eax);
    /* 4f0960 je 0x4f096b */
    if (t697 == 0) {
    fl_z = t697 == 0; fl_s = ((int32_t)t697 < 0);
    fl_r = t697;
    goto L_4f096b_0;
    }
    fl_z = t697 == 0; fl_s = ((int32_t)t697 < 0);
    fl_r = t697;
    goto L_4f0962_0;
    L_4f0944_0: COVX(0x4f0944);
    /* 4f0944 push 0x30 */
    const uint32_t t698 = 0x30u;
    esp -= 4; wr32(g + esp, t698);
    /* 4f0946 push 0 */
    const uint32_t t699 = 0x0u;
    esp -= 4; wr32(g + esp, t699);
    /* 4f0948 push ebx */
    const uint32_t t700 = ebx;
    esp -= 4; wr32(g + esp, t700);
    /* 4f0949 call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x4f094eu, 0, 0);
    /* 4f094e fld1  */
    /* 4f0950 fst dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)1.0);
    /* 4f0952 add esp, 0xc */
    const uint32_t t701 = (uint32_t)(esp + 0xcu);
    esp = t701;
    /* 4f0955 fst dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)1.0);
    /* 4f0958 fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)1.0);
    fl_z = t701 == 0; fl_s = ((int32_t)t701 < 0);
    fl_r = t701;
    goto L_4f095b_0;
    L_4f080f_0: COVX(0x4f080f);
    /* 4f080f fld dword ptr [esi + 4] */
    const double t702 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4f0812 fstp qword ptr [esp] */
    std_(g + (uint32_t)(esp), t702);
    /* 4f0815 call 0x8290a0 */
    CALL(sub_8290a0, 0x8290a0u, 0x4f081au, 1, 1);
    /* 4f081a fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 4f081e fld qword ptr [esp] */
    const double t703 = ldd(g + (uint32_t)(esp));
    /* 4f0821 fld dword ptr [esp + 0x14] */
    const double t704 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4f0825 call 0x859b6a */
    { const double n0_ = t704; const double n1_ = t703; x[0] = n0_; x[1] = n1_; }
    CALL(sub_859b6a, 0x859b6au, 0x4f082au, 2, 1);
    /* 4f082a fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 4f082e fld dword ptr [esp + 0x14] */
    const double t705 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4f0832 fmul qword ptr [0x904db8] */
    const double t706 = R(t705 * ldd(g + (uint32_t)(0x904db8u)));
    /* 4f0838 call 0x8287c0 */
    { const double n0_ = t706; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x4f083du, 1, 0);
    /* 4f083d mov edx, dword ptr [esp + 0x10] */
    edx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4f0841 mov dword ptr [edx], eax */
    wr32(g + (uint32_t)(edx), eax);
    /* 4f0843 add esp, 0xc */
    const uint32_t t707 = (uint32_t)(esp + 0xcu);
    esp = t707;
    /* 4f0846 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ecc63_0: COVX(0x4ecc63);
    /* 4ecc63 mov ebx, dword ptr [ecx*4 + 0x19ef4c8] */
    ebx = rd32(g + (uint32_t)(4*ecx + 0x19ef4c8u));
    /* 4ecc6a mov eax, 0x31 */
    eax = 0x31u;
    /* 4ecc6f test ebx, ebx */
    const uint32_t t708 = (ebx & ebx);
    /* 4ecc71 je 0x4ecc76 */
    if (t708 == 0) {
    fl_z = t708 == 0; fl_s = ((int32_t)t708 < 0);
    goto L_4ecc76_0;
    }
    fl_z = t708 == 0; fl_s = ((int32_t)t708 < 0);
    fl_r = t708;
    goto L_4ecc73_0;
    L_4ec96e_0: COVX(0x4ec96e);
    /* 4ec96e test ebx, 0x8000 */
    const uint32_t t709 = (ebx & 0x8000u);
    /* 4ec974 je 0x4ec988 */
    if (t709 == 0) {
    fl_z = t709 == 0; fl_s = ((int32_t)t709 < 0);
    fl_r = t709;
    goto L_4ec988_0;
    }
    fl_z = t709 == 0; fl_s = ((int32_t)t709 < 0);
    fl_r = t709;
    goto L_4ec976_0;
    L_4ec95a_0: COVX(0x4ec95a);
    /* 4ec95a push ebp */
    const uint32_t t710 = ebp;
    esp -= 4; wr32(g + esp, t710);
    /* 4ec95b mov ebp, esi */
    ebp = esi;
    /* 4ec95d neg ebp */
    const uint32_t t711 = (uint32_t)(0u - ebp);
    ebp = t711;
    /* 4ec95f cmp edi, ebp */
    const uint32_t t712 = edi;
    const uint32_t t713 = ebp;
    /* 4ec961 pop ebp */
    const uint32_t t714 = rd32(g + esp);
    esp += 4;
    ebp = t714;
    /* 4ec962 jl 0x4ec96e */
    if ((int32_t)t712 < (int32_t)t713) {
    fl_z = (uint32_t)t712 == (uint32_t)t713; fl_s = ((int32_t)(uint32_t)(t712 - t713) < 0);
    fl_a = t712; fl_b = t713;
    goto L_4ec96e_0;
    }
    fl_z = (uint32_t)t712 == (uint32_t)t713; fl_s = ((int32_t)(uint32_t)(t712 - t713) < 0);
    fl_a = t712; fl_b = t713;
    goto L_4ec964_0;
    L_4eb6e0_0: COVX(0x4eb6e0);
    /* 4eb6e0 sub esp, 0x14 */
    const uint32_t t715 = (uint32_t)(esp - 0x14u);
    const uint32_t t716 = esp;
    esp = t715;
    /* 4eb6e3 push esi */
    const uint32_t t717 = esi;
    esp -= 4; wr32(g + esp, t717);
    /* 4eb6e4 mov esi, dword ptr [0x1dd92a0] */
    esi = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4eb6ea imul esi, esi, 0x24d8 */
    const uint32_t t718 = (uint32_t)(esi * 0x24d8u);
    esi = t718;
    /* 4eb6f0 mov eax, dword ptr [esi + 0x1dd00a0] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd00a0u));
    /* 4eb6f6 sub eax, 1 */
    const uint32_t t719 = (uint32_t)(eax - 0x1u);
    const uint32_t t720 = eax;
    eax = t719;
    /* 4eb6f9 je 0x4eb7da */
    if (t719 == 0) {
    fl_z = t719 == 0; fl_s = ((int32_t)t719 < 0);
    fl_a = t720; fl_b = 0x1u; fl_r = t719;
    goto L_4eb7da_0;
    }
    fl_z = t719 == 0; fl_s = ((int32_t)t719 < 0);
    fl_a = t720; fl_b = 0x1u; fl_r = t719;
    goto L_4eb6ff_0;
    L_4eb9b1_0: COVX(0x4eb9b1);
    /* 4eb9b1 mov edi, dword ptr [0x1dd92a0] */
    edi = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4eb9b7 inc edi */
    const uint32_t t721 = (uint32_t)(edi + 1u);
    edi = t721;
    /* 4eb9b8 cmp edi, dword ptr [0x1dd946c] */
    const uint32_t t722 = edi;
    const uint32_t t723 = rd32(g + (uint32_t)(0x1dd946cu));
    /* 4eb9be mov dword ptr [0x1dd92a0], edi */
    wr32(g + (uint32_t)(0x1dd92a0u), edi);
    /* 4eb9c4 jl 0x4eb90e */
    if ((int32_t)t722 < (int32_t)t723) {
    fl_z = (uint32_t)t722 == (uint32_t)t723; fl_s = ((int32_t)(uint32_t)(t722 - t723) < 0);
    fl_a = t722; fl_b = t723;
    goto L_4eb90e_0;
    }
    fl_z = (uint32_t)t722 == (uint32_t)t723; fl_s = ((int32_t)(uint32_t)(t722 - t723) < 0);
    fl_a = t722; fl_b = t723;
    goto L_4eb9ca_0;
    L_4eb984_0: COVX(0x4eb984);
    /* 4eb984 cmp dword ptr [0x1dcff04], 0 */
    const uint32_t t724 = rd32(g + (uint32_t)(0x1dcff04u));
    const uint32_t t725 = 0x0u;
    /* 4eb98b je 0x4eb997 */
    if (t724 == t725) {
    fl_z = (uint32_t)t724 == (uint32_t)t725; fl_s = ((int32_t)(uint32_t)(t724 - t725) < 0);
    goto L_4eb997_0;
    }
    fl_z = (uint32_t)t724 == (uint32_t)t725; fl_s = ((int32_t)(uint32_t)(t724 - t725) < 0);
    fl_a = t724; fl_b = t725;
    goto L_4eb98d_0;
    L_4f0725_0: COVX(0x4f0725);
    /* 4f0725 jmp 0x4f0690 */
    goto L_4f0690_0;
    L_4f0451_0: COVX(0x4f0451);
    /* 4f0451 xor eax, eax */
    eax = 0u;
    /* 4f0453 pop edi */
    const uint32_t t726 = rd32(g + esp);
    esp += 4;
    edi = t726;
    /* 4f0454 pop esi */
    const uint32_t t727 = rd32(g + esp);
    esp += 4;
    esi = t727;
    /* 4f0455 pop ebx */
    const uint32_t t728 = rd32(g + esp);
    esp += 4;
    ebx = t728;
    /* 4f0456 add esp, 0x10 */
    const uint32_t t729 = (uint32_t)(esp + 0x10u);
    esp = t729;
    /* 4f0459 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0375_0: COVX(0x4f0375);
    /* 4f0375 mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 4f037b lea edi, [ebx + 0x30] */
    edi = (uint32_t)(ebx + 0x30u);
    /* 4f037e cmp edi, dword ptr [0x2670588] */
    const uint32_t t730 = edi;
    const uint32_t t731 = rd32(g + (uint32_t)(0x2670588u));
    /* 4f0384 ja 0x4f039a */
    if (t730 > t731) {
    fl_z = (uint32_t)t730 == (uint32_t)t731; fl_s = ((int32_t)(uint32_t)(t730 - t731) < 0);
    goto L_4f039a_0;
    }
    fl_z = (uint32_t)t730 == (uint32_t)t731; fl_s = ((int32_t)(uint32_t)(t730 - t731) < 0);
    fl_a = t730; fl_b = t731;
    goto L_4f0386_0;
    L_424600_0: COVX(0x424600);
    /* 424600 mov ecx, dword ptr [eax] */
    ecx = rd32(g + (uint32_t)(eax));
    /* 424602 fild dword ptr [eax] */
    const double t732 = (double)(int32_t)rd32(g + (uint32_t)(eax));
    /* 424604 sub esp, 0x1c */
    const uint32_t t733 = (uint32_t)(esp - 0x1cu);
    const uint32_t t734 = esp;
    esp = t733;
    /* 424607 test ecx, ecx */
    const uint32_t t735 = (ecx & ecx);
    /* 424609 jge 0x424611 */
    if (!((int32_t)t735 < 0)) {
    { const double n0_ = t732; x[0] = n0_; }
    fl_z = t735 == 0; fl_s = ((int32_t)t735 < 0);
    goto L_424611_0;
    }
    { const double n0_ = t732; x[0] = n0_; }
    fl_z = t735 == 0; fl_s = ((int32_t)t735 < 0);
    fl_r = t735;
    goto L_42460b_0;
    L_420306_0: COVX(0x420306);
    /* 420306 mov esp, ebp */
    esp = ebp;
    /* 420308 pop ebp */
    const uint32_t t736 = rd32(g + esp);
    esp += 4;
    ebp = t736;
    /* 420309 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_420390_0: COVX(0x420390);
    /* 420390 sub esp, 0x14 */
    const uint32_t t737 = (uint32_t)(esp - 0x14u);
    const uint32_t t738 = esp;
    esp = t737;
    /* 420393 fld dword ptr [0x174ba64] */
    const double t739 = (double)ldf(g + (uint32_t)(0x174ba64u));
    /* 420399 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 42039f fdiv qword ptr [0x9057b8] */
    const double t740 = R(t739 / ldd(g + (uint32_t)(0x9057b8u)));
    /* 4203a5 mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 4203a7 mov eax, dword ptr [eax + 0x74] */
    eax = rd32(g + (uint32_t)(eax + 0x74u));
    /* 4203aa lea edx, [esp] */
    edx = (uint32_t)(esp);
    /* 4203ad push edx */
    const uint32_t t741 = edx;
    esp -= 4; wr32(g + esp, t741);
    /* 4203ae fld dword ptr [esp + 0x1c] */
    const double t742 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4203b2 fmul st(1) */
    const double t743 = R(t742 * t740);
    /* 4203b4 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t743);
    /* 4203b8 fld dword ptr [0x174ba68] */
    const double t744 = (double)ldf(g + (uint32_t)(0x174ba68u));
    /* 4203be fdiv qword ptr [0x9057b0] */
    const double t745 = R(t744 / ldd(g + (uint32_t)(0x9057b0u)));
    /* 4203c4 fld dword ptr [esp + 0x20] */
    const double t746 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 4203c8 fmul st(1) */
    const double t747 = R(t746 * t745);
    /* 4203ca fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t747);
    /* 4203ce fld dword ptr [esp + 0x24] */
    const double t748 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 4203d2 fmulp st(2) */
    const double t749 = R(t740 * t748);
    /* 4203d4 fxch st(1) */
    /* 4203d6 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t749);
    /* 4203da fmul dword ptr [esp + 0x28] */
    const double t750 = R(t745 * (double)ldf(g + (uint32_t)(esp + 0x28u)));
    /* 4203de fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t750);
    /* 4203e2 call eax */
    const uint32_t t751 = eax;
    CALLI(t751, 0x4203e4u, 0, 0);
    /* 4203e4 add esp, 0x14 */
    const uint32_t t752 = (uint32_t)(esp + 0x14u);
    esp = t752;
    /* 4203e7 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_458e63_0: COVX(0x458e63);
    /* 458e63 fld dword ptr [0x905060] */
    const double t753 = (double)ldf(g + (uint32_t)(0x905060u));
    /* 458e69 add esp, 4 */
    const uint32_t t754 = (uint32_t)(esp + 0x4u);
    esp = t754;
    /* 458e6c fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t753);
    /* 458e70 fld1  */
    /* 458e72 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 458e76 fld dword ptr [esp + 0x3c] */
    const double t755 = (double)ldf(g + (uint32_t)(esp + 0x3cu));
    /* 458e7a fdiv dword ptr [esp + 0x40] */
    const double t756 = R(t755 / (double)ldf(g + (uint32_t)(esp + 0x40u)));
    /* 458e7e fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t756);
    /* 458e82 fld dword ptr [esp + 0x10] */
    const double t757 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 458e86 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t757);
    /* 458e89 call 0x42b230 */
    esp -= 4; wr32(g + esp, 0x458e8eu);
    goto L_42b230_0;
    L_458d34_0: COVX(0x458d34);
    /* 458d34 fstp st(1) */
    /* 458d36 fstp st(0) */
    /* 458d38 fstp st(0) */
    /* 458d3a fld dword ptr [0x905928] */
    const double t758 = (double)ldf(g + (uint32_t)(0x905928u));
    /* 458d40 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t758);
    /* 458d44 jmp 0x458dc4 */
    goto L_458dc4_0;
    L_458cf0_0: COVX(0x458cf0);
    /* 458cf0 fld dword ptr [0x194584c] */
    const double t759 = (double)ldf(g + (uint32_t)(0x194584cu));
    /* 458cf6 fucom st(3) */
    fccv = cmpcc(t759, x[2]);
    /* 458cf8 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458cfa fstp st(3) */
    /* 458cfc test ah, 0x44 */
    /* 458cff jnp 0x458d21 */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n2_ = t759; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458d21_0;
    }
    { const double n2_ = t759; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458d01_0;
    L_458cd1_0: COVX(0x458cd1);
    /* 458cd1 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_458cd3_0;
    L_458cb7_0: COVX(0x458cb7);
    /* 458cb7 fstp st(2) */
    /* 458cb9 fmul st(1), st(0) */
    const double t760 = R(x[0] * x[1]);
    /* 458cbb jmp 0x458cd3 */
    { const double n0_ = x[1]; const double n1_ = t760; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_458cd3_0;
    L_4ee20a_0: COVX(0x4ee20a);
    /* 4ee20a fld dword ptr [0x905060] */
    const double t761 = (double)ldf(g + (uint32_t)(0x905060u));
    /* 4ee210 add esp, 4 */
    const uint32_t t762 = (uint32_t)(esp + 0x4u);
    esp = t762;
    /* 4ee213 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t761);
    /* 4ee217 fld1  */
    /* 4ee219 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 4ee21d fld dword ptr [esp + 0x3c] */
    const double t763 = (double)ldf(g + (uint32_t)(esp + 0x3cu));
    /* 4ee221 fdiv dword ptr [esp + 0x40] */
    const double t764 = R(t763 / (double)ldf(g + (uint32_t)(esp + 0x40u)));
    /* 4ee225 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t764);
    /* 4ee229 fld dword ptr [esp + 0x10] */
    const double t765 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee22d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t765);
    /* 4ee230 call 0x42b230 */
    esp -= 4; wr32(g + esp, 0x4ee235u);
    goto L_42b230_0;
    L_4ee329_0: COVX(0x4ee329);
    /* 4ee329 fld dword ptr [0x905060] */
    const double t766 = (double)ldf(g + (uint32_t)(0x905060u));
    /* 4ee32f add esp, 4 */
    const uint32_t t767 = (uint32_t)(esp + 0x4u);
    esp = t767;
    /* 4ee332 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t766);
    /* 4ee336 fld1  */
    /* 4ee338 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)1.0);
    /* 4ee33c fld dword ptr [esp + 0x3c] */
    const double t768 = (double)ldf(g + (uint32_t)(esp + 0x3cu));
    /* 4ee340 fdiv dword ptr [esp + 0x40] */
    const double t769 = R(t768 / (double)ldf(g + (uint32_t)(esp + 0x40u)));
    /* 4ee344 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t769);
    /* 4ee348 fld dword ptr [esp + 0x10] */
    const double t770 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee34c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t770);
    /* 4ee34f call 0x42b230 */
    esp -= 4; wr32(g + esp, 0x4ee354u);
    goto L_42b230_0;
    L_427cc0_0: COVX(0x427cc0);
    /* 427cc0 push ecx */
    const uint32_t t771 = ecx;
    esp -= 4; wr32(g + esp, t771);
    /* 427cc1 mov eax, edi */
    eax = edi;
    /* 427cc3 call 0x427d20 */
    esp -= 4; wr32(g + esp, 0x427cc8u);
    goto L_427d20_0;
    L_427ad4_0: COVX(0x427ad4);
    /* 427ad4 mov eax, dword ptr [esp + 0x38] */
    eax = rd32(g + (uint32_t)(esp + 0x38u));
    /* 427ad8 fld dword ptr [esp + 0x20] */
    const double t772 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 427adc fld st(0) */
    /* 427ade lea edi, [esp + 0xc] */
    edi = (uint32_t)(esp + 0xcu);
    /* 427ae2 fmul dword ptr [eax + 4] */
    const double t773 = R(t772 * (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 427ae5 lea esi, [esp + 0x24] */
    esi = (uint32_t)(esp + 0x24u);
    /* 427ae9 fld dword ptr [eax + 8] */
    const double t774 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 427aec fld dword ptr [esp + 0x1c] */
    const double t775 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 427af0 fld st(0) */
    /* 427af2 fmulp st(2) */
    const double t776 = R(t774 * t775);
    /* 427af4 fxch st(2) */
    /* 427af6 fsubrp st(1) */
    const double t777 = R(t773 - t776);
    /* 427af8 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t777);
    /* 427afc fld dword ptr [eax + 8] */
    const double t778 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 427aff fld dword ptr [esp + 0x18] */
    const double t779 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 427b03 fld st(0) */
    /* 427b05 fmulp st(2) */
    const double t780 = R(t778 * t779);
    /* 427b07 fld dword ptr [eax] */
    const double t781 = (double)ldf(g + (uint32_t)(eax));
    /* 427b09 fmulp st(4) */
    const double t782 = R(t772 * t781);
    /* 427b0b fxch st(1) */
    /* 427b0d fsubrp st(3) */
    const double t783 = R(t780 - t782);
    /* 427b0f fxch st(2) */
    /* 427b11 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t783);
    /* 427b15 fmul dword ptr [eax] */
    const double t784 = R(t775 * (double)ldf(g + (uint32_t)(eax)));
    /* 427b17 fld dword ptr [eax + 4] */
    const double t785 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 427b1a fmulp st(2) */
    const double t786 = R(t779 * t785);
    /* 427b1c fsubrp st(1) */
    const double t787 = R(t784 - t786);
    /* 427b1e fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t787);
    /* 427b22 call 0x427cc0 */
    esp -= 4; wr32(g + esp, 0x427b27u);
    goto L_427cc0_0;
    L_426ba0_0: COVX(0x426ba0);
    /* 426ba0 test eax, eax */
    const uint32_t t788 = (eax & eax);
    /* 426ba2 je 0x426bea */
    if (t788 == 0) {
    fl_z = t788 == 0; fl_s = ((int32_t)t788 < 0);
    goto L_426bea_0;
    }
    fl_z = t788 == 0; fl_s = ((int32_t)t788 < 0);
    fl_r = t788;
    goto L_426ba4_0;
    L_42739c_0: COVX(0x42739c);
    /* 42739c pop ebx */
    const uint32_t t789 = rd32(g + esp);
    esp += 4;
    ebx = t789;
    /* 42739d mov esp, ebp */
    esp = ebp;
    /* 42739f pop ebp */
    const uint32_t t790 = rd32(g + esp);
    esp += 4;
    ebp = t790;
    /* 4273a0 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42aab0_0: COVX(0x42aab0);
    /* 42aab0 mov edx, ecx */
    edx = ecx;
    /* 42aab2 sar ecx, 4 */
    const uint32_t t791 = (uint32_t)((int32_t)ecx >> 4);
    ecx = t791;
    /* 42aab5 and ecx, 0xfff */
    const uint32_t t792 = (uint32_t)(ecx & 0xfffu);
    ecx = t792;
    /* 42aabb mov eax, ecx */
    eax = ecx;
    /* 42aabd and edx, 0xf */
    const uint32_t t793 = (uint32_t)(edx & 0xfu);
    edx = t793;
    /* 42aac0 sub esp, 8 */
    const uint32_t t794 = (uint32_t)(esp - 0x8u);
    const uint32_t t795 = esp;
    esp = t794;
    /* 42aac3 and eax, 0xc00 */
    const uint32_t t796 = (uint32_t)(eax & 0xc00u);
    eax = t796;
    /* 42aac8 test edx, edx */
    const uint32_t t797 = (edx & edx);
    /* 42aaca jne 0x42ab49 */
    if (t797 != 0) {
    fl_z = t797 == 0; fl_s = ((int32_t)t797 < 0);
    fl_r = t797;
    goto L_42ab49_0;
    }
    fl_z = t797 == 0; fl_s = ((int32_t)t797 < 0);
    fl_r = t797;
    goto L_42aacc_0;
    L_426dea_0: COVX(0x426dea);
    /* 426dea fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 426dee mov ecx, edi */
    ecx = edi;
    /* 426df0 call 0x42ac30 */
    esp -= 4; wr32(g + esp, 0x426df5u);
    goto L_42ac30_0;
    L_426e40_0: COVX(0x426e40);
    /* 426e40 sub esp, 0x30 */
    const uint32_t t798 = (uint32_t)(esp - 0x30u);
    const uint32_t t799 = esp;
    esp = t798;
    /* 426e43 push edi */
    const uint32_t t800 = edi;
    esp -= 4; wr32(g + esp, t800);
    /* 426e44 mov edi, eax */
    edi = eax;
    /* 426e46 test edi, edi */
    const uint32_t t801 = (edi & edi);
    /* 426e48 je 0x426f95 */
    if (t801 == 0) {
    fl_z = t801 == 0; fl_s = ((int32_t)t801 < 0);
    goto L_426f95_0;
    }
    fl_z = t801 == 0; fl_s = ((int32_t)t801 < 0);
    fl_r = t801;
    goto L_426e4e_0;
    L_77e144_0: COVX(0x77e144);
    /* 77e144 fld dword ptr [0x8af004] */
    const double t802 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 77e14a mov eax, dword ptr [0x267053c] */
    eax = rd32(g + (uint32_t)(0x267053cu));
    /* 77e14f fld st(0) */
    /* 77e151 fld dword ptr [0x25eff4c] */
    const double t803 = (double)ldf(g + (uint32_t)(0x25eff4cu));
    /* 77e157 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    /* 77e15c fucom st(1) */
    fccv = cmpcc(t803, t802);
    /* 77e15e fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77e160 fstp st(1) */
    /* 77e162 test ah, 0x44 */
    /* 77e165 jnp 0x77e1b0 */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t803; const double n1_ = t802; x[0] = n0_; x[1] = n1_; }
    goto L_77e1b0_0;
    }
    { const double n0_ = t803; const double n1_ = t802; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e167_0;
    L_41ae60_0: COVX(0x41ae60);
    /* 41ae60 mov ecx, dword ptr [esp + 4] */
    ecx = rd32(g + (uint32_t)(esp + 0x4u));
    /* 41ae64 movzx edx, cl */
    edx = ((ecx >> 0) & 0xFFu);
    /* 41ae67 mov dword ptr [esp + 4], edx */
    wr32(g + (uint32_t)(esp + 0x4u), edx);
    /* 41ae6b mov edx, ecx */
    edx = ecx;
    /* 41ae6d fild dword ptr [esp + 4] */
    const double t804 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x4u));
    /* 41ae71 shr edx, 8 */
    const uint32_t t805 = (uint32_t)(edx >> 8);
    edx = t805;
    /* 41ae74 fld qword ptr [0x905028] */
    const double t806 = ldd(g + (uint32_t)(0x905028u));
    /* 41ae7a movzx edx, dl */
    edx = ((edx >> 0) & 0xFFu);
    /* 41ae7d fdiv st(1), st(0) */
    const double t807 = R(t804 / t806);
    /* 41ae7f mov dword ptr [esp + 4], edx */
    wr32(g + (uint32_t)(esp + 0x4u), edx);
    /* 41ae83 mov edx, ecx */
    edx = ecx;
    /* 41ae85 shr edx, 0x10 */
    const uint32_t t808 = (uint32_t)(edx >> 16);
    edx = t808;
    /* 41ae88 movzx edx, dl */
    edx = ((edx >> 0) & 0xFFu);
    /* 41ae8b shr ecx, 0x18 */
    const uint32_t t809 = (uint32_t)(ecx >> 24);
    ecx = t809;
    /* 41ae8e fxch st(1) */
    /* 41ae90 fstp dword ptr [eax] */
    stf(g + (uint32_t)(eax), (float)t807);
    /* 41ae92 fild dword ptr [esp + 4] */
    const double t810 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x4u));
    /* 41ae96 mov dword ptr [esp + 4], edx */
    wr32(g + (uint32_t)(esp + 0x4u), edx);
    /* 41ae9a fdiv st(1) */
    const double t811 = R(t810 / t806);
    /* 41ae9c fstp dword ptr [eax + 4] */
    stf(g + (uint32_t)(eax + 0x4u), (float)t811);
    /* 41ae9f fild dword ptr [esp + 4] */
    const double t812 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x4u));
    /* 41aea3 mov dword ptr [esp + 4], ecx */
    wr32(g + (uint32_t)(esp + 0x4u), ecx);
    /* 41aea7 fdiv st(1) */
    const double t813 = R(t812 / t806);
    /* 41aea9 fstp dword ptr [eax + 8] */
    stf(g + (uint32_t)(eax + 0x8u), (float)t813);
    /* 41aeac fild dword ptr [esp + 4] */
    const double t814 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x4u));
    /* 41aeb0 fdivrp st(1) */
    const double t815 = R(t814 / t806);
    /* 41aeb2 fstp dword ptr [eax + 0xc] */
    stf(g + (uint32_t)(eax + 0xcu), (float)t815);
    /* 41aeb5 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41f5d6_0: COVX(0x41f5d6);
    /* 41f5d6 mov eax, dword ptr [0x1a557bc] */
    eax = rd32(g + (uint32_t)(0x1a557bcu));
    /* 41f5db mov ecx, dword ptr [esp + 4] */
    ecx = rd32(g + (uint32_t)(esp + 0x4u));
    /* 41f5df mov edx, dword ptr [esp + 8] */
    edx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 41f5e3 add eax, 0x2e8 */
    const uint32_t t816 = (uint32_t)(eax + 0x2e8u);
    eax = t816;
    /* 41f5e8 mov dword ptr [eax], ecx */
    wr32(g + (uint32_t)(eax), ecx);
    /* 41f5ea mov ecx, dword ptr [esp + 0xc] */
    ecx = rd32(g + (uint32_t)(esp + 0xcu));
    /* 41f5ee mov dword ptr [eax + 4], edx */
    wr32(g + (uint32_t)(eax + 0x4u), edx);
    /* 41f5f1 mov edx, dword ptr [esp + 0x10] */
    edx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 41f5f5 add esp, 4 */
    const uint32_t t817 = (uint32_t)(esp + 0x4u);
    esp = t817;
    /* 41f5f8 mov dword ptr [eax + 8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 41f5fb mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 41f601 push eax */
    const uint32_t t818 = eax;
    esp -= 4; wr32(g + esp, t818);
    /* 41f602 mov dword ptr [eax + 0xc], edx */
    wr32(g + (uint32_t)(eax + 0xcu), edx);
    /* 41f605 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 41f607 mov eax, dword ptr [edx + 0xf4] */
    eax = rd32(g + (uint32_t)(edx + 0xf4u));
    /* 41f60d push 0x44 */
    const uint32_t t819 = 0x44u;
    esp -= 4; wr32(g + esp, t819);
    /* 41f60f push 0 */
    const uint32_t t820 = 0x0u;
    esp -= 4; wr32(g + esp, t820);
    /* 41f611 call eax */
    const uint32_t t821 = eax;
    CALLI(t821, 0x41f613u, 0, 0);
    /* 41f613 mov esp, ebp */
    esp = ebp;
    /* 41f615 pop ebp */
    const uint32_t t822 = rd32(g + esp);
    esp += 4;
    ebp = t822;
    /* 41f616 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42a950_0: COVX(0x42a950);
    /* 42a950 push ecx */
    const uint32_t t823 = ecx;
    esp -= 4; wr32(g + esp, t823);
    /* 42a951 fld dword ptr [esp + 0xc] */
    const double t824 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 42a955 fld qword ptr [0x905028] */
    const double t825 = ldd(g + (uint32_t)(0x905028u));
    /* 42a95b fnstcw word ptr [esp + 0xc] */
    wr16(g + (uint32_t)(esp + 0xcu), X86C_FNSTCW());
    /* 42a95f movzx eax, word ptr [esp + 0xc] */
    eax = rd16z(g + (uint32_t)(esp + 0xcu));
    /* 42a964 fmul st(1), st(0) */
    const double t826 = R(t824 * t825);
    /* 42a966 or eax, 0xc00 */
    const uint32_t t827 = (uint32_t)(eax | 0xc00u);
    eax = t827;
    /* 42a96b fxch st(1) */
    /* 42a96d mov dword ptr [esp], eax */
    wr32(g + (uint32_t)(esp), eax);
    /* 42a970 fldcw word ptr [esp] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp)));
    /* 42a973 fistp dword ptr [esp] */
    wr32(g + (uint32_t)(esp), X86C_FIST32(t826));
    /* 42a976 mov al, byte ptr [esp] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp)]) & 0xFFu) << 0);
    /* 42a979 mov byte ptr [esp], al */
    wr8(g + (uint32_t)(esp), (u8)(((eax >> 0) & 0xFFu)));
    /* 42a97c mov byte ptr [esp + 3], 0xff */
    wr8(g + (uint32_t)(esp + 0x3u), (u8)(0xffu));
    /* 42a981 fldcw word ptr [esp + 0xc] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0xcu)));
    /* 42a985 fld dword ptr [esp + 0x10] */
    const double t828 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 42a989 fnstcw word ptr [esp + 0xc] */
    wr16(g + (uint32_t)(esp + 0xcu), X86C_FNSTCW());
    /* 42a98d fmul st(1) */
    X86C_RCSYNC();
    const double t829 = R(t828 * t825);
    /* 42a98f movzx eax, word ptr [esp + 0xc] */
    eax = rd16z(g + (uint32_t)(esp + 0xcu));
    /* 42a994 or eax, 0xc00 */
    const uint32_t t830 = (uint32_t)(eax | 0xc00u);
    eax = t830;
    /* 42a999 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 42a99d fldcw word ptr [esp + 0x10] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x10u)));
    /* 42a9a1 fistp dword ptr [esp + 0x10] */
    wr32(g + (uint32_t)(esp + 0x10u), X86C_FIST32(t829));
    /* 42a9a5 mov cl, byte ptr [esp + 0x10] */
    ecx = (ecx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x10u)]) & 0xFFu) << 0);
    /* 42a9a9 mov byte ptr [esp + 1], cl */
    wr8(g + (uint32_t)(esp + 0x1u), (u8)(((ecx >> 0) & 0xFFu)));
    /* 42a9ad fldcw word ptr [esp + 0xc] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0xcu)));
    /* 42a9b1 fmul dword ptr [esp + 0x14] */
    X86C_RCSYNC();
    const double t831 = R(t825 * (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 42a9b5 fnstcw word ptr [esp + 0xc] */
    wr16(g + (uint32_t)(esp + 0xcu), X86C_FNSTCW());
    /* 42a9b9 movzx eax, word ptr [esp + 0xc] */
    eax = rd16z(g + (uint32_t)(esp + 0xcu));
    /* 42a9be or eax, 0xc00 */
    const uint32_t t832 = (uint32_t)(eax | 0xc00u);
    eax = t832;
    /* 42a9c3 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 42a9c7 fldcw word ptr [esp + 0x10] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0x10u)));
    /* 42a9cb fistp dword ptr [esp + 0x10] */
    wr32(g + (uint32_t)(esp + 0x10u), X86C_FIST32(t831));
    /* 42a9cf mov dl, byte ptr [esp + 0x10] */
    edx = (edx & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x10u)]) & 0xFFu) << 0);
    /* 42a9d3 mov byte ptr [esp + 2], dl */
    wr8(g + (uint32_t)(esp + 0x2u), (u8)(((edx >> 0) & 0xFFu)));
    /* 42a9d7 mov eax, dword ptr [esp] */
    eax = rd32(g + (uint32_t)(esp));
    /* 42a9da fldcw word ptr [esp + 0xc] */
    X86C_FLDCW(rd16z(g + (uint32_t)(esp + 0xcu)));
    /* 42a9de push eax */
    const uint32_t t833 = eax;
    esp -= 4; wr32(g + esp, t833);
    /* 42a9df mov eax, dword ptr [esp + 0xc] */
    eax = rd32(g + (uint32_t)(esp + 0xcu));
    /* 42a9e3 shl eax, 6 */
    const uint32_t t834 = (uint32_t)(eax << 6);
    eax = t834;
    /* 42a9e6 add eax, 0x25f0120 */
    const uint32_t t835 = (uint32_t)(eax + 0x25f0120u);
    eax = t835;
    /* 42a9eb call 0x41f2a0 */
    X86C_RCSYNC();
    esp -= 4; wr32(g + esp, 0x42a9f0u);
    goto L_41f2a0_0;
    L_487152_0: COVX(0x487152);
    /* 487152 fld dword ptr [0x8af004] */
    const double t836 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 487158 mov eax, dword ptr [0x25f0120] */
    eax = rd32(g + (uint32_t)(0x25f0120u));
    /* 48715d fst dword ptr [eax + 0x28] */
    stf(g + (uint32_t)(eax + 0x28u), (float)t836);
    /* 487160 add esp, 0x10 */
    const uint32_t t837 = (uint32_t)(esp + 0x10u);
    esp = t837;
    /* 487163 fst dword ptr [eax + 0x2c] */
    stf(g + (uint32_t)(eax + 0x2cu), (float)t836);
    /* 487166 fld1  */
    /* 487168 fstp dword ptr [eax + 0x30] */
    stf(g + (uint32_t)(eax + 0x30u), (float)1.0);
    /* 48716b fld dword ptr [0x104dd30] */
    const double t838 = (double)ldf(g + (uint32_t)(0x104dd30u));
    /* 487171 fstp dword ptr [eax + 0x38] */
    stf(g + (uint32_t)(eax + 0x38u), (float)t838);
    /* 487174 fstp dword ptr [eax + 0x3c] */
    stf(g + (uint32_t)(eax + 0x3cu), (float)t836);
    /* 487177 fld dword ptr [0xc64b44] */
    const double t839 = (double)ldf(g + (uint32_t)(0xc64b44u));
    /* 48717d fstp dword ptr [eax + 0x40] */
    stf(g + (uint32_t)(eax + 0x40u), (float)t839);
    /* 487180 fld dword ptr [0x1196584] */
    const double t840 = (double)ldf(g + (uint32_t)(0x1196584u));
    /* 487186 fstp dword ptr [eax + 0x34] */
    stf(g + (uint32_t)(eax + 0x34u), (float)t840);
    /* 487189 mov al, 0xff */
    eax = (eax & ~(0xFFu << 0)) | (((0xffu) & 0xFFu) << 0);
    /* 48718b mov byte ptr [esp + 8], al */
    wr8(g + (uint32_t)(esp + 0x8u), (u8)(((eax >> 0) & 0xFFu)));
    /* 48718f mov byte ptr [esp + 9], al */
    wr8(g + (uint32_t)(esp + 0x9u), (u8)(((eax >> 0) & 0xFFu)));
    /* 487193 mov byte ptr [esp + 0xa], al */
    wr8(g + (uint32_t)(esp + 0xau), (u8)(((eax >> 0) & 0xFFu)));
    /* 487197 mov byte ptr [esp + 0xb], al */
    wr8(g + (uint32_t)(esp + 0xbu), (u8)(((eax >> 0) & 0xFFu)));
    /* 48719b mov eax, dword ptr [esp + 8] */
    eax = rd32(g + (uint32_t)(esp + 0x8u));
    /* 48719f push eax */
    const uint32_t t841 = eax;
    esp -= 4; wr32(g + esp, t841);
    /* 4871a0 mov eax, 1 */
    eax = 0x1u;
    /* 4871a5 call 0x41f4e0 */
    esp -= 4; wr32(g + esp, 0x4871aau);
    goto L_41f4e0_0;
    L_4ee432_0: COVX(0x4ee432);
    /* 4ee432 cmp dword ptr [esi + 0x1dcff50], 1 */
    const uint32_t t842 = rd32(g + (uint32_t)(esi + 0x1dcff50u));
    const uint32_t t843 = 0x1u;
    /* 4ee439 jne 0x4ee484 */
    if (t842 != t843) {
    fl_z = (uint32_t)t842 == (uint32_t)t843; fl_s = ((int32_t)(uint32_t)(t842 - t843) < 0);
    goto L_4ee484_0;
    }
    fl_z = (uint32_t)t842 == (uint32_t)t843; fl_s = ((int32_t)(uint32_t)(t842 - t843) < 0);
    fl_a = t842; fl_b = t843;
    goto L_4ee43b_0;
    L_4ebd84_0: COVX(0x4ebd84);
    /* 4ebd84 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebd34_0: COVX(0x4ebd34);
    /* 4ebd34 push esi */
    const uint32_t t844 = esi;
    esp -= 4; wr32(g + esp, t844);
    /* 4ebd35 mov esi, ecx */
    esi = ecx;
    /* 4ebd37 mov edx, eax */
    edx = eax;
    /* 4ebd39 imul esi, esi, 0x24d8 */
    const uint32_t t845 = (uint32_t)(esi * 0x24d8u);
    esi = t845;
    /* 4ebd3f imul edx, edx, 0x114 */
    const uint32_t t846 = (uint32_t)(edx * 0x114u);
    edx = t846;
    /* 4ebd45 mov dword ptr [edx + esi + 0x1dd0198], 0 */
    wr32(g + (uint32_t)(edx + esi + 0x1dd0198u), 0x0u);
    /* 4ebd50 cmp dword ptr [esi + 0x1dd0194], eax */
    const uint32_t t847 = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    const uint32_t t848 = eax;
    /* 4ebd56 jne 0x4ebd83 */
    if (t847 != t848) {
    fl_z = (uint32_t)t847 == (uint32_t)t848; fl_s = ((int32_t)(uint32_t)(t847 - t848) < 0);
    goto L_4ebd83_0;
    }
    fl_z = (uint32_t)t847 == (uint32_t)t848; fl_s = ((int32_t)(uint32_t)(t847 - t848) < 0);
    fl_a = t847; fl_b = t848;
    goto L_4ebd58_0;
    L_4ebcd0_0: COVX(0x4ebcd0);
    /* 4ebcd0 imul ecx, ecx, 0x24d8 */
    const uint32_t t849 = (uint32_t)(ecx * 0x24d8u);
    ecx = t849;
    /* 4ebcd6 cmp eax, dword ptr [ecx + 0x1dd0194] */
    const uint32_t t850 = eax;
    const uint32_t t851 = rd32(g + (uint32_t)(ecx + 0x1dd0194u));
    /* 4ebcdc jle 0x4ebce1 */
    if ((int32_t)t850 <= (int32_t)t851) {
    fl_z = (uint32_t)t850 == (uint32_t)t851; fl_s = ((int32_t)(uint32_t)(t850 - t851) < 0);
    fl_a = t850; fl_b = t851;
    goto L_4ebce1_0;
    }
    fl_z = (uint32_t)t850 == (uint32_t)t851; fl_s = ((int32_t)(uint32_t)(t850 - t851) < 0);
    fl_a = t850; fl_b = t851;
    goto L_4ebcde_0;
    L_4ee406_0: COVX(0x4ee406);
    /* 4ee406 pop edi */
    const uint32_t t852 = rd32(g + esp);
    esp += 4;
    edi = t852;
    /* 4ee407 mov dword ptr [esi + 0x1dcff4c], 0 */
    wr32(g + (uint32_t)(esi + 0x1dcff4cu), 0x0u);
    /* 4ee411 pop esi */
    const uint32_t t853 = rd32(g + esp);
    esp += 4;
    esi = t853;
    /* 4ee412 pop ebx */
    const uint32_t t854 = rd32(g + esp);
    esp += 4;
    ebx = t854;
    /* 4ee413 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4edca7_0: COVX(0x4edca7);
    /* 4edca7 pop edi */
    const uint32_t t855 = rd32(g + esp);
    esp += 4;
    edi = t855;
    /* 4edca8 xor eax, eax */
    eax = 0u;
    /* 4edcaa pop esi */
    const uint32_t t856 = rd32(g + esp);
    esp += 4;
    esi = t856;
    /* 4edcab add esp, 0x18 */
    const uint32_t t857 = (uint32_t)(esp + 0x18u);
    esp = t857;
    /* 4edcae ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4edc7f_0: COVX(0x4edc7f);
    /* 4edc7f fld dword ptr [0x1de94a4] */
    const double t858 = (double)ldf(g + (uint32_t)(0x1de94a4u));
    /* 4edc85 fcomp qword ptr [0x905668] */
    fccv = cmpcc(t858, ldd(g + (uint32_t)(0x905668u)));
    /* 4edc8b fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edc8d test ah, 0x41 */
    /* 4edc90 je 0x4edca7 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edc92_0;
    L_4ee501_0: COVX(0x4ee501);
    /* 4ee501 mov edx, 0x16 */
    edx = 0x16u;
    /* 4ee506 mov eax, ebx */
    eax = ebx;
    /* 4ee508 call 0x4ebbe0 */
    esp -= 4; wr32(g + esp, 0x4ee50du);
    goto L_4ebbe0_0;
    L_4f096b_0: COVX(0x4f096b);
    /* 4f096b mov eax, dword ptr [ebp] */
    eax = rd32(g + (uint32_t)(ebp));
    /* 4f096e test eax, eax */
    const uint32_t t859 = (eax & eax);
    /* 4f0970 je 0x4f097b */
    if (t859 == 0) {
    fl_z = t859 == 0; fl_s = ((int32_t)t859 < 0);
    fl_r = t859;
    goto L_4f097b_0;
    }
    fl_z = t859 == 0; fl_s = ((int32_t)t859 < 0);
    fl_r = t859;
    goto L_4f0972_0;
    L_4f0962_0: COVX(0x4f0962);
    /* 4f0962 push eax */
    const uint32_t t860 = eax;
    esp -= 4; wr32(g + esp, t860);
    /* 4f0963 call 0x4275b0 */
    esp -= 4; wr32(g + esp, 0x4f0968u);
    goto L_4275b0_0;
    L_4ecc76_0: COVX(0x4ecc76);
    /* 4ecc76 fld dword ptr [esi + 0x14] */
    const double t861 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 4ecc79 mov ebp, dword ptr [ecx*4 + 0x1de9600] */
    ebp = rd32(g + (uint32_t)(4*ecx + 0x1de9600u));
    /* 4ecc80 mov edi, ecx */
    edi = ecx;
    /* 4ecc82 imul edi, edi, 0x32 */
    const uint32_t t862 = (uint32_t)(edi * 0x32u);
    edi = t862;
    /* 4ecc85 add eax, edi */
    const uint32_t t863 = (uint32_t)(eax + edi);
    eax = t863;
    /* 4ecc87 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4ecc8a add eax, eax */
    const uint32_t t864 = (uint32_t)(eax + eax);
    eax = t864;
    /* 4ecc8c add eax, eax */
    const uint32_t t865 = (uint32_t)(eax + eax);
    eax = t865;
    /* 4ecc8e fsub dword ptr [eax + 0x19ef4d8] */
    const double t866 = R(t861 - (double)ldf(g + (uint32_t)(eax + 0x19ef4d8u)));
    /* 4ecc94 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t866);
    /* 4ecc98 fld dword ptr [esi + 0x18] */
    const double t867 = (double)ldf(g + (uint32_t)(esi + 0x18u));
    /* 4ecc9b fsub dword ptr [eax + 0x19ef4dc] */
    const double t868 = R(t867 - (double)ldf(g + (uint32_t)(eax + 0x19ef4dcu)));
    /* 4ecca1 fadd dword ptr [ebp + 0x13c] */
    const double t869 = R(t868 + (double)ldf(g + (uint32_t)(ebp + 0x13cu)));
    /* 4ecca7 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t869);
    /* 4eccab fld dword ptr [esi + 0x1c] */
    const double t870 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 4eccae fsub dword ptr [eax + 0x19ef4e0] */
    const double t871 = R(t870 - (double)ldf(g + (uint32_t)(eax + 0x19ef4e0u)));
    /* 4eccb4 lea eax, [esp + 0x18] */
    eax = (uint32_t)(esp + 0x18u);
    /* 4eccb8 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t871);
    /* 4eccbc call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4eccc1u);
    goto L_77fc30_0;
    L_4ecc73_0: COVX(0x4ecc73);
    /* 4ecc73 lea eax, [ebx - 1] */
    eax = (uint32_t)(ebx + 0xffffffffu);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4ecc76_0;
    L_4ec988_0: COVX(0x4ec988);
    /* 4ec988 add esi, ecx */
    const uint32_t t872 = (uint32_t)(esi + ecx);
    esi = t872;
    /* 4ec98a movzx ecx, si */
    ecx = (esi & 0xFFFFu);
    /* 4ec98d pop edi */
    const uint32_t t873 = rd32(g + esp);
    esp += 4;
    edi = t873;
    /* 4ec98e movzx ecx, cx */
    ecx = (ecx & 0xFFFFu);
    /* 4ec991 pop esi */
    const uint32_t t874 = rd32(g + esp);
    esp += 4;
    esi = t874;
    /* 4ec992 mov dword ptr [eax + 0x1dcff40], ecx */
    wr32(g + (uint32_t)(eax + 0x1dcff40u), ecx);
    /* 4ec998 pop ebx */
    const uint32_t t875 = rd32(g + esp);
    esp += 4;
    ebx = t875;
    /* 4ec999 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ec976_0: COVX(0x4ec976);
    /* 4ec976 sub ecx, esi */
    const uint32_t t876 = (uint32_t)(ecx - esi);
    const uint32_t t877 = ecx;
    ecx = t876;
    /* 4ec978 movzx ecx, cx */
    ecx = (ecx & 0xFFFFu);
    /* 4ec97b pop edi */
    const uint32_t t878 = rd32(g + esp);
    esp += 4;
    edi = t878;
    /* 4ec97c movzx ecx, cx */
    ecx = (ecx & 0xFFFFu);
    /* 4ec97f pop esi */
    const uint32_t t879 = rd32(g + esp);
    esp += 4;
    esi = t879;
    /* 4ec980 mov dword ptr [eax + 0x1dcff40], ecx */
    wr32(g + (uint32_t)(eax + 0x1dcff40u), ecx);
    /* 4ec986 pop ebx */
    const uint32_t t880 = rd32(g + esp);
    esp += 4;
    ebx = t880;
    /* 4ec987 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ec964_0: COVX(0x4ec964);
    /* 4ec964 pop edi */
    const uint32_t t881 = rd32(g + esp);
    esp += 4;
    edi = t881;
    /* 4ec965 pop esi */
    const uint32_t t882 = rd32(g + esp);
    esp += 4;
    esi = t882;
    /* 4ec966 mov dword ptr [eax + 0x1dcff40], edx */
    wr32(g + (uint32_t)(eax + 0x1dcff40u), edx);
    /* 4ec96c pop ebx */
    const uint32_t t883 = rd32(g + esp);
    esp += 4;
    ebx = t883;
    /* 4ec96d ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eb7da_0: COVX(0x4eb7da);
    /* 4eb7da call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb7dfu, 0, 0);
    /* 4eb7df mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb7e3 fild dword ptr [esp + 8] */
    const double t884 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb7e7 fmul qword ptr [0x904e90] */
    const double t885 = R(t884 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb7ed fsub qword ptr [0x904e98] */
    const double t886 = R(t885 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb7f3 fmul dword ptr [esi + 0x1dd00a8] */
    const double t887 = R(t886 * (double)ldf(g + (uint32_t)(esi + 0x1dd00a8u)));
    /* 4eb7f9 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t887);
    /* 4eb7fd call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb802u, 0, 0);
    /* 4eb802 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb806 fild dword ptr [esp + 8] */
    const double t888 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb80a fmul qword ptr [0x904e90] */
    const double t889 = R(t888 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb810 fsub qword ptr [0x904e98] */
    const double t890 = R(t889 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb816 fmul dword ptr [esi + 0x1dd00a8] */
    const double t891 = R(t890 * (double)ldf(g + (uint32_t)(esi + 0x1dd00a8u)));
    /* 4eb81c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t891);
    /* 4eb820 call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb825u, 0, 0);
    /* 4eb825 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb829 fild dword ptr [esp + 8] */
    const double t892 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb82d mov eax, dword ptr [esi + 0x1dd00a4] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd00a4u));
    /* 4eb833 fmul qword ptr [0x904e90] */
    const double t893 = R(t892 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb839 fsub qword ptr [0x904e98] */
    const double t894 = R(t893 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb83f fmul dword ptr [esi + 0x1dd00a8] */
    const double t895 = R(t894 * (double)ldf(g + (uint32_t)(esi + 0x1dd00a8u)));
    /* 4eb845 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t895);
    /* 4eb849 test eax, eax */
    const uint32_t t896 = (eax & eax);
    /* 4eb84b jle 0x4eb856 */
    if ((int32_t)t896 <= 0) {
    fl_z = t896 == 0; fl_s = ((int32_t)t896 < 0);
    fl_r = t896;
    goto L_4eb856_0;
    }
    fl_z = t896 == 0; fl_s = ((int32_t)t896 < 0);
    fl_r = t896;
    goto L_4eb84d_0;
    L_4eb6ff_0: COVX(0x4eb6ff);
    /* 4eb6ff sub eax, 1 */
    const uint32_t t897 = (uint32_t)(eax - 0x1u);
    const uint32_t t898 = eax;
    eax = t897;
    /* 4eb702 jne 0x4eb896 */
    if (t897 != 0) {
    fl_z = t897 == 0; fl_s = ((int32_t)t897 < 0);
    goto L_4eb896_0;
    }
    fl_z = t897 == 0; fl_s = ((int32_t)t897 < 0);
    fl_a = t898; fl_b = 0x1u; fl_r = t897;
    goto L_4eb708_0;
    L_4eb98d_0: COVX(0x4eb98d);
    /* 4eb98d call 0x4ec9a0 */
    esp -= 4; wr32(g + esp, 0x4eb992u);
    goto L_4ec9a0_0;
    L_4f039a_0: COVX(0x4f039a);
    /* 4f039a test ebx, ebx */
    const uint32_t t899 = (ebx & ebx);
    /* 4f039c je 0x4f03b5 */
    if (t899 == 0) {
    fl_z = t899 == 0; fl_s = ((int32_t)t899 < 0);
    fl_r = t899;
    goto L_4f03b5_0;
    }
    fl_z = t899 == 0; fl_s = ((int32_t)t899 < 0);
    fl_r = t899;
    goto L_4f039e_0;
    L_4f0386_0: COVX(0x4f0386);
    /* 4f0386 push 0x30 */
    const uint32_t t900 = 0x30u;
    esp -= 4; wr32(g + esp, t900);
    /* 4f0388 push ebx */
    const uint32_t t901 = ebx;
    esp -= 4; wr32(g + esp, t901);
    /* 4f0389 push edi */
    const uint32_t t902 = edi;
    esp -= 4; wr32(g + esp, t902);
    /* 4f038a call 0x7a62f0 */
    CALL(sub_7a62f0, 0x7a62f0u, 0x4f038fu, 0, 0);
    /* 4f038f mov ebx, edi */
    ebx = edi;
    /* 4f0391 add esp, 0xc */
    const uint32_t t903 = (uint32_t)(esp + 0xcu);
    esp = t903;
    /* 4f0394 mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    fl_z = t903 == 0; fl_s = ((int32_t)t903 < 0);
    goto L_4f039a_0;
    L_424611_0: COVX(0x424611);
    /* 424611 mov edx, dword ptr [eax + 4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 424614 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[0]);
    /* 424618 fild dword ptr [eax + 4] */
    const double t904 = (double)(int32_t)rd32(g + (uint32_t)(eax + 0x4u));
    /* 42461b test edx, edx */
    const uint32_t t905 = (edx & edx);
    /* 42461d jge 0x424625 */
    if (!((int32_t)t905 < 0)) {
    { const double n0_ = t904; x[0] = n0_; }
    fl_z = t905 == 0; fl_s = ((int32_t)t905 < 0);
    goto L_424625_0;
    }
    { const double n0_ = t904; x[0] = n0_; }
    fl_z = t905 == 0; fl_s = ((int32_t)t905 < 0);
    fl_r = t905;
    goto L_42461f_0;
    L_42460b_0: COVX(0x42460b);
    /* 42460b fadd dword ptr [0x904df8] */
    const double t906 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t906; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_424611_0;
    L_42b230_0: COVX(0x42b230);
    /* 42b230 sub esp, 8 */
    const uint32_t t907 = (uint32_t)(esp - 0x8u);
    const uint32_t t908 = esp;
    esp = t907;
    /* 42b233 fld dword ptr [esp + 0x14] */
    const double t909 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 42b237 sub esp, 0x10 */
    const uint32_t t910 = (uint32_t)(esp - 0x10u);
    const uint32_t t911 = esp;
    esp = t910;
    /* 42b23a fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t909);
    /* 42b23e mov eax, 0x25eff00 */
    eax = 0x25eff00u;
    /* 42b243 fld dword ptr [esp + 0x20] */
    const double t912 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 42b247 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t912);
    /* 42b24b fld dword ptr [0x174ba64] */
    const double t913 = (double)ldf(g + (uint32_t)(0x174ba64u));
    /* 42b251 fdiv qword ptr [0x9057b8] */
    const double t914 = R(t913 / ldd(g + (uint32_t)(0x9057b8u)));
    /* 42b257 fld dword ptr [0x174ba68] */
    const double t915 = (double)ldf(g + (uint32_t)(0x174ba68u));
    /* 42b25d fdiv qword ptr [0x9057b0] */
    const double t916 = R(t915 / ldd(g + (uint32_t)(0x9057b0u)));
    /* 42b263 fdivp st(1) */
    const double t917 = R(t914 / t916);
    /* 42b265 fmul dword ptr [esp + 0x1c] */
    const double t918 = R(t917 * (double)ldf(g + (uint32_t)(esp + 0x1cu)));
    /* 42b269 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t918);
    /* 42b26d fld dword ptr [esp + 0x14] */
    const double t919 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 42b271 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t919);
    /* 42b275 fild dword ptr [0x25efee4] */
    const double t920 = (double)(int32_t)rd32(g + (uint32_t)(0x25efee4u));
    /* 42b27b fmul qword ptr [0x9057a0] */
    const double t921 = R(t920 * ldd(g + (uint32_t)(0x9057a0u)));
    /* 42b281 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t921);
    /* 42b285 fld dword ptr [esp + 0x14] */
    const double t922 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 42b289 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t922);
    /* 42b28c call 0x427220 */
    esp -= 4; wr32(g + esp, 0x42b291u);
    goto L_427220_0;
    L_458e8e_0: COVX(0x458e8e);
    /* 458e8e add esp, 0xc */
    const uint32_t t923 = (uint32_t)(esp + 0xcu);
    esp = t923;
    /* 458e91 mov esp, ebp */
    esp = ebp;
    /* 458e93 pop ebp */
    const uint32_t t924 = rd32(g + esp);
    esp += 4;
    ebp = t924;
    /* 458e94 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_458d21_0: COVX(0x458d21);
    /* 458d21 fstp st(2) */
    /* 458d23 fmul dword ptr [0x1945854] */
    const double t925 = R(x[1] * (double)ldf(g + (uint32_t)(0x1945854u)));
    /* 458d29 fsubp st(1) */
    const double t926 = R(x[0] - t925);
    /* 458d2b fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t926);
    /* 458d2f jmp 0x458dc4 */
    goto L_458dc4_0;
    L_458d01_0: COVX(0x458d01);
    /* 458d01 fstp st(0) */
    /* 458d03 fld dword ptr [0x1945854] */
    const double t927 = (double)ldf(g + (uint32_t)(0x1945854u));
    /* 458d09 fcomp qword ptr [0x904e70] */
    fccv = cmpcc(t927, ldd(g + (uint32_t)(0x904e70u)));
    /* 458d0f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 458d11 test ah, 0x44 */
    /* 458d14 jp 0x458d46 */
    if (!par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458d46_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_458d16_0;
    L_4ee235_0: COVX(0x4ee235);
    /* 4ee235 add esp, 0xc */
    const uint32_t t928 = (uint32_t)(esp + 0xcu);
    esp = t928;
    /* 4ee238 mov esp, ebp */
    esp = ebp;
    /* 4ee23a pop ebp */
    const uint32_t t929 = rd32(g + esp);
    esp += 4;
    ebp = t929;
    /* 4ee23b ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee354_0: COVX(0x4ee354);
    /* 4ee354 add esp, 0xc */
    const uint32_t t930 = (uint32_t)(esp + 0xcu);
    esp = t930;
    /* 4ee357 mov esp, ebp */
    esp = ebp;
    /* 4ee359 pop ebp */
    const uint32_t t931 = rd32(g + esp);
    esp += 4;
    ebp = t931;
    /* 4ee35a ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_427d20_0: COVX(0x427d20);
    /* 427d20 push ebp */
    const uint32_t t932 = ebp;
    esp -= 4; wr32(g + esp, t932);
    /* 427d21 mov ebp, esp */
    ebp = esp;
    /* 427d23 and esp, 0xfffffff8 */
    const uint32_t t933 = (uint32_t)(esp & 0xfffffff8u);
    esp = t933;
    /* 427d26 sub esp, 8 */
    const uint32_t t934 = (uint32_t)(esp - 0x8u);
    const uint32_t t935 = esp;
    esp = t934;
    /* 427d29 fld dword ptr [eax] */
    const double t936 = (double)ldf(g + (uint32_t)(eax));
    /* 427d2b fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t936);
    /* 427d2e fld dword ptr [esp] */
    const double t937 = (double)ldf(g + (uint32_t)(esp));
    /* 427d31 fmul st(0), st(0) */
    const double t938 = R(t937 * t937);
    /* 427d33 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t938);
    /* 427d37 fld dword ptr [esp + 4] */
    const double t939 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427d3b fadd qword ptr [0x904e00] */
    const double t940 = R(t939 + ldd(g + (uint32_t)(0x904e00u)));
    /* 427d41 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t940);
    /* 427d45 fld dword ptr [eax + 4] */
    const double t941 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 427d48 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t941);
    /* 427d4b fld dword ptr [esp] */
    const double t942 = (double)ldf(g + (uint32_t)(esp));
    /* 427d4e fmul st(0), st(0) */
    const double t943 = R(t942 * t942);
    /* 427d50 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t943);
    /* 427d53 fld dword ptr [esp] */
    const double t944 = (double)ldf(g + (uint32_t)(esp));
    /* 427d56 fadd dword ptr [esp + 4] */
    const double t945 = R(t944 + (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 427d5a fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t945);
    /* 427d5e fld dword ptr [eax + 8] */
    const double t946 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 427d61 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t946);
    /* 427d64 fld dword ptr [esp] */
    const double t947 = (double)ldf(g + (uint32_t)(esp));
    /* 427d67 fmul st(0), st(0) */
    const double t948 = R(t947 * t947);
    /* 427d69 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t948);
    /* 427d6c fld dword ptr [esp] */
    const double t949 = (double)ldf(g + (uint32_t)(esp));
    /* 427d6f fadd dword ptr [esp + 4] */
    const double t950 = R(t949 + (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 427d73 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t950);
    /* 427d77 fld dword ptr [esp + 4] */
    const double t951 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427d7b call 0x8290a0 */
    { const double n0_ = t951; x[0] = n0_; }
    CALL(sub_8290a0, 0x8290a0u, 0x427d80u, 1, 1);
    /* 427d80 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 427d84 fld dword ptr [esp + 4] */
    const double t952 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427d88 mov esp, ebp */
    esp = ebp;
    /* 427d8a pop ebp */
    const uint32_t t953 = rd32(g + esp);
    esp += 4;
    ebp = t953;
    /* 427d8b ret  */
    { const double n0_ = t952; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_427cc8_0: COVX(0x427cc8);
    /* 427cc8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 427ccb fld dword ptr [0x89e8b4] */
    const double t954 = (double)ldf(g + (uint32_t)(0x89e8b4u));
    /* 427cd1 fld dword ptr [esp] */
    const double t955 = (double)ldf(g + (uint32_t)(esp));
    /* 427cd4 fcom st(1) */
    fccv = cmpcc(t955, t954);
    /* 427cd6 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 427cd8 fstp st(1) */
    /* 427cda test ah, 0x41 */
    /* 427cdd mov eax, esi */
    eax = esi;
    /* 427cdf jne 0x427d05 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t955; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_427d05_0;
    }
    { const double n0_ = t955; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_427ce1_0;
    L_427b27_0: COVX(0x427b27);
    /* 427b27 fld dword ptr [esp + 0x2c] */
    const double t956 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 427b2b fld st(0) */
    /* 427b2d fld dword ptr [esp + 0x1c] */
    const double t957 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 427b31 fld st(0) */
    /* 427b33 fmulp st(2) */
    const double t958 = R(t956 * t957);
    /* 427b35 fld dword ptr [esp + 0x20] */
    const double t959 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 427b39 fld st(0) */
    /* 427b3b fld dword ptr [esp + 0x28] */
    const double t960 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 427b3f fld st(0) */
    /* 427b41 fmulp st(2) */
    const double t961 = R(t959 * t960);
    /* 427b43 fxch st(4) */
    /* 427b45 fsubrp st(1) */
    const double t962 = R(t958 - t961);
    /* 427b47 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t962);
    /* 427b4b fld st(0) */
    /* 427b4d fmul dword ptr [esp + 0x24] */
    const double t963 = R(t959 * (double)ldf(g + (uint32_t)(esp + 0x24u)));
    /* 427b51 fld st(4) */
    /* 427b53 fld dword ptr [esp + 0x18] */
    const double t964 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 427b57 fld st(0) */
    /* 427b59 fmulp st(2) */
    const double t965 = R(t956 * t964);
    /* 427b5b fxch st(2) */
    /* 427b5d fsubrp st(1) */
    const double t966 = R(t963 - t965);
    /* 427b5f fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t966);
    /* 427b63 fld st(3) */
    /* 427b65 fmul st(1) */
    const double t967 = R(t960 * t964);
    /* 427b67 fld st(3) */
    /* 427b69 fmul dword ptr [esp + 0x24] */
    const double t968 = R(t957 * (double)ldf(g + (uint32_t)(esp + 0x24u)));
    /* 427b6d fsubp st(1) */
    const double t969 = R(t967 - t968);
    /* 427b6f fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t969);
    /* 427b73 fld dword ptr [esp + 0x24] */
    const double t970 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 427b77 fst dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t970);
    /* 427b79 fld dword ptr [esp + 0xc] */
    const double t971 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 427b7d fstp dword ptr [ebx + 4] */
    stf(g + (uint32_t)(ebx + 0x4u), (float)t971);
    /* 427b80 fxch st(1) */
    /* 427b82 fst dword ptr [ebx + 8] */
    stf(g + (uint32_t)(ebx + 0x8u), (float)t964);
    /* 427b85 fld dword ptr [0x8af004] */
    const double t972 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 427b8b fst dword ptr [ebx + 0xc] */
    stf(g + (uint32_t)(ebx + 0xcu), (float)t972);
    /* 427b8e fxch st(5) */
    /* 427b90 pop edi */
    const uint32_t t973 = rd32(g + esp);
    esp += 4;
    edi = t973;
    /* 427b91 fst dword ptr [ebx + 0x10] */
    stf(g + (uint32_t)(ebx + 0x10u), (float)t960);
    /* 427b94 pop esi */
    const uint32_t t974 = rd32(g + esp);
    esp += 4;
    esi = t974;
    /* 427b95 fld dword ptr [esp + 8] */
    const double t975 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 427b99 mov eax, ebx */
    eax = ebx;
    /* 427b9b fstp dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)t975);
    /* 427b9e fxch st(4) */
    /* 427ba0 fst dword ptr [ebx + 0x18] */
    stf(g + (uint32_t)(ebx + 0x18u), (float)t957);
    /* 427ba3 fxch st(5) */
    /* 427ba5 fst dword ptr [ebx + 0x1c] */
    stf(g + (uint32_t)(ebx + 0x1cu), (float)t972);
    /* 427ba8 fxch st(6) */
    /* 427baa fst dword ptr [ebx + 0x20] */
    stf(g + (uint32_t)(ebx + 0x20u), (float)t956);
    /* 427bad fld dword ptr [esp + 0xc] */
    const double t976 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 427bb1 fstp dword ptr [ebx + 0x24] */
    stf(g + (uint32_t)(ebx + 0x24u), (float)t976);
    /* 427bb4 fxch st(3) */
    /* 427bb6 fst dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)t959);
    /* 427bb9 fxch st(6) */
    /* 427bbb fstp dword ptr [ebx + 0x2c] */
    stf(g + (uint32_t)(ebx + 0x2cu), (float)t972);
    /* 427bbe fld dword ptr [ebp] */
    const double t977 = (double)ldf(g + (uint32_t)(ebp));
    /* 427bc1 fmulp st(2) */
    const double t978 = R(t970 * t977);
    /* 427bc3 fld dword ptr [ebp + 4] */
    const double t979 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 427bc6 fmulp st(4) */
    const double t980 = R(t960 * t979);
    /* 427bc8 fxch st(1) */
    /* 427bca faddp st(3) */
    const double t981 = R(t980 + t978);
    /* 427bcc fld dword ptr [ebp + 8] */
    const double t982 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427bcf fmulp st(2) */
    const double t983 = R(t956 * t982);
    /* 427bd1 fxch st(2) */
    /* 427bd3 faddp st(1) */
    const double t984 = R(t983 + t981);
    /* 427bd5 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t984);
    /* 427bd9 fld dword ptr [esp + 0x2c] */
    const double t985 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 427bdd fchs  */
    const double t986 = -t985;
    /* 427bdf fstp dword ptr [ebx + 0x30] */
    stf(g + (uint32_t)(ebx + 0x30u), (float)t986);
    /* 427be2 fld dword ptr [ebp] */
    const double t987 = (double)ldf(g + (uint32_t)(ebp));
    /* 427be5 fmul dword ptr [esp + 4] */
    const double t988 = R(t987 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 427be9 fld dword ptr [esp + 8] */
    const double t989 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 427bed fmul dword ptr [ebp + 4] */
    const double t990 = R(t989 * (double)ldf(g + (uint32_t)(ebp + 0x4u)));
    /* 427bf0 faddp st(1) */
    const double t991 = R(t988 + t990);
    /* 427bf2 fld dword ptr [ebp + 8] */
    const double t992 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427bf5 fmul dword ptr [esp + 0xc] */
    const double t993 = R(t992 * (double)ldf(g + (uint32_t)(esp + 0xcu)));
    /* 427bf9 faddp st(1) */
    const double t994 = R(t991 + t993);
    /* 427bfb fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t994);
    /* 427bff fld dword ptr [esp + 0x2c] */
    const double t995 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 427c03 fchs  */
    const double t996 = -t995;
    /* 427c05 fstp dword ptr [ebx + 0x34] */
    stf(g + (uint32_t)(ebx + 0x34u), (float)t996);
    /* 427c08 fmul dword ptr [ebp] */
    const double t997 = R(t964 * (double)ldf(g + (uint32_t)(ebp)));
    /* 427c0b fld dword ptr [ebp + 4] */
    const double t998 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 427c0e fmulp st(2) */
    const double t999 = R(t957 * t998);
    /* 427c10 faddp st(1) */
    const double t1000 = R(t999 + t997);
    /* 427c12 fld dword ptr [ebp + 8] */
    const double t1001 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427c15 pop ebp */
    const uint32_t t1002 = rd32(g + esp);
    esp += 4;
    ebp = t1002;
    /* 427c16 fmulp st(2) */
    const double t1003 = R(t959 * t1001);
    /* 427c18 faddp st(1) */
    const double t1004 = R(t1003 + t1000);
    /* 427c1a fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t1004);
    /* 427c1e fld dword ptr [esp + 0x28] */
    const double t1005 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 427c22 fchs  */
    const double t1006 = -t1005;
    /* 427c24 fstp dword ptr [ebx + 0x38] */
    stf(g + (uint32_t)(ebx + 0x38u), (float)t1006);
    /* 427c27 fld1  */
    /* 427c29 fstp dword ptr [ebx + 0x3c] */
    stf(g + (uint32_t)(ebx + 0x3cu), (float)1.0);
    /* 427c2c add esp, 0x24 */
    const uint32_t t1007 = (uint32_t)(esp + 0x24u);
    esp = t1007;
    /* 427c2f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426bea_0: COVX(0x426bea);
    /* 426bea ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426ba4_0: COVX(0x426ba4);
    /* 426ba4 fld dword ptr [ecx] */
    const double t1008 = (double)ldf(g + (uint32_t)(ecx));
    /* 426ba6 fstp dword ptr [eax] */
    stf(g + (uint32_t)(eax), (float)t1008);
    /* 426ba8 fld dword ptr [ecx + 0x10] */
    const double t1009 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 426bab fstp dword ptr [eax + 4] */
    stf(g + (uint32_t)(eax + 0x4u), (float)t1009);
    /* 426bae fld dword ptr [ecx + 0x20] */
    const double t1010 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 426bb1 fstp dword ptr [eax + 8] */
    stf(g + (uint32_t)(eax + 0x8u), (float)t1010);
    /* 426bb4 fld dword ptr [ecx + 0x30] */
    const double t1011 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 426bb7 fstp dword ptr [eax + 0xc] */
    stf(g + (uint32_t)(eax + 0xcu), (float)t1011);
    /* 426bba fld dword ptr [ecx + 4] */
    const double t1012 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 426bbd fstp dword ptr [eax + 0x10] */
    stf(g + (uint32_t)(eax + 0x10u), (float)t1012);
    /* 426bc0 fld dword ptr [ecx + 0x14] */
    const double t1013 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 426bc3 fstp dword ptr [eax + 0x14] */
    stf(g + (uint32_t)(eax + 0x14u), (float)t1013);
    /* 426bc6 fld dword ptr [ecx + 0x24] */
    const double t1014 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 426bc9 fstp dword ptr [eax + 0x18] */
    stf(g + (uint32_t)(eax + 0x18u), (float)t1014);
    /* 426bcc fld dword ptr [ecx + 0x34] */
    const double t1015 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 426bcf fstp dword ptr [eax + 0x1c] */
    stf(g + (uint32_t)(eax + 0x1cu), (float)t1015);
    /* 426bd2 fld dword ptr [ecx + 8] */
    const double t1016 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 426bd5 fstp dword ptr [eax + 0x20] */
    stf(g + (uint32_t)(eax + 0x20u), (float)t1016);
    /* 426bd8 fld dword ptr [ecx + 0x18] */
    const double t1017 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 426bdb fstp dword ptr [eax + 0x24] */
    stf(g + (uint32_t)(eax + 0x24u), (float)t1017);
    /* 426bde fld dword ptr [ecx + 0x28] */
    const double t1018 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 426be1 fstp dword ptr [eax + 0x28] */
    stf(g + (uint32_t)(eax + 0x28u), (float)t1018);
    /* 426be4 fld dword ptr [ecx + 0x38] */
    const double t1019 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 426be7 fstp dword ptr [eax + 0x2c] */
    stf(g + (uint32_t)(eax + 0x2cu), (float)t1019);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_426bea_0;
    L_42ab49_0: COVX(0x42ab49);
    /* 42ab49 cmp eax, 0x800 */
    const uint32_t t1020 = eax;
    const uint32_t t1021 = 0x800u;
    /* 42ab4e push esi */
    const uint32_t t1022 = esi;
    esp -= 4; wr32(g + esp, t1022);
    /* 42ab4f jg 0x42abb2 */
    if ((int32_t)t1020 > (int32_t)t1021) {
    fl_z = (uint32_t)t1020 == (uint32_t)t1021; fl_s = ((int32_t)(uint32_t)(t1020 - t1021) < 0);
    fl_a = t1020; fl_b = t1021;
    goto L_42abb2_0;
    }
    fl_z = (uint32_t)t1020 == (uint32_t)t1021; fl_s = ((int32_t)(uint32_t)(t1020 - t1021) < 0);
    fl_a = t1020; fl_b = t1021;
    goto L_42ab51_0;
    L_42aacc_0: COVX(0x42aacc);
    /* 42aacc cmp eax, 0x800 */
    const uint32_t t1023 = eax;
    const uint32_t t1024 = 0x800u;
    /* 42aad1 jg 0x42ab22 */
    if ((int32_t)t1023 > (int32_t)t1024) {
    fl_z = (uint32_t)t1023 == (uint32_t)t1024; fl_s = ((int32_t)(uint32_t)(t1023 - t1024) < 0);
    fl_a = t1023; fl_b = t1024;
    goto L_42ab22_0;
    }
    fl_z = (uint32_t)t1023 == (uint32_t)t1024; fl_s = ((int32_t)(uint32_t)(t1023 - t1024) < 0);
    fl_a = t1023; fl_b = t1024;
    goto L_42aad3_0;
    L_42ac30_0: COVX(0x42ac30);
    /* 42ac30 mov edx, ecx */
    edx = ecx;
    /* 42ac32 sar ecx, 4 */
    const uint32_t t1025 = (uint32_t)((int32_t)ecx >> 4);
    ecx = t1025;
    /* 42ac35 and ecx, 0xfff */
    const uint32_t t1026 = (uint32_t)(ecx & 0xfffu);
    ecx = t1026;
    /* 42ac3b mov eax, ecx */
    eax = ecx;
    /* 42ac3d and edx, 0xf */
    const uint32_t t1027 = (uint32_t)(edx & 0xfu);
    edx = t1027;
    /* 42ac40 sub esp, 8 */
    const uint32_t t1028 = (uint32_t)(esp - 0x8u);
    const uint32_t t1029 = esp;
    esp = t1028;
    /* 42ac43 and eax, 0xc00 */
    const uint32_t t1030 = (uint32_t)(eax & 0xc00u);
    eax = t1030;
    /* 42ac48 test edx, edx */
    const uint32_t t1031 = (edx & edx);
    /* 42ac4a jne 0x42acc9 */
    if (t1031 != 0) {
    fl_z = t1031 == 0; fl_s = ((int32_t)t1031 < 0);
    fl_r = t1031;
    goto L_42acc9_0;
    }
    fl_z = t1031 == 0; fl_s = ((int32_t)t1031 < 0);
    fl_r = t1031;
    goto L_42ac4c_0;
    L_426df5_0: COVX(0x426df5);
    /* 426df5 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 426df8 fld dword ptr [esp] */
    const double t1032 = (double)ldf(g + (uint32_t)(esp));
    /* 426dfb mov eax, esi */
    eax = esi;
    /* 426dfd fst dword ptr [esi] */
    stf(g + (uint32_t)(esi), (float)t1032);
    /* 426dff fld dword ptr [esp + 4] */
    const double t1033 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 426e03 fld st(0) */
    /* 426e05 fchs  */
    const double t1034 = -t1033;
    /* 426e07 fstp dword ptr [esi + 4] */
    stf(g + (uint32_t)(esi + 0x4u), (float)t1034);
    /* 426e0a fld dword ptr [0x8af004] */
    const double t1035 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 426e10 fst dword ptr [esi + 8] */
    stf(g + (uint32_t)(esi + 0x8u), (float)t1035);
    /* 426e13 fst dword ptr [esi + 0xc] */
    stf(g + (uint32_t)(esi + 0xcu), (float)t1035);
    /* 426e16 fst dword ptr [esi + 0x18] */
    stf(g + (uint32_t)(esi + 0x18u), (float)t1035);
    /* 426e19 fst dword ptr [esi + 0x1c] */
    stf(g + (uint32_t)(esi + 0x1cu), (float)t1035);
    /* 426e1c fst dword ptr [esi + 0x20] */
    stf(g + (uint32_t)(esi + 0x20u), (float)t1035);
    /* 426e1f fst dword ptr [esi + 0x24] */
    stf(g + (uint32_t)(esi + 0x24u), (float)t1035);
    /* 426e22 fxch st(1) */
    /* 426e24 fstp dword ptr [esi + 0x10] */
    stf(g + (uint32_t)(esi + 0x10u), (float)t1033);
    /* 426e27 fxch st(1) */
    /* 426e29 fstp dword ptr [esi + 0x14] */
    stf(g + (uint32_t)(esi + 0x14u), (float)t1032);
    /* 426e2c fld1  */
    /* 426e2e fstp dword ptr [esi + 0x28] */
    stf(g + (uint32_t)(esi + 0x28u), (float)1.0);
    /* 426e31 fstp dword ptr [esi + 0x2c] */
    stf(g + (uint32_t)(esi + 0x2cu), (float)t1035);
    /* 426e34 add esp, 8 */
    const uint32_t t1036 = (uint32_t)(esp + 0x8u);
    esp = t1036;
    /* 426e37 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426f95_0: COVX(0x426f95);
    /* 426f95 pop edi */
    const uint32_t t1037 = rd32(g + esp);
    esp += 4;
    edi = t1037;
    /* 426f96 add esp, 0x30 */
    const uint32_t t1038 = (uint32_t)(esp + 0x30u);
    esp = t1038;
    /* 426f99 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426e4e_0: COVX(0x426e4e);
    /* 426e4e test ecx, ecx */
    const uint32_t t1039 = (ecx & ecx);
    /* 426e50 je 0x426f95 */
    if (t1039 == 0) {
    fl_z = t1039 == 0; fl_s = ((int32_t)t1039 < 0);
    goto L_426f95_0;
    }
    fl_z = t1039 == 0; fl_s = ((int32_t)t1039 < 0);
    fl_r = t1039;
    goto L_426e56_0;
    L_77e1b0_0: COVX(0x77e1b0);
    /* 77e1b0 fstp st(1) */
    /* 77e1b2 pop edi */
    const uint32_t t1040 = rd32(g + esp);
    esp += 4;
    edi = t1040;
    /* 77e1b3 fstp st(0) */
    /* 77e1b5 pop esi */
    const uint32_t t1041 = rd32(g + esp);
    esp += 4;
    esi = t1041;
    /* 77e1b6 add esp, 0x4c */
    const uint32_t t1042 = (uint32_t)(esp + 0x4cu);
    esp = t1042;
    /* 77e1b9 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_77e167_0: COVX(0x77e167);
    /* 77e167 fld st(1) */
    /* 77e169 fld dword ptr [0x25eff44] */
    const double t1043 = (double)ldf(g + (uint32_t)(0x25eff44u));
    /* 77e16f fucom st(1) */
    fccv = cmpcc(t1043, x[1]);
    /* 77e171 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77e173 fstp st(1) */
    /* 77e175 test ah, 0x44 */
    /* 77e178 jnp 0x77e1ae */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n0_ = t1043; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e1ae_0;
    }
    { const double n0_ = t1043; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e17a_0;
    L_41f2a0_0: COVX(0x41f2a0);
    /* 41f2a0 push ecx */
    const uint32_t t1044 = ecx;
    esp -= 4; wr32(g + esp, t1044);
    /* 41f2a1 movzx ecx, byte ptr [esp + 8] */
    ecx = (uint32_t)g[(uint32_t)(esp + 0x8u)];
    /* 41f2a6 mov dword ptr [esp], ecx */
    wr32(g + (uint32_t)(esp), ecx);
    /* 41f2a9 mov eax, dword ptr [eax] */
    eax = rd32(g + (uint32_t)(eax));
    /* 41f2ab fild dword ptr [esp] */
    const double t1045 = (double)(int32_t)rd32(g + (uint32_t)(esp));
    /* 41f2ae fld qword ptr [0x905028] */
    const double t1046 = ldd(g + (uint32_t)(0x905028u));
    /* 41f2b4 fdiv st(1), st(0) */
    const double t1047 = R(t1045 / t1046);
    /* 41f2b6 fxch st(1) */
    /* 41f2b8 fstp dword ptr [eax + 0x18] */
    stf(g + (uint32_t)(eax + 0x18u), (float)t1047);
    /* 41f2bb mov edx, dword ptr [esp + 8] */
    edx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 41f2bf shr edx, 8 */
    const uint32_t t1048 = (uint32_t)(edx >> 8);
    edx = t1048;
    /* 41f2c2 movzx ecx, dl */
    ecx = ((edx >> 0) & 0xFFu);
    /* 41f2c5 mov dword ptr [esp], ecx */
    wr32(g + (uint32_t)(esp), ecx);
    /* 41f2c8 fild dword ptr [esp] */
    const double t1049 = (double)(int32_t)rd32(g + (uint32_t)(esp));
    /* 41f2cb fdiv st(1) */
    const double t1050 = R(t1049 / t1046);
    /* 41f2cd fstp dword ptr [eax + 0x1c] */
    stf(g + (uint32_t)(eax + 0x1cu), (float)t1050);
    /* 41f2d0 mov edx, dword ptr [esp + 8] */
    edx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 41f2d4 shr edx, 0x10 */
    const uint32_t t1051 = (uint32_t)(edx >> 16);
    edx = t1051;
    /* 41f2d7 movzx ecx, dl */
    ecx = ((edx >> 0) & 0xFFu);
    /* 41f2da mov dword ptr [esp], ecx */
    wr32(g + (uint32_t)(esp), ecx);
    /* 41f2dd fild dword ptr [esp] */
    const double t1052 = (double)(int32_t)rd32(g + (uint32_t)(esp));
    /* 41f2e0 fdiv st(1) */
    const double t1053 = R(t1052 / t1046);
    /* 41f2e2 fstp dword ptr [eax + 0x20] */
    stf(g + (uint32_t)(eax + 0x20u), (float)t1053);
    /* 41f2e5 mov edx, dword ptr [esp + 8] */
    edx = rd32(g + (uint32_t)(esp + 0x8u));
    /* 41f2e9 shr edx, 0x18 */
    const uint32_t t1054 = (uint32_t)(edx >> 24);
    edx = t1054;
    /* 41f2ec mov dword ptr [esp], edx */
    wr32(g + (uint32_t)(esp), edx);
    /* 41f2ef fild dword ptr [esp] */
    const double t1055 = (double)(int32_t)rd32(g + (uint32_t)(esp));
    /* 41f2f2 fdivrp st(1) */
    const double t1056 = R(t1055 / t1046);
    /* 41f2f4 fstp dword ptr [eax + 0x24] */
    stf(g + (uint32_t)(eax + 0x24u), (float)t1056);
    /* 41f2f7 pop ecx */
    const uint32_t t1057 = rd32(g + esp);
    esp += 4;
    ecx = t1057;
    /* 41f2f8 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42a9f0_0: COVX(0x42a9f0);
    /* 42a9f0 add esp, 8 */
    const uint32_t t1058 = (uint32_t)(esp + 0x8u);
    esp = t1058;
    /* 42a9f3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41f4e0_0: COVX(0x41f4e0);
    /* 41f4e0 push ebp */
    const uint32_t t1059 = ebp;
    esp -= 4; wr32(g + esp, t1059);
    /* 41f4e1 mov ebp, esp */
    ebp = esp;
    /* 41f4e3 and esp, 0xfffffff8 */
    const uint32_t t1060 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1060;
    /* 41f4e6 sub esp, 0x24 */
    const uint32_t t1061 = (uint32_t)(esp - 0x24u);
    const uint32_t t1062 = esp;
    esp = t1061;
    /* 41f4e9 mov ecx, dword ptr [0x1a557bc] */
    ecx = rd32(g + (uint32_t)(0x1a557bcu));
    /* 41f4ef push ebx */
    const uint32_t t1063 = ebx;
    esp -= 4; wr32(g + esp, t1063);
    /* 41f4f0 push esi */
    const uint32_t t1064 = esi;
    esp -= 4; wr32(g + esp, t1064);
    /* 41f4f1 push edi */
    const uint32_t t1065 = edi;
    esp -= 4; wr32(g + esp, t1065);
    /* 41f4f2 mov edi, eax */
    edi = eax;
    /* 41f4f4 shl eax, 4 */
    const uint32_t t1066 = (uint32_t)(eax << 4);
    eax = t1066;
    /* 41f4f7 mov edx, dword ptr [eax + ecx + 0x308] */
    edx = rd32(g + (uint32_t)(eax + ecx + 0x308u));
    /* 41f4fe mov esi, dword ptr [eax + ecx + 0x314] */
    esi = rd32(g + (uint32_t)(eax + ecx + 0x314u));
    /* 41f505 lea eax, [eax + ecx + 0x308] */
    eax = (uint32_t)(eax + ecx + 0x308u);
    /* 41f50c mov ecx, dword ptr [eax + 4] */
    ecx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 41f50f mov dword ptr [esp + 0x10], edx */
    wr32(g + (uint32_t)(esp + 0x10u), edx);
    /* 41f513 mov edx, dword ptr [eax + 8] */
    edx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 41f516 mov eax, dword ptr [ebp + 8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 41f519 push eax */
    const uint32_t t1067 = eax;
    esp -= 4; wr32(g + esp, t1067);
    /* 41f51a lea eax, [esp + 0x24] */
    eax = (uint32_t)(esp + 0x24u);
    /* 41f51e mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 41f522 mov dword ptr [esp + 0x1c], edx */
    wr32(g + (uint32_t)(esp + 0x1cu), edx);
    /* 41f526 call 0x41ae60 */
    esp -= 4; wr32(g + esp, 0x41f52bu);
    goto L_41ae60_0;
    L_4871aa_0: COVX(0x4871aa);
    /* 4871aa mov ecx, dword ptr [0x174b468] */
    ecx = rd32(g + (uint32_t)(0x174b468u));
    /* 4871b0 mov esi, dword ptr [0x1a557fc] */
    esi = rd32(g + (uint32_t)(0x1a557fcu));
    /* 4871b6 or dword ptr [0x26702e0], ecx */
    const uint32_t t1068 = (uint32_t)(rd32(g + (uint32_t)(0x26702e0u)) | ecx);
    wr32(g + (uint32_t)(0x26702e0u), t1068);
    /* 4871bc add esp, 4 */
    const uint32_t t1069 = (uint32_t)(esp + 0x4u);
    esp = t1069;
    /* 4871bf lea edx, [esp + 0x18] */
    edx = (uint32_t)(esp + 0x18u);
    /* 4871c3 lea eax, [esp + 0xc] */
    eax = (uint32_t)(esp + 0xcu);
    /* 4871c7 mov ecx, esi */
    ecx = esi;
    /* 4871c9 call 0x4273b0 */
    esp -= 4; wr32(g + esp, 0x4871ceu);
    goto L_4273b0_0;
    L_4ee43b_0: COVX(0x4ee43b);
    /* 4ee43b mov eax, ebx */
    eax = ebx;
    /* 4ee43d imul eax, eax, 0x34 */
    const uint32_t t1070 = (uint32_t)(eax * 0x34u);
    eax = t1070;
    /* 4ee440 movzx ecx, word ptr [eax + 0x1defc1a] */
    ecx = rd16z(g + (uint32_t)(eax + 0x1defc1au));
    /* 4ee447 sub ecx, 0x1e */
    const uint32_t t1071 = (uint32_t)(ecx - 0x1eu);
    const uint32_t t1072 = ecx;
    ecx = t1071;
    /* 4ee44a test ecx, ecx */
    const uint32_t t1073 = (ecx & ecx);
    /* 4ee44c jg 0x4ee45c */
    if ((int32_t)t1073 > 0) {
    fl_z = t1073 == 0; fl_s = ((int32_t)t1073 < 0);
    fl_r = t1073;
    goto L_4ee45c_0;
    }
    fl_z = t1073 == 0; fl_s = ((int32_t)t1073 < 0);
    fl_r = t1073;
    goto L_4ee44e_0;
    L_4ebd83_0: COVX(0x4ebd83);
    /* 4ebd83 pop esi */
    const uint32_t t1074 = rd32(g + esp);
    esp += 4;
    esi = t1074;
    goto L_4ebd84_0;
    L_4ebd58_0: COVX(0x4ebd58);
    /* 4ebd58 call 0x4ebae0 */
    esp -= 4; wr32(g + esp, 0x4ebd5du);
    goto L_4ebae0_0;
    L_4ebce1_0: COVX(0x4ebce1);
    /* 4ebce1 imul eax, eax, 0x114 */
    const uint32_t t1075 = (uint32_t)(eax * 0x114u);
    eax = t1075;
    /* 4ebce7 push esi */
    const uint32_t t1076 = esi;
    esp -= 4; wr32(g + esp, t1076);
    /* 4ebce8 lea esi, [eax + ecx] */
    esi = (uint32_t)(eax + ecx);
    /* 4ebceb xor ecx, ecx */
    ecx = 0u;
    /* 4ebced push 0x100 */
    const uint32_t t1077 = 0x100u;
    esp -= 4; wr32(g + esp, t1077);
    /* 4ebcf2 lea eax, [esi + 0x1dd12ec] */
    eax = (uint32_t)(esi + 0x1dd12ecu);
    /* 4ebcf8 push ecx */
    const uint32_t t1078 = ecx;
    esp -= 4; wr32(g + esp, t1078);
    /* 4ebcf9 push eax */
    const uint32_t t1079 = eax;
    esp -= 4; wr32(g + esp, t1079);
    /* 4ebcfa mov dword ptr [esi + 0x1dd12d8], edi */
    wr32(g + (uint32_t)(esi + 0x1dd12d8u), edi);
    /* 4ebd00 mov dword ptr [esi + 0x1dd12dc], ecx */
    wr32(g + (uint32_t)(esi + 0x1dd12dcu), ecx);
    /* 4ebd06 mov dword ptr [esi + 0x1dd12e0], ecx */
    wr32(g + (uint32_t)(esi + 0x1dd12e0u), ecx);
    /* 4ebd0c call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x4ebd11u, 0, 0);
    /* 4ebd11 mov eax, dword ptr [edi*8 + 0x8abe8c] */
    eax = rd32(g + (uint32_t)(8*edi + 0x8abe8cu));
    /* 4ebd18 add esp, 0xc */
    const uint32_t t1080 = (uint32_t)(esp + 0xcu);
    esp = t1080;
    /* 4ebd1b mov dword ptr [esi + 0x1dd12e4], eax */
    wr32(g + (uint32_t)(esi + 0x1dd12e4u), eax);
    /* 4ebd21 mov eax, 1 */
    eax = 0x1u;
    /* 4ebd26 pop esi */
    const uint32_t t1081 = rd32(g + esp);
    esp += 4;
    esi = t1081;
    /* 4ebd27 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebcde_0: COVX(0x4ebcde);
    /* 4ebcde xor eax, eax */
    eax = 0u;
    /* 4ebce0 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4edc92_0: COVX(0x4edc92);
    /* 4edc92 mov edi, dword ptr [ecx*4 + 0x19f2f64] */
    edi = rd32(g + (uint32_t)(4*ecx + 0x19f2f64u));
    /* 4edc99 lea eax, [ecx*4 + 0x19f2f64] */
    eax = (uint32_t)(4*ecx + 0x19f2f64u);
    /* 4edca0 test edi, edi */
    const uint32_t t1082 = (edi & edi);
    /* 4edca2 jle 0x4edcaf */
    if ((int32_t)t1082 <= 0) {
    fl_z = t1082 == 0; fl_s = ((int32_t)t1082 < 0);
    fl_r = t1082;
    goto L_4edcaf_0;
    }
    fl_z = t1082 == 0; fl_s = ((int32_t)t1082 < 0);
    fl_r = t1082;
    goto L_4edca4_0;
    L_4ebbe0_0: COVX(0x4ebbe0);
    /* 4ebbe0 mov ecx, eax */
    ecx = eax;
    /* 4ebbe2 imul ecx, ecx, 0x24d8 */
    const uint32_t t1083 = (uint32_t)(ecx * 0x24d8u);
    ecx = t1083;
    /* 4ebbe8 mov ecx, dword ptr [ecx + 0x1dd0194] */
    ecx = rd32(g + (uint32_t)(ecx + 0x1dd0194u));
    /* 4ebbee inc ecx */
    const uint32_t t1084 = (uint32_t)(ecx + 1u);
    ecx = t1084;
    /* 4ebbef cmp ecx, 0x10 */
    const uint32_t t1085 = ecx;
    const uint32_t t1086 = 0x10u;
    /* 4ebbf2 jl 0x4ebbf7 */
    if ((int32_t)t1085 < (int32_t)t1086) {
    fl_z = (uint32_t)t1085 == (uint32_t)t1086; fl_s = ((int32_t)(uint32_t)(t1085 - t1086) < 0);
    fl_a = t1085; fl_b = t1086;
    goto L_4ebbf7_0;
    }
    fl_z = (uint32_t)t1085 == (uint32_t)t1086; fl_s = ((int32_t)(uint32_t)(t1085 - t1086) < 0);
    fl_a = t1085; fl_b = t1086;
    goto L_4ebbf4_0;
    L_4ee50d_0: COVX(0x4ee50d);
    /* 4ee50d mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee513 xor edi, edi */
    edi = 0u;
    /* 4ee515 mov ecx, ebx */
    ecx = ebx;
    /* 4ee517 call 0x4ebcd0 */
    esp -= 4; wr32(g + esp, 0x4ee51cu);
    goto L_4ebcd0_0;
    L_4f097b_0: COVX(0x4f097b);
    /* 4f097b mov edx, edi */
    edx = edi;
    /* 4f097d mov eax, edi */
    eax = edi;
    /* 4f097f mov ecx, ebx */
    ecx = ebx;
    /* 4f0981 call 0x4273b0 */
    esp -= 4; wr32(g + esp, 0x4f0986u);
    goto L_4273b0_0;
    L_4f0972_0: COVX(0x4f0972);
    /* 4f0972 push eax */
    const uint32_t t1087 = eax;
    esp -= 4; wr32(g + esp, t1087);
    /* 4f0973 call 0x4274e0 */
    esp -= 4; wr32(g + esp, 0x4f0978u);
    goto L_4274e0_0;
    L_4275b0_0: COVX(0x4275b0);
    /* 4275b0 sub esp, 0x38 */
    const uint32_t t1088 = (uint32_t)(esp - 0x38u);
    const uint32_t t1089 = esp;
    esp = t1088;
    /* 4275b3 push ebp */
    const uint32_t t1090 = ebp;
    esp -= 4; wr32(g + esp, t1090);
    /* 4275b4 mov ebp, dword ptr [esp + 0x40] */
    ebp = rd32(g + (uint32_t)(esp + 0x40u));
    /* 4275b8 test ebx, ebx */
    const uint32_t t1091 = (ebx & ebx);
    /* 4275ba je 0x42766e */
    if (t1091 == 0) {
    fl_z = t1091 == 0; fl_s = ((int32_t)t1091 < 0);
    goto L_42766e_0;
    }
    fl_z = t1091 == 0; fl_s = ((int32_t)t1091 < 0);
    fl_r = t1091;
    goto L_4275c0_0;
    L_4f0968_0: COVX(0x4f0968);
    /* 4f0968 add esp, 4 */
    const uint32_t t1092 = (uint32_t)(esp + 0x4u);
    esp = t1092;
    fl_z = t1092 == 0; fl_s = ((int32_t)t1092 < 0);
    fl_r = t1092;
    goto L_4f096b_0;
    L_4eccc1_0: COVX(0x4eccc1);
    /* 4eccc1 fcomp dword ptr [0x1283704] */
    fccv = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x1283704u)));
    /* 4eccc7 mov ecx, dword ptr [esp + 0x14] */
    ecx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4ecccb fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ecccd test ah, 0x41 */
    /* 4eccd0 jne 0x4ecd1d */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ecd1d_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eccd2_0;
    L_4eb856_0: COVX(0x4eb856);
    /* 4eb856 jge 0x4eb864 */
    if (!((int32_t)fl_r < 0)) {
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4eb864_0;
    }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4eb858_0;
    L_4eb84d_0: COVX(0x4eb84d);
    /* 4eb84d dec eax */
    const uint32_t t1093 = (uint32_t)(eax - 1u);
    eax = t1093;
    /* 4eb84e mov dword ptr [esi + 0x1dd00a4], eax */
    wr32(g + (uint32_t)(esi + 0x1dd00a4u), eax);
    /* 4eb854 jmp 0x4eb878 */
    fl_z = t1093 == 0; fl_s = ((int32_t)t1093 < 0);
    goto L_4eb878_0;
    L_4eb896_0: COVX(0x4eb896);
    /* 4eb896 pop esi */
    const uint32_t t1094 = rd32(g + esp);
    esp += 4;
    esi = t1094;
    /* 4eb897 add esp, 0x14 */
    const uint32_t t1095 = (uint32_t)(esp + 0x14u);
    esp = t1095;
    /* 4eb89a ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eb708_0: COVX(0x4eb708);
    /* 4eb708 fld dword ptr [esi + 0x1dd00a8] */
    const double t1096 = (double)ldf(g + (uint32_t)(esi + 0x1dd00a8u));
    /* 4eb70e fimul dword ptr [esi + 0x1dd00a4] */
    const double t1097 = R(t1096 * (double)(int32_t)rd32(g + (uint32_t)(esi + 0x1dd00a4u)));
    /* 4eb714 fdiv qword ptr [0x905100] */
    const double t1098 = R(t1097 / ldd(g + (uint32_t)(0x905100u)));
    /* 4eb71a fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1098);
    /* 4eb71e call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb723u, 0, 0);
    /* 4eb723 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb727 fild dword ptr [esp + 8] */
    const double t1099 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb72b fmul qword ptr [0x904e90] */
    const double t1100 = R(t1099 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb731 fsub qword ptr [0x904e98] */
    const double t1101 = R(t1100 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb737 fmul dword ptr [esp + 4] */
    const double t1102 = R(t1101 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 4eb73b fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1102);
    /* 4eb73f call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb744u, 0, 0);
    /* 4eb744 mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb748 fild dword ptr [esp + 8] */
    const double t1103 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb74c fmul qword ptr [0x904e90] */
    const double t1104 = R(t1103 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb752 fsub qword ptr [0x904e98] */
    const double t1105 = R(t1104 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb758 fmul dword ptr [esp + 4] */
    const double t1106 = R(t1105 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 4eb75c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t1106);
    /* 4eb760 call 0x7a89d8 */
    CALL(sub_7a89d8, 0x7a89d8u, 0x4eb765u, 0, 0);
    /* 4eb765 dec dword ptr [esi + 0x1dd00a4] */
    const uint32_t t1107 = (uint32_t)(rd32(g + (uint32_t)(esi + 0x1dd00a4u)) - 1u);
    wr32(g + (uint32_t)(esi + 0x1dd00a4u), t1107);
    /* 4eb76b mov ecx, dword ptr [esp + 0x10] */
    ecx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4eb76f mov dword ptr [esp + 8], eax */
    wr32(g + (uint32_t)(esp + 0x8u), eax);
    /* 4eb773 fild dword ptr [esp + 8] */
    const double t1108 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 4eb777 mov eax, dword ptr [esp + 0xc] */
    eax = rd32(g + (uint32_t)(esp + 0xcu));
    /* 4eb77b mov dword ptr [esi + 0x1dd0094], eax */
    wr32(g + (uint32_t)(esi + 0x1dd0094u), eax);
    /* 4eb781 mov eax, dword ptr [esi + 0x1dd00a4] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd00a4u));
    /* 4eb787 fmul qword ptr [0x904e90] */
    const double t1109 = R(t1108 * ldd(g + (uint32_t)(0x904e90u)));
    /* 4eb78d mov dword ptr [esi + 0x1dd0098], ecx */
    wr32(g + (uint32_t)(esi + 0x1dd0098u), ecx);
    /* 4eb793 fsub qword ptr [0x904e98] */
    const double t1110 = R(t1109 - ldd(g + (uint32_t)(0x904e98u)));
    /* 4eb799 fmul dword ptr [esp + 4] */
    const double t1111 = R(t1110 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 4eb79d fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t1111);
    /* 4eb7a1 mov edx, dword ptr [esp + 0x14] */
    edx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4eb7a5 mov dword ptr [esi + 0x1dd009c], edx */
    wr32(g + (uint32_t)(esi + 0x1dd009cu), edx);
    /* 4eb7ab test eax, eax */
    const uint32_t t1112 = (eax & eax);
    /* 4eb7ad jg 0x4eb896 */
    if ((int32_t)t1112 > 0) {
    fl_z = t1112 == 0; fl_s = ((int32_t)t1112 < 0);
    goto L_4eb896_0;
    }
    fl_z = t1112 == 0; fl_s = ((int32_t)t1112 < 0);
    fl_r = t1112;
    goto L_4eb7b3_0;
    L_4ec9a0_0: COVX(0x4ec9a0);
    /* 4ec9a0 push ebx */
    const uint32_t t1113 = ebx;
    esp -= 4; wr32(g + esp, t1113);
    /* 4ec9a1 mov ebx, dword ptr [0x1dd92a0] */
    ebx = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4ec9a7 push esi */
    const uint32_t t1114 = esi;
    esp -= 4; wr32(g + esp, t1114);
    /* 4ec9a8 push edi */
    const uint32_t t1115 = edi;
    esp -= 4; wr32(g + esp, t1115);
    /* 4ec9a9 mov edi, ebx */
    edi = ebx;
    /* 4ec9ab imul edi, edi, 0x24d8 */
    const uint32_t t1116 = (uint32_t)(edi * 0x24d8u);
    edi = t1116;
    /* 4ec9b1 push ebx */
    const uint32_t t1117 = ebx;
    esp -= 4; wr32(g + esp, t1117);
    /* 4ec9b2 xor ecx, ecx */
    ecx = 0u;
    /* 4ec9b4 lea esi, [edi + 0x1dcff58] */
    esi = (uint32_t)(edi + 0x1dcff58u);
    /* 4ec9ba mov dword ptr [ebx*4 + 0x1dcfd08], 0 */
    wr32(g + (uint32_t)(4*ebx + 0x1dcfd08u), 0x0u);
    /* 4ec9c5 call 0x4f0bc0 */
    CALL(sub_4f0bc0, 0x4f0bc0u, 0x4ec9cau, 0, 0);
    /* 4ec9ca add esp, 4 */
    const uint32_t t1118 = (uint32_t)(esp + 0x4u);
    esp = t1118;
    /* 4ec9cd push ebx */
    const uint32_t t1119 = ebx;
    esp -= 4; wr32(g + esp, t1119);
    /* 4ec9ce lea ecx, [ebx + 1] */
    ecx = (uint32_t)(ebx + 0x1u);
    /* 4ec9d1 call 0x4f0bc0 */
    CALL(sub_4f0bc0, 0x4f0bc0u, 0x4ec9d6u, 0, 0);
    /* 4ec9d6 fld dword ptr [0x1286dd4] */
    const double t1120 = (double)ldf(g + (uint32_t)(0x1286dd4u));
    /* 4ec9dc mov dword ptr [esi + 0x18], 0x802002 */
    wr32(g + (uint32_t)(esi + 0x18u), 0x802002u);
    /* 4ec9e3 fstp dword ptr [esi + 0x1c] */
    stf(g + (uint32_t)(esi + 0x1cu), (float)t1120);
    /* 4ec9e6 mov eax, dword ptr [edi + 0x1dd00d4] */
    eax = rd32(g + (uint32_t)(edi + 0x1dd00d4u));
    /* 4ec9ec mov dword ptr [esi], eax */
    wr32(g + (uint32_t)(esi), eax);
    /* 4ec9ee mov ecx, dword ptr [edi + 0x1dd00d8] */
    ecx = rd32(g + (uint32_t)(edi + 0x1dd00d8u));
    /* 4ec9f4 mov eax, dword ptr [0x1dcff0c] */
    eax = rd32(g + (uint32_t)(0x1dcff0cu));
    /* 4ec9f9 mov dword ptr [esi + 4], ecx */
    wr32(g + (uint32_t)(esi + 0x4u), ecx);
    /* 4ec9fc mov edx, dword ptr [edi + 0x1dd00dc] */
    edx = rd32(g + (uint32_t)(edi + 0x1dd00dcu));
    /* 4eca02 mov ecx, dword ptr [0x1dcff10] */
    ecx = rd32(g + (uint32_t)(0x1dcff10u));
    /* 4eca08 mov dword ptr [esi + 0xc], eax */
    wr32(g + (uint32_t)(esi + 0xcu), eax);
    /* 4eca0b mov dword ptr [esi + 8], edx */
    wr32(g + (uint32_t)(esi + 0x8u), edx);
    /* 4eca0e mov edx, dword ptr [0x1dcff14] */
    edx = rd32(g + (uint32_t)(0x1dcff14u));
    /* 4eca14 mov dword ptr [esi + 0x10], ecx */
    wr32(g + (uint32_t)(esi + 0x10u), ecx);
    /* 4eca17 add esp, 4 */
    const uint32_t t1121 = (uint32_t)(esp + 0x4u);
    esp = t1121;
    /* 4eca1a mov eax, esi */
    eax = esi;
    /* 4eca1c mov dword ptr [esi + 0x14], edx */
    wr32(g + (uint32_t)(esi + 0x14u), edx);
    /* 4eca1f call 0x4efde0 */
    esp -= 4; wr32(g + esp, 0x4eca24u);
    goto L_4efde0_0;
    L_4eb992_0: COVX(0x4eb992);
    /* 4eb992 call 0x4ec520 */
    esp -= 4; wr32(g + esp, 0x4eb997u);
    goto L_4ec520_0;
    L_4f03b5_0: COVX(0x4f03b5);
    /* 4f03b5 mov eax, dword ptr [esi] */
    eax = rd32(g + (uint32_t)(esi));
    /* 4f03b7 fld dword ptr [eax + 8] */
    const double t1122 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4f03ba sub esp, 0xc */
    const uint32_t t1123 = (uint32_t)(esp - 0xcu);
    const uint32_t t1124 = esp;
    esp = t1123;
    /* 4f03bd fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1122);
    /* 4f03c1 fld dword ptr [eax + 4] */
    const double t1125 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4f03c4 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1125);
    /* 4f03c8 fld dword ptr [eax] */
    const double t1126 = (double)ldf(g + (uint32_t)(eax));
    /* 4f03ca mov eax, ebx */
    eax = ebx;
    /* 4f03cc fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1126);
    /* 4f03cf call 0x427470 */
    esp -= 4; wr32(g + esp, 0x4f03d4u);
    goto L_427470_0;
    L_4f039e_0: COVX(0x4f039e);
    /* 4f039e push 0x30 */
    const uint32_t t1127 = 0x30u;
    esp -= 4; wr32(g + esp, t1127);
    /* 4f03a0 push 0 */
    const uint32_t t1128 = 0x0u;
    esp -= 4; wr32(g + esp, t1128);
    /* 4f03a2 push ebx */
    const uint32_t t1129 = ebx;
    esp -= 4; wr32(g + esp, t1129);
    /* 4f03a3 call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x4f03a8u, 0, 0);
    /* 4f03a8 fld1  */
    /* 4f03aa fst dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)1.0);
    /* 4f03ac add esp, 0xc */
    const uint32_t t1130 = (uint32_t)(esp + 0xcu);
    esp = t1130;
    /* 4f03af fst dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)1.0);
    /* 4f03b2 fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)1.0);
    fl_z = t1130 == 0; fl_s = ((int32_t)t1130 < 0);
    fl_r = t1130;
    goto L_4f03b5_0;
    L_424625_0: COVX(0x424625);
    /* 424625 mov ecx, dword ptr [eax + 8] */
    ecx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 424628 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 42462c fild dword ptr [eax + 8] */
    const double t1131 = (double)(int32_t)rd32(g + (uint32_t)(eax + 0x8u));
    /* 42462f test ecx, ecx */
    const uint32_t t1132 = (ecx & ecx);
    /* 424631 jge 0x424639 */
    if (!((int32_t)t1132 < 0)) {
    { const double n0_ = t1131; x[0] = n0_; }
    fl_z = t1132 == 0; fl_s = ((int32_t)t1132 < 0);
    goto L_424639_0;
    }
    { const double n0_ = t1131; x[0] = n0_; }
    fl_z = t1132 == 0; fl_s = ((int32_t)t1132 < 0);
    fl_r = t1132;
    goto L_424633_0;
    L_42461f_0: COVX(0x42461f);
    /* 42461f fadd dword ptr [0x904df8] */
    const double t1133 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t1133; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_424625_0;
    L_427220_0: COVX(0x427220);
    /* 427220 push ebp */
    const uint32_t t1134 = ebp;
    esp -= 4; wr32(g + esp, t1134);
    /* 427221 mov ebp, esp */
    ebp = esp;
    /* 427223 and esp, 0xfffffff8 */
    const uint32_t t1135 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1135;
    /* 427226 sub esp, 0x44 */
    const uint32_t t1136 = (uint32_t)(esp - 0x44u);
    const uint32_t t1137 = esp;
    esp = t1136;
    /* 427229 fld dword ptr [ebp + 8] */
    const double t1138 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 42722c push ebx */
    const uint32_t t1139 = ebx;
    esp -= 4; wr32(g + esp, t1139);
    /* 42722d fmul qword ptr [0x904e98] */
    const double t1140 = R(t1138 * ldd(g + (uint32_t)(0x904e98u)));
    /* 427233 push esi */
    const uint32_t t1141 = esi;
    esp -= 4; wr32(g + esp, t1141);
    /* 427234 push edi */
    const uint32_t t1142 = edi;
    esp -= 4; wr32(g + esp, t1142);
    /* 427235 mov esi, eax */
    esi = eax;
    /* 427237 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1140);
    /* 42723b fld dword ptr [esp + 0xc] */
    const double t1143 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 42723f call 0x859a70 */
    { const double n0_ = t1143; x[0] = n0_; }
    CALL(sub_859a70, 0x859a70u, 0x427244u, 1, 1);
    /* 427244 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 427248 fld dword ptr [esp + 0xc] */
    const double t1144 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 42724c sub esp, 0x10 */
    const uint32_t t1145 = (uint32_t)(esp - 0x10u);
    const uint32_t t1146 = esp;
    esp = t1145;
    /* 42724f fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t1144);
    /* 427253 lea ebx, [esp + 0x20] */
    ebx = (uint32_t)(esp + 0x20u);
    /* 427257 fld dword ptr [esp + 0x1c] */
    const double t1147 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 42725b fld st(0) */
    /* 42725d fld dword ptr [ebp + 0xc] */
    const double t1148 = (double)ldf(g + (uint32_t)(ebp + 0xcu));
    /* 427260 fld st(0) */
    /* 427262 fmulp st(2) */
    const double t1149 = R(t1147 * t1148);
    /* 427264 fld1  */
    /* 427266 fld st(0) */
    /* 427268 fdivrp st(3) */
    const double t1150 = R(1.0 / t1149);
    /* 42726a fxch st(2) */
    /* 42726c fstp dword ptr [esi] */
    stf(g + (uint32_t)(esi), (float)t1150);
    /* 42726e fld dword ptr [0x8af004] */
    const double t1151 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 427274 fst dword ptr [esi + 4] */
    stf(g + (uint32_t)(esi + 0x4u), (float)t1151);
    /* 427277 fst dword ptr [esi + 8] */
    stf(g + (uint32_t)(esi + 0x8u), (float)t1151);
    /* 42727a fst dword ptr [esi + 0xc] */
    stf(g + (uint32_t)(esi + 0xcu), (float)t1151);
    /* 42727d fst dword ptr [esi + 0x10] */
    stf(g + (uint32_t)(esi + 0x10u), (float)t1151);
    /* 427280 fxch st(2) */
    /* 427282 fdivrp st(3) */
    const double t1152 = R(1.0 / t1147);
    /* 427284 fxch st(2) */
    /* 427286 fstp dword ptr [esi + 0x14] */
    stf(g + (uint32_t)(esi + 0x14u), (float)t1152);
    /* 427289 fst dword ptr [esi + 0x18] */
    stf(g + (uint32_t)(esi + 0x18u), (float)t1151);
    /* 42728c fst dword ptr [esi + 0x1c] */
    stf(g + (uint32_t)(esi + 0x1cu), (float)t1151);
    /* 42728f fst dword ptr [esi + 0x20] */
    stf(g + (uint32_t)(esi + 0x20u), (float)t1151);
    /* 427292 fst dword ptr [esi + 0x24] */
    stf(g + (uint32_t)(esi + 0x24u), (float)t1151);
    /* 427295 fld dword ptr [ebp + 0x14] */
    const double t1153 = (double)ldf(g + (uint32_t)(ebp + 0x14u));
    /* 427298 fld st(0) */
    /* 42729a fchs  */
    const double t1154 = -t1153;
    /* 42729c fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t1154);
    /* 4272a0 fld st(0) */
    /* 4272a2 fld dword ptr [ebp + 0x10] */
    const double t1155 = (double)ldf(g + (uint32_t)(ebp + 0x10u));
    /* 4272a5 fld st(0) */
    /* 4272a7 fsubp st(2) */
    const double t1156 = R(t1153 - t1155);
    /* 4272a9 fld dword ptr [esp + 0x1c] */
    const double t1157 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4272ad fld st(0) */
    /* 4272af fdiv st(3) */
    const double t1158 = R(t1157 / t1156);
    /* 4272b1 fstp dword ptr [esi + 0x28] */
    stf(g + (uint32_t)(esi + 0x28u), (float)t1158);
    /* 4272b4 fmul st(1) */
    const double t1159 = R(t1157 * t1155);
    /* 4272b6 fdivrp st(2) */
    const double t1160 = R(t1159 / t1156);
    /* 4272b8 fxch st(1) */
    /* 4272ba fstp dword ptr [esi + 0x2c] */
    stf(g + (uint32_t)(esi + 0x2cu), (float)t1160);
    /* 4272bd fxch st(2) */
    /* 4272bf fst dword ptr [esi + 0x30] */
    stf(g + (uint32_t)(esi + 0x30u), (float)t1151);
    /* 4272c2 fst dword ptr [esi + 0x34] */
    stf(g + (uint32_t)(esi + 0x34u), (float)t1151);
    /* 4272c5 fld dword ptr [0xb087cc] */
    const double t1161 = (double)ldf(g + (uint32_t)(0xb087ccu));
    /* 4272cb fstp dword ptr [esi + 0x38] */
    stf(g + (uint32_t)(esi + 0x38u), (float)t1161);
    /* 4272ce fstp dword ptr [esi + 0x3c] */
    stf(g + (uint32_t)(esi + 0x3cu), (float)t1151);
    /* 4272d1 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1153);
    /* 4272d5 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1155);
    /* 4272d9 fld dword ptr [0x174ba68] */
    const double t1162 = (double)ldf(g + (uint32_t)(0x174ba68u));
    /* 4272df fdiv qword ptr [0x9057b0] */
    const double t1163 = R(t1162 / ldd(g + (uint32_t)(0x9057b0u)));
    /* 4272e5 fld dword ptr [0x174ba64] */
    const double t1164 = (double)ldf(g + (uint32_t)(0x174ba64u));
    /* 4272eb fdiv qword ptr [0x9057b8] */
    const double t1165 = R(t1164 / ldd(g + (uint32_t)(0x9057b8u)));
    /* 4272f1 fdivp st(1) */
    const double t1166 = R(t1163 / t1165);
    /* 4272f3 fmulp st(1) */
    const double t1167 = R(t1148 * t1166);
    /* 4272f5 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t1167);
    /* 4272f9 fld dword ptr [esp + 0x1c] */
    const double t1168 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4272fd fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1168);
    /* 427301 fld dword ptr [ebp + 8] */
    const double t1169 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427304 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1169);
    /* 427307 call 0x427c30 */
    esp -= 4; wr32(g + esp, 0x42730cu);
    goto L_427c30_0;
    L_42b291_0: COVX(0x42b291);
    /* 42b291 mov eax, 0x25eff00 */
    eax = 0x25eff00u;
    /* 42b296 call 0x41fe70 */
    esp -= 4; wr32(g + esp, 0x42b29bu);
    goto L_41fe70_0;
    L_458d46_0: COVX(0x458d46);
    /* 458d46 fstp st(1) */
    /* 458d48 fstp st(0) */
    /* 458d4a fld dword ptr [0x905928] */
    const double t1170 = (double)ldf(g + (uint32_t)(0x905928u));
    /* 458d50 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t1170);
    /* 458d54 jmp 0x458dc4 */
    goto L_458dc4_0;
    L_458d16_0: COVX(0x458d16);
    /* 458d16 fmulp st(1) */
    const double t1171 = R(x[1] * x[0]);
    /* 458d18 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t1171);
    /* 458d1c jmp 0x458dc4 */
    goto L_458dc4_0;
    L_427d05_0: COVX(0x427d05);
    /* 427d05 fstp st(0) */
    /* 427d07 fld dword ptr [0x8af004] */
    const double t1172 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 427d0d fst dword ptr [esi + 8] */
    stf(g + (uint32_t)(esi + 0x8u), (float)t1172);
    /* 427d10 fst dword ptr [esi + 4] */
    stf(g + (uint32_t)(esi + 0x4u), (float)t1172);
    /* 427d13 fstp dword ptr [esi] */
    stf(g + (uint32_t)(esi), (float)t1172);
    /* 427d15 pop ecx */
    const uint32_t t1173 = rd32(g + esp);
    esp += 4;
    ecx = t1173;
    /* 427d16 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_427ce1_0: COVX(0x427ce1);
    /* 427ce1 fld1  */
    /* 427ce3 fdivrp st(1) */
    const double t1174 = R(1.0 / x[0]);
    /* 427ce5 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1174);
    /* 427ce8 fld dword ptr [edi] */
    const double t1175 = (double)ldf(g + (uint32_t)(edi));
    /* 427cea fld dword ptr [esp] */
    const double t1176 = (double)ldf(g + (uint32_t)(esp));
    /* 427ced fld st(0) */
    /* 427cef fmulp st(2) */
    const double t1177 = R(t1175 * t1176);
    /* 427cf1 fxch st(1) */
    /* 427cf3 fstp dword ptr [esi] */
    stf(g + (uint32_t)(esi), (float)t1177);
    /* 427cf5 fld dword ptr [edi + 4] */
    const double t1178 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 427cf8 fmul st(1) */
    const double t1179 = R(t1178 * t1176);
    /* 427cfa fstp dword ptr [esi + 4] */
    stf(g + (uint32_t)(esi + 0x4u), (float)t1179);
    /* 427cfd fmul dword ptr [edi + 8] */
    const double t1180 = R(t1176 * (double)ldf(g + (uint32_t)(edi + 0x8u)));
    /* 427d00 fstp dword ptr [esi + 8] */
    stf(g + (uint32_t)(esi + 0x8u), (float)t1180);
    /* 427d03 pop ecx */
    const uint32_t t1181 = rd32(g + esp);
    esp += 4;
    ecx = t1181;
    /* 427d04 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42abb2_0: COVX(0x42abb2);
    /* 42abb2 cmp eax, 0xc00 */
    const uint32_t t1182 = eax;
    const uint32_t t1183 = 0xc00u;
    /* 42abb7 jne 0x42abe5 */
    if (t1182 != t1183) {
    fl_z = (uint32_t)t1182 == (uint32_t)t1183; fl_s = ((int32_t)(uint32_t)(t1182 - t1183) < 0);
    goto L_42abe5_0;
    }
    fl_z = (uint32_t)t1182 == (uint32_t)t1183; fl_s = ((int32_t)(uint32_t)(t1182 - t1183) < 0);
    fl_a = t1182; fl_b = t1183;
    goto L_42abb9_0;
    L_42ab51_0: COVX(0x42ab51);
    /* 42ab51 je 0x42ab9c */
    if (fl_a == fl_b) {
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ab9c_0;
    }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ab53_0;
    L_42ab22_0: COVX(0x42ab22);
    /* 42ab22 cmp eax, 0xc00 */
    const uint32_t t1184 = eax;
    const uint32_t t1185 = 0xc00u;
    /* 42ab27 jne 0x42ac21 */
    if (t1184 != t1185) {
    fl_z = (uint32_t)t1184 == (uint32_t)t1185; fl_s = ((int32_t)(uint32_t)(t1184 - t1185) < 0);
    goto L_42ac21_0;
    }
    fl_z = (uint32_t)t1184 == (uint32_t)t1185; fl_s = ((int32_t)(uint32_t)(t1184 - t1185) < 0);
    fl_a = t1184; fl_b = t1185;
    goto L_42ab2d_0;
    L_42aad3_0: COVX(0x42aad3);
    /* 42aad3 je 0x42ab0f */
    if (fl_a == fl_b) {
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ab0f_0;
    }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42aad5_0;
    L_42acc9_0: COVX(0x42acc9);
    /* 42acc9 cmp eax, 0x800 */
    const uint32_t t1186 = eax;
    const uint32_t t1187 = 0x800u;
    /* 42acce push esi */
    const uint32_t t1188 = esi;
    esp -= 4; wr32(g + esp, t1188);
    /* 42accf jg 0x42ad4a */
    if ((int32_t)t1186 > (int32_t)t1187) {
    fl_z = (uint32_t)t1186 == (uint32_t)t1187; fl_s = ((int32_t)(uint32_t)(t1186 - t1187) < 0);
    fl_a = t1186; fl_b = t1187;
    goto L_42ad4a_0;
    }
    fl_z = (uint32_t)t1186 == (uint32_t)t1187; fl_s = ((int32_t)(uint32_t)(t1186 - t1187) < 0);
    fl_a = t1186; fl_b = t1187;
    goto L_42acd1_0;
    L_42ac4c_0: COVX(0x42ac4c);
    /* 42ac4c cmp eax, 0x800 */
    const uint32_t t1189 = eax;
    const uint32_t t1190 = 0x800u;
    /* 42ac51 jg 0x42acad */
    if ((int32_t)t1189 > (int32_t)t1190) {
    fl_z = (uint32_t)t1189 == (uint32_t)t1190; fl_s = ((int32_t)(uint32_t)(t1189 - t1190) < 0);
    fl_a = t1189; fl_b = t1190;
    goto L_42acad_0;
    }
    fl_z = (uint32_t)t1189 == (uint32_t)t1190; fl_s = ((int32_t)(uint32_t)(t1189 - t1190) < 0);
    fl_a = t1189; fl_b = t1190;
    goto L_42ac53_0;
    L_426e56_0: COVX(0x426e56);
    /* 426e56 test edx, edx */
    const uint32_t t1191 = (edx & edx);
    /* 426e58 je 0x426f95 */
    if (t1191 == 0) {
    fl_z = t1191 == 0; fl_s = ((int32_t)t1191 < 0);
    goto L_426f95_0;
    }
    fl_z = t1191 == 0; fl_s = ((int32_t)t1191 < 0);
    fl_r = t1191;
    goto L_426e5e_0;
    L_77e1ae_0: COVX(0x77e1ae);
    /* 77e1ae fstp st(2) */
    { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    goto L_77e1b0_0;
    L_77e17a_0: COVX(0x77e17a);
    /* 77e17a fld dword ptr [0x25eff48] */
    const double t1192 = (double)ldf(g + (uint32_t)(0x25eff48u));
    /* 77e180 fucom st(3) */
    fccv = cmpcc(t1192, x[2]);
    /* 77e182 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77e184 fstp st(3) */
    /* 77e186 test ah, 0x44 */
    /* 77e189 jnp 0x77e1ae */
    if (par8(((ax_sw >> 8) & 0x44u))) {
    { const double n2_ = t1192; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e1ae_0;
    }
    { const double n2_ = t1192; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x44u);
    goto L_77e18b_0;
    L_41f52b_0: COVX(0x41f52b);
    /* 41f52b add esp, 4 */
    const uint32_t t1193 = (uint32_t)(esp + 0x4u);
    esp = t1193;
    /* 41f52e cmp edi, 1 */
    const uint32_t t1194 = edi;
    const uint32_t t1195 = 0x1u;
    /* 41f531 je 0x41f549 */
    if (t1194 == t1195) {
    fl_z = (uint32_t)t1194 == (uint32_t)t1195; fl_s = ((int32_t)(uint32_t)(t1194 - t1195) < 0);
    fl_a = t1194; fl_b = t1195;
    goto L_41f549_0;
    }
    fl_z = (uint32_t)t1194 == (uint32_t)t1195; fl_s = ((int32_t)(uint32_t)(t1194 - t1195) < 0);
    fl_a = t1194; fl_b = t1195;
    goto L_41f533_0;
    L_4273b0_0: COVX(0x4273b0);
    /* 4273b0 sub esp, 8 */
    const uint32_t t1196 = (uint32_t)(esp - 0x8u);
    const uint32_t t1197 = esp;
    esp = t1196;
    /* 4273b3 fld dword ptr [ecx + 0x10] */
    const double t1198 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4273b6 fmul dword ptr [eax] */
    const double t1199 = R(t1198 * (double)ldf(g + (uint32_t)(eax)));
    /* 4273b8 fld dword ptr [ecx + 0x14] */
    const double t1200 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 4273bb fmul dword ptr [eax + 4] */
    const double t1201 = R(t1200 * (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4273be faddp st(1) */
    const double t1202 = R(t1199 + t1201);
    /* 4273c0 fld dword ptr [ecx + 0x18] */
    const double t1203 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4273c3 fmul dword ptr [eax + 8] */
    const double t1204 = R(t1203 * (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4273c6 faddp st(1) */
    const double t1205 = R(t1202 + t1204);
    /* 4273c8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1205);
    /* 4273cb fld dword ptr [ecx + 0x20] */
    const double t1206 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4273ce fmul dword ptr [eax] */
    const double t1207 = R(t1206 * (double)ldf(g + (uint32_t)(eax)));
    /* 4273d0 fld dword ptr [ecx + 0x24] */
    const double t1208 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4273d3 fmul dword ptr [eax + 4] */
    const double t1209 = R(t1208 * (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4273d6 faddp st(1) */
    const double t1210 = R(t1207 + t1209);
    /* 4273d8 fld dword ptr [ecx + 0x28] */
    const double t1211 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4273db fmul dword ptr [eax + 8] */
    const double t1212 = R(t1211 * (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4273de faddp st(1) */
    const double t1213 = R(t1210 + t1212);
    /* 4273e0 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1213);
    /* 4273e4 fld dword ptr [ecx + 4] */
    const double t1214 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4273e7 fmul dword ptr [eax + 4] */
    const double t1215 = R(t1214 * (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4273ea fld dword ptr [ecx] */
    const double t1216 = (double)ldf(g + (uint32_t)(ecx));
    /* 4273ec fmul dword ptr [eax] */
    const double t1217 = R(t1216 * (double)ldf(g + (uint32_t)(eax)));
    /* 4273ee faddp st(1) */
    const double t1218 = R(t1215 + t1217);
    /* 4273f0 fld dword ptr [ecx + 8] */
    const double t1219 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4273f3 fmul dword ptr [eax + 8] */
    const double t1220 = R(t1219 * (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4273f6 faddp st(1) */
    const double t1221 = R(t1218 + t1220);
    /* 4273f8 fstp dword ptr [edx] */
    stf(g + (uint32_t)(edx), (float)t1221);
    /* 4273fa fld dword ptr [esp] */
    const double t1222 = (double)ldf(g + (uint32_t)(esp));
    /* 4273fd fstp dword ptr [edx + 4] */
    stf(g + (uint32_t)(edx + 0x4u), (float)t1222);
    /* 427400 fld dword ptr [esp + 4] */
    const double t1223 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427404 fstp dword ptr [edx + 8] */
    stf(g + (uint32_t)(edx + 0x8u), (float)t1223);
    /* 427407 add esp, 8 */
    const uint32_t t1224 = (uint32_t)(esp + 0x8u);
    esp = t1224;
    /* 42740a ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4871ce_0: COVX(0x4871ce);
    /* 4871ce fld dword ptr [0x2670534] */
    const double t1225 = (double)ldf(g + (uint32_t)(0x2670534u));
    /* 4871d4 mov eax, dword ptr [0x25f0120] */
    eax = rd32(g + (uint32_t)(0x25f0120u));
    /* 4871d9 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1225);
    /* 4871dd fld dword ptr [esp + 0x18] */
    const double t1226 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4871e1 lea edx, [esp + 0xc] */
    edx = (uint32_t)(esp + 0xcu);
    /* 4871e5 fchs  */
    const double t1227 = -t1226;
    /* 4871e7 push 0 */
    const uint32_t t1228 = 0x0u;
    esp -= 4; wr32(g + esp, t1228);
    /* 4871e9 fld dword ptr [esp + 0xc] */
    const double t1229 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4871ed mov ecx, edx */
    ecx = edx;
    /* 4871ef fld st(0) */
    /* 4871f1 fmulp st(2) */
    const double t1230 = R(t1227 * t1229);
    /* 4871f3 fxch st(1) */
    /* 4871f5 fstp dword ptr [eax] */
    stf(g + (uint32_t)(eax), (float)t1230);
    /* 4871f7 fld dword ptr [esp + 0x20] */
    const double t1231 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 4871fb fchs  */
    const double t1232 = -t1231;
    /* 4871fd fmul st(1) */
    const double t1233 = R(t1232 * t1229);
    /* 4871ff fstp dword ptr [eax + 4] */
    stf(g + (uint32_t)(eax + 0x4u), (float)t1233);
    /* 487202 fld dword ptr [esp + 0x24] */
    const double t1234 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 487206 fchs  */
    const double t1235 = -t1234;
    /* 487208 fmulp st(1) */
    const double t1236 = R(t1229 * t1235);
    /* 48720a fstp dword ptr [eax + 8] */
    stf(g + (uint32_t)(eax + 0x8u), (float)t1236);
    /* 48720d mov eax, esi */
    eax = esi;
    /* 48720f fld dword ptr [esp + 0x10] */
    const double t1237 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 487213 fld qword ptr [0x9063f0] */
    const double t1238 = ldd(g + (uint32_t)(0x9063f0u));
    /* 487219 fmul st(1), st(0) */
    const double t1239 = R(t1237 * t1238);
    /* 48721b fxch st(1) */
    /* 48721d fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t1239);
    /* 487221 fld dword ptr [esp + 0x14] */
    const double t1240 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 487225 fmul st(1) */
    const double t1241 = R(t1240 * t1238);
    /* 487227 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t1241);
    /* 48722b fmul dword ptr [esp + 0x18] */
    const double t1242 = R(t1238 * (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 48722f fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t1242);
    /* 487233 call 0x426cc0 */
    esp -= 4; wr32(g + esp, 0x487238u);
    goto L_426cc0_0;
    L_4ee45c_0: COVX(0x4ee45c);
    /* 4ee45c mov edx, 3 */
    edx = 0x3u;
    /* 4ee461 mov eax, ebx */
    eax = ebx;
    /* 4ee463 call 0x4ebbe0 */
    esp -= 4; wr32(g + esp, 0x4ee468u);
    goto L_4ebbe0_0;
    L_4ee44e_0: COVX(0x4ee44e);
    /* 4ee44e movzx edx, word ptr [eax + 0x1defc18] */
    edx = rd16z(g + (uint32_t)(eax + 0x1defc18u));
    /* 4ee455 sub edx, 0x1e */
    const uint32_t t1243 = (uint32_t)(edx - 0x1eu);
    const uint32_t t1244 = edx;
    edx = t1243;
    /* 4ee458 test edx, edx */
    const uint32_t t1245 = (edx & edx);
    /* 4ee45a jle 0x4ee484 */
    if ((int32_t)t1245 <= 0) {
    fl_z = t1245 == 0; fl_s = ((int32_t)t1245 < 0);
    goto L_4ee484_0;
    }
    fl_z = t1245 == 0; fl_s = ((int32_t)t1245 < 0);
    fl_r = t1245;
    goto L_4ee45c_0;
    L_4ebae0_0: COVX(0x4ebae0);
    /* 4ebae0 imul ecx, ecx, 0x24d8 */
    const uint32_t t1246 = (uint32_t)(ecx * 0x24d8u);
    ecx = t1246;
    /* 4ebae6 mov eax, dword ptr [ecx + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(ecx + 0x1dd0194u));
    /* 4ebaec sub eax, 1 */
    const uint32_t t1247 = (uint32_t)(eax - 0x1u);
    const uint32_t t1248 = eax;
    eax = t1247;
    /* 4ebaef jns 0x4ebaf5 */
    if (!((int32_t)t1247 < 0)) {
    fl_z = t1247 == 0; fl_s = ((int32_t)t1247 < 0);
    fl_a = t1248; fl_b = 0x1u; fl_r = t1247;
    goto L_4ebaf5_0;
    }
    fl_z = t1247 == 0; fl_s = ((int32_t)t1247 < 0);
    fl_a = t1248; fl_b = 0x1u; fl_r = t1247;
    goto L_4ebaf1_0;
    L_4ebd5d_0: COVX(0x4ebd5d);
    /* 4ebd5d test eax, eax */
    const uint32_t t1249 = (eax & eax);
    /* 4ebd5f jl 0x4ebd83 */
    if (((int32_t)t1249 < 0)) {
    fl_z = t1249 == 0; fl_s = ((int32_t)t1249 < 0);
    goto L_4ebd83_0;
    }
    fl_z = t1249 == 0; fl_s = ((int32_t)t1249 < 0);
    fl_r = t1249;
    goto L_4ebd61_0;
    L_4edcaf_0: COVX(0x4edcaf);
    /* 4edcaf mov eax, dword ptr [0x1dd92a0] */
    eax = rd32(g + (uint32_t)(0x1dd92a0u));
    /* 4edcb4 mov edi, dword ptr [eax*4 + 0x1dea6c0] */
    edi = rd32(g + (uint32_t)(4*eax + 0x1dea6c0u));
    /* 4edcbb cmp byte ptr [edi], 0x45 */
    const uint32_t t1250 = (uint32_t)g[(uint32_t)(edi)];
    const uint32_t t1251 = 0x45u;
    /* 4edcbe jne 0x4edcd3 */
    if ((uint8_t)t1250 != (uint8_t)t1251) {
    fl_z = (uint8_t)t1250 == (uint8_t)t1251; fl_s = ((int8_t)(uint8_t)(t1250 - t1251) < 0);
    fl_a = t1250; fl_b = t1251;
    goto L_4edcd3_0;
    }
    fl_z = (uint8_t)t1250 == (uint8_t)t1251; fl_s = ((int8_t)(uint8_t)(t1250 - t1251) < 0);
    fl_a = t1250; fl_b = t1251;
    goto L_4edcc0_0;
    L_4edca4_0: COVX(0x4edca4);
    /* 4edca4 dec edi */
    const uint32_t t1252 = (uint32_t)(edi - 1u);
    edi = t1252;
    /* 4edca5 mov dword ptr [eax], edi */
    wr32(g + (uint32_t)(eax), edi);
    fl_z = t1252 == 0; fl_s = ((int32_t)t1252 < 0);
    goto L_4edca7_0;
    L_4ebbf7_0: COVX(0x4ebbf7);
    /* 4ebbf7 push edx */
    const uint32_t t1253 = edx;
    esp -= 4; wr32(g + esp, t1253);
    /* 4ebbf8 push ecx */
    const uint32_t t1254 = ecx;
    esp -= 4; wr32(g + esp, t1254);
    /* 4ebbf9 call 0x4ebb40 */
    esp -= 4; wr32(g + esp, 0x4ebbfeu);
    goto L_4ebb40_0;
    L_4ebbf4_0: COVX(0x4ebbf4);
    /* 4ebbf4 xor eax, eax */
    eax = 0u;
    /* 4ebbf6 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0986_0: COVX(0x4f0986);
    /* 4f0986 pop esi */
    const uint32_t t1255 = rd32(g + esp);
    esp += 4;
    esi = t1255;
    /* 4f0987 lea eax, [ebx - 0x30] */
    eax = (uint32_t)(ebx + 0xffffffd0u);
    /* 4f098a pop ebp */
    const uint32_t t1256 = rd32(g + esp);
    esp += 4;
    ebp = t1256;
    /* 4f098b pop ebx */
    const uint32_t t1257 = rd32(g + esp);
    esp += 4;
    ebx = t1257;
    /* 4f098c cmp eax, dword ptr [0x267053c] */
    const uint32_t t1258 = eax;
    const uint32_t t1259 = rd32(g + (uint32_t)(0x267053cu));
    /* 4f0992 jb 0x4f0999 */
    if (t1258 < t1259) {
    fl_z = (uint32_t)t1258 == (uint32_t)t1259; fl_s = ((int32_t)(uint32_t)(t1258 - t1259) < 0);
    goto L_4f0999_0;
    }
    fl_z = (uint32_t)t1258 == (uint32_t)t1259; fl_s = ((int32_t)(uint32_t)(t1258 - t1259) < 0);
    fl_a = t1258; fl_b = t1259;
    goto L_4f0994_0;
    L_4274e0_0: COVX(0x4274e0);
    /* 4274e0 sub esp, 0x38 */
    const uint32_t t1260 = (uint32_t)(esp - 0x38u);
    const uint32_t t1261 = esp;
    esp = t1260;
    /* 4274e3 push ebp */
    const uint32_t t1262 = ebp;
    esp -= 4; wr32(g + esp, t1262);
    /* 4274e4 mov ebp, dword ptr [esp + 0x40] */
    ebp = rd32(g + (uint32_t)(esp + 0x40u));
    /* 4274e8 test ebx, ebx */
    const uint32_t t1263 = (ebx & ebx);
    /* 4274ea je 0x4275a1 */
    if (t1263 == 0) {
    fl_z = t1263 == 0; fl_s = ((int32_t)t1263 < 0);
    goto L_4275a1_0;
    }
    fl_z = t1263 == 0; fl_s = ((int32_t)t1263 < 0);
    fl_r = t1263;
    goto L_4274f0_0;
    L_4f0978_0: COVX(0x4f0978);
    /* 4f0978 add esp, 4 */
    const uint32_t t1264 = (uint32_t)(esp + 0x4u);
    esp = t1264;
    fl_z = t1264 == 0; fl_s = ((int32_t)t1264 < 0);
    fl_r = t1264;
    goto L_4f097b_0;
    L_42766e_0: COVX(0x42766e);
    /* 42766e pop ebp */
    const uint32_t t1265 = rd32(g + esp);
    esp += 4;
    ebp = t1265;
    /* 42766f add esp, 0x38 */
    const uint32_t t1266 = (uint32_t)(esp + 0x38u);
    esp = t1266;
    /* 427672 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4275c0_0: COVX(0x4275c0);
    /* 4275c0 test ebp, ebp */
    const uint32_t t1267 = (ebp & ebp);
    /* 4275c2 je 0x42766e */
    if (t1267 == 0) {
    fl_z = t1267 == 0; fl_s = ((int32_t)t1267 < 0);
    goto L_42766e_0;
    }
    fl_z = t1267 == 0; fl_s = ((int32_t)t1267 < 0);
    fl_r = t1267;
    goto L_4275c8_0;
    L_4ecd1d_0: COVX(0x4ecd1d);
    /* 4ecd1d mov edx, dword ptr [0x174b03c] */
    edx = rd32(g + (uint32_t)(0x174b03cu));
    /* 4ecd23 movsx eax, byte ptr [esi] */
    eax = (uint32_t)(int32_t)(int8_t)(uint32_t)g[(uint32_t)(esi)];
    /* 4ecd26 and edx, 0xf */
    const uint32_t t1268 = (uint32_t)(edx & 0xfu);
    edx = t1268;
    /* 4ecd29 shl ecx, 4 */
    const uint32_t t1269 = (uint32_t)(ecx << 4);
    ecx = t1269;
    /* 4ecd2c add edx, ecx */
    const uint32_t t1270 = (uint32_t)(edx + ecx);
    edx = t1270;
    /* 4ecd2e mov dword ptr [edx*4 + 0x19efe38], eax */
    wr32(g + (uint32_t)(4*edx + 0x19efe38u), eax);
    fl_z = t1270 == 0; fl_s = ((int32_t)t1270 < 0);
    goto L_4ecd35_0;
    L_4eccd2_0: COVX(0x4eccd2);
    /* 4eccd2 fld dword ptr [esi + 0x14] */
    const double t1271 = (double)ldf(g + (uint32_t)(esi + 0x14u));
    /* 4eccd5 inc dword ptr [0x19f1738] */
    const uint32_t t1272 = (uint32_t)(rd32(g + (uint32_t)(0x19f1738u)) + 1u);
    wr32(g + (uint32_t)(0x19f1738u), t1272);
    /* 4eccdb lea eax, [edi + ebx] */
    eax = (uint32_t)(edi + ebx);
    /* 4eccde lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4ecce1 add eax, eax */
    const uint32_t t1273 = (uint32_t)(eax + eax);
    eax = t1273;
    /* 4ecce3 add eax, eax */
    const uint32_t t1274 = (uint32_t)(eax + eax);
    eax = t1274;
    /* 4ecce5 fstp dword ptr [eax + 0x19ef4d8] */
    stf(g + (uint32_t)(eax + 0x19ef4d8u), (float)t1271);
    /* 4ecceb fld dword ptr [ebp + 0x13c] */
    const double t1275 = (double)ldf(g + (uint32_t)(ebp + 0x13cu));
    /* 4eccf1 fadd dword ptr [esi + 0x18] */
    const double t1276 = R(t1275 + (double)ldf(g + (uint32_t)(esi + 0x18u)));
    /* 4eccf4 fstp dword ptr [eax + 0x19ef4dc] */
    stf(g + (uint32_t)(eax + 0x19ef4dcu), (float)t1276);
    /* 4eccfa fld dword ptr [esi + 0x1c] */
    const double t1277 = (double)ldf(g + (uint32_t)(esi + 0x1cu));
    /* 4eccfd fstp dword ptr [eax + 0x19ef4e0] */
    stf(g + (uint32_t)(eax + 0x19ef4e0u), (float)t1277);
    /* 4ecd03 lea eax, [ebx + 1] */
    eax = (uint32_t)(ebx + 0x1u);
    /* 4ecd06 cmp eax, 0x32 */
    const uint32_t t1278 = eax;
    const uint32_t t1279 = 0x32u;
    /* 4ecd09 mov dword ptr [ecx*4 + 0x19ef4c8], eax */
    wr32(g + (uint32_t)(4*ecx + 0x19ef4c8u), eax);
    /* 4ecd10 jl 0x4ecd1d */
    if ((int32_t)t1278 < (int32_t)t1279) {
    fl_z = (uint32_t)t1278 == (uint32_t)t1279; fl_s = ((int32_t)(uint32_t)(t1278 - t1279) < 0);
    goto L_4ecd1d_0;
    }
    fl_z = (uint32_t)t1278 == (uint32_t)t1279; fl_s = ((int32_t)(uint32_t)(t1278 - t1279) < 0);
    fl_a = t1278; fl_b = t1279;
    goto L_4ecd12_0;
    L_4eb864_0: COVX(0x4eb864);
    /* 4eb864 mov dword ptr [esi + 0x1dd00a0], 2 */
    wr32(g + (uint32_t)(esi + 0x1dd00a0u), 0x2u);
    /* 4eb86e mov dword ptr [esi + 0x1dd00a4], 0x3c */
    wr32(g + (uint32_t)(esi + 0x1dd00a4u), 0x3cu);
    goto L_4eb878_0;
    L_4eb858_0: COVX(0x4eb858);
    /* 4eb858 mov dword ptr [esi + 0x1dd00a4], 0xffffffff */
    wr32(g + (uint32_t)(esi + 0x1dd00a4u), 0xffffffffu);
    /* 4eb862 jmp 0x4eb878 */
    goto L_4eb878_0;
    L_4eb878_0: COVX(0x4eb878);
    /* 4eb878 mov eax, dword ptr [esp + 0xc] */
    eax = rd32(g + (uint32_t)(esp + 0xcu));
    /* 4eb87c mov ecx, dword ptr [esp + 0x10] */
    ecx = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4eb880 mov edx, dword ptr [esp + 0x14] */
    edx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4eb884 mov dword ptr [esi + 0x1dd0094], eax */
    wr32(g + (uint32_t)(esi + 0x1dd0094u), eax);
    /* 4eb88a mov dword ptr [esi + 0x1dd0098], ecx */
    wr32(g + (uint32_t)(esi + 0x1dd0098u), ecx);
    /* 4eb890 mov dword ptr [esi + 0x1dd009c], edx */
    wr32(g + (uint32_t)(esi + 0x1dd009cu), edx);
    goto L_4eb896_0;
    L_4eb7b3_0: COVX(0x4eb7b3);
    /* 4eb7b3 fld dword ptr [0x8af004] */
    const double t1280 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4eb7b9 mov dword ptr [esi + 0x1dd00a0], 0 */
    wr32(g + (uint32_t)(esi + 0x1dd00a0u), 0x0u);
    /* 4eb7c3 fst dword ptr [esi + 0x1dd0094] */
    stf(g + (uint32_t)(esi + 0x1dd0094u), (float)t1280);
    /* 4eb7c9 fst dword ptr [esi + 0x1dd0098] */
    stf(g + (uint32_t)(esi + 0x1dd0098u), (float)t1280);
    /* 4eb7cf fstp dword ptr [esi + 0x1dd009c] */
    stf(g + (uint32_t)(esi + 0x1dd009cu), (float)t1280);
    /* 4eb7d5 pop esi */
    const uint32_t t1281 = rd32(g + esp);
    esp += 4;
    esi = t1281;
    /* 4eb7d6 add esp, 0x14 */
    const uint32_t t1282 = (uint32_t)(esp + 0x14u);
    esp = t1282;
    /* 4eb7d9 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efde0_0: COVX(0x4efde0);
    /* 4efde0 push ebp */
    const uint32_t t1283 = ebp;
    esp -= 4; wr32(g + esp, t1283);
    /* 4efde1 mov ebp, esp */
    ebp = esp;
    /* 4efde3 and esp, 0xfffffff8 */
    const uint32_t t1284 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1284;
    /* 4efde6 push ecx */
    const uint32_t t1285 = ecx;
    esp -= 4; wr32(g + esp, t1285);
    /* 4efde7 push ebx */
    const uint32_t t1286 = ebx;
    esp -= 4; wr32(g + esp, t1286);
    /* 4efde8 push esi */
    const uint32_t t1287 = esi;
    esp -= 4; wr32(g + esp, t1287);
    /* 4efde9 push edi */
    const uint32_t t1288 = edi;
    esp -= 4; wr32(g + esp, t1288);
    /* 4efdea xor edi, edi */
    edi = 0u;
    /* 4efdec mov esi, eax */
    esi = eax;
    /* 4efdee mov dword ptr [0x1dcfd24], edi */
    wr32(g + (uint32_t)(0x1dcfd24u), edi);
    /* 4efdf4 call 0x4ee8b0 */
    esp -= 4; wr32(g + esp, 0x4efdf9u);
    goto L_4ee8b0_0;
    L_4eca24_0: COVX(0x4eca24);
    /* 4eca24 mov dword ptr [0x1dcff00], 0 */
    wr32(g + (uint32_t)(0x1dcff00u), 0x0u);
    /* 4eca2e test eax, eax */
    const uint32_t t1289 = (eax & eax);
    /* 4eca30 je 0x4eca4c */
    if (t1289 == 0) {
    fl_z = t1289 == 0; fl_s = ((int32_t)t1289 < 0);
    goto L_4eca4c_0;
    }
    fl_z = t1289 == 0; fl_s = ((int32_t)t1289 < 0);
    fl_r = t1289;
    goto L_4eca32_0;
    L_427470_0: COVX(0x427470);
    /* 427470 test eax, eax */
    const uint32_t t1290 = (eax & eax);
    /* 427472 je 0x4274d6 */
    if (t1290 == 0) {
    fl_z = t1290 == 0; fl_s = ((int32_t)t1290 < 0);
    goto L_4274d6_0;
    }
    fl_z = t1290 == 0; fl_s = ((int32_t)t1290 < 0);
    fl_r = t1290;
    goto L_427474_0;
    L_4f03d4_0: COVX(0x4f03d4);
    /* 4f03d4 mov eax, dword ptr [esi + 8] */
    eax = rd32(g + (uint32_t)(esi + 0x8u));
    /* 4f03d7 mov eax, dword ptr [eax + 8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4f03da add esp, 0xc */
    const uint32_t t1291 = (uint32_t)(esp + 0xcu);
    esp = t1291;
    /* 4f03dd test eax, eax */
    const uint32_t t1292 = (eax & eax);
    /* 4f03df je 0x4f03ea */
    if (t1292 == 0) {
    fl_z = t1292 == 0; fl_s = ((int32_t)t1292 < 0);
    fl_r = t1292;
    goto L_4f03ea_0;
    }
    fl_z = t1292 == 0; fl_s = ((int32_t)t1292 < 0);
    fl_r = t1292;
    goto L_4f03e1_0;
    L_424639_0: COVX(0x424639);
    /* 424639 mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 42463c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 424640 fild dword ptr [eax + 0xc] */
    const double t1293 = (double)(int32_t)rd32(g + (uint32_t)(eax + 0xcu));
    /* 424643 test edx, edx */
    const uint32_t t1294 = (edx & edx);
    /* 424645 jge 0x42464d */
    if (!((int32_t)t1294 < 0)) {
    { const double n0_ = t1293; x[0] = n0_; }
    fl_z = t1294 == 0; fl_s = ((int32_t)t1294 < 0);
    goto L_42464d_0;
    }
    { const double n0_ = t1293; x[0] = n0_; }
    fl_z = t1294 == 0; fl_s = ((int32_t)t1294 < 0);
    fl_r = t1294;
    goto L_424647_0;
    L_424633_0: COVX(0x424633);
    /* 424633 fadd dword ptr [0x904df8] */
    const double t1295 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t1295; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_424639_0;
    L_427c30_0: COVX(0x427c30);
    /* 427c30 push ebp */
    const uint32_t t1296 = ebp;
    esp -= 4; wr32(g + esp, t1296);
    /* 427c31 mov ebp, esp */
    ebp = esp;
    /* 427c33 and esp, 0xfffffff8 */
    const uint32_t t1297 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1297;
    /* 427c36 sub esp, 8 */
    const uint32_t t1298 = (uint32_t)(esp - 0x8u);
    const uint32_t t1299 = esp;
    esp = t1298;
    /* 427c39 fld dword ptr [ebp + 8] */
    const double t1300 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 427c3c push esi */
    const uint32_t t1301 = esi;
    esp -= 4; wr32(g + esp, t1301);
    /* 427c3d fmul qword ptr [0x904e98] */
    const double t1302 = R(t1300 * ldd(g + (uint32_t)(0x904e98u)));
    /* 427c43 push edi */
    const uint32_t t1303 = edi;
    esp -= 4; wr32(g + esp, t1303);
    /* 427c44 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1302);
    /* 427c48 fld dword ptr [esp + 0xc] */
    const double t1304 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 427c4c call 0x859a70 */
    { const double n0_ = t1304; x[0] = n0_; }
    CALL(sub_859a70, 0x859a70u, 0x427c51u, 1, 1);
    /* 427c51 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 427c55 fld dword ptr [esp + 0xc] */
    const double t1305 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 427c59 mov ecx, 0x10 */
    ecx = 0x10u;
    /* 427c5e fld1  */
    /* 427c60 mov esi, 0x1af1a10 */
    esi = 0x1af1a10u;
    /* 427c65 fdivrp st(1) */
    const double t1306 = R(1.0 / t1305);
    /* 427c67 mov edi, ebx */
    edi = ebx;
    /* 427c69 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 427c6b pop edi */
    const uint32_t t1307 = rd32(g + esp);
    esp += 4;
    edi = t1307;
    /* 427c6c mov eax, ebx */
    eax = ebx;
    /* 427c6e pop esi */
    const uint32_t t1308 = rd32(g + esp);
    esp += 4;
    esi = t1308;
    /* 427c6f fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1306);
    /* 427c73 fld dword ptr [esp + 4] */
    const double t1309 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427c77 fld st(0) */
    /* 427c79 fdiv dword ptr [ebp + 0xc] */
    const double t1310 = R(t1309 / (double)ldf(g + (uint32_t)(ebp + 0xcu)));
    /* 427c7c fstp dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t1310);
    /* 427c7e fstp dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)t1309);
    /* 427c81 fld dword ptr [ebp + 0x14] */
    const double t1311 = (double)ldf(g + (uint32_t)(ebp + 0x14u));
    /* 427c84 fld st(0) */
    /* 427c86 fld dword ptr [ebp + 0x10] */
    const double t1312 = (double)ldf(g + (uint32_t)(ebp + 0x10u));
    /* 427c89 fld st(0) */
    /* 427c8b fsub st(2) */
    const double t1313 = R(t1312 - t1311);
    /* 427c8d fdiv st(2), st(0) */
    const double t1314 = R(t1311 / t1313);
    /* 427c8f fxch st(2) */
    /* 427c91 fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)t1314);
    /* 427c94 fld dword ptr [0xb087cc] */
    const double t1315 = (double)ldf(g + (uint32_t)(0xb087ccu));
    /* 427c9a fstp dword ptr [ebx + 0x2c] */
    stf(g + (uint32_t)(ebx + 0x2cu), (float)t1315);
    /* 427c9d fmulp st(2) */
    const double t1316 = R(t1311 * t1312);
    /* 427c9f fdivp st(1) */
    const double t1317 = R(t1316 / t1313);
    /* 427ca1 fstp dword ptr [ebx + 0x38] */
    stf(g + (uint32_t)(ebx + 0x38u), (float)t1317);
    /* 427ca4 fld dword ptr [0x8af004] */
    const double t1318 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 427caa fstp dword ptr [ebx + 0x3c] */
    stf(g + (uint32_t)(ebx + 0x3cu), (float)t1318);
    /* 427cad mov esp, ebp */
    esp = ebp;
    /* 427caf pop ebp */
    const uint32_t t1319 = rd32(g + esp);
    esp += 4;
    ebp = t1319;
    /* 427cb0 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42730c_0: COVX(0x42730c);
    /* 42730c add esp, 0x10 */
    const uint32_t t1320 = (uint32_t)(esp + 0x10u);
    esp = t1320;
    /* 42730f mov ecx, 0x10 */
    ecx = 0x10u;
    /* 427314 mov esi, eax */
    esi = eax;
    /* 427316 mov edi, 0x1af18c0 */
    edi = 0x1af18c0u;
    /* 42731b rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 42731d pop edi */
    const uint32_t t1321 = rd32(g + esp);
    esp += 4;
    edi = t1321;
    /* 42731e pop esi */
    const uint32_t t1322 = rd32(g + esp);
    esp += 4;
    esi = t1322;
    /* 42731f pop ebx */
    const uint32_t t1323 = rd32(g + esp);
    esp += 4;
    ebx = t1323;
    /* 427320 mov esp, ebp */
    esp = ebp;
    /* 427322 pop ebp */
    const uint32_t t1324 = rd32(g + esp);
    esp += 4;
    ebp = t1324;
    /* 427323 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41fe70_0: COVX(0x41fe70);
    /* 41fe70 push ebp */
    const uint32_t t1325 = ebp;
    esp -= 4; wr32(g + esp, t1325);
    /* 41fe71 mov ebp, esp */
    ebp = esp;
    /* 41fe73 and esp, 0xfffffff8 */
    const uint32_t t1326 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1326;
    /* 41fe76 sub esp, 0x80 */
    const uint32_t t1327 = (uint32_t)(esp - 0x80u);
    const uint32_t t1328 = esp;
    esp = t1327;
    /* 41fe7c push esi */
    const uint32_t t1329 = esi;
    esp -= 4; wr32(g + esp, t1329);
    /* 41fe7d push edi */
    const uint32_t t1330 = edi;
    esp -= 4; wr32(g + esp, t1330);
    /* 41fe7e lea ecx, [esp + 8] */
    ecx = (uint32_t)(esp + 0x8u);
    /* 41fe82 call 0x426c50 */
    esp -= 4; wr32(g + esp, 0x41fe87u);
    goto L_426c50_0;
    L_42b29b_0: COVX(0x42b29b);
    /* 42b29b fld dword ptr [esp + 0x20] */
    const double t1331 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 42b29f mov eax, dword ptr [0x25effc0] */
    eax = rd32(g + (uint32_t)(0x25effc0u));
    /* 42b2a4 fstp dword ptr [0x25eff44] */
    stf(g + (uint32_t)(0x25eff44u), (float)t1331);
    /* 42b2aa fld dword ptr [esp + 0x24] */
    const double t1332 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 42b2ae mov dword ptr [0x25eff40], 0 */
    wr32(g + (uint32_t)(0x25eff40u), 0x0u);
    /* 42b2b8 fstp dword ptr [0x25eff48] */
    stf(g + (uint32_t)(0x25eff48u), (float)t1332);
    /* 42b2be fld dword ptr [esp + 0x1c] */
    const double t1333 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 42b2c2 fstp dword ptr [0x25eff4c] */
    stf(g + (uint32_t)(0x25eff4cu), (float)t1333);
    /* 42b2c8 movzx ecx, word ptr [eax + 8] */
    ecx = rd16z(g + (uint32_t)(eax + 0x8u));
    /* 42b2cc mov dword ptr [esp + 0x20], ecx */
    wr32(g + (uint32_t)(esp + 0x20u), ecx);
    /* 42b2d0 fild dword ptr [esp + 0x20] */
    const double t1334 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x20u));
    /* 42b2d4 fmul dword ptr [0x25eff14] */
    const double t1335 = R(t1334 * (double)ldf(g + (uint32_t)(0x25eff14u)));
    /* 42b2da fmul qword ptr [0x904e98] */
    const double t1336 = R(t1335 * ldd(g + (uint32_t)(0x904e98u)));
    /* 42b2e0 fstp dword ptr [0x25eff50] */
    stf(g + (uint32_t)(0x25eff50u), (float)t1336);
    /* 42b2e6 fld dword ptr [0x25eff50] */
    const double t1337 = (double)ldf(g + (uint32_t)(0x25eff50u));
    /* 42b2ec fld1  */
    /* 42b2ee fdivrp st(1) */
    const double t1338 = R(1.0 / t1337);
    /* 42b2f0 fstp dword ptr [0x25eff54] */
    stf(g + (uint32_t)(0x25eff54u), (float)t1338);
    /* 42b2f6 add esp, 0x18 */
    const uint32_t t1339 = (uint32_t)(esp + 0x18u);
    esp = t1339;
    /* 42b2f9 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42abe5_0: COVX(0x42abe5);
    /* 42abe5 fld dword ptr [esp + 8] */
    const double t1340 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42abe9 fld dword ptr [esp + 4] */
    const double t1341 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 42abed fld st(0) */
    /* 42abef fsubp st(2) */
    const double t1342 = R(t1340 - t1341);
    /* 42abf1 fxch st(1) */
    /* 42abf3 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1342);
    /* 42abf7 fld dword ptr [esp + 8] */
    const double t1343 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42abfb mov dword ptr [esp + 8], edx */
    wr32(g + (uint32_t)(esp + 0x8u), edx);
    /* 42abff fild dword ptr [esp + 8] */
    const double t1344 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 42ac03 test edx, edx */
    const uint32_t t1345 = (edx & edx);
    /* 42ac05 jge 0x42ac0d */
    if (!((int32_t)t1345 < 0)) {
    { const double n0_ = t1344; const double n1_ = t1343; const double n2_ = t1341; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = t1345 == 0; fl_s = ((int32_t)t1345 < 0);
    goto L_42ac0d_0;
    }
    { const double n0_ = t1344; const double n1_ = t1343; const double n2_ = t1341; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = t1345 == 0; fl_s = ((int32_t)t1345 < 0);
    fl_r = t1345;
    goto L_42ac07_0;
    L_42abb9_0: COVX(0x42abb9);
    /* 42abb9 lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42abc0 mov esi, 0x8b0f88 */
    esi = 0x8b0f88u;
    /* 42abc5 sub esi, eax */
    const uint32_t t1346 = (uint32_t)(esi - eax);
    const uint32_t t1347 = esi;
    esi = t1346;
    /* 42abc7 fld dword ptr [esi] */
    const double t1348 = (double)ldf(g + (uint32_t)(esi));
    /* 42abc9 lea ecx, [ecx*4 + 4] */
    ecx = (uint32_t)(4*ecx + 0x4u);
    /* 42abd0 fchs  */
    const double t1349 = -t1348;
    /* 42abd2 mov eax, 0x8b0f88 */
    eax = 0x8b0f88u;
    /* 42abd7 sub eax, ecx */
    const uint32_t t1350 = (uint32_t)(eax - ecx);
    const uint32_t t1351 = eax;
    eax = t1350;
    /* 42abd9 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1349);
    /* 42abdd fld dword ptr [eax] */
    const double t1352 = (double)ldf(g + (uint32_t)(eax));
    { const double n0_ = t1352; x[0] = n0_; }
    fl_z = t1350 == 0; fl_s = ((int32_t)t1350 < 0);
    goto L_42abdf_0;
    L_42ab9c_0: COVX(0x42ab9c);
    /* 42ab9c fld dword ptr [ecx*4 + 0x8aaf88] */
    const double t1353 = (double)ldf(g + (uint32_t)(4*ecx + 0x8aaf88u));
    /* 42aba3 fchs  */
    const double t1354 = -t1353;
    /* 42aba5 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1354);
    /* 42aba9 fld dword ptr [ecx*4 + 0x8aaf8c] */
    const double t1355 = (double)ldf(g + (uint32_t)(4*ecx + 0x8aaf8cu));
    /* 42abb0 jmp 0x42abdf */
    { const double n0_ = t1355; x[0] = n0_; }
    goto L_42abdf_0;
    L_42ab53_0: COVX(0x42ab53);
    /* 42ab53 test eax, eax */
    const uint32_t t1356 = (eax & eax);
    /* 42ab55 je 0x42ab88 */
    if (t1356 == 0) {
    fl_z = t1356 == 0; fl_s = ((int32_t)t1356 < 0);
    fl_r = t1356;
    goto L_42ab88_0;
    }
    fl_z = t1356 == 0; fl_s = ((int32_t)t1356 < 0);
    fl_r = t1356;
    goto L_42ab57_0;
    L_42ac21_0: COVX(0x42ac21);
    /* 42ac21 fld dword ptr [esp] */
    const double t1357 = (double)ldf(g + (uint32_t)(esp));
    /* 42ac24 add esp, 8 */
    const uint32_t t1358 = (uint32_t)(esp + 0x8u);
    esp = t1358;
    /* 42ac27 ret  */
    { const double n0_ = t1357; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ab2d_0: COVX(0x42ab2d);
    /* 42ab2d lea edx, [ecx*4] */
    edx = (uint32_t)(4*ecx);
    /* 42ab34 mov eax, 0x8b0f88 */
    eax = 0x8b0f88u;
    /* 42ab39 sub eax, edx */
    const uint32_t t1359 = (uint32_t)(eax - edx);
    const uint32_t t1360 = eax;
    eax = t1359;
    /* 42ab3b fld dword ptr [eax] */
    const double t1361 = (double)ldf(g + (uint32_t)(eax));
    /* 42ab3d fchs  */
    const double t1362 = -t1361;
    /* 42ab3f fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1362);
    /* 42ab42 fld dword ptr [esp] */
    const double t1363 = (double)ldf(g + (uint32_t)(esp));
    /* 42ab45 add esp, 8 */
    const uint32_t t1364 = (uint32_t)(esp + 0x8u);
    esp = t1364;
    /* 42ab48 ret  */
    { const double n0_ = t1363; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ab0f_0: COVX(0x42ab0f);
    /* 42ab0f fld dword ptr [ecx*4 + 0x8aaf88] */
    const double t1365 = (double)ldf(g + (uint32_t)(4*ecx + 0x8aaf88u));
    /* 42ab16 fchs  */
    const double t1366 = -t1365;
    /* 42ab18 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1366);
    /* 42ab1b fld dword ptr [esp] */
    const double t1367 = (double)ldf(g + (uint32_t)(esp));
    /* 42ab1e add esp, 8 */
    const uint32_t t1368 = (uint32_t)(esp + 0x8u);
    esp = t1368;
    /* 42ab21 ret  */
    { const double n0_ = t1367; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42aad5_0: COVX(0x42aad5);
    /* 42aad5 test eax, eax */
    const uint32_t t1369 = (eax & eax);
    /* 42aad7 je 0x42aafe */
    if (t1369 == 0) {
    fl_z = t1369 == 0; fl_s = ((int32_t)t1369 < 0);
    fl_r = t1369;
    goto L_42aafe_0;
    }
    fl_z = t1369 == 0; fl_s = ((int32_t)t1369 < 0);
    fl_r = t1369;
    goto L_42aad9_0;
    L_42ad4a_0: COVX(0x42ad4a);
    /* 42ad4a cmp eax, 0xc00 */
    const uint32_t t1370 = eax;
    const uint32_t t1371 = 0xc00u;
    /* 42ad4f jne 0x42ad67 */
    if (t1370 != t1371) {
    fl_z = (uint32_t)t1370 == (uint32_t)t1371; fl_s = ((int32_t)(uint32_t)(t1370 - t1371) < 0);
    goto L_42ad67_0;
    }
    fl_z = (uint32_t)t1370 == (uint32_t)t1371; fl_s = ((int32_t)(uint32_t)(t1370 - t1371) < 0);
    fl_a = t1370; fl_b = t1371;
    goto L_42ad51_0;
    L_42acd1_0: COVX(0x42acd1);
    /* 42acd1 je 0x42ad20 */
    if (fl_a == fl_b) {
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ad20_0;
    }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42acd3_0;
    L_42acad_0: COVX(0x42acad);
    /* 42acad cmp eax, 0xc00 */
    const uint32_t t1372 = eax;
    const uint32_t t1373 = 0xc00u;
    /* 42acb2 jne 0x42ada3 */
    if (t1372 != t1373) {
    fl_z = (uint32_t)t1372 == (uint32_t)t1373; fl_s = ((int32_t)(uint32_t)(t1372 - t1373) < 0);
    goto L_42ada3_0;
    }
    fl_z = (uint32_t)t1372 == (uint32_t)t1373; fl_s = ((int32_t)(uint32_t)(t1372 - t1373) < 0);
    fl_a = t1372; fl_b = t1373;
    goto L_42acb8_0;
    L_42ac53_0: COVX(0x42ac53);
    /* 42ac53 je 0x42ac91 */
    if (fl_a == fl_b) {
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ac91_0;
    }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ac55_0;
    L_426e5e_0: COVX(0x426e5e);
    /* 426e5e cmp edi, edx */
    const uint32_t t1374 = edi;
    const uint32_t t1375 = edx;
    /* 426e60 jne 0x426eb9 */
    if (t1374 != t1375) {
    fl_z = (uint32_t)t1374 == (uint32_t)t1375; fl_s = ((int32_t)(uint32_t)(t1374 - t1375) < 0);
    goto L_426eb9_0;
    }
    fl_z = (uint32_t)t1374 == (uint32_t)t1375; fl_s = ((int32_t)(uint32_t)(t1374 - t1375) < 0);
    fl_a = t1374; fl_b = t1375;
    goto L_426e62_0;
    L_77e18b_0: COVX(0x77e18b);
    /* 77e18b mov esi, dword ptr [ebx + 0x1c] */
    esi = rd32(g + (uint32_t)(ebx + 0x1cu));
    /* 77e18e fxch st(2) */
    /* 77e190 sub esp, 0xc */
    const uint32_t t1376 = (uint32_t)(esp - 0xcu);
    const uint32_t t1377 = esp;
    esp = t1376;
    /* 77e193 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[2]);
    /* 77e197 fxch st(1) */
    /* 77e199 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 77e19d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[1]);
    /* 77e1a0 call 0x42b300 */
    esp -= 4; wr32(g + esp, 0x77e1a5u);
    goto L_42b300_0;
    L_41f549_0: COVX(0x41f549);
    /* 41f549 fld dword ptr [esp + 0x20] */
    const double t1378 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 41f54d fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t1378);
    /* 41f551 fld dword ptr [esp + 0x24] */
    const double t1379 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 41f555 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t1379);
    /* 41f559 mov ebx, dword ptr [esp + 0x14] */
    ebx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 41f55d fld dword ptr [esp + 0x28] */
    const double t1380 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 41f561 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t1380);
    /* 41f565 mov ecx, dword ptr [esp + 0x18] */
    ecx = rd32(g + (uint32_t)(esp + 0x18u));
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_41f569_0;
    L_41f533_0: COVX(0x41f533);
    /* 41f533 mov ecx, dword ptr [esp + 0x20] */
    ecx = rd32(g + (uint32_t)(esp + 0x20u));
    /* 41f537 mov ebx, dword ptr [esp + 0x24] */
    ebx = rd32(g + (uint32_t)(esp + 0x24u));
    /* 41f53b mov esi, dword ptr [esp + 0x2c] */
    esi = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 41f53f mov dword ptr [esp + 0x10], ecx */
    wr32(g + (uint32_t)(esp + 0x10u), ecx);
    /* 41f543 mov ecx, dword ptr [esp + 0x28] */
    ecx = rd32(g + (uint32_t)(esp + 0x28u));
    /* 41f547 jmp 0x41f569 */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_41f569_0;
    L_426cc0_0: COVX(0x426cc0);
    /* 426cc0 sub esp, 0xc */
    const uint32_t t1381 = (uint32_t)(esp - 0xcu);
    const uint32_t t1382 = esp;
    esp = t1381;
    /* 426cc3 cmp byte ptr [esp + 0x10], 0 */
    const uint32_t t1383 = (uint32_t)g[(uint32_t)(esp + 0x10u)];
    const uint32_t t1384 = 0x0u;
    /* 426cc8 fld dword ptr [eax + 4] */
    const double t1385 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 426ccb fmul dword ptr [ecx + 4] */
    const double t1386 = R(t1385 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 426cce fld dword ptr [eax] */
    const double t1387 = (double)ldf(g + (uint32_t)(eax));
    /* 426cd0 fmul dword ptr [ecx] */
    const double t1388 = R(t1387 * (double)ldf(g + (uint32_t)(ecx)));
    /* 426cd2 faddp st(1) */
    const double t1389 = R(t1386 + t1388);
    /* 426cd4 fld dword ptr [eax + 8] */
    const double t1390 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 426cd7 fmul dword ptr [ecx + 8] */
    const double t1391 = R(t1390 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 426cda faddp st(1) */
    const double t1392 = R(t1389 + t1391);
    /* 426cdc fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1392);
    /* 426cdf fld dword ptr [eax + 0x10] */
    const double t1393 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 426ce2 fmul dword ptr [ecx] */
    const double t1394 = R(t1393 * (double)ldf(g + (uint32_t)(ecx)));
    /* 426ce4 fld dword ptr [eax + 0x14] */
    const double t1395 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 426ce7 fmul dword ptr [ecx + 4] */
    const double t1396 = R(t1395 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 426cea faddp st(1) */
    const double t1397 = R(t1394 + t1396);
    /* 426cec fld dword ptr [eax + 0x18] */
    const double t1398 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 426cef fmul dword ptr [ecx + 8] */
    const double t1399 = R(t1398 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 426cf2 faddp st(1) */
    const double t1400 = R(t1397 + t1399);
    /* 426cf4 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1400);
    /* 426cf8 fld dword ptr [eax + 0x20] */
    const double t1401 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 426cfb fmul dword ptr [ecx] */
    const double t1402 = R(t1401 * (double)ldf(g + (uint32_t)(ecx)));
    /* 426cfd fld dword ptr [eax + 0x24] */
    const double t1403 = (double)ldf(g + (uint32_t)(eax + 0x24u));
    /* 426d00 fmul dword ptr [ecx + 4] */
    const double t1404 = R(t1403 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 426d03 faddp st(1) */
    const double t1405 = R(t1402 + t1404);
    /* 426d05 fld dword ptr [eax + 0x28] */
    const double t1406 = (double)ldf(g + (uint32_t)(eax + 0x28u));
    /* 426d08 fmul dword ptr [ecx + 8] */
    const double t1407 = R(t1406 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 426d0b faddp st(1) */
    const double t1408 = R(t1405 + t1407);
    /* 426d0d fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1408);
    /* 426d11 jne 0x426d32 */
    if ((uint8_t)t1383 != (uint8_t)t1384) {
    fl_z = (uint8_t)t1383 == (uint8_t)t1384; fl_s = ((int8_t)(uint8_t)(t1383 - t1384) < 0);
    goto L_426d32_0;
    }
    fl_z = (uint8_t)t1383 == (uint8_t)t1384; fl_s = ((int8_t)(uint8_t)(t1383 - t1384) < 0);
    fl_a = t1383; fl_b = t1384;
    goto L_426d13_0;
    L_487238_0: COVX(0x487238);
    /* 487238 mov eax, dword ptr [0x25f0120] */
    eax = rd32(g + (uint32_t)(0x25f0120u));
    /* 48723d fld dword ptr [esp + 0x10] */
    const double t1409 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 487241 fstp dword ptr [eax] */
    stf(g + (uint32_t)(eax), (float)t1409);
    /* 487243 add esp, 4 */
    const uint32_t t1410 = (uint32_t)(esp + 0x4u);
    esp = t1410;
    /* 487246 fld dword ptr [esp + 0x10] */
    const double t1411 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 48724a fstp dword ptr [eax + 4] */
    stf(g + (uint32_t)(eax + 0x4u), (float)t1411);
    /* 48724d fld dword ptr [esp + 0x14] */
    const double t1412 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 487251 fstp dword ptr [eax + 8] */
    stf(g + (uint32_t)(eax + 0x8u), (float)t1412);
    /* 487254 xor eax, eax */
    eax = 0u;
    /* 487256 pop edi */
    const uint32_t t1413 = rd32(g + esp);
    esp += 4;
    edi = t1413;
    /* 487257 pop esi */
    const uint32_t t1414 = rd32(g + esp);
    esp += 4;
    esi = t1414;
    /* 487258 add esp, 0x1c */
    const uint32_t t1415 = (uint32_t)(esp + 0x1cu);
    esp = t1415;
    /* 48725b jmp 0x42aa60 */
    fl_z = t1415 == 0; fl_s = ((int32_t)t1415 < 0);
    fl_r = t1415;
    goto L_42aa60_0;
    L_4ee468_0: COVX(0x4ee468);
    /* 4ee468 mov eax, dword ptr [esi + 0x1dd0194] */
    eax = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ee46e mov edi, 8 */
    edi = 0x8u;
    /* 4ee473 mov ecx, ebx */
    ecx = ebx;
    /* 4ee475 call 0x4ebcd0 */
    esp -= 4; wr32(g + esp, 0x4ee47au);
    goto L_4ebcd0_0;
    L_4ebaf5_0: COVX(0x4ebaf5);
    /* 4ebaf5 test eax, eax */
    const uint32_t t1416 = (eax & eax);
    /* 4ebaf7 je 0x4ebb18 */
    if (t1416 == 0) {
    fl_z = t1416 == 0; fl_s = ((int32_t)t1416 < 0);
    goto L_4ebb18_0;
    }
    fl_z = t1416 == 0; fl_s = ((int32_t)t1416 < 0);
    fl_r = t1416;
    goto L_4ebaf9_0;
    L_4ebaf1_0: COVX(0x4ebaf1);
    /* 4ebaf1 or eax, 0xffffffff */
    const uint32_t t1417 = (uint32_t)(eax | 0xffffffffu);
    eax = t1417;
    /* 4ebaf4 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebd61_0: COVX(0x4ebd61);
    /* 4ebd61 mov dword ptr [esi + 0x1dd0194], eax */
    wr32(g + (uint32_t)(esi + 0x1dd0194u), eax);
    /* 4ebd67 imul eax, eax, 0x114 */
    const uint32_t t1418 = (uint32_t)(eax * 0x114u);
    eax = t1418;
    /* 4ebd6d add eax, esi */
    const uint32_t t1419 = (uint32_t)(eax + esi);
    eax = t1419;
    /* 4ebd6f mov dword ptr [eax + 0x1dd01a0], 0 */
    wr32(g + (uint32_t)(eax + 0x1dd01a0u), 0x0u);
    /* 4ebd79 mov dword ptr [eax + 0x1dd12e0], 0 */
    wr32(g + (uint32_t)(eax + 0x1dd12e0u), 0x0u);
    fl_z = t1419 == 0; fl_s = ((int32_t)t1419 < 0);
    goto L_4ebd83_0;
    L_4edcd3_0: COVX(0x4edcd3);
    /* 4edcd3 mov edi, dword ptr [ecx*4 + 0x1dd92b0] */
    edi = rd32(g + (uint32_t)(4*ecx + 0x1dd92b0u));
    /* 4edcda lea eax, [ecx + ecx*4] */
    eax = (uint32_t)(ecx + 4*ecx);
    /* 4edcdd lea eax, [edx + eax*2] */
    eax = (uint32_t)(edx + 2*eax);
    /* 4edce0 push ebx */
    const uint32_t t1420 = ebx;
    esp -= 4; wr32(g + esp, t1420);
    /* 4edce1 mov ebx, dword ptr [edi] */
    ebx = rd32(g + (uint32_t)(edi));
    /* 4edce3 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4edce6 lea eax, [eax*4 + 0x19f2f88] */
    eax = (uint32_t)(4*eax + 0x19f2f88u);
    /* 4edced mov dword ptr [eax], ebx */
    wr32(g + (uint32_t)(eax), ebx);
    /* 4edcef mov ebx, dword ptr [edi + 4] */
    ebx = rd32(g + (uint32_t)(edi + 0x4u));
    /* 4edcf2 mov dword ptr [eax + 4], ebx */
    wr32(g + (uint32_t)(eax + 0x4u), ebx);
    /* 4edcf5 mov ebx, dword ptr [edi + 8] */
    ebx = rd32(g + (uint32_t)(edi + 0x8u));
    /* 4edcf8 mov dword ptr [eax + 8], ebx */
    wr32(g + (uint32_t)(eax + 0x8u), ebx);
    /* 4edcfb mov eax, ecx */
    eax = ecx;
    /* 4edcfd imul eax, eax, 0x24d8 */
    const uint32_t t1421 = (uint32_t)(eax * 0x24d8u);
    eax = t1421;
    /* 4edd03 inc esi */
    const uint32_t t1422 = (uint32_t)(esi + 1u);
    esi = t1422;
    /* 4edd04 cmp dword ptr [eax + 0x1dcff50], 0 */
    const uint32_t t1423 = rd32(g + (uint32_t)(eax + 0x1dcff50u));
    const uint32_t t1424 = 0x0u;
    /* 4edd0b mov dword ptr [ecx*4 + 0x19f2f74], esi */
    wr32(g + (uint32_t)(4*ecx + 0x19f2f74u), esi);
    /* 4edd12 pop ebx */
    const uint32_t t1425 = rd32(g + esp);
    esp += 4;
    ebx = t1425;
    /* 4edd13 je 0x4edca7 */
    if (t1423 == t1424) {
    fl_z = (uint32_t)t1423 == (uint32_t)t1424; fl_s = ((int32_t)(uint32_t)(t1423 - t1424) < 0);
    goto L_4edca7_0;
    }
    fl_z = (uint32_t)t1423 == (uint32_t)t1424; fl_s = ((int32_t)(uint32_t)(t1423 - t1424) < 0);
    fl_a = t1423; fl_b = t1424;
    goto L_4edd15_0;
    L_4edcc0_0: COVX(0x4edcc0);
    /* 4edcc0 pop edi */
    const uint32_t t1426 = rd32(g + esp);
    esp += 4;
    edi = t1426;
    /* 4edcc1 mov dword ptr [eax*4 + 0x19f2f64], 0xb4 */
    wr32(g + (uint32_t)(4*eax + 0x19f2f64u), 0xb4u);
    /* 4edccc xor eax, eax */
    eax = 0u;
    /* 4edcce pop esi */
    const uint32_t t1427 = rd32(g + esp);
    esp += 4;
    esi = t1427;
    /* 4edccf add esp, 0x18 */
    const uint32_t t1428 = (uint32_t)(esp + 0x18u);
    esp = t1428;
    /* 4edcd2 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebb40_0: COVX(0x4ebb40);
    /* 4ebb40 push ebx */
    const uint32_t t1429 = ebx;
    esp -= 4; wr32(g + esp, t1429);
    /* 4ebb41 push ebp */
    const uint32_t t1430 = ebp;
    esp -= 4; wr32(g + esp, t1430);
    /* 4ebb42 mov ebp, dword ptr [esp + 0x10] */
    ebp = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4ebb46 push esi */
    const uint32_t t1431 = esi;
    esp -= 4; wr32(g + esp, t1431);
    /* 4ebb47 mov esi, eax */
    esi = eax;
    /* 4ebb49 mov eax, dword ptr [esp + 0x10] */
    eax = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4ebb4d imul esi, esi, 0x24d8 */
    const uint32_t t1432 = (uint32_t)(esi * 0x24d8u);
    esi = t1432;
    /* 4ebb53 mov ebx, dword ptr [esi + 0x1dd0194] */
    ebx = rd32(g + (uint32_t)(esi + 0x1dd0194u));
    /* 4ebb59 imul eax, eax, 0x114 */
    const uint32_t t1433 = (uint32_t)(eax * 0x114u);
    eax = t1433;
    /* 4ebb5f push edi */
    const uint32_t t1434 = edi;
    esp -= 4; wr32(g + esp, t1434);
    /* 4ebb60 lea edi, [eax + esi] */
    edi = (uint32_t)(eax + esi);
    /* 4ebb63 xor ecx, ecx */
    ecx = 0u;
    /* 4ebb65 lea eax, [edi + 0x1dd0198] */
    eax = (uint32_t)(edi + 0x1dd0198u);
    /* 4ebb6b push 0x100 */
    const uint32_t t1435 = 0x100u;
    esp -= 4; wr32(g + esp, t1435);
    /* 4ebb70 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 4ebb74 mov dword ptr [eax], ebp */
    wr32(g + (uint32_t)(eax), ebp);
    /* 4ebb76 lea eax, [edi + 0x1dd01ac] */
    eax = (uint32_t)(edi + 0x1dd01acu);
    /* 4ebb7c push ecx */
    const uint32_t t1436 = ecx;
    esp -= 4; wr32(g + esp, t1436);
    /* 4ebb7d push eax */
    const uint32_t t1437 = eax;
    esp -= 4; wr32(g + esp, t1437);
    /* 4ebb7e mov dword ptr [edi + 0x1dd019c], ecx */
    wr32(g + (uint32_t)(edi + 0x1dd019cu), ecx);
    /* 4ebb84 mov dword ptr [edi + 0x1dd01a0], ecx */
    wr32(g + (uint32_t)(edi + 0x1dd01a0u), ecx);
    /* 4ebb8a call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x4ebb8fu, 0, 0);
    /* 4ebb8f mov eax, dword ptr [esp + 0x20] */
    eax = rd32(g + (uint32_t)(esp + 0x20u));
    /* 4ebb93 lea ecx, [ebp + ebp*2] */
    ecx = (uint32_t)(ebp + 2*ebp);
    /* 4ebb97 mov edx, dword ptr [ecx*4 + 0x8abd3c] */
    edx = rd32(g + (uint32_t)(4*ecx + 0x8abd3cu));
    /* 4ebb9e add esp, 0xc */
    const uint32_t t1438 = (uint32_t)(esp + 0xcu);
    esp = t1438;
    /* 4ebba1 cmp eax, ebx */
    const uint32_t t1439 = eax;
    const uint32_t t1440 = ebx;
    /* 4ebba3 mov dword ptr [edi + 0x1dd01a4], edx */
    wr32(g + (uint32_t)(edi + 0x1dd01a4u), edx);
    /* 4ebba9 mov dword ptr [edi + 0x1dd01a8], 0 */
    wr32(g + (uint32_t)(edi + 0x1dd01a8u), 0x0u);
    /* 4ebbb3 jle 0x4ebbd5 */
    if ((int32_t)t1439 <= (int32_t)t1440) {
    fl_z = (uint32_t)t1439 == (uint32_t)t1440; fl_s = ((int32_t)(uint32_t)(t1439 - t1440) < 0);
    goto L_4ebbd5_0;
    }
    fl_z = (uint32_t)t1439 == (uint32_t)t1440; fl_s = ((int32_t)(uint32_t)(t1439 - t1440) < 0);
    fl_a = t1439; fl_b = t1440;
    goto L_4ebbb5_0;
    L_4ebbfe_0: COVX(0x4ebbfe);
    /* 4ebbfe add esp, 8 */
    const uint32_t t1441 = (uint32_t)(esp + 0x8u);
    esp = t1441;
    /* 4ebc01 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0999_0: COVX(0x4f0999);
    /* 4f0999 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0994_0: COVX(0x4f0994);
    /* 4f0994 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4f0999_0;
    L_4275a1_0: COVX(0x4275a1);
    /* 4275a1 pop ebp */
    const uint32_t t1442 = rd32(g + esp);
    esp += 4;
    ebp = t1442;
    /* 4275a2 add esp, 0x38 */
    const uint32_t t1443 = (uint32_t)(esp + 0x38u);
    esp = t1443;
    /* 4275a5 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4274f0_0: COVX(0x4274f0);
    /* 4274f0 test ebp, ebp */
    const uint32_t t1444 = (ebp & ebp);
    /* 4274f2 je 0x4275a1 */
    if (t1444 == 0) {
    fl_z = t1444 == 0; fl_s = ((int32_t)t1444 < 0);
    goto L_4275a1_0;
    }
    fl_z = t1444 == 0; fl_s = ((int32_t)t1444 < 0);
    fl_r = t1444;
    goto L_4274f8_0;
    L_4275c8_0: COVX(0x4275c8);
    /* 4275c8 push esi */
    const uint32_t t1445 = esi;
    esp -= 4; wr32(g + esp, t1445);
    /* 4275c9 push edi */
    const uint32_t t1446 = edi;
    esp -= 4; wr32(g + esp, t1446);
    /* 4275ca mov ecx, 0xc */
    ecx = 0xcu;
    /* 4275cf mov esi, ebx */
    esi = ebx;
    /* 4275d1 lea edi, [esp + 0x14] */
    edi = (uint32_t)(esp + 0x14u);
    /* 4275d5 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 4275d7 mov ecx, ebp */
    ecx = ebp;
    /* 4275d9 call 0x42aab0 */
    esp -= 4; wr32(g + esp, 0x4275deu);
    goto L_42aab0_0;
    L_4ecd12_0: COVX(0x4ecd12);
    /* 4ecd12 mov dword ptr [ecx*4 + 0x19ef4c8], 0 */
    wr32(g + (uint32_t)(4*ecx + 0x19ef4c8u), 0x0u);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4ecd1d_0;
    L_4ee8b0_0: COVX(0x4ee8b0);
    /* 4ee8b0 mov ecx, dword ptr [eax + 0xc] */
    ecx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 4ee8b3 mov dword ptr [eax + 0x108], ecx */
    wr32(g + (uint32_t)(eax + 0x108u), ecx);
    /* 4ee8b9 mov edx, dword ptr [eax + 0x10] */
    edx = rd32(g + (uint32_t)(eax + 0x10u));
    /* 4ee8bc mov dword ptr [eax + 0x10c], edx */
    wr32(g + (uint32_t)(eax + 0x10cu), edx);
    /* 4ee8c2 mov ecx, dword ptr [eax + 0x14] */
    ecx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 4ee8c5 mov dword ptr [eax + 0x110], ecx */
    wr32(g + (uint32_t)(eax + 0x110u), ecx);
    /* 4ee8cb fld dword ptr [eax + 0x108] */
    const double t1447 = (double)ldf(g + (uint32_t)(eax + 0x108u));
    /* 4ee8d1 fsub dword ptr [eax] */
    const double t1448 = R(t1447 - (double)ldf(g + (uint32_t)(eax)));
    /* 4ee8d3 fstp dword ptr [eax + 0x108] */
    stf(g + (uint32_t)(eax + 0x108u), (float)t1448);
    /* 4ee8d9 fld dword ptr [eax + 0x10c] */
    const double t1449 = (double)ldf(g + (uint32_t)(eax + 0x10cu));
    /* 4ee8df fsub dword ptr [eax + 4] */
    const double t1450 = R(t1449 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4ee8e2 fstp dword ptr [eax + 0x10c] */
    stf(g + (uint32_t)(eax + 0x10cu), (float)t1450);
    /* 4ee8e8 fld dword ptr [eax + 0x110] */
    const double t1451 = (double)ldf(g + (uint32_t)(eax + 0x110u));
    /* 4ee8ee fsub dword ptr [eax + 8] */
    const double t1452 = R(t1451 - (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4ee8f1 fstp dword ptr [eax + 0x110] */
    stf(g + (uint32_t)(eax + 0x110u), (float)t1452);
    /* 4ee8f7 mov dword ptr [eax + 0x138], 0xffffffff */
    wr32(g + (uint32_t)(eax + 0x138u), 0xffffffffu);
    /* 4ee901 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efdf9_0: COVX(0x4efdf9);
    /* 4efdf9 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 4efdfc mov ecx, dword ptr [esi + 0x10] */
    ecx = rd32(g + (uint32_t)(esi + 0x10u));
    /* 4efdff mov edx, dword ptr [esi + 0x14] */
    edx = rd32(g + (uint32_t)(esi + 0x14u));
    /* 4efe02 mov dword ptr [esi + 0x20], eax */
    wr32(g + (uint32_t)(esi + 0x20u), eax);
    /* 4efe05 mov dword ptr [esi + 0x24], ecx */
    wr32(g + (uint32_t)(esi + 0x24u), ecx);
    /* 4efe08 mov dword ptr [esi + 0x28], edx */
    wr32(g + (uint32_t)(esi + 0x28u), edx);
    /* 4efe0b fld dword ptr [esi + 0x10c] */
    const double t1453 = (double)ldf(g + (uint32_t)(esi + 0x10cu));
    /* 4efe11 fld dword ptr [esi + 0x108] */
    const double t1454 = (double)ldf(g + (uint32_t)(esi + 0x108u));
    /* 4efe17 fld dword ptr [esi + 0x110] */
    const double t1455 = (double)ldf(g + (uint32_t)(esi + 0x110u));
    /* 4efe1d fld st(1) */
    /* 4efe1f fmulp st(2) */
    const double t1456 = R(t1454 * t1454);
    /* 4efe21 fxch st(1) */
    /* 4efe23 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1456);
    /* 4efe27 fld dword ptr [esp + 0xc] */
    const double t1457 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4efe2b fld st(2) */
    /* 4efe2d fmulp st(3) */
    const double t1458 = R(t1453 * t1453);
    /* 4efe2f fxch st(2) */
    /* 4efe31 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1458);
    /* 4efe35 fld dword ptr [esp + 0xc] */
    const double t1459 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4efe39 faddp st(2) */
    const double t1460 = R(t1457 + t1459);
    /* 4efe3b fmul st(0), st(0) */
    const double t1461 = R(t1455 * t1455);
    /* 4efe3d fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1461);
    /* 4efe41 fadd dword ptr [esp + 0xc] */
    const double t1462 = R(t1460 + (double)ldf(g + (uint32_t)(esp + 0xcu)));
    /* 4efe45 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1462);
    /* 4efe49 fld dword ptr [esp + 0xc] */
    const double t1463 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4efe4d fcomp dword ptr [0x906d8c] */
    fccv = cmpcc(t1463, (double)ldf(g + (uint32_t)(0x906d8cu)));
    /* 4efe53 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4efe55 test ah, 0x41 */
    /* 4efe58 jne 0x4efe63 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efe63_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efe5a_0;
    L_4eca4c_0: COVX(0x4eca4c);
    /* 4eca4c pop edi */
    const uint32_t t1464 = rd32(g + esp);
    esp += 4;
    edi = t1464;
    /* 4eca4d pop esi */
    const uint32_t t1465 = rd32(g + esp);
    esp += 4;
    esi = t1465;
    /* 4eca4e pop ebx */
    const uint32_t t1466 = rd32(g + esp);
    esp += 4;
    ebx = t1466;
    /* 4eca4f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eca32_0: COVX(0x4eca32);
    /* 4eca32 mov eax, dword ptr [esi + 0x20] */
    eax = rd32(g + (uint32_t)(esi + 0x20u));
    /* 4eca35 mov ecx, dword ptr [esi + 0x24] */
    ecx = rd32(g + (uint32_t)(esi + 0x24u));
    /* 4eca38 mov edx, dword ptr [esi + 0x28] */
    edx = rd32(g + (uint32_t)(esi + 0x28u));
    /* 4eca3b mov dword ptr [0x1dcff0c], eax */
    wr32(g + (uint32_t)(0x1dcff0cu), eax);
    /* 4eca40 mov dword ptr [0x1dcff10], ecx */
    wr32(g + (uint32_t)(0x1dcff10u), ecx);
    /* 4eca46 mov dword ptr [0x1dcff14], edx */
    wr32(g + (uint32_t)(0x1dcff14u), edx);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4eca4c_0;
    L_4274d6_0: COVX(0x4274d6);
    /* 4274d6 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_427474_0: COVX(0x427474);
    /* 427474 fld dword ptr [eax + 4] */
    const double t1467 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 427477 fld dword ptr [esp + 8] */
    const double t1468 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42747b fld st(0) */
    /* 42747d fmulp st(2) */
    const double t1469 = R(t1467 * t1468);
    /* 42747f fld dword ptr [eax] */
    const double t1470 = (double)ldf(g + (uint32_t)(eax));
    /* 427481 fld dword ptr [esp + 4] */
    const double t1471 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427485 fld st(0) */
    /* 427487 fmulp st(2) */
    const double t1472 = R(t1470 * t1471);
    /* 427489 fxch st(3) */
    /* 42748b faddp st(1) */
    const double t1473 = R(t1472 + t1469);
    /* 42748d fld dword ptr [eax + 8] */
    const double t1474 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 427490 fld dword ptr [esp + 0xc] */
    const double t1475 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 427494 fld st(0) */
    /* 427496 fmulp st(2) */
    const double t1476 = R(t1474 * t1475);
    /* 427498 fxch st(2) */
    /* 42749a faddp st(1) */
    const double t1477 = R(t1476 + t1473);
    /* 42749c fadd dword ptr [eax + 0xc] */
    const double t1478 = R(t1477 + (double)ldf(g + (uint32_t)(eax + 0xcu)));
    /* 42749f fstp dword ptr [eax + 0xc] */
    stf(g + (uint32_t)(eax + 0xcu), (float)t1478);
    /* 4274a2 fld dword ptr [eax + 0x10] */
    const double t1479 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 4274a5 fmul st(3) */
    const double t1480 = R(t1479 * t1471);
    /* 4274a7 fld dword ptr [eax + 0x14] */
    const double t1481 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 4274aa fmul st(3) */
    const double t1482 = R(t1481 * t1468);
    /* 4274ac faddp st(1) */
    const double t1483 = R(t1480 + t1482);
    /* 4274ae fld dword ptr [eax + 0x18] */
    const double t1484 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 4274b1 fmul st(2) */
    const double t1485 = R(t1484 * t1475);
    /* 4274b3 faddp st(1) */
    const double t1486 = R(t1483 + t1485);
    /* 4274b5 fadd dword ptr [eax + 0x1c] */
    const double t1487 = R(t1486 + (double)ldf(g + (uint32_t)(eax + 0x1cu)));
    /* 4274b8 fstp dword ptr [eax + 0x1c] */
    stf(g + (uint32_t)(eax + 0x1cu), (float)t1487);
    /* 4274bb fld dword ptr [eax + 0x20] */
    const double t1488 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 4274be fmulp st(3) */
    const double t1489 = R(t1471 * t1488);
    /* 4274c0 fld dword ptr [eax + 0x24] */
    const double t1490 = (double)ldf(g + (uint32_t)(eax + 0x24u));
    /* 4274c3 fmulp st(2) */
    const double t1491 = R(t1468 * t1490);
    /* 4274c5 fxch st(2) */
    /* 4274c7 faddp st(1) */
    const double t1492 = R(t1491 + t1489);
    /* 4274c9 fld dword ptr [eax + 0x28] */
    const double t1493 = (double)ldf(g + (uint32_t)(eax + 0x28u));
    /* 4274cc fmulp st(2) */
    const double t1494 = R(t1475 * t1493);
    /* 4274ce faddp st(1) */
    const double t1495 = R(t1494 + t1492);
    /* 4274d0 fadd dword ptr [eax + 0x2c] */
    const double t1496 = R(t1495 + (double)ldf(g + (uint32_t)(eax + 0x2cu)));
    /* 4274d3 fstp dword ptr [eax + 0x2c] */
    stf(g + (uint32_t)(eax + 0x2cu), (float)t1496);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4274d6_0;
    L_4f03ea_0: COVX(0x4f03ea);
    /* 4f03ea mov ecx, dword ptr [esi + 8] */
    ecx = rd32(g + (uint32_t)(esi + 0x8u));
    /* 4f03ed mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 4f03ef test eax, eax */
    const uint32_t t1497 = (eax & eax);
    /* 4f03f1 je 0x4f03fc */
    if (t1497 == 0) {
    fl_z = t1497 == 0; fl_s = ((int32_t)t1497 < 0);
    fl_r = t1497;
    goto L_4f03fc_0;
    }
    fl_z = t1497 == 0; fl_s = ((int32_t)t1497 < 0);
    fl_r = t1497;
    goto L_4f03f3_0;
    L_4f03e1_0: COVX(0x4f03e1);
    /* 4f03e1 push eax */
    const uint32_t t1498 = eax;
    esp -= 4; wr32(g + esp, t1498);
    /* 4f03e2 call 0x427680 */
    esp -= 4; wr32(g + esp, 0x4f03e7u);
    goto L_427680_0;
    L_42464d_0: COVX(0x42464d);
    /* 42464d mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 424653 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 424657 mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 424659 mov eax, dword ptr [eax + 0x6c] */
    eax = rd32(g + (uint32_t)(eax + 0x6cu));
    /* 42465c lea edx, [esp + 8] */
    edx = (uint32_t)(esp + 0x8u);
    /* 424660 push edx */
    const uint32_t t1499 = edx;
    esp -= 4; wr32(g + esp, t1499);
    /* 424661 call eax */
    const uint32_t t1500 = eax;
    CALLI(t1500, 0x424663u, 0, 0);
    /* 424663 add esp, 0x1c */
    const uint32_t t1501 = (uint32_t)(esp + 0x1cu);
    esp = t1501;
    /* 424666 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_424647_0: COVX(0x424647);
    /* 424647 fadd dword ptr [0x904df8] */
    const double t1502 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t1502; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_42464d_0;
    L_426c50_0: COVX(0x426c50);
    /* 426c50 test eax, eax */
    const uint32_t t1503 = (eax & eax);
    /* 426c52 je 0x426cb2 */
    if (t1503 == 0) {
    fl_z = t1503 == 0; fl_s = ((int32_t)t1503 < 0);
    goto L_426cb2_0;
    }
    fl_z = t1503 == 0; fl_s = ((int32_t)t1503 < 0);
    fl_r = t1503;
    goto L_426c54_0;
    L_41fe87_0: COVX(0x41fe87);
    /* 41fe87 lea eax, [esp + 0x48] */
    eax = (uint32_t)(esp + 0x48u);
    /* 41fe8b mov edx, ecx */
    edx = ecx;
    /* 41fe8d call 0x424fb0 */
    esp -= 4; wr32(g + esp, 0x41fe92u);
    goto L_424fb0_0;
    L_42ac0d_0: COVX(0x42ac0d);
    /* 42ac0d fmul qword ptr [0x9057a8] */
    const double t1504 = R(x[0] * ldd(g + (uint32_t)(0x9057a8u)));
    /* 42ac13 pop esi */
    const uint32_t t1505 = rd32(g + esp);
    esp += 4;
    esi = t1505;
    /* 42ac14 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1504);
    /* 42ac18 fmul dword ptr [esp + 4] */
    const double t1506 = R(x[1] * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 42ac1c faddp st(1) */
    const double t1507 = R(x[2] + t1506);
    /* 42ac1e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1507);
    goto L_42ac21_0;
    L_42ac07_0: COVX(0x42ac07);
    /* 42ac07 fadd dword ptr [0x904df8] */
    const double t1508 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t1508; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_42ac0d_0;
    L_42abdf_0: COVX(0x42abdf);
    /* 42abdf fchs  */
    const double t1509 = -x[0];
    { const double n0_ = t1509; x[0] = n0_; }
    goto L_42abe1_0;
    L_42ab88_0: COVX(0x42ab88);
    /* 42ab88 fld dword ptr [ecx*4 + 0x8acf88] */
    const double t1510 = (double)ldf(g + (uint32_t)(4*ecx + 0x8acf88u));
    /* 42ab8f fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1510);
    /* 42ab93 fld dword ptr [ecx*4 + 0x8acf8c] */
    const double t1511 = (double)ldf(g + (uint32_t)(4*ecx + 0x8acf8cu));
    /* 42ab9a jmp 0x42abe1 */
    { const double n0_ = t1511; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_42abe1_0;
    L_42ab57_0: COVX(0x42ab57);
    /* 42ab57 cmp eax, 0x400 */
    const uint32_t t1512 = eax;
    const uint32_t t1513 = 0x400u;
    /* 42ab5c jne 0x42abe5 */
    if (t1512 != t1513) {
    fl_z = (uint32_t)t1512 == (uint32_t)t1513; fl_s = ((int32_t)(uint32_t)(t1512 - t1513) < 0);
    goto L_42abe5_0;
    }
    fl_z = (uint32_t)t1512 == (uint32_t)t1513; fl_s = ((int32_t)(uint32_t)(t1512 - t1513) < 0);
    fl_a = t1512; fl_b = t1513;
    goto L_42ab62_0;
    L_42aafe_0: COVX(0x42aafe);
    /* 42aafe fld dword ptr [ecx*4 + 0x8acf88] */
    const double t1514 = (double)ldf(g + (uint32_t)(4*ecx + 0x8acf88u));
    /* 42ab05 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1514);
    /* 42ab08 fld dword ptr [esp] */
    const double t1515 = (double)ldf(g + (uint32_t)(esp));
    /* 42ab0b add esp, 8 */
    const uint32_t t1516 = (uint32_t)(esp + 0x8u);
    esp = t1516;
    /* 42ab0e ret  */
    { const double n0_ = t1515; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42aad9_0: COVX(0x42aad9);
    /* 42aad9 cmp eax, 0x400 */
    const uint32_t t1517 = eax;
    const uint32_t t1518 = 0x400u;
    /* 42aade jne 0x42ac21 */
    if (t1517 != t1518) {
    fl_z = (uint32_t)t1517 == (uint32_t)t1518; fl_s = ((int32_t)(uint32_t)(t1517 - t1518) < 0);
    goto L_42ac21_0;
    }
    fl_z = (uint32_t)t1517 == (uint32_t)t1518; fl_s = ((int32_t)(uint32_t)(t1517 - t1518) < 0);
    fl_a = t1517; fl_b = t1518;
    goto L_42aae4_0;
    L_42ad67_0: COVX(0x42ad67);
    /* 42ad67 fld dword ptr [esp + 8] */
    const double t1519 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42ad6b fld dword ptr [esp + 4] */
    const double t1520 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 42ad6f fld st(0) */
    /* 42ad71 fsubp st(2) */
    const double t1521 = R(t1519 - t1520);
    /* 42ad73 fxch st(1) */
    /* 42ad75 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1521);
    /* 42ad79 fld dword ptr [esp + 8] */
    const double t1522 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42ad7d mov dword ptr [esp + 8], edx */
    wr32(g + (uint32_t)(esp + 0x8u), edx);
    /* 42ad81 fild dword ptr [esp + 8] */
    const double t1523 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x8u));
    /* 42ad85 test edx, edx */
    const uint32_t t1524 = (edx & edx);
    /* 42ad87 jge 0x42ad8f */
    if (!((int32_t)t1524 < 0)) {
    { const double n0_ = t1523; const double n1_ = t1522; const double n2_ = t1520; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = t1524 == 0; fl_s = ((int32_t)t1524 < 0);
    goto L_42ad8f_0;
    }
    { const double n0_ = t1523; const double n1_ = t1522; const double n2_ = t1520; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = t1524 == 0; fl_s = ((int32_t)t1524 < 0);
    fl_r = t1524;
    goto L_42ad89_0;
    L_42ad51_0: COVX(0x42ad51);
    /* 42ad51 fld dword ptr [ecx*4 + 0x8a9f88] */
    const double t1525 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f88u));
    /* 42ad58 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1525);
    /* 42ad5c fld dword ptr [ecx*4 + 0x8a9f8c] */
    const double t1526 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f8cu));
    { const double n0_ = t1526; x[0] = n0_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ad63_0;
    L_42ad20_0: COVX(0x42ad20);
    /* 42ad20 lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42ad27 mov esi, 0x8aff88 */
    esi = 0x8aff88u;
    /* 42ad2c sub esi, eax */
    const uint32_t t1527 = (uint32_t)(esi - eax);
    const uint32_t t1528 = esi;
    esi = t1527;
    /* 42ad2e fld dword ptr [esi] */
    const double t1529 = (double)ldf(g + (uint32_t)(esi));
    /* 42ad30 lea ecx, [ecx*4 + 4] */
    ecx = (uint32_t)(4*ecx + 0x4u);
    /* 42ad37 fchs  */
    const double t1530 = -t1529;
    /* 42ad39 mov eax, 0x8aff88 */
    eax = 0x8aff88u;
    /* 42ad3e fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1530);
    /* 42ad42 sub eax, ecx */
    const uint32_t t1531 = (uint32_t)(eax - ecx);
    const uint32_t t1532 = eax;
    eax = t1531;
    /* 42ad44 fld dword ptr [eax] */
    const double t1533 = (double)ldf(g + (uint32_t)(eax));
    /* 42ad46 fchs  */
    const double t1534 = -t1533;
    /* 42ad48 jmp 0x42ad63 */
    { const double n0_ = t1534; x[0] = n0_; }
    fl_z = t1531 == 0; fl_s = ((int32_t)t1531 < 0);
    goto L_42ad63_0;
    L_42acd3_0: COVX(0x42acd3);
    /* 42acd3 test eax, eax */
    const uint32_t t1535 = (eax & eax);
    /* 42acd5 je 0x42acfa */
    if (t1535 == 0) {
    fl_z = t1535 == 0; fl_s = ((int32_t)t1535 < 0);
    fl_r = t1535;
    goto L_42acfa_0;
    }
    fl_z = t1535 == 0; fl_s = ((int32_t)t1535 < 0);
    fl_r = t1535;
    goto L_42acd7_0;
    L_42ada3_0: COVX(0x42ada3);
    /* 42ada3 fld dword ptr [esp] */
    const double t1536 = (double)ldf(g + (uint32_t)(esp));
    /* 42ada6 add esp, 8 */
    const uint32_t t1537 = (uint32_t)(esp + 0x8u);
    esp = t1537;
    /* 42ada9 ret  */
    { const double n0_ = t1536; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42acb8_0: COVX(0x42acb8);
    /* 42acb8 fld dword ptr [ecx*4 + 0x8a9f88] */
    const double t1538 = (double)ldf(g + (uint32_t)(4*ecx + 0x8a9f88u));
    /* 42acbf fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1538);
    /* 42acc2 fld dword ptr [esp] */
    const double t1539 = (double)ldf(g + (uint32_t)(esp));
    /* 42acc5 add esp, 8 */
    const uint32_t t1540 = (uint32_t)(esp + 0x8u);
    esp = t1540;
    /* 42acc8 ret  */
    { const double n0_ = t1539; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ac91_0: COVX(0x42ac91);
    /* 42ac91 lea edx, [ecx*4] */
    edx = (uint32_t)(4*ecx);
    /* 42ac98 mov eax, 0x8aff88 */
    eax = 0x8aff88u;
    /* 42ac9d sub eax, edx */
    const uint32_t t1541 = (uint32_t)(eax - edx);
    const uint32_t t1542 = eax;
    eax = t1541;
    /* 42ac9f fld dword ptr [eax] */
    const double t1543 = (double)ldf(g + (uint32_t)(eax));
    /* 42aca1 fchs  */
    const double t1544 = -t1543;
    /* 42aca3 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1544);
    /* 42aca6 fld dword ptr [esp] */
    const double t1545 = (double)ldf(g + (uint32_t)(esp));
    /* 42aca9 add esp, 8 */
    const uint32_t t1546 = (uint32_t)(esp + 0x8u);
    esp = t1546;
    /* 42acac ret  */
    { const double n0_ = t1545; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ac55_0: COVX(0x42ac55);
    /* 42ac55 test eax, eax */
    const uint32_t t1547 = (eax & eax);
    /* 42ac57 je 0x42ac77 */
    if (t1547 == 0) {
    fl_z = t1547 == 0; fl_s = ((int32_t)t1547 < 0);
    fl_r = t1547;
    goto L_42ac77_0;
    }
    fl_z = t1547 == 0; fl_s = ((int32_t)t1547 < 0);
    fl_r = t1547;
    goto L_42ac59_0;
    L_426eb9_0: COVX(0x426eb9);
    /* 426eb9 cmp ecx, edx */
    const uint32_t t1548 = ecx;
    const uint32_t t1549 = edx;
    /* 426ebb jne 0x426f14 */
    if (t1548 != t1549) {
    fl_z = (uint32_t)t1548 == (uint32_t)t1549; fl_s = ((int32_t)(uint32_t)(t1548 - t1549) < 0);
    goto L_426f14_0;
    }
    fl_z = (uint32_t)t1548 == (uint32_t)t1549; fl_s = ((int32_t)(uint32_t)(t1548 - t1549) < 0);
    fl_a = t1548; fl_b = t1549;
    goto L_426ebd_0;
    L_426e62_0: COVX(0x426e62);
    /* 426e62 fld dword ptr [edi] */
    const double t1550 = (double)ldf(g + (uint32_t)(edi));
    /* 426e64 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1550);
    /* 426e68 fld dword ptr [edi + 4] */
    const double t1551 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 426e6b fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1551);
    /* 426e6f fld dword ptr [edi + 8] */
    const double t1552 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 426e72 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1552);
    /* 426e76 fld dword ptr [edi + 0xc] */
    const double t1553 = (double)ldf(g + (uint32_t)(edi + 0xcu));
    /* 426e79 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t1553);
    /* 426e7d fld dword ptr [edi + 0x10] */
    const double t1554 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 426e80 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t1554);
    /* 426e84 fld dword ptr [edi + 0x14] */
    const double t1555 = (double)ldf(g + (uint32_t)(edi + 0x14u));
    /* 426e87 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t1555);
    /* 426e8b fld dword ptr [edi + 0x18] */
    const double t1556 = (double)ldf(g + (uint32_t)(edi + 0x18u));
    /* 426e8e fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t1556);
    /* 426e92 fld dword ptr [edi + 0x1c] */
    const double t1557 = (double)ldf(g + (uint32_t)(edi + 0x1cu));
    /* 426e95 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t1557);
    /* 426e99 fld dword ptr [edi + 0x20] */
    const double t1558 = (double)ldf(g + (uint32_t)(edi + 0x20u));
    /* 426e9c fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t1558);
    /* 426ea0 fld dword ptr [edi + 0x24] */
    const double t1559 = (double)ldf(g + (uint32_t)(edi + 0x24u));
    /* 426ea3 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t1559);
    /* 426ea7 fld dword ptr [edi + 0x28] */
    const double t1560 = (double)ldf(g + (uint32_t)(edi + 0x28u));
    /* 426eaa fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t1560);
    /* 426eae fld dword ptr [edi + 0x2c] */
    const double t1561 = (double)ldf(g + (uint32_t)(edi + 0x2cu));
    /* 426eb1 lea edi, [esp + 4] */
    edi = (uint32_t)(esp + 0x4u);
    /* 426eb5 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t1561);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_426eb9_0;
    L_42b300_0: COVX(0x42b300);
    /* 42b300 push ebp */
    const uint32_t t1562 = ebp;
    esp -= 4; wr32(g + esp, t1562);
    /* 42b301 mov ebp, esp */
    ebp = esp;
    /* 42b303 and esp, 0xfffffff8 */
    const uint32_t t1563 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1563;
    /* 42b306 sub esp, 0x10 */
    const uint32_t t1564 = (uint32_t)(esp - 0x10u);
    const uint32_t t1565 = esp;
    esp = t1564;
    /* 42b309 mov eax, esi */
    eax = esi;
    /* 42b30b call 0x42c390 */
    esp -= 4; wr32(g + esp, 0x42b310u);
    goto L_42c390_0;
    L_77e1a5_0: COVX(0x77e1a5);
    /* 77e1a5 add esp, 0xc */
    const uint32_t t1566 = (uint32_t)(esp + 0xcu);
    esp = t1566;
    /* 77e1a8 pop edi */
    const uint32_t t1567 = rd32(g + esp);
    esp += 4;
    edi = t1567;
    /* 77e1a9 pop esi */
    const uint32_t t1568 = rd32(g + esp);
    esp += 4;
    esi = t1568;
    /* 77e1aa add esp, 0x4c */
    const uint32_t t1569 = (uint32_t)(esp + 0x4cu);
    esp = t1569;
    /* 77e1ad ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41f569_0: COVX(0x41f569);
    /* 41f569 xor edx, edx */
    edx = 0u;
    /* 41f56b cmp edi, 1 */
    const uint32_t t1570 = edi;
    const uint32_t t1571 = 0x1u;
    /* 41f56e jne 0x41f572 */
    if (t1570 != t1571) {
    fl_z = (uint32_t)t1570 == (uint32_t)t1571; fl_s = ((int32_t)(uint32_t)(t1570 - t1571) < 0);
    goto L_41f572_0;
    }
    fl_z = (uint32_t)t1570 == (uint32_t)t1571; fl_s = ((int32_t)(uint32_t)(t1570 - t1571) < 0);
    fl_a = t1570; fl_b = t1571;
    goto L_41f570_0;
    L_426d32_0: COVX(0x426d32);
    /* 426d32 fld dword ptr [esp] */
    const double t1572 = (double)ldf(g + (uint32_t)(esp));
    /* 426d35 fstp dword ptr [edx] */
    stf(g + (uint32_t)(edx), (float)t1572);
    /* 426d37 fld dword ptr [esp + 4] */
    const double t1573 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 426d3b fstp dword ptr [edx + 4] */
    stf(g + (uint32_t)(edx + 0x4u), (float)t1573);
    /* 426d3e fld dword ptr [esp + 8] */
    const double t1574 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 426d42 fstp dword ptr [edx + 8] */
    stf(g + (uint32_t)(edx + 0x8u), (float)t1574);
    /* 426d45 add esp, 0xc */
    const uint32_t t1575 = (uint32_t)(esp + 0xcu);
    esp = t1575;
    /* 426d48 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426d13_0: COVX(0x426d13);
    /* 426d13 fld dword ptr [eax + 0xc] */
    const double t1576 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 426d16 fadd dword ptr [esp] */
    const double t1577 = R(t1576 + (double)ldf(g + (uint32_t)(esp)));
    /* 426d19 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1577);
    /* 426d1c fld dword ptr [eax + 0x1c] */
    const double t1578 = (double)ldf(g + (uint32_t)(eax + 0x1cu));
    /* 426d1f fadd dword ptr [esp + 4] */
    const double t1579 = R(t1578 + (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 426d23 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1579);
    /* 426d27 fld dword ptr [eax + 0x2c] */
    const double t1580 = (double)ldf(g + (uint32_t)(eax + 0x2cu));
    /* 426d2a fadd dword ptr [esp + 8] */
    const double t1581 = R(t1580 + (double)ldf(g + (uint32_t)(esp + 0x8u)));
    /* 426d2e fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1581);
    fl_z = (uint8_t)fl_a == (uint8_t)fl_b; fl_s = ((int8_t)(uint8_t)(fl_a - fl_b) < 0);
    goto L_426d32_0;
    L_42aa60_0: COVX(0x42aa60);
    /* 42aa60 mov edx, dword ptr [eax*4 + 0x174b468] */
    edx = rd32(g + (uint32_t)(4*eax + 0x174b468u));
    /* 42aa67 shl eax, 6 */
    const uint32_t t1582 = (uint32_t)(eax << 6);
    eax = t1582;
    /* 42aa6a mov eax, dword ptr [eax + 0x25f0120] */
    eax = rd32(g + (uint32_t)(eax + 0x25f0120u));
    /* 42aa70 or ecx, 0xffffffff */
    const uint32_t t1583 = (uint32_t)(ecx | 0xffffffffu);
    ecx = t1583;
    /* 42aa73 cmp edx, 1 */
    const uint32_t t1584 = edx;
    const uint32_t t1585 = 0x1u;
    /* 42aa76 jne 0x42aa7f */
    if (t1584 != t1585) {
    fl_z = (uint32_t)t1584 == (uint32_t)t1585; fl_s = ((int32_t)(uint32_t)(t1584 - t1585) < 0);
    fl_a = t1584; fl_b = t1585;
    goto L_42aa7f_0;
    }
    fl_z = (uint32_t)t1584 == (uint32_t)t1585; fl_s = ((int32_t)(uint32_t)(t1584 - t1585) < 0);
    fl_a = t1584; fl_b = t1585;
    goto L_42aa78_0;
    L_4ee47a_0: COVX(0x4ee47a);
    /* 4ee47a mov dword ptr [esi + 0x1dcff4c], 1 */
    wr32(g + (uint32_t)(esi + 0x1dcff4cu), 0x1u);
    goto L_4ee484_0;
    L_4ebb18_0: COVX(0x4ebb18);
    /* 4ebb18 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebaf9_0: COVX(0x4ebaf9);
    /* 4ebaf9 mov edx, eax */
    edx = eax;
    /* 4ebafb imul edx, edx, 0x114 */
    const uint32_t t1586 = (uint32_t)(edx * 0x114u);
    edx = t1586;
    /* 4ebb01 lea ecx, [edx + ecx + 0x1dd0198] */
    ecx = (uint32_t)(edx + ecx + 0x1dd0198u);
    fl_z = t1586 == 0; fl_s = ((int32_t)t1586 < 0);
    fl_r = t1586;
    goto L_4ebb08_0;
    L_4edd15_0: COVX(0x4edd15);
    /* 4edd15 mov eax, ecx */
    eax = ecx;
    /* 4edd17 shl eax, 4 */
    const uint32_t t1587 = (uint32_t)(eax << 4);
    eax = t1587;
    /* 4edd1a sub eax, ecx */
    const uint32_t t1588 = (uint32_t)(eax - ecx);
    const uint32_t t1589 = eax;
    eax = t1588;
    /* 4edd1c add eax, eax */
    const uint32_t t1590 = (uint32_t)(eax + eax);
    eax = t1590;
    /* 4edd1e add eax, eax */
    const uint32_t t1591 = (uint32_t)(eax + eax);
    eax = t1591;
    /* 4edd20 add eax, eax */
    const uint32_t t1592 = (uint32_t)(eax + eax);
    eax = t1592;
    /* 4edd22 test edx, edx */
    const uint32_t t1593 = (edx & edx);
    /* 4edd24 jne 0x4edd60 */
    if (t1593 != 0) {
    fl_z = t1593 == 0; fl_s = ((int32_t)t1593 < 0);
    fl_r = t1593;
    goto L_4edd60_0;
    }
    fl_z = t1593 == 0; fl_s = ((int32_t)t1593 < 0);
    fl_r = t1593;
    goto L_4edd26_0;
    L_4ebbd5_0: COVX(0x4ebbd5);
    /* 4ebbd5 mov eax, dword ptr [esp + 0x18] */
    eax = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4ebbd9 pop edi */
    const uint32_t t1594 = rd32(g + esp);
    esp += 4;
    edi = t1594;
    /* 4ebbda pop esi */
    const uint32_t t1595 = rd32(g + esp);
    esp += 4;
    esi = t1595;
    /* 4ebbdb pop ebp */
    const uint32_t t1596 = rd32(g + esp);
    esp += 4;
    ebp = t1596;
    /* 4ebbdc pop ebx */
    const uint32_t t1597 = rd32(g + esp);
    esp += 4;
    ebx = t1597;
    /* 4ebbdd ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ebbb5_0: COVX(0x4ebbb5);
    /* 4ebbb5 imul ebx, ebx, 0x114 */
    const uint32_t t1598 = (uint32_t)(ebx * 0x114u);
    ebx = t1598;
    /* 4ebbbb mov dword ptr [esi + 0x1dd0194], eax */
    wr32(g + (uint32_t)(esi + 0x1dd0194u), eax);
    /* 4ebbc1 lea esi, [ebx + esi + 0x1dd12d8] */
    esi = (uint32_t)(ebx + esi + 0x1dd12d8u);
    /* 4ebbc8 lea edi, [edi + 0x1dd12d8] */
    edi = (uint32_t)(edi + 0x1dd12d8u);
    /* 4ebbce mov ecx, 0x45 */
    ecx = 0x45u;
    /* 4ebbd3 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    fl_z = t1598 == 0; fl_s = ((int32_t)t1598 < 0);
    goto L_4ebbd5_0;
    L_4274f8_0: COVX(0x4274f8);
    /* 4274f8 push esi */
    const uint32_t t1599 = esi;
    esp -= 4; wr32(g + esp, t1599);
    /* 4274f9 push edi */
    const uint32_t t1600 = edi;
    esp -= 4; wr32(g + esp, t1600);
    /* 4274fa mov ecx, 0xc */
    ecx = 0xcu;
    /* 4274ff mov esi, ebx */
    esi = ebx;
    /* 427501 lea edi, [esp + 0x14] */
    edi = (uint32_t)(esp + 0x14u);
    /* 427505 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 427507 mov ecx, ebp */
    ecx = ebp;
    /* 427509 call 0x42aab0 */
    esp -= 4; wr32(g + esp, 0x42750eu);
    goto L_42aab0_0;
    L_4275de_0: COVX(0x4275de);
    /* 4275de mov ecx, ebp */
    ecx = ebp;
    /* 4275e0 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 4275e4 call 0x42ac30 */
    esp -= 4; wr32(g + esp, 0x4275e9u);
    goto L_42ac30_0;
    L_4efe63_0: COVX(0x4efe63);
    /* 4efe63 mov eax, esi */
    eax = esi;
    /* 4efe65 call 0x4ee910 */
    esp -= 4; wr32(g + esp, 0x4efe6au);
    goto L_4ee910_0;
    L_4efe5a_0: COVX(0x4efe5a);
    /* 4efe5a xor eax, eax */
    eax = 0u;
    /* 4efe5c pop edi */
    const uint32_t t1601 = rd32(g + esp);
    esp += 4;
    edi = t1601;
    /* 4efe5d pop esi */
    const uint32_t t1602 = rd32(g + esp);
    esp += 4;
    esi = t1602;
    /* 4efe5e pop ebx */
    const uint32_t t1603 = rd32(g + esp);
    esp += 4;
    ebx = t1603;
    /* 4efe5f mov esp, ebp */
    esp = ebp;
    /* 4efe61 pop ebp */
    const uint32_t t1604 = rd32(g + esp);
    esp += 4;
    ebp = t1604;
    /* 4efe62 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f03fc_0: COVX(0x4f03fc);
    /* 4f03fc mov edx, dword ptr [esi + 8] */
    edx = rd32(g + (uint32_t)(esi + 0x8u));
    /* 4f03ff mov eax, dword ptr [edx + 4] */
    eax = rd32(g + (uint32_t)(edx + 0x4u));
    /* 4f0402 test eax, eax */
    const uint32_t t1605 = (eax & eax);
    /* 4f0404 je 0x4f040f */
    if (t1605 == 0) {
    fl_z = t1605 == 0; fl_s = ((int32_t)t1605 < 0);
    fl_r = t1605;
    goto L_4f040f_0;
    }
    fl_z = t1605 == 0; fl_s = ((int32_t)t1605 < 0);
    fl_r = t1605;
    goto L_4f0406_0;
    L_4f03f3_0: COVX(0x4f03f3);
    /* 4f03f3 push eax */
    const uint32_t t1606 = eax;
    esp -= 4; wr32(g + esp, t1606);
    /* 4f03f4 call 0x4274e0 */
    esp -= 4; wr32(g + esp, 0x4f03f9u);
    goto L_4274e0_0;
    L_427680_0: COVX(0x427680);
    /* 427680 sub esp, 0x38 */
    const uint32_t t1607 = (uint32_t)(esp - 0x38u);
    const uint32_t t1608 = esp;
    esp = t1607;
    /* 427683 push ebp */
    const uint32_t t1609 = ebp;
    esp -= 4; wr32(g + esp, t1609);
    /* 427684 mov ebp, dword ptr [esp + 0x40] */
    ebp = rd32(g + (uint32_t)(esp + 0x40u));
    /* 427688 test ebx, ebx */
    const uint32_t t1610 = (ebx & ebx);
    /* 42768a je 0x427740 */
    if (t1610 == 0) {
    fl_z = t1610 == 0; fl_s = ((int32_t)t1610 < 0);
    goto L_427740_0;
    }
    fl_z = t1610 == 0; fl_s = ((int32_t)t1610 < 0);
    fl_r = t1610;
    goto L_427690_0;
    L_4f03e7_0: COVX(0x4f03e7);
    /* 4f03e7 add esp, 4 */
    const uint32_t t1611 = (uint32_t)(esp + 0x4u);
    esp = t1611;
    fl_z = t1611 == 0; fl_s = ((int32_t)t1611 < 0);
    fl_r = t1611;
    goto L_4f03ea_0;
    L_426cb2_0: COVX(0x426cb2);
    /* 426cb2 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426c54_0: COVX(0x426c54);
    /* 426c54 fld dword ptr [eax] */
    const double t1612 = (double)ldf(g + (uint32_t)(eax));
    /* 426c56 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t1612);
    /* 426c58 fld dword ptr [eax + 0x10] */
    const double t1613 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 426c5b fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t1613);
    /* 426c5e fld dword ptr [eax + 0x20] */
    const double t1614 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 426c61 fstp dword ptr [ecx + 8] */
    stf(g + (uint32_t)(ecx + 0x8u), (float)t1614);
    /* 426c64 fld dword ptr [eax + 0x30] */
    const double t1615 = (double)ldf(g + (uint32_t)(eax + 0x30u));
    /* 426c67 fstp dword ptr [ecx + 0xc] */
    stf(g + (uint32_t)(ecx + 0xcu), (float)t1615);
    /* 426c6a fld dword ptr [eax + 4] */
    const double t1616 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 426c6d fstp dword ptr [ecx + 0x10] */
    stf(g + (uint32_t)(ecx + 0x10u), (float)t1616);
    /* 426c70 fld dword ptr [eax + 0x14] */
    const double t1617 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 426c73 fstp dword ptr [ecx + 0x14] */
    stf(g + (uint32_t)(ecx + 0x14u), (float)t1617);
    /* 426c76 fld dword ptr [eax + 0x24] */
    const double t1618 = (double)ldf(g + (uint32_t)(eax + 0x24u));
    /* 426c79 fstp dword ptr [ecx + 0x18] */
    stf(g + (uint32_t)(ecx + 0x18u), (float)t1618);
    /* 426c7c fld dword ptr [eax + 0x34] */
    const double t1619 = (double)ldf(g + (uint32_t)(eax + 0x34u));
    /* 426c7f fstp dword ptr [ecx + 0x1c] */
    stf(g + (uint32_t)(ecx + 0x1cu), (float)t1619);
    /* 426c82 fld dword ptr [eax + 8] */
    const double t1620 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 426c85 fstp dword ptr [ecx + 0x20] */
    stf(g + (uint32_t)(ecx + 0x20u), (float)t1620);
    /* 426c88 fld dword ptr [eax + 0x18] */
    const double t1621 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 426c8b fstp dword ptr [ecx + 0x24] */
    stf(g + (uint32_t)(ecx + 0x24u), (float)t1621);
    /* 426c8e fld dword ptr [eax + 0x28] */
    const double t1622 = (double)ldf(g + (uint32_t)(eax + 0x28u));
    /* 426c91 fstp dword ptr [ecx + 0x28] */
    stf(g + (uint32_t)(ecx + 0x28u), (float)t1622);
    /* 426c94 fld dword ptr [eax + 0x38] */
    const double t1623 = (double)ldf(g + (uint32_t)(eax + 0x38u));
    /* 426c97 fstp dword ptr [ecx + 0x2c] */
    stf(g + (uint32_t)(ecx + 0x2cu), (float)t1623);
    /* 426c9a fld dword ptr [eax + 0xc] */
    const double t1624 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 426c9d fstp dword ptr [ecx + 0x30] */
    stf(g + (uint32_t)(ecx + 0x30u), (float)t1624);
    /* 426ca0 fld dword ptr [eax + 0x1c] */
    const double t1625 = (double)ldf(g + (uint32_t)(eax + 0x1cu));
    /* 426ca3 fstp dword ptr [ecx + 0x34] */
    stf(g + (uint32_t)(ecx + 0x34u), (float)t1625);
    /* 426ca6 fld dword ptr [eax + 0x2c] */
    const double t1626 = (double)ldf(g + (uint32_t)(eax + 0x2cu));
    /* 426ca9 fstp dword ptr [ecx + 0x38] */
    stf(g + (uint32_t)(ecx + 0x38u), (float)t1626);
    /* 426cac fld dword ptr [eax + 0x3c] */
    const double t1627 = (double)ldf(g + (uint32_t)(eax + 0x3cu));
    /* 426caf fstp dword ptr [ecx + 0x3c] */
    stf(g + (uint32_t)(ecx + 0x3cu), (float)t1627);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_426cb2_0;
    L_424fb0_0: COVX(0x424fb0);
    /* 424fb0 push esi */
    const uint32_t t1628 = esi;
    esp -= 4; wr32(g + esp, t1628);
    /* 424fb1 add edx, 0x20 */
    const uint32_t t1629 = (uint32_t)(edx + 0x20u);
    edx = t1629;
    /* 424fb4 lea ecx, [eax + 8] */
    ecx = (uint32_t)(eax + 0x8u);
    /* 424fb7 mov esi, 4 */
    esi = 0x4u;
    /* 424fbc lea esp, [esp] */
    esp = (uint32_t)(esp);
    fl_z = t1629 == 0; fl_s = ((int32_t)t1629 < 0);
    goto L_424fc0_0;
    L_41fe92_0: COVX(0x41fe92);
    /* 41fe92 mov eax, dword ptr [0x1a557bc] */
    eax = rd32(g + (uint32_t)(0x1a557bcu));
    /* 41fe97 add eax, 0x368 */
    const uint32_t t1630 = (uint32_t)(eax + 0x368u);
    eax = t1630;
    /* 41fe9c mov edi, eax */
    edi = eax;
    /* 41fe9e mov ecx, 0x10 */
    ecx = 0x10u;
    /* 41fea3 lea esi, [esp + 0x48] */
    esi = (uint32_t)(esp + 0x48u);
    /* 41fea7 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 41fea9 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 41feaf mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 41feb1 push eax */
    const uint32_t t1631 = eax;
    esp -= 4; wr32(g + esp, t1631);
    /* 41feb2 mov eax, dword ptr [edx + 0xf0] */
    eax = rd32(g + (uint32_t)(edx + 0xf0u));
    /* 41feb8 push 8 */
    const uint32_t t1632 = 0x8u;
    esp -= 4; wr32(g + esp, t1632);
    /* 41feba push 0 */
    const uint32_t t1633 = 0x0u;
    esp -= 4; wr32(g + esp, t1633);
    /* 41febc call eax */
    const uint32_t t1634 = eax;
    CALLI(t1634, 0x41febeu, 0, 0);
    /* 41febe pop edi */
    const uint32_t t1635 = rd32(g + esp);
    esp += 4;
    edi = t1635;
    /* 41febf pop esi */
    const uint32_t t1636 = rd32(g + esp);
    esp += 4;
    esi = t1636;
    /* 41fec0 mov esp, ebp */
    esp = ebp;
    /* 41fec2 pop ebp */
    const uint32_t t1637 = rd32(g + esp);
    esp += 4;
    ebp = t1637;
    /* 41fec3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42abe1_0: COVX(0x42abe1);
    /* 42abe1 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[0]);
    goto L_42abe5_0;
    L_42ab62_0: COVX(0x42ab62);
    /* 42ab62 lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42ab69 mov esi, 0x8aef88 */
    esi = 0x8aef88u;
    /* 42ab6e sub esi, eax */
    const uint32_t t1638 = (uint32_t)(esi - eax);
    const uint32_t t1639 = esi;
    esi = t1638;
    /* 42ab70 fld dword ptr [esi] */
    const double t1640 = (double)ldf(g + (uint32_t)(esi));
    /* 42ab72 lea ecx, [ecx*4 + 4] */
    ecx = (uint32_t)(4*ecx + 0x4u);
    /* 42ab79 mov eax, 0x8aef88 */
    eax = 0x8aef88u;
    /* 42ab7e fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1640);
    /* 42ab82 sub eax, ecx */
    const uint32_t t1641 = (uint32_t)(eax - ecx);
    const uint32_t t1642 = eax;
    eax = t1641;
    /* 42ab84 fld dword ptr [eax] */
    const double t1643 = (double)ldf(g + (uint32_t)(eax));
    /* 42ab86 jmp 0x42abe1 */
    { const double n0_ = t1643; x[0] = n0_; }
    fl_z = t1641 == 0; fl_s = ((int32_t)t1641 < 0);
    goto L_42abe1_0;
    L_42aae4_0: COVX(0x42aae4);
    /* 42aae4 lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42aaeb mov ecx, 0x8aef88 */
    ecx = 0x8aef88u;
    /* 42aaf0 sub ecx, eax */
    const uint32_t t1644 = (uint32_t)(ecx - eax);
    const uint32_t t1645 = ecx;
    ecx = t1644;
    /* 42aaf2 fld dword ptr [ecx] */
    const double t1646 = (double)ldf(g + (uint32_t)(ecx));
    /* 42aaf4 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1646);
    /* 42aaf7 fld dword ptr [esp] */
    const double t1647 = (double)ldf(g + (uint32_t)(esp));
    /* 42aafa add esp, 8 */
    const uint32_t t1648 = (uint32_t)(esp + 0x8u);
    esp = t1648;
    /* 42aafd ret  */
    { const double n0_ = t1647; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ad8f_0: COVX(0x42ad8f);
    /* 42ad8f fmul qword ptr [0x9057a8] */
    const double t1649 = R(x[0] * ldd(g + (uint32_t)(0x9057a8u)));
    /* 42ad95 pop esi */
    const uint32_t t1650 = rd32(g + esp);
    esp += 4;
    esi = t1650;
    /* 42ad96 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1649);
    /* 42ad9a fmul dword ptr [esp + 4] */
    const double t1651 = R(x[1] * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 42ad9e faddp st(1) */
    const double t1652 = R(x[2] + t1651);
    /* 42ada0 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1652);
    goto L_42ada3_0;
    L_42ad89_0: COVX(0x42ad89);
    /* 42ad89 fadd dword ptr [0x904df8] */
    const double t1653 = R(x[0] + (double)ldf(g + (uint32_t)(0x904df8u)));
    { const double n0_ = t1653; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_42ad8f_0;
    L_42ad63_0: COVX(0x42ad63);
    /* 42ad63 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)x[0]);
    goto L_42ad67_0;
    L_42acfa_0: COVX(0x42acfa);
    /* 42acfa lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42ad01 mov esi, 0x8adf88 */
    esi = 0x8adf88u;
    /* 42ad06 sub esi, eax */
    const uint32_t t1654 = (uint32_t)(esi - eax);
    const uint32_t t1655 = esi;
    esi = t1654;
    /* 42ad08 fld dword ptr [esi] */
    const double t1656 = (double)ldf(g + (uint32_t)(esi));
    /* 42ad0a lea ecx, [ecx*4 + 4] */
    ecx = (uint32_t)(4*ecx + 0x4u);
    /* 42ad11 mov eax, 0x8adf88 */
    eax = 0x8adf88u;
    /* 42ad16 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1656);
    /* 42ad1a sub eax, ecx */
    const uint32_t t1657 = (uint32_t)(eax - ecx);
    const uint32_t t1658 = eax;
    eax = t1657;
    /* 42ad1c fld dword ptr [eax] */
    const double t1659 = (double)ldf(g + (uint32_t)(eax));
    /* 42ad1e jmp 0x42ad63 */
    { const double n0_ = t1659; x[0] = n0_; }
    fl_z = t1657 == 0; fl_s = ((int32_t)t1657 < 0);
    goto L_42ad63_0;
    L_42acd7_0: COVX(0x42acd7);
    /* 42acd7 cmp eax, 0x400 */
    const uint32_t t1660 = eax;
    const uint32_t t1661 = 0x400u;
    /* 42acdc jne 0x42ad67 */
    if (t1660 != t1661) {
    fl_z = (uint32_t)t1660 == (uint32_t)t1661; fl_s = ((int32_t)(uint32_t)(t1660 - t1661) < 0);
    goto L_42ad67_0;
    }
    fl_z = (uint32_t)t1660 == (uint32_t)t1661; fl_s = ((int32_t)(uint32_t)(t1660 - t1661) < 0);
    fl_a = t1660; fl_b = t1661;
    goto L_42ace2_0;
    L_42ac77_0: COVX(0x42ac77);
    /* 42ac77 lea eax, [ecx*4] */
    eax = (uint32_t)(4*ecx);
    /* 42ac7e mov ecx, 0x8adf88 */
    ecx = 0x8adf88u;
    /* 42ac83 sub ecx, eax */
    const uint32_t t1662 = (uint32_t)(ecx - eax);
    const uint32_t t1663 = ecx;
    ecx = t1662;
    /* 42ac85 fld dword ptr [ecx] */
    const double t1664 = (double)ldf(g + (uint32_t)(ecx));
    /* 42ac87 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1664);
    /* 42ac8a fld dword ptr [esp] */
    const double t1665 = (double)ldf(g + (uint32_t)(esp));
    /* 42ac8d add esp, 8 */
    const uint32_t t1666 = (uint32_t)(esp + 0x8u);
    esp = t1666;
    /* 42ac90 ret  */
    { const double n0_ = t1665; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42ac59_0: COVX(0x42ac59);
    /* 42ac59 cmp eax, 0x400 */
    const uint32_t t1667 = eax;
    const uint32_t t1668 = 0x400u;
    /* 42ac5e jne 0x42ada3 */
    if (t1667 != t1668) {
    fl_z = (uint32_t)t1667 == (uint32_t)t1668; fl_s = ((int32_t)(uint32_t)(t1667 - t1668) < 0);
    goto L_42ada3_0;
    }
    fl_z = (uint32_t)t1667 == (uint32_t)t1668; fl_s = ((int32_t)(uint32_t)(t1667 - t1668) < 0);
    fl_a = t1667; fl_b = t1668;
    goto L_42ac64_0;
    L_426f14_0: COVX(0x426f14);
    /* 426f14 push esi */
    const uint32_t t1669 = esi;
    esp -= 4; wr32(g + esp, t1669);
    /* 426f15 mov esi, edx */
    esi = edx;
    /* 426f17 lea eax, [edi + 8] */
    eax = (uint32_t)(edi + 0x8u);
    /* 426f1a sub esi, edi */
    const uint32_t t1670 = (uint32_t)(esi - edi);
    const uint32_t t1671 = esi;
    esi = t1670;
    /* 426f1c mov edi, 3 */
    edi = 0x3u;
    fl_z = t1670 == 0; fl_s = ((int32_t)t1670 < 0);
    fl_a = t1671; fl_b = edi; fl_r = t1670;
    goto L_426f21_0;
    L_426ebd_0: COVX(0x426ebd);
    /* 426ebd fld dword ptr [ecx] */
    const double t1672 = (double)ldf(g + (uint32_t)(ecx));
    /* 426ebf fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1672);
    /* 426ec3 fld dword ptr [ecx + 4] */
    const double t1673 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 426ec6 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1673);
    /* 426eca fld dword ptr [ecx + 8] */
    const double t1674 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 426ecd fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1674);
    /* 426ed1 fld dword ptr [ecx + 0xc] */
    const double t1675 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 426ed4 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t1675);
    /* 426ed8 fld dword ptr [ecx + 0x10] */
    const double t1676 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 426edb fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t1676);
    /* 426edf fld dword ptr [ecx + 0x14] */
    const double t1677 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 426ee2 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t1677);
    /* 426ee6 fld dword ptr [ecx + 0x18] */
    const double t1678 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 426ee9 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t1678);
    /* 426eed fld dword ptr [ecx + 0x1c] */
    const double t1679 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 426ef0 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t1679);
    /* 426ef4 fld dword ptr [ecx + 0x20] */
    const double t1680 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 426ef7 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t1680);
    /* 426efb fld dword ptr [ecx + 0x24] */
    const double t1681 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 426efe fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t1681);
    /* 426f02 fld dword ptr [ecx + 0x28] */
    const double t1682 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 426f05 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t1682);
    /* 426f09 fld dword ptr [ecx + 0x2c] */
    const double t1683 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 426f0c lea ecx, [esp + 4] */
    ecx = (uint32_t)(esp + 0x4u);
    /* 426f10 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t1683);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_426f14_0;
    L_42c390_0: COVX(0x42c390);
    /* 42c390 push ecx */
    const uint32_t t1684 = ecx;
    esp -= 4; wr32(g + esp, t1684);
    /* 42c391 mov dword ptr [0x25efee8], eax */
    wr32(g + (uint32_t)(0x25efee8u), eax);
    /* 42c396 cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 42c397 sub eax, edx */
    const uint32_t t1685 = (uint32_t)(eax - edx);
    const uint32_t t1686 = eax;
    eax = t1685;
    /* 42c399 sar eax, 1 */
    const uint32_t t1687 = (uint32_t)((int32_t)eax >> 1);
    eax = t1687;
    /* 42c39b mov dword ptr [esp], eax */
    wr32(g + (uint32_t)(esp), eax);
    /* 42c39e fild dword ptr [esp] */
    const double t1688 = (double)(int32_t)rd32(g + (uint32_t)(esp));
    /* 42c3a1 fmul qword ptr [0x9057a0] */
    const double t1689 = R(t1688 * ldd(g + (uint32_t)(0x9057a0u)));
    /* 42c3a7 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1689);
    /* 42c3aa fld dword ptr [esp] */
    const double t1690 = (double)ldf(g + (uint32_t)(esp));
    /* 42c3ad call 0x859a70 */
    { const double n0_ = t1690; x[0] = n0_; }
    CALL(sub_859a70, 0x859a70u, 0x42c3b2u, 1, 1);
    /* 42c3b2 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 42c3b5 fld dword ptr [esp] */
    const double t1691 = (double)ldf(g + (uint32_t)(esp));
    /* 42c3b8 fld dword ptr [0x267032c] */
    const double t1692 = (double)ldf(g + (uint32_t)(0x267032cu));
    /* 42c3be fdiv dword ptr [0x2670328] */
    const double t1693 = R(t1692 / (double)ldf(g + (uint32_t)(0x2670328u)));
    /* 42c3c4 fmulp st(1) */
    const double t1694 = R(t1691 * t1693);
    /* 42c3c6 call 0x86c060 */
    { const double n0_ = t1694; x[0] = n0_; }
    CALL(sub_86c060, 0x86c060u, 0x42c3cbu, 1, 1);
    /* 42c3cb fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 42c3ce fld dword ptr [esp] */
    const double t1695 = (double)ldf(g + (uint32_t)(esp));
    /* 42c3d1 fmul qword ptr [0x904db8] */
    const double t1696 = R(t1695 * ldd(g + (uint32_t)(0x904db8u)));
    /* 42c3d7 call 0x8287c0 */
    { const double n0_ = t1696; x[0] = n0_; }
    CALL(sub_8287c0, 0x8287c0u, 0x42c3dcu, 1, 0);
    /* 42c3dc add eax, eax */
    const uint32_t t1697 = (uint32_t)(eax + eax);
    eax = t1697;
    /* 42c3de mov dword ptr [0x25efee4], eax */
    wr32(g + (uint32_t)(0x25efee4u), eax);
    /* 42c3e3 pop ecx */
    const uint32_t t1698 = rd32(g + esp);
    esp += 4;
    ecx = t1698;
    /* 42c3e4 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42b310_0: COVX(0x42b310);
    /* 42b310 fld dword ptr [ebp + 0x10] */
    const double t1699 = (double)ldf(g + (uint32_t)(ebp + 0x10u));
    /* 42b313 sub esp, 0xc */
    const uint32_t t1700 = (uint32_t)(esp - 0xcu);
    const uint32_t t1701 = esp;
    esp = t1700;
    /* 42b316 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1699);
    /* 42b31a fld dword ptr [ebp + 0xc] */
    const double t1702 = (double)ldf(g + (uint32_t)(ebp + 0xcu));
    /* 42b31d fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1702);
    /* 42b321 fld dword ptr [ebp + 8] */
    const double t1703 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 42b324 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1703);
    /* 42b327 call 0x42b230 */
    esp -= 4; wr32(g + esp, 0x42b32cu);
    goto L_42b230_0;
    L_41f572_0: COVX(0x41f572);
    /* 41f572 mov edi, dword ptr [0x1a557bc] */
    edi = rd32(g + (uint32_t)(0x1a557bcu));
    /* 41f578 mov eax, edx */
    eax = edx;
    /* 41f57a shl eax, 4 */
    const uint32_t t1704 = (uint32_t)(eax << 4);
    eax = t1704;
    /* 41f57d lea eax, [eax + edi + 0x308] */
    eax = (uint32_t)(eax + edi + 0x308u);
    /* 41f584 mov edi, dword ptr [esp + 0x10] */
    edi = rd32(g + (uint32_t)(esp + 0x10u));
    /* 41f588 mov dword ptr [eax], edi */
    wr32(g + (uint32_t)(eax), edi);
    /* 41f58a mov dword ptr [eax + 4], ebx */
    wr32(g + (uint32_t)(eax + 0x4u), ebx);
    /* 41f58d mov dword ptr [eax + 8], ecx */
    wr32(g + (uint32_t)(eax + 0x8u), ecx);
    /* 41f590 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 41f596 push eax */
    const uint32_t t1705 = eax;
    esp -= 4; wr32(g + esp, t1705);
    /* 41f597 add edx, 0x42 */
    const uint32_t t1706 = (uint32_t)(edx + 0x42u);
    edx = t1706;
    /* 41f59a mov dword ptr [eax + 0xc], esi */
    wr32(g + (uint32_t)(eax + 0xcu), esi);
    /* 41f59d mov esi, dword ptr [ecx] */
    esi = rd32(g + (uint32_t)(ecx));
    /* 41f59f push edx */
    const uint32_t t1707 = edx;
    esp -= 4; wr32(g + esp, t1707);
    /* 41f5a0 mov edx, dword ptr [esi + 0xf4] */
    edx = rd32(g + (uint32_t)(esi + 0xf4u));
    /* 41f5a6 push 0 */
    const uint32_t t1708 = 0x0u;
    esp -= 4; wr32(g + esp, t1708);
    /* 41f5a8 call edx */
    const uint32_t t1709 = edx;
    CALLI(t1709, 0x41f5aau, 0, 0);
    /* 41f5aa pop edi */
    const uint32_t t1710 = rd32(g + esp);
    esp += 4;
    edi = t1710;
    /* 41f5ab pop esi */
    const uint32_t t1711 = rd32(g + esp);
    esp += 4;
    esi = t1711;
    /* 41f5ac pop ebx */
    const uint32_t t1712 = rd32(g + esp);
    esp += 4;
    ebx = t1712;
    /* 41f5ad mov esp, ebp */
    esp = ebp;
    /* 41f5af pop ebp */
    const uint32_t t1713 = rd32(g + esp);
    esp += 4;
    ebp = t1713;
    /* 41f5b0 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_41f570_0: COVX(0x41f570);
    /* 41f570 mov edx, edi */
    edx = edi;
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_41f572_0;
    L_42aa7f_0: COVX(0x42aa7f);
    /* 42aa7f cmp edx, 2 */
    const uint32_t t1714 = edx;
    const uint32_t t1715 = 0x2u;
    /* 42aa82 jne 0x42aa8c */
    if (t1714 != t1715) {
    fl_z = (uint32_t)t1714 == (uint32_t)t1715; fl_s = ((int32_t)(uint32_t)(t1714 - t1715) < 0);
    fl_a = t1714; fl_b = t1715;
    goto L_42aa8c_0;
    }
    fl_z = (uint32_t)t1714 == (uint32_t)t1715; fl_s = ((int32_t)(uint32_t)(t1714 - t1715) < 0);
    fl_a = t1714; fl_b = t1715;
    goto L_42aa84_0;
    L_42aa78_0: COVX(0x42aa78);
    /* 42aa78 xor ecx, ecx */
    ecx = 0u;
    /* 42aa7a jmp 0x4240d0 */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4240d0_0;
    L_4ebb08_0: COVX(0x4ebb08);
    /* 4ebb08 cmp dword ptr [ecx], 0 */
    const uint32_t t1716 = rd32(g + (uint32_t)(ecx));
    const uint32_t t1717 = 0x0u;
    /* 4ebb0b jne 0x4ebb18 */
    if (t1716 != t1717) {
    fl_z = (uint32_t)t1716 == (uint32_t)t1717; fl_s = ((int32_t)(uint32_t)(t1716 - t1717) < 0);
    goto L_4ebb18_0;
    }
    fl_z = (uint32_t)t1716 == (uint32_t)t1717; fl_s = ((int32_t)(uint32_t)(t1716 - t1717) < 0);
    fl_a = t1716; fl_b = t1717;
    goto L_4ebb0d_0;
    L_4edd60_0: COVX(0x4edd60);
    /* 4edd60 mov ecx, dword ptr [eax + 0x19f2f88] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f88u));
    /* 4edd66 mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4edd6a mov ecx, dword ptr [eax + 0x19f2f8c] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f8cu));
    /* 4edd70 mov dword ptr [esp + 0xc], ecx */
    wr32(g + (uint32_t)(esp + 0xcu), ecx);
    /* 4edd74 mov ecx, dword ptr [eax + 0x19f2f90] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f90u));
    /* 4edd7a mov dword ptr [esp + 0x10], ecx */
    wr32(g + (uint32_t)(esp + 0x10u), ecx);
    /* 4edd7e mov ecx, dword ptr [eax + 0x19f2f88] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f88u));
    /* 4edd84 mov dword ptr [esp + 0x14], ecx */
    wr32(g + (uint32_t)(esp + 0x14u), ecx);
    /* 4edd88 mov ecx, dword ptr [eax + 0x19f2f8c] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f8cu));
    /* 4edd8e mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4edd92 mov ecx, dword ptr [eax + 0x19f2f90] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f90u));
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4edd98_0;
    L_4edd26_0: COVX(0x4edd26);
    /* 4edd26 mov ecx, dword ptr [eax + 0x19f2f94] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f94u));
    /* 4edd2c mov dword ptr [esp + 8], ecx */
    wr32(g + (uint32_t)(esp + 0x8u), ecx);
    /* 4edd30 mov ecx, dword ptr [eax + 0x19f2f98] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f98u));
    /* 4edd36 mov dword ptr [esp + 0xc], ecx */
    wr32(g + (uint32_t)(esp + 0xcu), ecx);
    /* 4edd3a mov ecx, dword ptr [eax + 0x19f2f9c] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f9cu));
    /* 4edd40 mov dword ptr [esp + 0x10], ecx */
    wr32(g + (uint32_t)(esp + 0x10u), ecx);
    /* 4edd44 mov ecx, dword ptr [eax + 0x19f2f94] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f94u));
    /* 4edd4a mov dword ptr [esp + 0x14], ecx */
    wr32(g + (uint32_t)(esp + 0x14u), ecx);
    /* 4edd4e mov ecx, dword ptr [eax + 0x19f2f98] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f98u));
    /* 4edd54 mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4edd58 mov ecx, dword ptr [eax + 0x19f2f9c] */
    ecx = rd32(g + (uint32_t)(eax + 0x19f2f9cu));
    /* 4edd5e jmp 0x4edd98 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4edd98_0;
    L_42750e_0: COVX(0x42750e);
    /* 42750e mov ecx, ebp */
    ecx = ebp;
    /* 427510 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 427514 call 0x42ac30 */
    esp -= 4; wr32(g + esp, 0x427519u);
    goto L_42ac30_0;
    L_4275e9_0: COVX(0x4275e9);
    /* 4275e9 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 4275ed pop edi */
    const uint32_t t1718 = rd32(g + esp);
    esp += 4;
    edi = t1718;
    /* 4275ee fld dword ptr [esp + 8] */
    const double t1719 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4275f2 pop esi */
    const uint32_t t1720 = rd32(g + esp);
    esp += 4;
    esi = t1720;
    /* 4275f3 fld st(0) */
    /* 4275f5 fchs  */
    const double t1721 = -t1719;
    /* 4275f7 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1721);
    /* 4275fb fld dword ptr [esp + 4] */
    const double t1722 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 4275ff fld st(0) */
    /* 427601 fld dword ptr [esp + 0x14] */
    const double t1723 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 427605 fld st(0) */
    /* 427607 fmulp st(2) */
    const double t1724 = R(t1722 * t1723);
    /* 427609 fld dword ptr [esp + 0xc] */
    const double t1725 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 42760d fld st(0) */
    /* 42760f fld dword ptr [esp + 8] */
    const double t1726 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 427613 fld st(0) */
    /* 427615 fmulp st(2) */
    const double t1727 = R(t1725 * t1726);
    /* 427617 fxch st(4) */
    /* 427619 faddp st(1) */
    const double t1728 = R(t1727 + t1724);
    /* 42761b fstp dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t1728);
    /* 42761d fld st(2) */
    /* 42761f fmulp st(2) */
    const double t1729 = R(t1723 * t1726);
    /* 427621 fmul st(4) */
    const double t1730 = R(t1725 * t1719);
    /* 427623 faddp st(1) */
    const double t1731 = R(t1729 + t1730);
    /* 427625 fstp dword ptr [ebx + 8] */
    stf(g + (uint32_t)(ebx + 0x8u), (float)t1731);
    /* 427628 fld st(1) */
    /* 42762a fld dword ptr [esp + 0x24] */
    const double t1732 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 42762e fld st(0) */
    /* 427630 fmulp st(2) */
    const double t1733 = R(t1722 * t1732);
    /* 427632 fld dword ptr [esp + 0x1c] */
    const double t1734 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 427636 fld st(0) */
    /* 427638 fmul st(4) */
    const double t1735 = R(t1734 * t1726);
    /* 42763a faddp st(3) */
    const double t1736 = R(t1733 + t1735);
    /* 42763c fxch st(2) */
    /* 42763e fstp dword ptr [ebx + 0x10] */
    stf(g + (uint32_t)(ebx + 0x10u), (float)t1736);
    /* 427641 fmul st(2) */
    const double t1737 = R(t1732 * t1726);
    /* 427643 fld st(4) */
    /* 427645 fmulp st(2) */
    const double t1738 = R(t1734 * t1719);
    /* 427647 faddp st(1) */
    const double t1739 = R(t1738 + t1737);
    /* 427649 fstp dword ptr [ebx + 0x18] */
    stf(g + (uint32_t)(ebx + 0x18u), (float)t1739);
    /* 42764c fld dword ptr [esp + 0x34] */
    const double t1740 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 427650 fld st(0) */
    /* 427652 fmulp st(3) */
    const double t1741 = R(t1722 * t1740);
    /* 427654 fld dword ptr [esp + 0x2c] */
    const double t1742 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 427658 fld st(0) */
    /* 42765a fmul st(3) */
    const double t1743 = R(t1742 * t1726);
    /* 42765c faddp st(4) */
    const double t1744 = R(t1741 + t1743);
    /* 42765e fxch st(3) */
    /* 427660 fstp dword ptr [ebx + 0x20] */
    stf(g + (uint32_t)(ebx + 0x20u), (float)t1744);
    /* 427663 fmulp st(1) */
    const double t1745 = R(t1726 * t1740);
    /* 427665 fxch st(1) */
    /* 427667 fmulp st(2) */
    const double t1746 = R(t1719 * t1742);
    /* 427669 faddp st(1) */
    const double t1747 = R(t1746 + t1745);
    /* 42766b fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)t1747);
    goto L_42766e_0;
    L_4ee910_0: COVX(0x4ee910);
    /* 4ee910 push ecx */
    const uint32_t t1748 = ecx;
    esp -= 4; wr32(g + esp, t1748);
    /* 4ee911 fld dword ptr [0x8af004] */
    const double t1749 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4ee917 push 0x1dcfd40 */
    const uint32_t t1750 = 0x1dcfd40u;
    esp -= 4; wr32(g + esp, t1750);
    /* 4ee91c fst dword ptr [0x1dcfd5c] */
    stf(g + (uint32_t)(0x1dcfd5cu), (float)t1749);
    /* 4ee922 fld1  */
    /* 4ee924 fstp dword ptr [0x1dcfd60] */
    stf(g + (uint32_t)(0x1dcfd60u), (float)1.0);
    /* 4ee92a fstp dword ptr [0x1dcfd64] */
    stf(g + (uint32_t)(0x1dcfd64u), (float)t1749);
    /* 4ee930 mov ecx, dword ptr [eax] */
    ecx = rd32(g + (uint32_t)(eax));
    /* 4ee932 fld dword ptr [0x8ae6c0] */
    const double t1751 = (double)ldf(g + (uint32_t)(0x8ae6c0u));
    /* 4ee938 mov dword ptr [0x1dcfd44], ecx */
    wr32(g + (uint32_t)(0x1dcfd44u), ecx);
    /* 4ee93e mov edx, dword ptr [eax + 4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4ee941 mov dword ptr [0x1dcfd48], edx */
    wr32(g + (uint32_t)(0x1dcfd48u), edx);
    /* 4ee947 mov ecx, dword ptr [eax + 8] */
    ecx = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4ee94a fstp dword ptr [0x1dcfd40] */
    stf(g + (uint32_t)(0x1dcfd40u), (float)t1751);
    /* 4ee950 mov dword ptr [0x1dcfd4c], ecx */
    wr32(g + (uint32_t)(0x1dcfd4cu), ecx);
    /* 4ee956 mov edx, dword ptr [eax + 0xc] */
    edx = rd32(g + (uint32_t)(eax + 0xcu));
    /* 4ee959 mov dword ptr [0x1dcfd50], edx */
    wr32(g + (uint32_t)(0x1dcfd50u), edx);
    /* 4ee95f fld dword ptr [0x1dcfd50] */
    const double t1752 = (double)ldf(g + (uint32_t)(0x1dcfd50u));
    /* 4ee965 mov ecx, dword ptr [eax + 0x10] */
    ecx = rd32(g + (uint32_t)(eax + 0x10u));
    /* 4ee968 mov dword ptr [0x1dcfd54], ecx */
    wr32(g + (uint32_t)(0x1dcfd54u), ecx);
    /* 4ee96e mov edx, dword ptr [eax + 0x14] */
    edx = rd32(g + (uint32_t)(eax + 0x14u));
    /* 4ee971 mov dword ptr [0x1dcfd58], edx */
    wr32(g + (uint32_t)(0x1dcfd58u), edx);
    /* 4ee977 fsub dword ptr [eax] */
    const double t1753 = R(t1752 - (double)ldf(g + (uint32_t)(eax)));
    /* 4ee979 fstp dword ptr [0x1dcfd50] */
    stf(g + (uint32_t)(0x1dcfd50u), (float)t1753);
    /* 4ee97f fld dword ptr [0x1dcfd54] */
    const double t1754 = (double)ldf(g + (uint32_t)(0x1dcfd54u));
    /* 4ee985 fsub dword ptr [eax + 4] */
    const double t1755 = R(t1754 - (double)ldf(g + (uint32_t)(eax + 0x4u)));
    /* 4ee988 fstp dword ptr [0x1dcfd54] */
    stf(g + (uint32_t)(0x1dcfd54u), (float)t1755);
    /* 4ee98e fld dword ptr [0x1dcfd58] */
    const double t1756 = (double)ldf(g + (uint32_t)(0x1dcfd58u));
    /* 4ee994 fsub dword ptr [eax + 8] */
    const double t1757 = R(t1756 - (double)ldf(g + (uint32_t)(eax + 0x8u)));
    /* 4ee997 fstp dword ptr [0x1dcfd58] */
    stf(g + (uint32_t)(0x1dcfd58u), (float)t1757);
    /* 4ee99d call 0x48baf0 */
    esp -= 4; wr32(g + esp, 0x4ee9a2u);
    goto L_48baf0_0;
    L_4efe6a_0: COVX(0x4efe6a);
    /* 4efe6a xor eax, eax */
    eax = 0u;
    /* 4efe6c xor ebx, ebx */
    ebx = 0u;
    /* 4efe6e cmp ax, word ptr [0x1de9484] */
    const uint32_t t1758 = (eax & 0xFFFFu);
    const uint32_t t1759 = rd16z(g + (uint32_t)(0x1de9484u));
    /* 4efe75 jge 0x4efee0 */
    if ((int16_t)(uint16_t)t1758 >= (int16_t)(uint16_t)t1759) {
    fl_z = (uint16_t)t1758 == (uint16_t)t1759; fl_s = ((int16_t)(uint16_t)(t1758 - t1759) < 0);
    goto L_4efee0_0;
    }
    fl_z = (uint16_t)t1758 == (uint16_t)t1759; fl_s = ((int16_t)(uint16_t)(t1758 - t1759) < 0);
    fl_a = t1758; fl_b = t1759;
    goto L_4efe77_0;
    L_4f040f_0: COVX(0x4f040f);
    /* 4f040f push ebx */
    const uint32_t t1760 = ebx;
    esp -= 4; wr32(g + esp, t1760);
    /* 4f0410 mov ecx, ebx */
    ecx = ebx;
    /* 4f0412 call 0x427040 */
    esp -= 4; wr32(g + esp, 0x4f0417u);
    goto L_427040_0;
    L_4f0406_0: COVX(0x4f0406);
    /* 4f0406 push eax */
    const uint32_t t1761 = eax;
    esp -= 4; wr32(g + esp, t1761);
    /* 4f0407 call 0x4275b0 */
    esp -= 4; wr32(g + esp, 0x4f040cu);
    goto L_4275b0_0;
    L_4f03f9_0: COVX(0x4f03f9);
    /* 4f03f9 add esp, 4 */
    const uint32_t t1762 = (uint32_t)(esp + 0x4u);
    esp = t1762;
    fl_z = t1762 == 0; fl_s = ((int32_t)t1762 < 0);
    fl_r = t1762;
    goto L_4f03fc_0;
    L_427740_0: COVX(0x427740);
    /* 427740 pop ebp */
    const uint32_t t1763 = rd32(g + esp);
    esp += 4;
    ebp = t1763;
    /* 427741 add esp, 0x38 */
    const uint32_t t1764 = (uint32_t)(esp + 0x38u);
    esp = t1764;
    /* 427744 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_427690_0: COVX(0x427690);
    /* 427690 test ebp, ebp */
    const uint32_t t1765 = (ebp & ebp);
    /* 427692 je 0x427740 */
    if (t1765 == 0) {
    fl_z = t1765 == 0; fl_s = ((int32_t)t1765 < 0);
    goto L_427740_0;
    }
    fl_z = t1765 == 0; fl_s = ((int32_t)t1765 < 0);
    fl_r = t1765;
    goto L_427698_0;
    L_424fc0_0: COVX(0x424fc0);
    /* 424fc0 fld dword ptr [edx - 0x20] */
    const double t1766 = (double)ldf(g + (uint32_t)(edx + 0xffffffe0u));
    /* 424fc3 add ecx, 0x10 */
    const uint32_t t1767 = (uint32_t)(ecx + 0x10u);
    ecx = t1767;
    /* 424fc6 fstp dword ptr [ecx - 0x18] */
    stf(g + (uint32_t)(ecx + 0xffffffe8u), (float)t1766);
    /* 424fc9 add edx, 4 */
    const uint32_t t1768 = (uint32_t)(edx + 0x4u);
    edx = t1768;
    /* 424fcc sub esi, 1 */
    const uint32_t t1769 = (uint32_t)(esi - 0x1u);
    const uint32_t t1770 = esi;
    esi = t1769;
    /* 424fcf fld dword ptr [edx - 0x14] */
    const double t1771 = (double)ldf(g + (uint32_t)(edx + 0xffffffecu));
    /* 424fd2 fstp dword ptr [ecx - 0x14] */
    stf(g + (uint32_t)(ecx + 0xffffffecu), (float)t1771);
    /* 424fd5 fld dword ptr [edx - 4] */
    const double t1772 = (double)ldf(g + (uint32_t)(edx + 0xfffffffcu));
    /* 424fd8 fstp dword ptr [ecx - 0x10] */
    stf(g + (uint32_t)(ecx + 0xfffffff0u), (float)t1772);
    /* 424fdb fld dword ptr [edx + 0xc] */
    const double t1773 = (double)ldf(g + (uint32_t)(edx + 0xcu));
    /* 424fde fstp dword ptr [ecx - 0xc] */
    stf(g + (uint32_t)(ecx + 0xfffffff4u), (float)t1773);
    /* 424fe1 jne 0x424fc0 */
    if (t1769 != 0) {
    fl_z = t1769 == 0; fl_s = ((int32_t)t1769 < 0);
    goto L_424fc0_0;
    }
    fl_z = t1769 == 0; fl_s = ((int32_t)t1769 < 0);
    fl_a = t1770; fl_b = 0x1u; fl_r = t1769;
    goto L_424fe3_0;
    L_42ace2_0: COVX(0x42ace2);
    /* 42ace2 fld dword ptr [ecx*4 + 0x8abf88] */
    const double t1774 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf88u));
    /* 42ace9 fchs  */
    const double t1775 = -t1774;
    /* 42aceb fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1775);
    /* 42acef fld dword ptr [ecx*4 + 0x8abf8c] */
    const double t1776 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf8cu));
    /* 42acf6 fchs  */
    const double t1777 = -t1776;
    /* 42acf8 jmp 0x42ad63 */
    { const double n0_ = t1777; x[0] = n0_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42ad63_0;
    L_42ac64_0: COVX(0x42ac64);
    /* 42ac64 fld dword ptr [ecx*4 + 0x8abf88] */
    const double t1778 = (double)ldf(g + (uint32_t)(4*ecx + 0x8abf88u));
    /* 42ac6b fchs  */
    const double t1779 = -t1778;
    /* 42ac6d fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1779);
    /* 42ac70 fld dword ptr [esp] */
    const double t1780 = (double)ldf(g + (uint32_t)(esp));
    /* 42ac73 add esp, 8 */
    const uint32_t t1781 = (uint32_t)(esp + 0x8u);
    esp = t1781;
    /* 42ac76 ret  */
    { const double n0_ = t1780; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426f21_0: COVX(0x426f21);
    /* 426f21 fld dword ptr [eax - 4] */
    const double t1782 = (double)ldf(g + (uint32_t)(eax + 0xfffffffcu));
    /* 426f24 add eax, 0x10 */
    const uint32_t t1783 = (uint32_t)(eax + 0x10u);
    eax = t1783;
    /* 426f27 fmul dword ptr [ecx + 0x10] */
    const double t1784 = R(t1782 * (double)ldf(g + (uint32_t)(ecx + 0x10u)));
    /* 426f2a add edx, 0x10 */
    const uint32_t t1785 = (uint32_t)(edx + 0x10u);
    edx = t1785;
    /* 426f2d sub edi, 1 */
    const uint32_t t1786 = (uint32_t)(edi - 0x1u);
    const uint32_t t1787 = edi;
    edi = t1786;
    /* 426f30 fld dword ptr [eax - 0x18] */
    const double t1788 = (double)ldf(g + (uint32_t)(eax + 0xffffffe8u));
    /* 426f33 fmul dword ptr [ecx] */
    const double t1789 = R(t1788 * (double)ldf(g + (uint32_t)(ecx)));
    /* 426f35 faddp st(1) */
    const double t1790 = R(t1784 + t1789);
    /* 426f37 fld dword ptr [ecx + 0x20] */
    const double t1791 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 426f3a fmul dword ptr [eax - 0x10] */
    const double t1792 = R(t1791 * (double)ldf(g + (uint32_t)(eax + 0xfffffff0u)));
    /* 426f3d faddp st(1) */
    const double t1793 = R(t1790 + t1792);
    /* 426f3f fstp dword ptr [edx - 0x10] */
    stf(g + (uint32_t)(edx + 0xfffffff0u), (float)t1793);
    /* 426f42 fld dword ptr [eax - 0x14] */
    const double t1794 = (double)ldf(g + (uint32_t)(eax + 0xffffffecu));
    /* 426f45 fmul dword ptr [ecx + 0x14] */
    const double t1795 = R(t1794 * (double)ldf(g + (uint32_t)(ecx + 0x14u)));
    /* 426f48 fld dword ptr [eax - 0x18] */
    const double t1796 = (double)ldf(g + (uint32_t)(eax + 0xffffffe8u));
    /* 426f4b fmul dword ptr [ecx + 4] */
    const double t1797 = R(t1796 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 426f4e faddp st(1) */
    const double t1798 = R(t1795 + t1797);
    /* 426f50 fld dword ptr [eax - 0x10] */
    const double t1799 = (double)ldf(g + (uint32_t)(eax + 0xfffffff0u));
    /* 426f53 fmul dword ptr [ecx + 0x24] */
    const double t1800 = R(t1799 * (double)ldf(g + (uint32_t)(ecx + 0x24u)));
    /* 426f56 faddp st(1) */
    const double t1801 = R(t1798 + t1800);
    /* 426f58 fstp dword ptr [esi + eax - 0x14] */
    stf(g + (uint32_t)(esi + eax + 0xffffffecu), (float)t1801);
    /* 426f5c fld dword ptr [eax - 0x14] */
    const double t1802 = (double)ldf(g + (uint32_t)(eax + 0xffffffecu));
    /* 426f5f fmul dword ptr [ecx + 0x18] */
    const double t1803 = R(t1802 * (double)ldf(g + (uint32_t)(ecx + 0x18u)));
    /* 426f62 fld dword ptr [eax - 0x18] */
    const double t1804 = (double)ldf(g + (uint32_t)(eax + 0xffffffe8u));
    /* 426f65 fmul dword ptr [ecx + 8] */
    const double t1805 = R(t1804 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 426f68 faddp st(1) */
    const double t1806 = R(t1803 + t1805);
    /* 426f6a fld dword ptr [eax - 0x10] */
    const double t1807 = (double)ldf(g + (uint32_t)(eax + 0xfffffff0u));
    /* 426f6d fmul dword ptr [ecx + 0x28] */
    const double t1808 = R(t1807 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 426f70 faddp st(1) */
    const double t1809 = R(t1806 + t1808);
    /* 426f72 fstp dword ptr [esi + eax - 0x10] */
    stf(g + (uint32_t)(esi + eax + 0xfffffff0u), (float)t1809);
    /* 426f76 fld dword ptr [eax - 0x14] */
    const double t1810 = (double)ldf(g + (uint32_t)(eax + 0xffffffecu));
    /* 426f79 fmul dword ptr [ecx + 0x1c] */
    const double t1811 = R(t1810 * (double)ldf(g + (uint32_t)(ecx + 0x1cu)));
    /* 426f7c fld dword ptr [eax - 0x18] */
    const double t1812 = (double)ldf(g + (uint32_t)(eax + 0xffffffe8u));
    /* 426f7f fmul dword ptr [ecx + 0xc] */
    const double t1813 = R(t1812 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 426f82 faddp st(1) */
    const double t1814 = R(t1811 + t1813);
    /* 426f84 fld dword ptr [eax - 0x10] */
    const double t1815 = (double)ldf(g + (uint32_t)(eax + 0xfffffff0u));
    /* 426f87 fmul dword ptr [ecx + 0x2c] */
    const double t1816 = R(t1815 * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 426f8a faddp st(1) */
    const double t1817 = R(t1814 + t1816);
    /* 426f8c fadd dword ptr [eax - 0xc] */
    const double t1818 = R(t1817 + (double)ldf(g + (uint32_t)(eax + 0xfffffff4u)));
    /* 426f8f fstp dword ptr [edx - 4] */
    stf(g + (uint32_t)(edx + 0xfffffffcu), (float)t1818);
    /* 426f92 jne 0x426f21 */
    if (t1786 != 0) {
    fl_z = t1786 == 0; fl_s = ((int32_t)t1786 < 0);
    fl_a = t1787; fl_b = 0x1u; fl_r = t1786;
    goto L_426f21_0;
    }
    fl_z = t1786 == 0; fl_s = ((int32_t)t1786 < 0);
    fl_a = t1787; fl_b = 0x1u; fl_r = t1786;
    goto L_426f94_0;
    L_42b32c_0: COVX(0x42b32c);
    /* 42b32c fld dword ptr [ebp + 8] */
    const double t1819 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 42b32f mov eax, esi */
    eax = esi;
    /* 42b331 fld st(0) */
    /* 42b333 cdq  */
    edx = (uint32_t)((int32_t)eax >> 31);
    /* 42b334 fld dword ptr [0x2670328] */
    const double t1820 = (double)ldf(g + (uint32_t)(0x2670328u));
    /* 42b33a sub eax, edx */
    const uint32_t t1821 = (uint32_t)(eax - edx);
    const uint32_t t1822 = eax;
    eax = t1821;
    /* 42b33c fld st(0) */
    /* 42b33e sar eax, 1 */
    const uint32_t t1823 = (uint32_t)((int32_t)eax >> 1);
    eax = t1823;
    /* 42b340 fdiv dword ptr [0x267032c] */
    const double t1824 = R(t1820 / (double)ldf(g + (uint32_t)(0x267032cu)));
    /* 42b346 mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 42b34a add esp, 0xc */
    const uint32_t t1825 = (uint32_t)(esp + 0xcu);
    esp = t1825;
    /* 42b34d fdivp st(2) */
    const double t1826 = R(t1819 / t1824);
    /* 42b34f fxch st(1) */
    /* 42b351 fstp dword ptr [0x267031c] */
    stf(g + (uint32_t)(0x267031cu), (float)t1826);
    /* 42b357 fld1  */
    /* 42b359 fstp dword ptr [0x2670320] */
    stf(g + (uint32_t)(0x2670320u), (float)1.0);
    /* 42b35f fld1  */
    /* 42b361 fdivrp st(2) */
    const double t1827 = R(1.0 / t1819);
    /* 42b363 fxch st(1) */
    /* 42b365 fstp dword ptr [0x2670324] */
    stf(g + (uint32_t)(0x2670324u), (float)t1827);
    /* 42b36b fdiv dword ptr [0x267031c] */
    const double t1828 = R(t1820 / (double)ldf(g + (uint32_t)(0x267031cu)));
    /* 42b371 fstp qword ptr [esp + 8] */
    std_(g + (uint32_t)(esp + 0x8u), t1828);
    /* 42b375 fild dword ptr [esp + 4] */
    const double t1829 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x4u));
    /* 42b379 fmul qword ptr [0x9057a0] */
    const double t1830 = R(t1829 * ldd(g + (uint32_t)(0x9057a0u)));
    /* 42b37f fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1830);
    /* 42b383 fld dword ptr [esp + 4] */
    const double t1831 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 42b387 call 0x859a70 */
    { const double n0_ = t1831; x[0] = n0_; }
    CALL(sub_859a70, 0x859a70u, 0x42b38cu, 1, 1);
    /* 42b38c fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 42b390 fld dword ptr [esp + 4] */
    const double t1832 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 42b394 fadd st(0), st(0) */
    const double t1833 = R(t1832 + t1832);
    /* 42b396 fdivr qword ptr [esp + 8] */
    const double t1834 = R(ldd(g + (uint32_t)(esp + 0x8u)) / t1833);
    /* 42b39a fstp dword ptr [0x2670318] */
    stf(g + (uint32_t)(0x2670318u), (float)t1834);
    /* 42b3a0 fld dword ptr [0x2670318] */
    const double t1835 = (double)ldf(g + (uint32_t)(0x2670318u));
    /* 42b3a6 fld st(0) */
    /* 42b3a8 fmul dword ptr [0x267031c] */
    const double t1836 = R(t1835 * (double)ldf(g + (uint32_t)(0x267031cu)));
    /* 42b3ae fstp dword ptr [0x2670300] */
    stf(g + (uint32_t)(0x2670300u), (float)t1836);
    /* 42b3b4 fchs  */
    const double t1837 = -t1835;
    /* 42b3b6 fstp dword ptr [0x2670304] */
    stf(g + (uint32_t)(0x2670304u), (float)t1837);
    /* 42b3bc fld dword ptr [0x2670300] */
    const double t1838 = (double)ldf(g + (uint32_t)(0x2670300u));
    /* 42b3c2 fld1  */
    /* 42b3c4 fld st(0) */
    /* 42b3c6 fdivrp st(2) */
    const double t1839 = R(1.0 / t1838);
    /* 42b3c8 fxch st(1) */
    /* 42b3ca fstp dword ptr [0x2670310] */
    stf(g + (uint32_t)(0x2670310u), (float)t1839);
    /* 42b3d0 fdiv dword ptr [0x2670304] */
    const double t1840 = R(1.0 / (double)ldf(g + (uint32_t)(0x2670304u)));
    /* 42b3d6 fstp dword ptr [0x2670314] */
    stf(g + (uint32_t)(0x2670314u), (float)t1840);
    /* 42b3dc fld dword ptr [ebp + 0x10] */
    const double t1841 = (double)ldf(g + (uint32_t)(ebp + 0x10u));
    /* 42b3df fstp dword ptr [0x2670560] */
    stf(g + (uint32_t)(0x2670560u), (float)t1841);
    /* 42b3e5 fld dword ptr [ebp + 0xc] */
    const double t1842 = (double)ldf(g + (uint32_t)(ebp + 0xcu));
    /* 42b3e8 fstp dword ptr [0x2670564] */
    stf(g + (uint32_t)(0x2670564u), (float)t1842);
    /* 42b3ee mov esp, ebp */
    esp = ebp;
    /* 42b3f0 pop ebp */
    const uint32_t t1843 = rd32(g + esp);
    esp += 4;
    ebp = t1843;
    /* 42b3f1 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_42aa8c_0: COVX(0x42aa8c);
    /* 42aa8c cmp edx, 4 */
    const uint32_t t1844 = edx;
    const uint32_t t1845 = 0x4u;
    /* 42aa8f jne 0x42aa99 */
    if (t1844 != t1845) {
    fl_z = (uint32_t)t1844 == (uint32_t)t1845; fl_s = ((int32_t)(uint32_t)(t1844 - t1845) < 0);
    fl_a = t1844; fl_b = t1845;
    goto L_42aa99_0;
    }
    fl_z = (uint32_t)t1844 == (uint32_t)t1845; fl_s = ((int32_t)(uint32_t)(t1844 - t1845) < 0);
    fl_a = t1844; fl_b = t1845;
    goto L_42aa91_0;
    L_42aa84_0: COVX(0x42aa84);
    /* 42aa84 lea ecx, [edx - 1] */
    ecx = (uint32_t)(edx + 0xffffffffu);
    /* 42aa87 jmp 0x4240d0 */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4240d0_0;
    L_4240d0_0: COVX(0x4240d0);
    /* 4240d0 push esi */
    const uint32_t t1846 = esi;
    esp -= 4; wr32(g + esp, t1846);
    /* 4240d1 mov esi, ecx */
    esi = ecx;
    /* 4240d3 mov ecx, dword ptr [0x1a557bc] */
    ecx = rd32(g + (uint32_t)(0x1a557bcu));
    /* 4240d9 push edi */
    const uint32_t t1847 = edi;
    esp -= 4; wr32(g + esp, t1847);
    /* 4240da mov edi, eax */
    edi = eax;
    /* 4240dc mov eax, esi */
    eax = esi;
    /* 4240de shl eax, 4 */
    const uint32_t t1848 = (uint32_t)(eax << 4);
    eax = t1848;
    /* 4240e1 add eax, esi */
    const uint32_t t1849 = (uint32_t)(eax + esi);
    eax = t1849;
    /* 4240e3 lea eax, [ecx + eax*4 + 0x38] */
    eax = (uint32_t)(ecx + 4*eax + 0x38u);
    /* 4240e7 mov ecx, edi */
    ecx = edi;
    /* 4240e9 call 0x424170 */
    esp -= 4; wr32(g + esp, 0x4240eeu);
    goto L_424170_0;
    L_4ebb0d_0: COVX(0x4ebb0d);
    /* 4ebb0d dec eax */
    const uint32_t t1850 = (uint32_t)(eax - 1u);
    eax = t1850;
    /* 4ebb0e sub ecx, 0x114 */
    const uint32_t t1851 = (uint32_t)(ecx - 0x114u);
    const uint32_t t1852 = ecx;
    ecx = t1851;
    /* 4ebb14 test eax, eax */
    const uint32_t t1853 = (eax & eax);
    /* 4ebb16 jne 0x4ebb08 */
    if (t1853 != 0) {
    fl_z = t1853 == 0; fl_s = ((int32_t)t1853 < 0);
    fl_r = t1853;
    goto L_4ebb08_0;
    }
    fl_z = t1853 == 0; fl_s = ((int32_t)t1853 < 0);
    goto L_4ebb18_0;
    L_4edd98_0: COVX(0x4edd98);
    /* 4edd98 mov dword ptr [esp + 0x1c], ecx */
    wr32(g + (uint32_t)(esp + 0x1cu), ecx);
    /* 4edd9c mov esi, 2 */
    esi = 0x2u;
    /* 4edda1 lea ecx, [eax + 0x19f2f8c] */
    ecx = (uint32_t)(eax + 0x19f2f8cu);
    /* 4edda7 jmp 0x4eddb0 */
    goto L_4eddb0_0;
    L_427519_0: COVX(0x427519);
    /* 427519 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 42751d pop edi */
    const uint32_t t1854 = rd32(g + esp);
    esp += 4;
    edi = t1854;
    /* 42751e fld dword ptr [esp + 0x14] */
    const double t1855 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 427522 pop esi */
    const uint32_t t1856 = rd32(g + esp);
    esp += 4;
    esi = t1856;
    /* 427523 fld st(0) */
    /* 427525 fld dword ptr [esp + 4] */
    const double t1857 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 427529 fld st(0) */
    /* 42752b fmulp st(2) */
    const double t1858 = R(t1855 * t1857);
    /* 42752d fld dword ptr [esp + 0x14] */
    const double t1859 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 427531 fld st(0) */
    /* 427533 fld dword ptr [esp + 8] */
    const double t1860 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 427537 fld st(0) */
    /* 427539 fmulp st(2) */
    const double t1861 = R(t1859 * t1860);
    /* 42753b fxch st(4) */
    /* 42753d faddp st(1) */
    const double t1862 = R(t1861 + t1858);
    /* 42753f fstp dword ptr [ebx + 4] */
    stf(g + (uint32_t)(ebx + 0x4u), (float)t1862);
    /* 427542 fld st(2) */
    /* 427544 fchs  */
    const double t1863 = -t1860;
    /* 427546 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1863);
    /* 42754a fld dword ptr [esp + 8] */
    const double t1864 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 42754e fld st(0) */
    /* 427550 fmulp st(5) */
    const double t1865 = R(t1855 * t1864);
    /* 427552 fld st(2) */
    /* 427554 fmulp st(2) */
    const double t1866 = R(t1859 * t1857);
    /* 427556 fxch st(4) */
    /* 427558 faddp st(1) */
    const double t1867 = R(t1866 + t1865);
    /* 42755a fstp dword ptr [ebx + 8] */
    stf(g + (uint32_t)(ebx + 0x8u), (float)t1867);
    /* 42755d fld dword ptr [esp + 0x20] */
    const double t1868 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 427561 fld st(0) */
    /* 427563 fmul st(2) */
    const double t1869 = R(t1868 * t1857);
    /* 427565 fld dword ptr [esp + 0x24] */
    const double t1870 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 427569 fld st(0) */
    /* 42756b fmul st(5) */
    const double t1871 = R(t1870 * t1860);
    /* 42756d faddp st(2) */
    const double t1872 = R(t1869 + t1871);
    /* 42756f fxch st(1) */
    /* 427571 fstp dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)t1872);
    /* 427574 fld st(4) */
    /* 427576 fmulp st(2) */
    const double t1873 = R(t1868 * t1864);
    /* 427578 fmul st(2) */
    const double t1874 = R(t1870 * t1857);
    /* 42757a faddp st(1) */
    const double t1875 = R(t1873 + t1874);
    /* 42757c fstp dword ptr [ebx + 0x18] */
    stf(g + (uint32_t)(ebx + 0x18u), (float)t1875);
    /* 42757f fld dword ptr [esp + 0x30] */
    const double t1876 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 427583 fld st(0) */
    /* 427585 fmul st(2) */
    const double t1877 = R(t1876 * t1857);
    /* 427587 fld dword ptr [esp + 0x34] */
    const double t1878 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 42758b fld st(0) */
    /* 42758d fmulp st(5) */
    const double t1879 = R(t1860 * t1878);
    /* 42758f fxch st(1) */
    /* 427591 faddp st(4) */
    const double t1880 = R(t1879 + t1877);
    /* 427593 fxch st(3) */
    /* 427595 fstp dword ptr [ebx + 0x24] */
    stf(g + (uint32_t)(ebx + 0x24u), (float)t1880);
    /* 427598 fmulp st(3) */
    const double t1881 = R(t1864 * t1876);
    /* 42759a fmulp st(1) */
    const double t1882 = R(t1878 * t1857);
    /* 42759c faddp st(1) */
    const double t1883 = R(t1881 + t1882);
    /* 42759e fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)t1883);
    goto L_4275a1_0;
    L_48baf0_0: COVX(0x48baf0);
    /* 48baf0 sub esp, 0x10 */
    const uint32_t t1884 = (uint32_t)(esp - 0x10u);
    const uint32_t t1885 = esp;
    esp = t1884;
    /* 48baf3 push ebx */
    const uint32_t t1886 = ebx;
    esp -= 4; wr32(g + esp, t1886);
    /* 48baf4 push ebp */
    const uint32_t t1887 = ebp;
    esp -= 4; wr32(g + esp, t1887);
    /* 48baf5 push esi */
    const uint32_t t1888 = esi;
    esp -= 4; wr32(g + esp, t1888);
    /* 48baf6 mov esi, dword ptr [esp + 0x20] */
    esi = rd32(g + (uint32_t)(esp + 0x20u));
    /* 48bafa push edi */
    const uint32_t t1889 = edi;
    esp -= 4; wr32(g + esp, t1889);
    /* 48bafb xor ebp, ebp */
    ebp = 0u;
    /* 48bafd lea eax, [esi + 0x10] */
    eax = (uint32_t)(esi + 0x10u);
    /* 48bb00 xor edi, edi */
    edi = 0u;
    /* 48bb02 mov dword ptr [0x194715c], ebp */
    wr32(g + (uint32_t)(0x194715cu), ebp);
    /* 48bb08 mov ebx, 0x194f030 */
    ebx = 0x194f030u;
    /* 48bb0d call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x48bb12u);
    goto L_77fc30_0;
    L_4ee9a2_0: COVX(0x4ee9a2);
    /* 4ee9a2 add esp, 4 */
    const uint32_t t1890 = (uint32_t)(esp + 0x4u);
    esp = t1890;
    /* 4ee9a5 pop ecx */
    const uint32_t t1891 = rd32(g + esp);
    esp += 4;
    ecx = t1891;
    /* 4ee9a6 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efee0_0: COVX(0x4efee0);
    /* 4efee0 call 0x4efd50 */
    esp -= 4; wr32(g + esp, 0x4efee5u);
    goto L_4efd50_0;
    L_4efe77_0: COVX(0x4efe77);
    /* 4efe77 fld dword ptr [0x8af004] */
    const double t1892 = (double)ldf(g + (uint32_t)(0x8af004u));
    { const double n0_ = t1892; x[0] = n0_; }
    fl_z = (uint16_t)fl_a == (uint16_t)fl_b; fl_s = ((int16_t)(uint16_t)(fl_a - fl_b) < 0);
    goto L_4efe7d_0;
    L_427040_0: COVX(0x427040);
    /* 427040 push ebp */
    const uint32_t t1893 = ebp;
    esp -= 4; wr32(g + esp, t1893);
    /* 427041 mov ebp, esp */
    ebp = esp;
    /* 427043 and esp, 0xfffffff8 */
    const uint32_t t1894 = (uint32_t)(esp & 0xfffffff8u);
    esp = t1894;
    /* 427046 sub esp, 0x84 */
    const uint32_t t1895 = (uint32_t)(esp - 0x84u);
    const uint32_t t1896 = esp;
    esp = t1895;
    /* 42704c push ebx */
    const uint32_t t1897 = ebx;
    esp -= 4; wr32(g + esp, t1897);
    /* 42704d push esi */
    const uint32_t t1898 = esi;
    esp -= 4; wr32(g + esp, t1898);
    /* 42704e push edi */
    const uint32_t t1899 = edi;
    esp -= 4; wr32(g + esp, t1899);
    /* 42704f lea eax, [esp + 0x10] */
    eax = (uint32_t)(esp + 0x10u);
    /* 427053 call 0x426bf0 */
    esp -= 4; wr32(g + esp, 0x427058u);
    goto L_426bf0_0;
    L_4f0417_0: COVX(0x4f0417);
    /* 4f0417 mov ecx, dword ptr [esi + 0xc] */
    ecx = rd32(g + (uint32_t)(esi + 0xcu));
    /* 4f041a add esp, 4 */
    const uint32_t t1900 = (uint32_t)(esp + 0x4u);
    esp = t1900;
    /* 4f041d push 0 */
    const uint32_t t1901 = 0x0u;
    esp -= 4; wr32(g + esp, t1901);
    /* 4f041f lea edx, [esp + 0x14] */
    edx = (uint32_t)(esp + 0x14u);
    /* 4f0423 mov eax, ebx */
    eax = ebx;
    /* 4f0425 call 0x426cc0 */
    esp -= 4; wr32(g + esp, 0x4f042au);
    goto L_426cc0_0;
    L_4f040c_0: COVX(0x4f040c);
    /* 4f040c add esp, 4 */
    const uint32_t t1902 = (uint32_t)(esp + 0x4u);
    esp = t1902;
    fl_z = t1902 == 0; fl_s = ((int32_t)t1902 < 0);
    fl_r = t1902;
    goto L_4f040f_0;
    L_427698_0: COVX(0x427698);
    /* 427698 push esi */
    const uint32_t t1903 = esi;
    esp -= 4; wr32(g + esp, t1903);
    /* 427699 push edi */
    const uint32_t t1904 = edi;
    esp -= 4; wr32(g + esp, t1904);
    /* 42769a mov ecx, 0xc */
    ecx = 0xcu;
    /* 42769f mov esi, ebx */
    esi = ebx;
    /* 4276a1 lea edi, [esp + 0x14] */
    edi = (uint32_t)(esp + 0x14u);
    /* 4276a5 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 4276a7 mov ecx, ebp */
    ecx = ebp;
    /* 4276a9 call 0x42aab0 */
    esp -= 4; wr32(g + esp, 0x4276aeu);
    goto L_42aab0_0;
    L_424fe3_0: COVX(0x424fe3);
    /* 424fe3 pop esi */
    const uint32_t t1905 = rd32(g + esp);
    esp += 4;
    esi = t1905;
    /* 424fe4 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426f94_0: COVX(0x426f94);
    /* 426f94 pop esi */
    const uint32_t t1906 = rd32(g + esp);
    esp += 4;
    esi = t1906;
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_426f95_0;
    L_42aa99_0: COVX(0x42aa99);
    /* 42aa99 cmp edx, 8 */
    const uint32_t t1907 = edx;
    const uint32_t t1908 = 0x8u;
    /* 42aa9c jne 0x42aaa1 */
    if (t1907 != t1908) {
    fl_z = (uint32_t)t1907 == (uint32_t)t1908; fl_s = ((int32_t)(uint32_t)(t1907 - t1908) < 0);
    goto L_42aaa1_0;
    }
    fl_z = (uint32_t)t1907 == (uint32_t)t1908; fl_s = ((int32_t)(uint32_t)(t1907 - t1908) < 0);
    fl_a = t1907; fl_b = t1908;
    goto L_42aa9e_0;
    L_42aa91_0: COVX(0x42aa91);
    /* 42aa91 lea ecx, [edx - 2] */
    ecx = (uint32_t)(edx + 0xfffffffeu);
    /* 42aa94 jmp 0x4240d0 */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4240d0_0;
    L_424170_0: COVX(0x424170);
    /* 424170 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 424172 mov dword ptr [eax], edx */
    wr32(g + (uint32_t)(eax), edx);
    /* 424174 mov edx, dword ptr [ecx + 4] */
    edx = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 424177 mov dword ptr [eax + 4], edx */
    wr32(g + (uint32_t)(eax + 0x4u), edx);
    /* 42417a mov edx, dword ptr [ecx + 8] */
    edx = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 42417d mov dword ptr [eax + 8], edx */
    wr32(g + (uint32_t)(eax + 0x8u), edx);
    /* 424180 mov edx, dword ptr [ecx + 0xc] */
    edx = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 424183 mov dword ptr [eax + 0xc], edx */
    wr32(g + (uint32_t)(eax + 0xcu), edx);
    /* 424186 mov edx, dword ptr [ecx + 0x10] */
    edx = rd32(g + (uint32_t)(ecx + 0x10u));
    /* 424189 mov dword ptr [eax + 0x10], edx */
    wr32(g + (uint32_t)(eax + 0x10u), edx);
    /* 42418c mov edx, dword ptr [ecx + 0x14] */
    edx = rd32(g + (uint32_t)(ecx + 0x14u));
    /* 42418f mov dword ptr [eax + 0x14], edx */
    wr32(g + (uint32_t)(eax + 0x14u), edx);
    /* 424192 mov edx, dword ptr [ecx + 0x18] */
    edx = rd32(g + (uint32_t)(ecx + 0x18u));
    /* 424195 mov dword ptr [eax + 0x18], edx */
    wr32(g + (uint32_t)(eax + 0x18u), edx);
    /* 424198 mov edx, dword ptr [ecx + 0x1c] */
    edx = rd32(g + (uint32_t)(ecx + 0x1cu));
    /* 42419b mov dword ptr [eax + 0x1c], edx */
    wr32(g + (uint32_t)(eax + 0x1cu), edx);
    /* 42419e mov edx, dword ptr [ecx + 0x20] */
    edx = rd32(g + (uint32_t)(ecx + 0x20u));
    /* 4241a1 mov dword ptr [eax + 0x20], edx */
    wr32(g + (uint32_t)(eax + 0x20u), edx);
    /* 4241a4 mov edx, dword ptr [ecx + 0x24] */
    edx = rd32(g + (uint32_t)(ecx + 0x24u));
    /* 4241a7 mov dword ptr [eax + 0x24], edx */
    wr32(g + (uint32_t)(eax + 0x24u), edx);
    /* 4241aa fld dword ptr [ecx + 0x28] */
    const double t1909 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4241ad fstp dword ptr [eax + 0x28] */
    stf(g + (uint32_t)(eax + 0x28u), (float)t1909);
    /* 4241b0 fld dword ptr [ecx + 0x2c] */
    const double t1910 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 4241b3 fstp dword ptr [eax + 0x2c] */
    stf(g + (uint32_t)(eax + 0x2cu), (float)t1910);
    /* 4241b6 fld dword ptr [ecx + 0x30] */
    const double t1911 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 4241b9 fstp dword ptr [eax + 0x30] */
    stf(g + (uint32_t)(eax + 0x30u), (float)t1911);
    /* 4241bc fld dword ptr [ecx + 0x34] */
    const double t1912 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4241bf fstp dword ptr [eax + 0x34] */
    stf(g + (uint32_t)(eax + 0x34u), (float)t1912);
    /* 4241c2 fld dword ptr [ecx + 0x38] */
    const double t1913 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 4241c5 fstp dword ptr [eax + 0x38] */
    stf(g + (uint32_t)(eax + 0x38u), (float)t1913);
    /* 4241c8 fld dword ptr [ecx + 0x3c] */
    const double t1914 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 4241cb fstp dword ptr [eax + 0x3c] */
    stf(g + (uint32_t)(eax + 0x3cu), (float)t1914);
    /* 4241ce fld dword ptr [ecx + 0x40] */
    const double t1915 = (double)ldf(g + (uint32_t)(ecx + 0x40u));
    /* 4241d1 fstp dword ptr [eax + 0x40] */
    stf(g + (uint32_t)(eax + 0x40u), (float)t1915);
    /* 4241d4 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4240ee_0: COVX(0x4240ee);
    /* 4240ee mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 4240f4 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 4240f6 mov edx, dword ptr [edx + 0xf4] */
    edx = rd32(g + (uint32_t)(edx + 0xf4u));
    /* 4240fc push edi */
    const uint32_t t1916 = edi;
    esp -= 4; wr32(g + esp, t1916);
    /* 4240fd lea eax, [esi + 0x14] */
    eax = (uint32_t)(esi + 0x14u);
    /* 424100 push eax */
    const uint32_t t1917 = eax;
    esp -= 4; wr32(g + esp, t1917);
    /* 424101 push 0 */
    const uint32_t t1918 = 0x0u;
    esp -= 4; wr32(g + esp, t1918);
    /* 424103 call edx */
    const uint32_t t1919 = edx;
    CALLI(t1919, 0x424105u, 0, 0);
    /* 424105 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 42410b mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 42410d mov eax, dword ptr [eax + 0xf4] */
    eax = rd32(g + (uint32_t)(eax + 0xf4u));
    /* 424113 lea edx, [edi + 0xc] */
    edx = (uint32_t)(edi + 0xcu);
    /* 424116 push edx */
    const uint32_t t1920 = edx;
    esp -= 4; wr32(g + esp, t1920);
    /* 424117 lea edx, [esi + 0x18] */
    edx = (uint32_t)(esi + 0x18u);
    /* 42411a push edx */
    const uint32_t t1921 = edx;
    esp -= 4; wr32(g + esp, t1921);
    /* 42411b push 0 */
    const uint32_t t1922 = 0x0u;
    esp -= 4; wr32(g + esp, t1922);
    /* 42411d call eax */
    const uint32_t t1923 = eax;
    CALLI(t1923, 0x42411fu, 0, 0);
    /* 42411f mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 424125 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 424127 mov edx, dword ptr [edx + 0xf4] */
    edx = rd32(g + (uint32_t)(edx + 0xf4u));
    /* 42412d lea eax, [edi + 0x18] */
    eax = (uint32_t)(edi + 0x18u);
    /* 424130 push eax */
    const uint32_t t1924 = eax;
    esp -= 4; wr32(g + esp, t1924);
    /* 424131 lea eax, [esi + 0x1c] */
    eax = (uint32_t)(esi + 0x1cu);
    /* 424134 push eax */
    const uint32_t t1925 = eax;
    esp -= 4; wr32(g + esp, t1925);
    /* 424135 push 0 */
    const uint32_t t1926 = 0x0u;
    esp -= 4; wr32(g + esp, t1926);
    /* 424137 call edx */
    const uint32_t t1927 = edx;
    CALLI(t1927, 0x424139u, 0, 0);
    /* 424139 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 42413f mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 424141 mov eax, dword ptr [eax + 0xf4] */
    eax = rd32(g + (uint32_t)(eax + 0xf4u));
    /* 424147 lea edx, [edi + 0x28] */
    edx = (uint32_t)(edi + 0x28u);
    /* 42414a push edx */
    const uint32_t t1928 = edx;
    esp -= 4; wr32(g + esp, t1928);
    /* 42414b lea edx, [esi + 0x20] */
    edx = (uint32_t)(esi + 0x20u);
    /* 42414e push edx */
    const uint32_t t1929 = edx;
    esp -= 4; wr32(g + esp, t1929);
    /* 42414f push 0 */
    const uint32_t t1930 = 0x0u;
    esp -= 4; wr32(g + esp, t1930);
    /* 424151 call eax */
    const uint32_t t1931 = eax;
    CALLI(t1931, 0x424153u, 0, 0);
    /* 424153 mov ecx, dword ptr [0x1a557c0] */
    ecx = rd32(g + (uint32_t)(0x1a557c0u));
    /* 424159 mov edx, dword ptr [ecx] */
    edx = rd32(g + (uint32_t)(ecx));
    /* 42415b mov eax, dword ptr [edx + 0xf4] */
    eax = rd32(g + (uint32_t)(edx + 0xf4u));
    /* 424161 add edi, 0x38 */
    const uint32_t t1932 = (uint32_t)(edi + 0x38u);
    edi = t1932;
    /* 424164 push edi */
    const uint32_t t1933 = edi;
    esp -= 4; wr32(g + esp, t1933);
    /* 424165 add esi, 0x24 */
    const uint32_t t1934 = (uint32_t)(esi + 0x24u);
    esi = t1934;
    /* 424168 push esi */
    const uint32_t t1935 = esi;
    esp -= 4; wr32(g + esp, t1935);
    /* 424169 push 0 */
    const uint32_t t1936 = 0x0u;
    esp -= 4; wr32(g + esp, t1936);
    /* 42416b call eax */
    const uint32_t t1937 = eax;
    CALLI(t1937, 0x42416du, 0, 0);
    /* 42416d pop edi */
    const uint32_t t1938 = rd32(g + esp);
    esp += 4;
    edi = t1938;
    /* 42416e pop esi */
    const uint32_t t1939 = rd32(g + esp);
    esp += 4;
    esi = t1939;
    /* 42416f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eddb0_0: COVX(0x4eddb0);
    /* 4eddb0 lea eax, [esi - 2] */
    eax = (uint32_t)(esi + 0xfffffffeu);
    /* 4eddb3 cmp edx, eax */
    const uint32_t t1940 = edx;
    const uint32_t t1941 = eax;
    /* 4eddb5 je 0x4ede41 */
    if (t1940 == t1941) {
    fl_z = (uint32_t)t1940 == (uint32_t)t1941; fl_s = ((int32_t)(uint32_t)(t1940 - t1941) < 0);
    goto L_4ede41_0;
    }
    fl_z = (uint32_t)t1940 == (uint32_t)t1941; fl_s = ((int32_t)(uint32_t)(t1940 - t1941) < 0);
    fl_a = t1940; fl_b = t1941;
    goto L_4eddbb_0;
    L_48bb12_0: COVX(0x48bb12);
    /* 48bb12 fadd dword ptr [esi] */
    const double t1942 = R(x[0] + (double)ldf(g + (uint32_t)(esi)));
    /* 48bb14 sub esp, 0x10 */
    const uint32_t t1943 = (uint32_t)(esp - 0x10u);
    const uint32_t t1944 = esp;
    esp = t1943;
    /* 48bb17 lea eax, [esi + 4] */
    eax = (uint32_t)(esi + 0x4u);
    /* 48bb1a fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t1942);
    /* 48bb1e fld dword ptr [esp + 0x24] */
    const double t1945 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 48bb22 fmul st(0), st(0) */
    const double t1946 = R(t1945 * t1945);
    /* 48bb24 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t1946);
    /* 48bb28 fld dword ptr [esi] */
    const double t1947 = (double)ldf(g + (uint32_t)(esi));
    /* 48bb2a fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t1947);
    /* 48bb2e fld dword ptr [esi + 0xc] */
    const double t1948 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 48bb31 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t1948);
    /* 48bb35 fld dword ptr [esi + 8] */
    const double t1949 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 48bb38 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t1949);
    /* 48bb3c fld dword ptr [eax] */
    const double t1950 = (double)ldf(g + (uint32_t)(eax));
    /* 48bb3e fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t1950);
    /* 48bb41 call 0x47cd60 */
    esp -= 4; wr32(g + esp, 0x48bb46u);
    goto L_47cd60_0;
    L_4efd50_0: COVX(0x4efd50);
    /* 4efd50 sub esp, 0x1c */
    const uint32_t t1951 = (uint32_t)(esp - 0x1cu);
    const uint32_t t1952 = esp;
    esp = t1951;
    /* 4efd53 mov eax, dword ptr [esi] */
    eax = rd32(g + (uint32_t)(esi));
    /* 4efd55 mov ecx, dword ptr [esi + 4] */
    ecx = rd32(g + (uint32_t)(esi + 0x4u));
    /* 4efd58 mov edx, dword ptr [esi + 8] */
    edx = rd32(g + (uint32_t)(esi + 0x8u));
    /* 4efd5b push ebx */
    const uint32_t t1953 = ebx;
    esp -= 4; wr32(g + esp, t1953);
    /* 4efd5c mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 4efd60 mov eax, dword ptr [esi + 0xc] */
    eax = rd32(g + (uint32_t)(esi + 0xcu));
    /* 4efd63 mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4efd67 mov ecx, dword ptr [esi + 0x10] */
    ecx = rd32(g + (uint32_t)(esi + 0x10u));
    /* 4efd6a mov dword ptr [esp + 0x1c], edx */
    wr32(g + (uint32_t)(esp + 0x1cu), edx);
    /* 4efd6e mov edx, dword ptr [esi + 0x14] */
    edx = rd32(g + (uint32_t)(esi + 0x14u));
    /* 4efd71 push edi */
    const uint32_t t1954 = edi;
    esp -= 4; wr32(g + esp, t1954);
    /* 4efd72 xor ebx, ebx */
    ebx = 0u;
    /* 4efd74 mov dword ptr [esp + 0xc], eax */
    wr32(g + (uint32_t)(esp + 0xcu), eax);
    /* 4efd78 mov dword ptr [esp + 0x10], ecx */
    wr32(g + (uint32_t)(esp + 0x10u), ecx);
    /* 4efd7c mov dword ptr [esp + 0x14], edx */
    wr32(g + (uint32_t)(esp + 0x14u), edx);
    /* 4efd80 xor edi, edi */
    edi = 0u;
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4efd82_0;
    L_4efee5_0: COVX(0x4efee5);
    /* 4efee5 pop edi */
    const uint32_t t1955 = rd32(g + esp);
    esp += 4;
    edi = t1955;
    /* 4efee6 pop esi */
    const uint32_t t1956 = rd32(g + esp);
    esp += 4;
    esi = t1956;
    /* 4efee7 pop ebx */
    const uint32_t t1957 = rd32(g + esp);
    esp += 4;
    ebx = t1957;
    /* 4efee8 mov esp, ebp */
    esp = ebp;
    /* 4efeea pop ebp */
    const uint32_t t1958 = rd32(g + esp);
    esp += 4;
    ebp = t1958;
    /* 4efeeb ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efe7d_0: COVX(0x4efe7d);
    /* 4efe7d mov ecx, dword ptr [esi + 0x18] */
    ecx = rd32(g + (uint32_t)(esi + 0x18u));
    /* 4efe80 mov eax, dword ptr [0x1a5a2dc] */
    eax = rd32(g + (uint32_t)(0x1a5a2dcu));
    /* 4efe85 test dword ptr [edi + eax], ecx */
    const uint32_t t1959 = (rd32(g + (uint32_t)(edi + eax)) & ecx);
    /* 4efe88 jne 0x4efecf */
    if (t1959 != 0) {
    fl_z = t1959 == 0; fl_s = ((int32_t)t1959 < 0);
    goto L_4efecf_0;
    }
    fl_z = t1959 == 0; fl_s = ((int32_t)t1959 < 0);
    fl_r = t1959;
    goto L_4efe8a_0;
    L_426bf0_0: COVX(0x426bf0);
    /* 426bf0 test ecx, ecx */
    const uint32_t t1960 = (ecx & ecx);
    /* 426bf2 je 0x426c4e */
    if (t1960 == 0) {
    fl_z = t1960 == 0; fl_s = ((int32_t)t1960 < 0);
    goto L_426c4e_0;
    }
    fl_z = t1960 == 0; fl_s = ((int32_t)t1960 < 0);
    fl_r = t1960;
    goto L_426bf4_0;
    L_427058_0: COVX(0x427058);
    /* 427058 lea ebx, [esp + 0x50] */
    ebx = (uint32_t)(esp + 0x50u);
    /* 42705c mov ecx, eax */
    ecx = eax;
    /* 42705e call 0x424ff0 */
    esp -= 4; wr32(g + esp, 0x427063u);
    goto L_424ff0_0;
    L_4f042a_0: COVX(0x4f042a);
    /* 4f042a lea eax, [ebx - 0x30] */
    eax = (uint32_t)(ebx + 0xffffffd0u);
    /* 4f042d add esp, 4 */
    const uint32_t t1961 = (uint32_t)(esp + 0x4u);
    esp = t1961;
    /* 4f0430 cmp eax, dword ptr [0x267053c] */
    const uint32_t t1962 = eax;
    const uint32_t t1963 = rd32(g + (uint32_t)(0x267053cu));
    /* 4f0436 jb 0x4f043d */
    if (t1962 < t1963) {
    fl_z = (uint32_t)t1962 == (uint32_t)t1963; fl_s = ((int32_t)(uint32_t)(t1962 - t1963) < 0);
    goto L_4f043d_0;
    }
    fl_z = (uint32_t)t1962 == (uint32_t)t1963; fl_s = ((int32_t)(uint32_t)(t1962 - t1963) < 0);
    fl_a = t1962; fl_b = t1963;
    goto L_4f0438_0;
    L_4276ae_0: COVX(0x4276ae);
    /* 4276ae mov ecx, ebp */
    ecx = ebp;
    /* 4276b0 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 4276b4 call 0x42ac30 */
    esp -= 4; wr32(g + esp, 0x4276b9u);
    goto L_42ac30_0;
    L_42aaa1_0: COVX(0x42aaa1);
    /* 42aaa1 jmp 0x4240d0 */
    goto L_4240d0_0;
    L_42aa9e_0: COVX(0x42aa9e);
    /* 42aa9e lea ecx, [edx - 5] */
    ecx = (uint32_t)(edx + 0xfffffffbu);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_42aaa1_0;
    L_4ede41_0: COVX(0x4ede41);
    /* 4ede41 lea eax, [esi - 1] */
    eax = (uint32_t)(esi + 0xffffffffu);
    /* 4ede44 cmp edx, eax */
    const uint32_t t1964 = edx;
    const uint32_t t1965 = eax;
    /* 4ede46 je 0x4eded6 */
    if (t1964 == t1965) {
    fl_z = (uint32_t)t1964 == (uint32_t)t1965; fl_s = ((int32_t)(uint32_t)(t1964 - t1965) < 0);
    goto L_4eded6_0;
    }
    fl_z = (uint32_t)t1964 == (uint32_t)t1965; fl_s = ((int32_t)(uint32_t)(t1964 - t1965) < 0);
    fl_a = t1964; fl_b = t1965;
    goto L_4ede4c_0;
    L_4eddbb_0: COVX(0x4eddbb);
    /* 4eddbb fld dword ptr [esp + 8] */
    const double t1966 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eddbf fld dword ptr [ecx - 4] */
    const double t1967 = (double)ldf(g + (uint32_t)(ecx + 0xfffffffcu));
    /* 4eddc2 fcompp  */
    fccv = cmpcc(t1967, t1966);
    /* 4eddc4 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eddc6 test ah, 0x41 */
    /* 4eddc9 jne 0x4eddd2 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eddd2_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eddcb_0;
    L_47cd60_0: COVX(0x47cd60);
    /* 47cd60 sub esp, 0x1c */
    const uint32_t t1968 = (uint32_t)(esp - 0x1cu);
    const uint32_t t1969 = esp;
    esp = t1968;
    /* 47cd63 push ebx */
    const uint32_t t1970 = ebx;
    esp -= 4; wr32(g + esp, t1970);
    /* 47cd64 mov ebx, dword ptr [0x1a557fc] */
    ebx = rd32(g + (uint32_t)(0x1a557fcu));
    /* 47cd6a xor eax, eax */
    eax = 0u;
    /* 47cd6c push ebp */
    const uint32_t t1971 = ebp;
    esp -= 4; wr32(g + esp, t1971);
    /* 47cd6d mov ebp, dword ptr [0x1a5a2dc] */
    ebp = rd32(g + (uint32_t)(0x1a5a2dcu));
    /* 47cd73 mov word ptr [0x1de9484], ax */
    wr16(g + (uint32_t)(0x1de9484u), (eax & 0xFFFFu));
    /* 47cd79 lea eax, [ebx + 0x30] */
    eax = (uint32_t)(ebx + 0x30u);
    /* 47cd7c push esi */
    const uint32_t t1972 = esi;
    esp -= 4; wr32(g + esp, t1972);
    /* 47cd7d push edi */
    const uint32_t t1973 = edi;
    esp -= 4; wr32(g + esp, t1973);
    /* 47cd7e cmp eax, dword ptr [0x2670588] */
    const uint32_t t1974 = eax;
    const uint32_t t1975 = rd32(g + (uint32_t)(0x2670588u));
    /* 47cd84 ja 0x47cd99 */
    if (t1974 > t1975) {
    fl_z = (uint32_t)t1974 == (uint32_t)t1975; fl_s = ((int32_t)(uint32_t)(t1974 - t1975) < 0);
    goto L_47cd99_0;
    }
    fl_z = (uint32_t)t1974 == (uint32_t)t1975; fl_s = ((int32_t)(uint32_t)(t1974 - t1975) < 0);
    fl_a = t1974; fl_b = t1975;
    goto L_47cd86_0;
    L_48bb46_0: COVX(0x48bb46);
    /* 48bb46 mov ecx, dword ptr [0x1a5a400] */
    ecx = rd32(g + (uint32_t)(0x1a5a400u));
    /* 48bb4c add esp, 0x10 */
    const uint32_t t1976 = (uint32_t)(esp + 0x10u);
    esp = t1976;
    /* 48bb4f cmp ecx, edi */
    const uint32_t t1977 = ecx;
    const uint32_t t1978 = edi;
    /* 48bb51 je 0x48bcce */
    if (t1977 == t1978) {
    fl_z = (uint32_t)t1977 == (uint32_t)t1978; fl_s = ((int32_t)(uint32_t)(t1977 - t1978) < 0);
    goto L_48bcce_0;
    }
    fl_z = (uint32_t)t1977 == (uint32_t)t1978; fl_s = ((int32_t)(uint32_t)(t1977 - t1978) < 0);
    fl_a = t1977; fl_b = t1978;
    goto L_48bb57_0;
    L_4efd82_0: COVX(0x4efd82);
    /* 4efd82 push esi */
    const uint32_t t1979 = esi;
    esp -= 4; wr32(g + esp, t1979);
    /* 4efd83 lea eax, [esp + 0x10] */
    eax = (uint32_t)(esp + 0x10u);
    /* 4efd87 push eax */
    const uint32_t t1980 = eax;
    esp -= 4; wr32(g + esp, t1980);
    /* 4efd88 lea ecx, [esp + 0x20] */
    ecx = (uint32_t)(esp + 0x20u);
    /* 4efd8c push ecx */
    const uint32_t t1981 = ecx;
    esp -= 4; wr32(g + esp, t1981);
    /* 4efd8d mov eax, edi */
    eax = edi;
    /* 4efd8f call 0x4ef890 */
    esp -= 4; wr32(g + esp, 0x4efd94u);
    goto L_4ef890_0;
    L_4efecf_0: COVX(0x4efecf);
    /* 4efecf movsx edx, word ptr [0x1de9484] */
    edx = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1de9484u));
    /* 4efed6 inc ebx */
    const uint32_t t1982 = (uint32_t)(ebx + 1u);
    ebx = t1982;
    /* 4efed7 add edi, 0xc */
    const uint32_t t1983 = (uint32_t)(edi + 0xcu);
    edi = t1983;
    /* 4efeda cmp ebx, edx */
    const uint32_t t1984 = ebx;
    const uint32_t t1985 = edx;
    /* 4efedc jl 0x4efe7d */
    if ((int32_t)t1984 < (int32_t)t1985) {
    fl_z = (uint32_t)t1984 == (uint32_t)t1985; fl_s = ((int32_t)(uint32_t)(t1984 - t1985) < 0);
    goto L_4efe7d_0;
    }
    fl_z = (uint32_t)t1984 == (uint32_t)t1985; fl_s = ((int32_t)(uint32_t)(t1984 - t1985) < 0);
    fl_a = t1984; fl_b = t1985;
    goto L_4efede_0;
    L_4efe8a_0: COVX(0x4efe8a);
    /* 4efe8a mov ecx, dword ptr [edi + eax + 4] */
    ecx = rd32(g + (uint32_t)(edi + eax + 0x4u));
    /* 4efe8e fst dword ptr [0x194a214] */
    stf(g + (uint32_t)(0x194a214u), (float)x[0]);
    /* 4efe94 fst dword ptr [0x194a210] */
    stf(g + (uint32_t)(0x194a210u), (float)x[0]);
    /* 4efe9a fst dword ptr [0x194a20c] */
    stf(g + (uint32_t)(0x194a20cu), (float)x[0]);
    /* 4efea0 fcom dword ptr [0x1dcfd40] */
    fccv = cmpcc(x[0], (double)ldf(g + (uint32_t)(0x1dcfd40u)));
    /* 4efea6 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4efea8 test ah, 1 */
    /* 4efeab je 0x4efecf */
    if (((ax_sw >> 8) & 0x1u) == 0) {
    goto L_4efecf_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4efead_0;
    L_426c4e_0: COVX(0x426c4e);
    /* 426c4e ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_426bf4_0: COVX(0x426bf4);
    /* 426bf4 fld dword ptr [ecx] */
    const double t1986 = (double)ldf(g + (uint32_t)(ecx));
    /* 426bf6 fstp dword ptr [eax] */
    stf(g + (uint32_t)(eax), (float)t1986);
    /* 426bf8 fld dword ptr [ecx + 4] */
    const double t1987 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 426bfb fstp dword ptr [eax + 0x10] */
    stf(g + (uint32_t)(eax + 0x10u), (float)t1987);
    /* 426bfe fld dword ptr [ecx + 8] */
    const double t1988 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 426c01 fstp dword ptr [eax + 0x20] */
    stf(g + (uint32_t)(eax + 0x20u), (float)t1988);
    /* 426c04 fld dword ptr [ecx + 0xc] */
    const double t1989 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 426c07 fstp dword ptr [eax + 0x30] */
    stf(g + (uint32_t)(eax + 0x30u), (float)t1989);
    /* 426c0a fld dword ptr [ecx + 0x10] */
    const double t1990 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 426c0d fstp dword ptr [eax + 4] */
    stf(g + (uint32_t)(eax + 0x4u), (float)t1990);
    /* 426c10 fld dword ptr [ecx + 0x14] */
    const double t1991 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 426c13 fstp dword ptr [eax + 0x14] */
    stf(g + (uint32_t)(eax + 0x14u), (float)t1991);
    /* 426c16 fld dword ptr [ecx + 0x18] */
    const double t1992 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 426c19 fstp dword ptr [eax + 0x24] */
    stf(g + (uint32_t)(eax + 0x24u), (float)t1992);
    /* 426c1c fld dword ptr [ecx + 0x1c] */
    const double t1993 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 426c1f fstp dword ptr [eax + 0x34] */
    stf(g + (uint32_t)(eax + 0x34u), (float)t1993);
    /* 426c22 fld dword ptr [ecx + 0x20] */
    const double t1994 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 426c25 fstp dword ptr [eax + 8] */
    stf(g + (uint32_t)(eax + 0x8u), (float)t1994);
    /* 426c28 fld dword ptr [ecx + 0x24] */
    const double t1995 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 426c2b fstp dword ptr [eax + 0x18] */
    stf(g + (uint32_t)(eax + 0x18u), (float)t1995);
    /* 426c2e fld dword ptr [ecx + 0x28] */
    const double t1996 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 426c31 fstp dword ptr [eax + 0x28] */
    stf(g + (uint32_t)(eax + 0x28u), (float)t1996);
    /* 426c34 fld dword ptr [ecx + 0x2c] */
    const double t1997 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 426c37 fstp dword ptr [eax + 0x38] */
    stf(g + (uint32_t)(eax + 0x38u), (float)t1997);
    /* 426c3a fld dword ptr [0x8af004] */
    const double t1998 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 426c40 fst dword ptr [eax + 0xc] */
    stf(g + (uint32_t)(eax + 0xcu), (float)t1998);
    /* 426c43 fst dword ptr [eax + 0x1c] */
    stf(g + (uint32_t)(eax + 0x1cu), (float)t1998);
    /* 426c46 fstp dword ptr [eax + 0x2c] */
    stf(g + (uint32_t)(eax + 0x2cu), (float)t1998);
    /* 426c49 fld1  */
    /* 426c4b fstp dword ptr [eax + 0x3c] */
    stf(g + (uint32_t)(eax + 0x3cu), (float)1.0);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_426c4e_0;
    L_424ff0_0: COVX(0x424ff0);
    /* 424ff0 sub esp, 0x74 */
    const uint32_t t1999 = (uint32_t)(esp - 0x74u);
    const uint32_t t2000 = esp;
    esp = t1999;
    /* 424ff3 fld dword ptr [ecx] */
    const double t2001 = (double)ldf(g + (uint32_t)(ecx));
    /* 424ff5 push esi */
    const uint32_t t2002 = esi;
    esp -= 4; wr32(g + esp, t2002);
    /* 424ff6 fmul dword ptr [ecx + 0x14] */
    const double t2003 = R(t2001 * (double)ldf(g + (uint32_t)(ecx + 0x14u)));
    /* 424ff9 push edi */
    const uint32_t t2004 = edi;
    esp -= 4; wr32(g + esp, t2004);
    /* 424ffa fld dword ptr [ecx + 0x10] */
    const double t2005 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 424ffd fmul dword ptr [ecx + 4] */
    const double t2006 = R(t2005 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 425000 fsubp st(1) */
    const double t2007 = R(t2003 - t2006);
    /* 425002 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2007);
    /* 425006 fld dword ptr [ecx + 0x18] */
    const double t2008 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 425009 fmul dword ptr [ecx] */
    const double t2009 = R(t2008 * (double)ldf(g + (uint32_t)(ecx)));
    /* 42500b fld dword ptr [ecx + 0x10] */
    const double t2010 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 42500e fmul dword ptr [ecx + 8] */
    const double t2011 = R(t2010 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 425011 fsubp st(1) */
    const double t2012 = R(t2009 - t2011);
    /* 425013 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t2012);
    /* 425017 fld dword ptr [ecx + 0x1c] */
    const double t2013 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 42501a fmul dword ptr [ecx] */
    const double t2014 = R(t2013 * (double)ldf(g + (uint32_t)(ecx)));
    /* 42501c fld dword ptr [ecx + 0x10] */
    const double t2015 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 42501f fmul dword ptr [ecx + 0xc] */
    const double t2016 = R(t2015 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 425022 fsubp st(1) */
    const double t2017 = R(t2014 - t2016);
    /* 425024 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t2017);
    /* 425028 fld dword ptr [ecx + 0x18] */
    const double t2018 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 42502b fmul dword ptr [ecx + 4] */
    const double t2019 = R(t2018 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 42502e fld dword ptr [ecx + 0x14] */
    const double t2020 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 425031 fmul dword ptr [ecx + 8] */
    const double t2021 = R(t2020 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 425034 fsubp st(1) */
    const double t2022 = R(t2019 - t2021);
    /* 425036 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t2022);
    /* 42503a fld dword ptr [ecx + 0x1c] */
    const double t2023 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 42503d fmul dword ptr [ecx + 4] */
    const double t2024 = R(t2023 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 425040 fld dword ptr [ecx + 0x14] */
    const double t2025 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 425043 fmul dword ptr [ecx + 0xc] */
    const double t2026 = R(t2025 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 425046 fsubp st(1) */
    const double t2027 = R(t2024 - t2026);
    /* 425048 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2027);
    /* 42504c fld dword ptr [ecx + 0x1c] */
    const double t2028 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 42504f fmul dword ptr [ecx + 8] */
    const double t2029 = R(t2028 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 425052 fld dword ptr [ecx + 0x18] */
    const double t2030 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 425055 fmul dword ptr [ecx + 0xc] */
    const double t2031 = R(t2030 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 425058 fsubp st(1) */
    const double t2032 = R(t2029 - t2031);
    /* 42505a fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2032);
    /* 42505e fld dword ptr [ecx + 0x34] */
    const double t2033 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 425061 fmul dword ptr [ecx + 0x20] */
    const double t2034 = R(t2033 * (double)ldf(g + (uint32_t)(ecx + 0x20u)));
    /* 425064 fld dword ptr [ecx + 0x30] */
    const double t2035 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 425067 fmul dword ptr [ecx + 0x24] */
    const double t2036 = R(t2035 * (double)ldf(g + (uint32_t)(ecx + 0x24u)));
    /* 42506a fsubp st(1) */
    const double t2037 = R(t2034 - t2036);
    /* 42506c fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2037);
    /* 425070 fld dword ptr [ecx + 0x38] */
    const double t2038 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 425073 fmul dword ptr [ecx + 0x20] */
    const double t2039 = R(t2038 * (double)ldf(g + (uint32_t)(ecx + 0x20u)));
    /* 425076 fld dword ptr [ecx + 0x30] */
    const double t2040 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 425079 fmul dword ptr [ecx + 0x28] */
    const double t2041 = R(t2040 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 42507c fsubp st(1) */
    const double t2042 = R(t2039 - t2041);
    /* 42507e fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2042);
    /* 425082 fld dword ptr [ecx + 0x3c] */
    const double t2043 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 425085 fmul dword ptr [ecx + 0x20] */
    const double t2044 = R(t2043 * (double)ldf(g + (uint32_t)(ecx + 0x20u)));
    /* 425088 fld dword ptr [ecx + 0x30] */
    const double t2045 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 42508b fmul dword ptr [ecx + 0x2c] */
    const double t2046 = R(t2045 * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 42508e fsubp st(1) */
    const double t2047 = R(t2044 - t2046);
    /* 425090 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2047);
    /* 425094 fld dword ptr [ecx + 0x38] */
    const double t2048 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 425097 fmul dword ptr [ecx + 0x24] */
    const double t2049 = R(t2048 * (double)ldf(g + (uint32_t)(ecx + 0x24u)));
    /* 42509a fld dword ptr [ecx + 0x34] */
    const double t2050 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 42509d fmul dword ptr [ecx + 0x28] */
    const double t2051 = R(t2050 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 4250a0 fsubp st(1) */
    const double t2052 = R(t2049 - t2051);
    /* 4250a2 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t2052);
    /* 4250a6 fld dword ptr [ecx + 0x3c] */
    const double t2053 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 4250a9 fmul dword ptr [ecx + 0x24] */
    const double t2054 = R(t2053 * (double)ldf(g + (uint32_t)(ecx + 0x24u)));
    /* 4250ac fld dword ptr [ecx + 0x34] */
    const double t2055 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4250af fmul dword ptr [ecx + 0x2c] */
    const double t2056 = R(t2055 * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 4250b2 fsubp st(1) */
    const double t2057 = R(t2054 - t2056);
    /* 4250b4 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t2057);
    /* 4250b8 fld dword ptr [ecx + 0x3c] */
    const double t2058 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 4250bb fmul dword ptr [ecx + 0x28] */
    const double t2059 = R(t2058 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 4250be fld dword ptr [ecx + 0x38] */
    const double t2060 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 4250c1 fmul dword ptr [ecx + 0x2c] */
    const double t2061 = R(t2060 * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 4250c4 fsubp st(1) */
    const double t2062 = R(t2059 - t2061);
    /* 4250c6 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2062);
    /* 4250ca fld dword ptr [esp + 0x28] */
    const double t2063 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 4250ce fld st(0) */
    /* 4250d0 fld dword ptr [esp + 0x18] */
    const double t2064 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4250d4 fld st(0) */
    /* 4250d6 fmulp st(2) */
    const double t2065 = R(t2063 * t2064);
    /* 4250d8 fld dword ptr [esp + 0x2c] */
    const double t2066 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 4250dc fld st(0) */
    /* 4250de fld dword ptr [esp + 0x30] */
    const double t2067 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 4250e2 fld st(0) */
    /* 4250e4 fmulp st(2) */
    const double t2068 = R(t2066 * t2067);
    /* 4250e6 fxch st(4) */
    /* 4250e8 fsubrp st(1) */
    const double t2069 = R(t2065 - t2068);
    /* 4250ea fld dword ptr [esp + 0x34] */
    const double t2070 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 4250ee fld st(0) */
    /* 4250f0 fmul dword ptr [esp + 0x24] */
    const double t2071 = R(t2070 * (double)ldf(g + (uint32_t)(esp + 0x24u)));
    /* 4250f4 faddp st(2) */
    const double t2072 = R(t2069 + t2071);
    /* 4250f6 fld dword ptr [esp + 0xc] */
    const double t2073 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4250fa fmul dword ptr [esp + 0x20] */
    const double t2074 = R(t2073 * (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 4250fe faddp st(2) */
    const double t2075 = R(t2072 + t2074);
    /* 425100 fld dword ptr [esp + 8] */
    const double t2076 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 425104 fmul dword ptr [esp + 0x1c] */
    const double t2077 = R(t2076 * (double)ldf(g + (uint32_t)(esp + 0x1cu)));
    /* 425108 fsubp st(2) */
    const double t2078 = R(t2075 - t2077);
    /* 42510a fld dword ptr [esp + 0x10] */
    const double t2079 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 42510e fmul dword ptr [esp + 0x14] */
    const double t2080 = R(t2079 * (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 425112 faddp st(2) */
    const double t2081 = R(t2078 + t2080);
    /* 425114 fxch st(1) */
    /* 425116 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2081);
    /* 42511a fld dword ptr [0x8af004] */
    const double t2082 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 425120 fld dword ptr [esp + 0x28] */
    const double t2083 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 425124 fcom st(1) */
    fccv = cmpcc(t2083, t2082);
    /* 425126 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 7u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 425128 fstp st(1) */
    /* 42512a test ah, 5 */
    /* 42512d jp 0x425131 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2083; const double n1_ = t2070; const double n2_ = t2066; const double n3_ = t2064; const double n4_ = t2067; const double n5_ = t2063; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
    goto L_425131_0;
    }
    { const double n0_ = t2083; const double n1_ = t2070; const double n2_ = t2066; const double n3_ = t2064; const double n4_ = t2067; const double n5_ = t2063; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; x[5] = n5_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_42512f_0;
    L_427063_0: COVX(0x427063);
    /* 427063 mov eax, dword ptr [ebp + 8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 427066 mov ecx, 0x10 */
    ecx = 0x10u;
    /* 42706b mov esi, ebx */
    esi = ebx;
    /* 42706d lea edi, [esp + 0x10] */
    edi = (uint32_t)(esp + 0x10u);
    /* 427071 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 427073 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 427077 call 0x426ba0 */
    esp -= 4; wr32(g + esp, 0x42707cu);
    goto L_426ba0_0;
    L_4f043d_0: COVX(0x4f043d);
    /* 4f043d mov esi, dword ptr [esi + 4] */
    esi = rd32(g + (uint32_t)(esi + 0x4u));
    /* 4f0440 fld dword ptr [esp + 0x10] */
    const double t2084 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4f0444 fld dword ptr [esi] */
    const double t2085 = (double)ldf(g + (uint32_t)(esi));
    /* 4f0446 fcomp st(1) */
    fccv = cmpcc(t2085, t2084);
    /* 4f0448 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f044a test ah, 5 */
    /* 4f044d jp 0x4f045a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2084; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f045a_0;
    }
    { const double n0_ = t2084; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f044f_0;
    L_4f0438_0: COVX(0x4f0438);
    /* 4f0438 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4f043d_0;
    L_4276b9_0: COVX(0x4276b9);
    /* 4276b9 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)x[0]);
    /* 4276bd pop edi */
    const uint32_t t2086 = rd32(g + esp);
    esp += 4;
    edi = t2086;
    /* 4276be fld dword ptr [esp + 0x10] */
    const double t2087 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4276c2 pop esi */
    const uint32_t t2088 = rd32(g + esp);
    esp += 4;
    esi = t2088;
    /* 4276c3 fld st(0) */
    /* 4276c5 fld dword ptr [esp + 4] */
    const double t2089 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 4276c9 fld st(0) */
    /* 4276cb fmulp st(2) */
    const double t2090 = R(t2087 * t2089);
    /* 4276cd fld dword ptr [esp + 0x10] */
    const double t2091 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4276d1 fld st(0) */
    /* 4276d3 fld dword ptr [esp + 8] */
    const double t2092 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4276d7 fld st(0) */
    /* 4276d9 fmulp st(2) */
    const double t2093 = R(t2091 * t2092);
    /* 4276db fxch st(4) */
    /* 4276dd faddp st(1) */
    const double t2094 = R(t2093 + t2090);
    /* 4276df fstp dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t2094);
    /* 4276e1 fld st(2) */
    /* 4276e3 fchs  */
    const double t2095 = -t2092;
    /* 4276e5 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2095);
    /* 4276e9 fld dword ptr [esp + 8] */
    const double t2096 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4276ed fld st(0) */
    /* 4276ef fmulp st(5) */
    const double t2097 = R(t2087 * t2096);
    /* 4276f1 fld st(2) */
    /* 4276f3 fmulp st(2) */
    const double t2098 = R(t2091 * t2089);
    /* 4276f5 fxch st(4) */
    /* 4276f7 faddp st(1) */
    const double t2099 = R(t2098 + t2097);
    /* 4276f9 fstp dword ptr [ebx + 4] */
    stf(g + (uint32_t)(ebx + 0x4u), (float)t2099);
    /* 4276fc fld dword ptr [esp + 0x1c] */
    const double t2100 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 427700 fld st(0) */
    /* 427702 fmul st(2) */
    const double t2101 = R(t2100 * t2089);
    /* 427704 fld dword ptr [esp + 0x20] */
    const double t2102 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 427708 fld st(0) */
    /* 42770a fmul st(5) */
    const double t2103 = R(t2102 * t2092);
    /* 42770c faddp st(2) */
    const double t2104 = R(t2101 + t2103);
    /* 42770e fxch st(1) */
    /* 427710 fstp dword ptr [ebx + 0x10] */
    stf(g + (uint32_t)(ebx + 0x10u), (float)t2104);
    /* 427713 fld st(4) */
    /* 427715 fmulp st(2) */
    const double t2105 = R(t2100 * t2096);
    /* 427717 fmul st(2) */
    const double t2106 = R(t2102 * t2089);
    /* 427719 faddp st(1) */
    const double t2107 = R(t2105 + t2106);
    /* 42771b fstp dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)t2107);
    /* 42771e fld dword ptr [esp + 0x2c] */
    const double t2108 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 427722 fld st(0) */
    /* 427724 fmul st(2) */
    const double t2109 = R(t2108 * t2089);
    /* 427726 fld dword ptr [esp + 0x30] */
    const double t2110 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 42772a fld st(0) */
    /* 42772c fmulp st(5) */
    const double t2111 = R(t2092 * t2110);
    /* 42772e fxch st(1) */
    /* 427730 faddp st(4) */
    const double t2112 = R(t2111 + t2109);
    /* 427732 fxch st(3) */
    /* 427734 fstp dword ptr [ebx + 0x20] */
    stf(g + (uint32_t)(ebx + 0x20u), (float)t2112);
    /* 427737 fmulp st(3) */
    const double t2113 = R(t2096 * t2108);
    /* 427739 fmulp st(1) */
    const double t2114 = R(t2110 * t2089);
    /* 42773b faddp st(1) */
    const double t2115 = R(t2113 + t2114);
    /* 42773d fstp dword ptr [ebx + 0x24] */
    stf(g + (uint32_t)(ebx + 0x24u), (float)t2115);
    goto L_427740_0;
    L_4eded6_0: COVX(0x4eded6);
    /* 4eded6 cmp edx, esi */
    const uint32_t t2116 = edx;
    const uint32_t t2117 = esi;
    /* 4eded8 je 0x4edf68 */
    if (t2116 == t2117) {
    fl_z = (uint32_t)t2116 == (uint32_t)t2117; fl_s = ((int32_t)(uint32_t)(t2116 - t2117) < 0);
    goto L_4edf68_0;
    }
    fl_z = (uint32_t)t2116 == (uint32_t)t2117; fl_s = ((int32_t)(uint32_t)(t2116 - t2117) < 0);
    fl_a = t2116; fl_b = t2117;
    goto L_4edede_0;
    L_4ede4c_0: COVX(0x4ede4c);
    /* 4ede4c fld dword ptr [esp + 8] */
    const double t2118 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4ede50 fld dword ptr [ecx + 8] */
    const double t2119 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4ede53 fcompp  */
    fccv = cmpcc(t2119, t2118);
    /* 4ede55 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede57 test ah, 0x41 */
    /* 4ede5a jne 0x4ede63 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ede63_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ede5c_0;
    L_4eddd2_0: COVX(0x4eddd2);
    /* 4eddd2 fld dword ptr [esp + 0xc] */
    const double t2120 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4eddd6 fld dword ptr [ecx] */
    const double t2121 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eddd8 fcompp  */
    fccv = cmpcc(t2121, t2120);
    /* 4eddda fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edddc test ah, 0x41 */
    /* 4edddf jne 0x4edde7 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edde7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edde1_0;
    L_4eddcb_0: COVX(0x4eddcb);
    /* 4eddcb fld dword ptr [ecx - 4] */
    const double t2122 = (double)ldf(g + (uint32_t)(ecx + 0xfffffffcu));
    /* 4eddce fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2122);
    goto L_4eddd2_0;
    L_47cd99_0: COVX(0x47cd99);
    /* 47cd99 mov eax, dword ptr [0x1a5a2c8] */
    eax = rd32(g + (uint32_t)(0x1a5a2c8u));
    /* 47cd9e fld dword ptr [esp + 0x38] */
    const double t2123 = (double)ldf(g + (uint32_t)(esp + 0x38u));
    /* 47cda2 mov ecx, dword ptr [0x1a5a2d0] */
    ecx = rd32(g + (uint32_t)(0x1a5a2d0u));
    /* 47cda8 fld dword ptr [esp + 0x34] */
    const double t2124 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 47cdac fld dword ptr [esp + 0x30] */
    const double t2125 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 47cdb0 lea edx, [eax + eax*2] */
    edx = (uint32_t)(eax + 2*eax);
    /* 47cdb3 lea esi, [ecx + edx*4 - 0xc] */
    esi = (uint32_t)(ecx + 4*edx + 0xfffffff4u);
    /* 47cdb7 cmp esi, ecx */
    const uint32_t t2126 = esi;
    const uint32_t t2127 = ecx;
    /* 47cdb9 jb 0x47cfda */
    if (t2126 < t2127) {
    { const double n0_ = t2125; const double n1_ = t2124; const double n2_ = t2123; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = (uint32_t)t2126 == (uint32_t)t2127; fl_s = ((int32_t)(uint32_t)(t2126 - t2127) < 0);
    goto L_47cfda_0;
    }
    { const double n0_ = t2125; const double n1_ = t2124; const double n2_ = t2123; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = (uint32_t)t2126 == (uint32_t)t2127; fl_s = ((int32_t)(uint32_t)(t2126 - t2127) < 0);
    fl_a = t2126; fl_b = t2127;
    goto L_47cdbf_0;
    L_47cd86_0: COVX(0x47cd86);
    /* 47cd86 mov esi, ebx */
    esi = ebx;
    /* 47cd88 mov ecx, 0xc */
    ecx = 0xcu;
    /* 47cd8d mov edi, eax */
    edi = eax;
    /* 47cd8f mov ebx, eax */
    ebx = eax;
    /* 47cd91 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 47cd93 mov dword ptr [0x1a557fc], ebx */
    wr32(g + (uint32_t)(0x1a557fcu), ebx);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_47cd99_0;
    L_48bcce_0: COVX(0x48bcce);
    /* 48bcce mov eax, ebp */
    eax = ebp;
    /* 48bcd0 pop edi */
    const uint32_t t2128 = rd32(g + esp);
    esp += 4;
    edi = t2128;
    /* 48bcd1 pop esi */
    const uint32_t t2129 = rd32(g + esp);
    esp += 4;
    esi = t2129;
    /* 48bcd2 pop ebp */
    const uint32_t t2130 = rd32(g + esp);
    esp += 4;
    ebp = t2130;
    /* 48bcd3 pop ebx */
    const uint32_t t2131 = rd32(g + esp);
    esp += 4;
    ebx = t2131;
    /* 48bcd4 add esp, 0x10 */
    const uint32_t t2132 = (uint32_t)(esp + 0x10u);
    esp = t2132;
    /* 48bcd7 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_48bb57_0: COVX(0x48bb57);
    /* 48bb57 fld dword ptr [esp + 0x18] */
    const double t2133 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 48bb5b fld dword ptr [esp + 0x14] */
    const double t2134 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    { const double n0_ = t2134; const double n1_ = t2133; x[0] = n0_; x[1] = n1_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bb5f_0;
    L_4ef890_0: COVX(0x4ef890);
    /* 4ef890 sub esp, 0x90 */
    const uint32_t t2135 = (uint32_t)(esp - 0x90u);
    const uint32_t t2136 = esp;
    esp = t2135;
    /* 4ef896 mov edx, dword ptr [esp + 0x9c] */
    edx = rd32(g + (uint32_t)(esp + 0x9cu));
    /* 4ef89d fld dword ptr [edx + 0x1c] */
    const double t2137 = (double)ldf(g + (uint32_t)(edx + 0x1cu));
    /* 4ef8a0 mov ecx, eax */
    ecx = eax;
    /* 4ef8a2 shl ecx, 4 */
    const uint32_t t2138 = (uint32_t)(ecx << 4);
    ecx = t2138;
    /* 4ef8a5 fstp dword ptr [esp + 0x4c] */
    stf(g + (uint32_t)(esp + 0x4cu), (float)t2137);
    /* 4ef8a9 sub ecx, eax */
    const uint32_t t2139 = (uint32_t)(ecx - eax);
    const uint32_t t2140 = ecx;
    ecx = t2139;
    /* 4ef8ab push ebx */
    const uint32_t t2141 = ebx;
    esp -= 4; wr32(g + esp, t2141);
    /* 4ef8ac lea eax, [edx + ecx*4 + 0x54] */
    eax = (uint32_t)(edx + 4*ecx + 0x54u);
    /* 4ef8b0 push ebp */
    const uint32_t t2142 = ebp;
    esp -= 4; wr32(g + esp, t2142);
    /* 4ef8b1 mov ebp, dword ptr [esp + 0x9c] */
    ebp = rd32(g + (uint32_t)(esp + 0x9cu));
    /* 4ef8b8 mov dword ptr [esp + 0x94], eax */
    wr32(g + (uint32_t)(esp + 0x94u), eax);
    /* 4ef8bf xor eax, eax */
    eax = 0u;
    /* 4ef8c1 xor ecx, ecx */
    ecx = 0u;
    /* 4ef8c3 cmp dword ptr [0x1dcfd24], eax */
    const uint32_t t2143 = rd32(g + (uint32_t)(0x1dcfd24u));
    const uint32_t t2144 = eax;
    /* 4ef8c9 push esi */
    const uint32_t t2145 = esi;
    esp -= 4; wr32(g + esp, t2145);
    /* 4ef8ca push edi */
    const uint32_t t2146 = edi;
    esp -= 4; wr32(g + esp, t2146);
    /* 4ef8cb mov dword ptr [esp + 0x88], eax */
    wr32(g + (uint32_t)(esp + 0x88u), eax);
    /* 4ef8d2 mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4ef8d6 jle 0x4efc25 */
    if ((int32_t)t2143 <= (int32_t)t2144) {
    fl_z = (uint32_t)t2143 == (uint32_t)t2144; fl_s = ((int32_t)(uint32_t)(t2143 - t2144) < 0);
    goto L_4efc25_0;
    }
    fl_z = (uint32_t)t2143 == (uint32_t)t2144; fl_s = ((int32_t)(uint32_t)(t2143 - t2144) < 0);
    fl_a = t2143; fl_b = t2144;
    goto L_4ef8dc_0;
    L_4efd94_0: COVX(0x4efd94);
    /* 4efd94 add esp, 0xc */
    const uint32_t t2147 = (uint32_t)(esp + 0xcu);
    esp = t2147;
    /* 4efd97 test eax, eax */
    const uint32_t t2148 = (eax & eax);
    /* 4efd99 je 0x4efdbf */
    if (t2148 == 0) {
    fl_z = t2148 == 0; fl_s = ((int32_t)t2148 < 0);
    fl_r = t2148;
    goto L_4efdbf_0;
    }
    fl_z = t2148 == 0; fl_s = ((int32_t)t2148 < 0);
    fl_r = t2148;
    goto L_4efd9b_0;
    L_4efede_0: COVX(0x4efede);
    /* 4efede fstp st(0) */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4efee0_0;
    L_4efead_0: COVX(0x4efead);
    /* 4efead push 1 */
    const uint32_t t2149 = 0x1u;
    esp -= 4; wr32(g + esp, t2149);
    /* 4efeaf fstp st(0) */
    /* 4efeb1 push 0x1dcfd40 */
    const uint32_t t2150 = 0x1dcfd40u;
    esp -= 4; wr32(g + esp, t2150);
    /* 4efeb6 mov eax, ecx */
    eax = ecx;
    /* 4efeb8 call 0x48ce40 */
    CALL(sub_48ce40, 0x48ce40u, 0x4efebdu, 0, 0);
    /* 4efebd add esp, 8 */
    const uint32_t t2151 = (uint32_t)(esp + 0x8u);
    esp = t2151;
    /* 4efec0 test eax, eax */
    const uint32_t t2152 = (eax & eax);
    /* 4efec2 je 0x4efec9 */
    if (t2152 == 0) {
    fl_z = t2152 == 0; fl_s = ((int32_t)t2152 < 0);
    fl_r = t2152;
    goto L_4efec9_0;
    }
    fl_z = t2152 == 0; fl_s = ((int32_t)t2152 < 0);
    fl_r = t2152;
    goto L_4efec4_0;
    L_425131_0: COVX(0x425131);
    /* 425131 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 425135 fld dword ptr [0x89e8b4] */
    const double t2153 = (double)ldf(g + (uint32_t)(0x89e8b4u));
    /* 42513b fcomp dword ptr [esp + 0x18] */
    fccv = cmpcc(t2153, (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 42513f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 425141 test ah, 1 */
    /* 425144 jne 0x425166 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_425166_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; const double n4_ = x[5]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_425146_0;
    L_42512f_0: COVX(0x42512f);
    /* 42512f fchs  */
    const double t2154 = -x[0];
    { const double n0_ = t2154; x[0] = n0_; }
    goto L_425131_0;
    L_42707c_0: COVX(0x42707c);
    /* 42707c pop edi */
    const uint32_t t2155 = rd32(g + esp);
    esp += 4;
    edi = t2155;
    /* 42707d pop esi */
    const uint32_t t2156 = rd32(g + esp);
    esp += 4;
    esi = t2156;
    /* 42707e mov eax, 1 */
    eax = 0x1u;
    /* 427083 pop ebx */
    const uint32_t t2157 = rd32(g + esp);
    esp += 4;
    ebx = t2157;
    /* 427084 mov esp, ebp */
    esp = ebp;
    /* 427086 pop ebp */
    const uint32_t t2158 = rd32(g + esp);
    esp += 4;
    ebp = t2158;
    /* 427087 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f045a_0: COVX(0x4f045a);
    /* 4f045a fld dword ptr [esi] */
    const double t2159 = (double)ldf(g + (uint32_t)(esi));
    /* 4f045c fchs  */
    const double t2160 = -t2159;
    /* 4f045e fcompp  */
    fccv = cmpcc(t2160, x[0]);
    /* 4f0460 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f0462 test ah, 0x41 */
    /* 4f0465 je 0x4f0451 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4f0451_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4f0467_0;
    L_4f044f_0: COVX(0x4f044f);
    /* 4f044f fstp st(0) */
    goto L_4f0451_0;
    L_4edf68_0: COVX(0x4edf68);
    /* 4edf68 lea eax, [esi + 1] */
    eax = (uint32_t)(esi + 0x1u);
    /* 4edf6b cmp edx, eax */
    const uint32_t t2161 = edx;
    const uint32_t t2162 = eax;
    /* 4edf6d je 0x4edffd */
    if (t2161 == t2162) {
    fl_z = (uint32_t)t2161 == (uint32_t)t2162; fl_s = ((int32_t)(uint32_t)(t2161 - t2162) < 0);
    goto L_4edffd_0;
    }
    fl_z = (uint32_t)t2161 == (uint32_t)t2162; fl_s = ((int32_t)(uint32_t)(t2161 - t2162) < 0);
    fl_a = t2161; fl_b = t2162;
    goto L_4edf73_0;
    L_4edede_0: COVX(0x4edede);
    /* 4edede fld dword ptr [esp + 8] */
    const double t2163 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4edee2 fld dword ptr [ecx + 0x14] */
    const double t2164 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 4edee5 fcompp  */
    fccv = cmpcc(t2164, t2163);
    /* 4edee7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edee9 test ah, 0x41 */
    /* 4edeec jne 0x4edef5 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edef5_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edeee_0;
    L_4ede63_0: COVX(0x4ede63);
    /* 4ede63 fld dword ptr [esp + 0xc] */
    const double t2165 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ede67 fld dword ptr [ecx + 0xc] */
    const double t2166 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 4ede6a fcompp  */
    fccv = cmpcc(t2166, t2165);
    /* 4ede6c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede6e test ah, 0x41 */
    /* 4ede71 jne 0x4ede7a */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ede7a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ede73_0;
    L_4ede5c_0: COVX(0x4ede5c);
    /* 4ede5c fld dword ptr [ecx + 8] */
    const double t2167 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4ede5f fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2167);
    goto L_4ede63_0;
    L_4edde7_0: COVX(0x4edde7);
    /* 4edde7 fld dword ptr [esp + 0x10] */
    const double t2168 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4eddeb fld dword ptr [ecx + 4] */
    const double t2169 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4eddee fcompp  */
    fccv = cmpcc(t2169, t2168);
    /* 4eddf0 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eddf2 test ah, 0x41 */
    /* 4eddf5 jne 0x4eddfe */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eddfe_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eddf7_0;
    L_4edde1_0: COVX(0x4edde1);
    /* 4edde1 fld dword ptr [ecx] */
    const double t2170 = (double)ldf(g + (uint32_t)(ecx));
    /* 4edde3 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2170);
    goto L_4edde7_0;
    L_47cfda_0: COVX(0x47cfda);
    /* 47cfda lea eax, [ebx - 0x30] */
    eax = (uint32_t)(ebx + 0xffffffd0u);
    /* 47cfdd cmp eax, dword ptr [0x267053c] */
    const uint32_t t2171 = eax;
    const uint32_t t2172 = rd32(g + (uint32_t)(0x267053cu));
    /* 47cfe3 jb 0x47cfea */
    if (t2171 < t2172) {
    fl_z = (uint32_t)t2171 == (uint32_t)t2172; fl_s = ((int32_t)(uint32_t)(t2171 - t2172) < 0);
    goto L_47cfea_0;
    }
    fl_z = (uint32_t)t2171 == (uint32_t)t2172; fl_s = ((int32_t)(uint32_t)(t2171 - t2172) < 0);
    fl_a = t2171; fl_b = t2172;
    goto L_47cfe5_0;
    L_47cdbf_0: COVX(0x47cdbf);
    /* 47cdbf fld qword ptr [0x905090] */
    const double t2173 = ldd(g + (uint32_t)(0x905090u));
    { const double n0_ = t2173; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_47cdc5_0;
    L_48bb5f_0: COVX(0x48bb5f);
    /* 48bb5f movsx eax, word ptr [0x1de9484] */
    eax = (uint32_t)(int32_t)(int16_t)rd16z(g + (uint32_t)(0x1de9484u));
    /* 48bb66 cmp eax, edi */
    const uint32_t t2174 = eax;
    const uint32_t t2175 = edi;
    /* 48bb68 mov dword ptr [ecx + 0x1c], edi */
    wr32(g + (uint32_t)(ecx + 0x1cu), edi);
    /* 48bb6b mov dword ptr [ecx + 0x24], edi */
    wr32(g + (uint32_t)(ecx + 0x24u), edi);
    /* 48bb6e jle 0x48bdca */
    if ((int32_t)t2174 <= (int32_t)t2175) {
    fl_z = (uint32_t)t2174 == (uint32_t)t2175; fl_s = ((int32_t)(uint32_t)(t2174 - t2175) < 0);
    goto L_48bdca_0;
    }
    fl_z = (uint32_t)t2174 == (uint32_t)t2175; fl_s = ((int32_t)(uint32_t)(t2174 - t2175) < 0);
    fl_a = t2174; fl_b = t2175;
    goto L_48bb74_0;
    L_4efc25_0: COVX(0x4efc25);
    /* 4efc25 jmp dword ptr [eax*4 + 0x4efd34] */
    switch (eax) {
    case 0u:
    goto L_4efc2c_0;
    case 1u:
    goto L_4efc43_0;
    case 2u:
    goto L_4efd22_0;
    case 3u:
    goto L_4efc43_0;
    default: __builtin_unreachable();
    }
    L_4ef8dc_0: COVX(0x4ef8dc);
    /* 4ef8dc mov eax, dword ptr [0x1a5a794] */
    eax = rd32(g + (uint32_t)(0x1a5a794u));
    /* 4ef8e1 add eax, 0x60 */
    const uint32_t t2176 = (uint32_t)(eax + 0x60u);
    eax = t2176;
    /* 4ef8e4 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 4ef8e8 jmp 0x4ef8f7 */
    fl_z = t2176 == 0; fl_s = ((int32_t)t2176 < 0);
    goto L_4ef8f7_0;
    L_4efdbf_0: COVX(0x4efdbf);
    /* 4efdbf mov edx, dword ptr [esp + 0xc] */
    edx = rd32(g + (uint32_t)(esp + 0xcu));
    /* 4efdc3 mov eax, dword ptr [esp + 0x10] */
    eax = rd32(g + (uint32_t)(esp + 0x10u));
    /* 4efdc7 mov ecx, dword ptr [esp + 0x14] */
    ecx = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4efdcb mov dword ptr [esi + 0x20], edx */
    wr32(g + (uint32_t)(esi + 0x20u), edx);
    /* 4efdce mov dword ptr [esi + 0x24], eax */
    wr32(g + (uint32_t)(esi + 0x24u), eax);
    /* 4efdd1 pop edi */
    const uint32_t t2177 = rd32(g + esp);
    esp += 4;
    edi = t2177;
    /* 4efdd2 mov eax, ebx */
    eax = ebx;
    /* 4efdd4 mov dword ptr [esi + 0x28], ecx */
    wr32(g + (uint32_t)(esi + 0x28u), ecx);
    /* 4efdd7 pop ebx */
    const uint32_t t2178 = rd32(g + esp);
    esp += 4;
    ebx = t2178;
    /* 4efdd8 add esp, 0x1c */
    const uint32_t t2179 = (uint32_t)(esp + 0x1cu);
    esp = t2179;
    /* 4efddb ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efd9b_0: COVX(0x4efd9b);
    /* 4efd9b mov edx, dword ptr [esi + 0x20] */
    edx = rd32(g + (uint32_t)(esi + 0x20u));
    /* 4efd9e mov eax, dword ptr [esi + 0x24] */
    eax = rd32(g + (uint32_t)(esi + 0x24u));
    /* 4efda1 mov ecx, dword ptr [esi + 0x28] */
    ecx = rd32(g + (uint32_t)(esi + 0x28u));
    /* 4efda4 inc edi */
    const uint32_t t2180 = (uint32_t)(edi + 1u);
    edi = t2180;
    /* 4efda5 inc ebx */
    const uint32_t t2181 = (uint32_t)(ebx + 1u);
    ebx = t2181;
    /* 4efda6 cmp edi, 3 */
    const uint32_t t2182 = edi;
    const uint32_t t2183 = 0x3u;
    /* 4efda9 mov dword ptr [esp + 0xc], edx */
    wr32(g + (uint32_t)(esp + 0xcu), edx);
    /* 4efdad mov dword ptr [esp + 0x10], eax */
    wr32(g + (uint32_t)(esp + 0x10u), eax);
    /* 4efdb1 mov dword ptr [esp + 0x14], ecx */
    wr32(g + (uint32_t)(esp + 0x14u), ecx);
    /* 4efdb5 jl 0x4efd82 */
    if ((int32_t)t2182 < (int32_t)t2183) {
    fl_z = (uint32_t)t2182 == (uint32_t)t2183; fl_s = ((int32_t)(uint32_t)(t2182 - t2183) < 0);
    goto L_4efd82_0;
    }
    fl_z = (uint32_t)t2182 == (uint32_t)t2183; fl_s = ((int32_t)(uint32_t)(t2182 - t2183) < 0);
    fl_a = t2182; fl_b = t2183;
    goto L_4efdb7_0;
    L_4efec9_0: COVX(0x4efec9);
    /* 4efec9 fld dword ptr [0x8af004] */
    const double t2184 = (double)ldf(g + (uint32_t)(0x8af004u));
    { const double n0_ = t2184; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4efecf_0;
    L_4efec4_0: COVX(0x4efec4);
    /* 4efec4 call 0x4ef620 */
    esp -= 4; wr32(g + esp, 0x4efec9u);
    goto L_4ef620_0;
    L_425166_0: COVX(0x425166);
    /* 425166 fld st(4) */
    /* 425168 fmul dword ptr [ecx + 0x14] */
    const double t2185 = R(x[4] * (double)ldf(g + (uint32_t)(ecx + 0x14u)));
    /* 42516b fld dword ptr [ecx + 0x18] */
    const double t2186 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 42516e fmul st(3) */
    const double t2187 = R(t2186 * x[1]);
    /* 425170 fsubp st(1) */
    const double t2188 = R(t2185 - t2187);
    /* 425172 fld dword ptr [ecx + 0x1c] */
    const double t2189 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 425175 fmul st(2) */
    const double t2190 = R(t2189 * x[0]);
    /* 425177 faddp st(1) */
    const double t2191 = R(t2188 + t2190);
    /* 425179 fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2191);
    /* 42517d fld dword ptr [ecx + 0x18] */
    const double t2192 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 425180 fmul dword ptr [esp + 0xc] */
    const double t2193 = R(t2192 * (double)ldf(g + (uint32_t)(esp + 0xcu)));
    /* 425184 fld st(5) */
    /* 425186 fmul dword ptr [ecx + 0x10] */
    const double t2194 = R(x[4] * (double)ldf(g + (uint32_t)(ecx + 0x10u)));
    /* 425189 fsubp st(1) */
    const double t2195 = R(t2193 - t2194);
    /* 42518b fld dword ptr [ecx + 0x1c] */
    const double t2196 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 42518e fmul dword ptr [esp + 8] */
    const double t2197 = R(t2196 * (double)ldf(g + (uint32_t)(esp + 0x8u)));
    /* 425192 fsubp st(1) */
    const double t2198 = R(t2195 - t2197);
    /* 425194 fstp dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t2198);
    /* 425198 fld st(1) */
    /* 42519a fmul dword ptr [ecx + 0x10] */
    const double t2199 = R(x[1] * (double)ldf(g + (uint32_t)(ecx + 0x10u)));
    /* 42519d fld dword ptr [esp + 0xc] */
    const double t2200 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4251a1 fmul dword ptr [ecx + 0x14] */
    const double t2201 = R(t2200 * (double)ldf(g + (uint32_t)(ecx + 0x14u)));
    /* 4251a4 fsubp st(1) */
    const double t2202 = R(t2199 - t2201);
    /* 4251a6 fld dword ptr [ecx + 0x1c] */
    const double t2203 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 4251a9 fmul dword ptr [esp + 0x10] */
    const double t2204 = R(t2203 * (double)ldf(g + (uint32_t)(esp + 0x10u)));
    /* 4251ad faddp st(1) */
    const double t2205 = R(t2202 + t2204);
    /* 4251af fstp dword ptr [esp + 0x58] */
    stf(g + (uint32_t)(esp + 0x58u), (float)t2205);
    /* 4251b3 fld dword ptr [esp + 8] */
    const double t2206 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4251b7 fmul dword ptr [ecx + 0x14] */
    const double t2207 = R(t2206 * (double)ldf(g + (uint32_t)(ecx + 0x14u)));
    /* 4251ba fld st(1) */
    /* 4251bc fmul dword ptr [ecx + 0x10] */
    const double t2208 = R(x[0] * (double)ldf(g + (uint32_t)(ecx + 0x10u)));
    /* 4251bf fsubp st(1) */
    const double t2209 = R(t2207 - t2208);
    /* 4251c1 fld dword ptr [ecx + 0x18] */
    const double t2210 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4251c4 fmul dword ptr [esp + 0x10] */
    const double t2211 = R(t2210 * (double)ldf(g + (uint32_t)(esp + 0x10u)));
    /* 4251c8 fsubp st(1) */
    const double t2212 = R(t2209 - t2211);
    /* 4251ca fstp dword ptr [esp + 0x68] */
    stf(g + (uint32_t)(esp + 0x68u), (float)t2212);
    /* 4251ce fld st(1) */
    /* 4251d0 fmul dword ptr [ecx + 8] */
    const double t2213 = R(x[1] * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4251d3 fld st(5) */
    /* 4251d5 fmul dword ptr [ecx + 4] */
    const double t2214 = R(x[4] * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 4251d8 fsubp st(1) */
    const double t2215 = R(t2213 - t2214);
    /* 4251da fld st(1) */
    /* 4251dc fmul dword ptr [ecx + 0xc] */
    const double t2216 = R(x[0] * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 4251df fsubp st(1) */
    const double t2217 = R(t2215 - t2216);
    /* 4251e1 fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t2217);
    /* 4251e5 fld dword ptr [ecx] */
    const double t2218 = (double)ldf(g + (uint32_t)(ecx));
    /* 4251e7 fmulp st(5) */
    const double t2219 = R(x[4] * t2218);
    /* 4251e9 fld dword ptr [esp + 0xc] */
    const double t2220 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4251ed fld st(0) */
    /* 4251ef fmul dword ptr [ecx + 8] */
    const double t2221 = R(t2220 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4251f2 fsubp st(6) */
    const double t2222 = R(t2219 - t2221);
    /* 4251f4 fld dword ptr [esp + 8] */
    const double t2223 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4251f8 fmul dword ptr [ecx + 0xc] */
    const double t2224 = R(t2223 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 4251fb faddp st(6) */
    const double t2225 = R(t2222 + t2224);
    /* 4251fd fxch st(5) */
    /* 4251ff fstp dword ptr [esp + 0x4c] */
    stf(g + (uint32_t)(esp + 0x4cu), (float)t2225);
    /* 425203 fld dword ptr [ecx + 4] */
    const double t2226 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 425206 fmulp st(5) */
    const double t2227 = R(t2220 * t2226);
    /* 425208 fld dword ptr [ecx] */
    const double t2228 = (double)ldf(g + (uint32_t)(ecx));
    /* 42520a fmulp st(2) */
    const double t2229 = R(x[1] * t2228);
    /* 42520c fxch st(4) */
    /* 42520e fsubrp st(1) */
    const double t2230 = R(t2227 - t2229);
    /* 425210 fld dword ptr [esp + 0x10] */
    const double t2231 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 425214 fld st(0) */
    /* 425216 fmul dword ptr [ecx + 0xc] */
    const double t2232 = R(t2231 * (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 425219 fsubp st(2) */
    const double t2233 = R(t2230 - t2232);
    /* 42521b fxch st(1) */
    /* 42521d fstp dword ptr [esp + 0x5c] */
    stf(g + (uint32_t)(esp + 0x5cu), (float)t2233);
    /* 425221 fld dword ptr [ecx] */
    const double t2234 = (double)ldf(g + (uint32_t)(ecx));
    /* 425223 fmulp st(4) */
    const double t2235 = R(x[0] * t2234);
    /* 425225 fld dword ptr [esp + 8] */
    const double t2236 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 425229 fmul dword ptr [ecx + 4] */
    const double t2237 = R(t2236 * (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 42522c fsubp st(4) */
    const double t2238 = R(t2235 - t2237);
    /* 42522e fmul dword ptr [ecx + 8] */
    const double t2239 = R(t2231 * (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 425231 faddp st(3) */
    const double t2240 = R(t2238 + t2239);
    /* 425233 fxch st(2) */
    /* 425235 fstp dword ptr [esp + 0x6c] */
    stf(g + (uint32_t)(esp + 0x6cu), (float)t2240);
    /* 425239 fld dword ptr [ecx + 0x34] */
    const double t2241 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 42523c fld dword ptr [esp + 0x14] */
    const double t2242 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 425240 fld st(0) */
    /* 425242 fmulp st(2) */
    const double t2243 = R(t2241 * t2242);
    /* 425244 fld dword ptr [ecx + 0x38] */
    const double t2244 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 425247 fld dword ptr [esp + 0x1c] */
    const double t2245 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 42524b fld st(0) */
    /* 42524d fmulp st(2) */
    const double t2246 = R(t2244 * t2245);
    /* 42524f fxch st(3) */
    /* 425251 fsubrp st(1) */
    const double t2247 = R(t2243 - t2246);
    /* 425253 fld dword ptr [ecx + 0x3c] */
    const double t2248 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 425256 fld dword ptr [esp + 0x20] */
    const double t2249 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 42525a fld st(0) */
    /* 42525c fmulp st(2) */
    const double t2250 = R(t2248 * t2249);
    /* 42525e fxch st(2) */
    /* 425260 faddp st(1) */
    const double t2251 = R(t2250 + t2247);
    /* 425262 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t2251);
    /* 425266 fld dword ptr [ecx + 0x38] */
    const double t2252 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 425269 fld dword ptr [esp + 0x24] */
    const double t2253 = (double)ldf(g + (uint32_t)(esp + 0x24u));
    /* 42526d fld st(0) */
    /* 42526f fmulp st(2) */
    const double t2254 = R(t2252 * t2253);
    /* 425271 fld dword ptr [ecx + 0x30] */
    const double t2255 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 425274 fmulp st(4) */
    const double t2256 = R(t2242 * t2255);
    /* 425276 fxch st(1) */
    /* 425278 fsubrp st(3) */
    const double t2257 = R(t2254 - t2256);
    /* 42527a fld dword ptr [ecx + 0x3c] */
    const double t2258 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 42527d fmul st(5) */
    const double t2259 = R(t2258 * x[3]);
    /* 42527f fsubp st(3) */
    const double t2260 = R(t2257 - t2259);
    /* 425281 fxch st(2) */
    /* 425283 fstp dword ptr [esp + 0x50] */
    stf(g + (uint32_t)(esp + 0x50u), (float)t2260);
    /* 425287 fld st(2) */
    /* 425289 fmul dword ptr [ecx + 0x30] */
    const double t2261 = R(t2245 * (double)ldf(g + (uint32_t)(ecx + 0x30u)));
    /* 42528c fld dword ptr [ecx + 0x34] */
    const double t2262 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 42528f fmul st(3) */
    const double t2263 = R(t2262 * t2253);
    /* 425291 fsubp st(1) */
    const double t2264 = R(t2261 - t2263);
    /* 425293 fld dword ptr [ecx + 0x3c] */
    const double t2265 = (double)ldf(g + (uint32_t)(ecx + 0x3cu));
    /* 425296 fmul st(6) */
    const double t2266 = R(t2265 * x[2]);
    /* 425298 faddp st(1) */
    const double t2267 = R(t2264 + t2266);
    /* 42529a fstp dword ptr [esp + 0x60] */
    stf(g + (uint32_t)(esp + 0x60u), (float)t2267);
    /* 42529e fld dword ptr [ecx + 0x34] */
    const double t2268 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4252a1 fmul st(4) */
    const double t2269 = R(t2268 * x[3]);
    /* 4252a3 fld st(1) */
    /* 4252a5 fmul dword ptr [ecx + 0x30] */
    const double t2270 = R(t2249 * (double)ldf(g + (uint32_t)(ecx + 0x30u)));
    /* 4252a8 fsubp st(1) */
    const double t2271 = R(t2269 - t2270);
    /* 4252aa fld dword ptr [ecx + 0x38] */
    const double t2272 = (double)ldf(g + (uint32_t)(ecx + 0x38u));
    /* 4252ad fmul st(6) */
    const double t2273 = R(t2272 * x[2]);
    /* 4252af fsubp st(1) */
    const double t2274 = R(t2271 - t2273);
    /* 4252b1 fstp dword ptr [esp + 0x70] */
    stf(g + (uint32_t)(esp + 0x70u), (float)t2274);
    /* 4252b5 fld st(2) */
    /* 4252b7 fmul dword ptr [ecx + 0x28] */
    const double t2275 = R(t2245 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 4252ba fld dword ptr [esp + 0x14] */
    const double t2276 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4252be fmul dword ptr [ecx + 0x24] */
    const double t2277 = R(t2276 * (double)ldf(g + (uint32_t)(ecx + 0x24u)));
    /* 4252c1 fsubp st(1) */
    const double t2278 = R(t2275 - t2277);
    /* 4252c3 fld st(1) */
    /* 4252c5 fmul dword ptr [ecx + 0x2c] */
    const double t2279 = R(t2249 * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 4252c8 fsubp st(1) */
    const double t2280 = R(t2278 - t2279);
    /* 4252ca fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t2280);
    /* 4252ce fld dword ptr [ecx + 0x20] */
    const double t2281 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4252d1 fmul dword ptr [esp + 0x14] */
    const double t2282 = R(t2281 * (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 4252d5 fld st(2) */
    /* 4252d7 fmul dword ptr [ecx + 0x28] */
    const double t2283 = R(t2253 * (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 4252da fsubp st(1) */
    const double t2284 = R(t2282 - t2283);
    /* 4252dc fld st(4) */
    /* 4252de fmul dword ptr [ecx + 0x2c] */
    const double t2285 = R(x[3] * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 4252e1 faddp st(1) */
    const double t2286 = R(t2284 + t2285);
    /* 4252e3 fstp dword ptr [esp + 0x54] */
    stf(g + (uint32_t)(esp + 0x54u), (float)t2286);
    /* 4252e7 fld dword ptr [ecx + 0x24] */
    const double t2287 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4252ea fmulp st(2) */
    const double t2288 = R(t2253 * t2287);
    /* 4252ec fld dword ptr [ecx + 0x20] */
    const double t2289 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4252ef fmulp st(3) */
    const double t2290 = R(t2245 * t2289);
    /* 4252f1 fxch st(1) */
    /* 4252f3 fsubrp st(2) */
    const double t2291 = R(t2288 - t2290);
    /* 4252f5 fld st(3) */
    /* 4252f7 fmul dword ptr [ecx + 0x2c] */
    const double t2292 = R(x[2] * (double)ldf(g + (uint32_t)(ecx + 0x2cu)));
    /* 4252fa fsubp st(2) */
    const double t2293 = R(t2291 - t2292);
    /* 4252fc fxch st(1) */
    /* 4252fe fstp dword ptr [esp + 0x64] */
    stf(g + (uint32_t)(esp + 0x64u), (float)t2293);
    /* 425302 fmul dword ptr [ecx + 0x20] */
    const double t2294 = R(t2249 * (double)ldf(g + (uint32_t)(ecx + 0x20u)));
    /* 425305 fld dword ptr [ecx + 0x24] */
    const double t2295 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 425308 fmulp st(2) */
    const double t2296 = R(x[3] * t2295);
    /* 42530a fsubrp st(1) */
    const double t2297 = R(t2294 - t2296);
    /* 42530c fld dword ptr [ecx + 0x28] */
    const double t2298 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 42530f fmulp st(2) */
    const double t2299 = R(x[2] * t2298);
    /* 425311 faddp st(1) */
    const double t2300 = R(t2299 + t2297);
    /* 425313 fstp dword ptr [esp + 0x74] */
    stf(g + (uint32_t)(esp + 0x74u), (float)t2300);
    /* 425317 fld dword ptr [esp + 0x28] */
    const double t2301 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 42531b push ecx */
    const uint32_t t2302 = ecx;
    esp -= 4; wr32(g + esp, t2302);
    /* 42531c fld1  */
    /* 42531e lea eax, [esp + 0x3c] */
    eax = (uint32_t)(esp + 0x3cu);
    /* 425322 fdivrp st(1) */
    const double t2303 = R(1.0 / t2301);
    /* 425324 fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2303);
    /* 425328 fld dword ptr [esp + 0x38] */
    const double t2304 = (double)ldf(g + (uint32_t)(esp + 0x38u));
    /* 42532c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t2304);
    /* 42532f call 0x425350 */
    esp -= 4; wr32(g + esp, 0x425334u);
    goto L_425350_0;
    L_425146_0: COVX(0x425146);
    /* 425146 fstp st(4) */
    /* 425148 mov esi, 0x1af1a50 */
    esi = 0x1af1a50u;
    /* 42514d fstp st(1) */
    /* 42514f mov ecx, 0x10 */
    ecx = 0x10u;
    /* 425154 fstp st(0) */
    /* 425156 mov edi, ebx */
    edi = ebx;
    /* 425158 fstp st(0) */
    /* 42515a mov eax, ebx */
    eax = ebx;
    /* 42515c fstp st(0) */
    /* 42515e rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 425160 pop edi */
    const uint32_t t2305 = rd32(g + esp);
    esp += 4;
    edi = t2305;
    /* 425161 pop esi */
    const uint32_t t2306 = rd32(g + esp);
    esp += 4;
    esi = t2306;
    /* 425162 add esp, 0x74 */
    const uint32_t t2307 = (uint32_t)(esp + 0x74u);
    esp = t2307;
    /* 425165 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0467_0: COVX(0x4f0467);
    /* 4f0467 fld dword ptr [esp + 0x14] */
    const double t2308 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4f046b fld dword ptr [esi + 4] */
    const double t2309 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4f046e fcomp st(1) */
    fccv = cmpcc(t2309, t2308);
    /* 4f0470 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f0472 test ah, 5 */
    /* 4f0475 jnp 0x4f044f */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2308; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f044f_0;
    }
    { const double n0_ = t2308; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f0477_0;
    L_4edffd_0: COVX(0x4edffd);
    /* 4edffd lea eax, [esi + 2] */
    eax = (uint32_t)(esi + 0x2u);
    /* 4ee000 cmp edx, eax */
    const uint32_t t2310 = edx;
    const uint32_t t2311 = eax;
    /* 4ee002 je 0x4ee092 */
    if (t2310 == t2311) {
    fl_z = (uint32_t)t2310 == (uint32_t)t2311; fl_s = ((int32_t)(uint32_t)(t2310 - t2311) < 0);
    goto L_4ee092_0;
    }
    fl_z = (uint32_t)t2310 == (uint32_t)t2311; fl_s = ((int32_t)(uint32_t)(t2310 - t2311) < 0);
    fl_a = t2310; fl_b = t2311;
    goto L_4ee008_0;
    L_4edf73_0: COVX(0x4edf73);
    /* 4edf73 fld dword ptr [esp + 8] */
    const double t2312 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4edf77 fld dword ptr [ecx + 0x20] */
    const double t2313 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4edf7a fcompp  */
    fccv = cmpcc(t2313, t2312);
    /* 4edf7c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf7e test ah, 0x41 */
    /* 4edf81 jne 0x4edf8a */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edf8a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edf83_0;
    L_4edef5_0: COVX(0x4edef5);
    /* 4edef5 fld dword ptr [esp + 0xc] */
    const double t2314 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4edef9 fld dword ptr [ecx + 0x18] */
    const double t2315 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4edefc fcompp  */
    fccv = cmpcc(t2315, t2314);
    /* 4edefe fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf00 test ah, 0x41 */
    /* 4edf03 jne 0x4edf0c */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edf0c_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edf05_0;
    L_4edeee_0: COVX(0x4edeee);
    /* 4edeee fld dword ptr [ecx + 0x14] */
    const double t2316 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 4edef1 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2316);
    goto L_4edef5_0;
    L_4ede7a_0: COVX(0x4ede7a);
    /* 4ede7a fld dword ptr [esp + 0x10] */
    const double t2317 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ede7e fld dword ptr [ecx + 0x10] */
    const double t2318 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4ede81 fcompp  */
    fccv = cmpcc(t2318, t2317);
    /* 4ede83 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede85 test ah, 0x41 */
    /* 4ede88 jne 0x4ede91 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ede91_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ede8a_0;
    L_4ede73_0: COVX(0x4ede73);
    /* 4ede73 fld dword ptr [ecx + 0xc] */
    const double t2319 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 4ede76 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2319);
    goto L_4ede7a_0;
    L_4eddfe_0: COVX(0x4eddfe);
    /* 4eddfe fld dword ptr [esp + 0x14] */
    const double t2320 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ede02 fld dword ptr [ecx - 4] */
    const double t2321 = (double)ldf(g + (uint32_t)(ecx + 0xfffffffcu));
    /* 4ede05 fcompp  */
    fccv = cmpcc(t2321, t2320);
    /* 4ede07 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede09 test ah, 5 */
    /* 4ede0c jp 0x4ede15 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ede15_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ede0e_0;
    L_4eddf7_0: COVX(0x4eddf7);
    /* 4eddf7 fld dword ptr [ecx + 4] */
    const double t2322 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4eddfa fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2322);
    goto L_4eddfe_0;
    L_47cfea_0: COVX(0x47cfea);
    /* 47cfea cmp dword ptr [0x171caac], 1 */
    const uint32_t t2323 = rd32(g + (uint32_t)(0x171caacu));
    const uint32_t t2324 = 0x1u;
    /* 47cff1 jne 0x47d143 */
    if (t2323 != t2324) {
    fl_z = (uint32_t)t2323 == (uint32_t)t2324; fl_s = ((int32_t)(uint32_t)(t2323 - t2324) < 0);
    goto L_47d143_0;
    }
    fl_z = (uint32_t)t2323 == (uint32_t)t2324; fl_s = ((int32_t)(uint32_t)(t2323 - t2324) < 0);
    fl_a = t2323; fl_b = t2324;
    goto L_47cff7_0;
    L_47cfe5_0: COVX(0x47cfe5);
    /* 47cfe5 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_47cfea_0;
    L_47cdc5_0: COVX(0x47cdc5);
    /* 47cdc5 mov eax, dword ptr [esi] */
    eax = rd32(g + (uint32_t)(esi));
    /* 47cdc7 mov edi, dword ptr [esi + 4] */
    edi = rd32(g + (uint32_t)(esi + 0x4u));
    /* 47cdca test eax, 0x2002 */
    const uint32_t t2325 = (eax & 0x2002u);
    /* 47cdcf je 0x47cdea */
    if (t2325 == 0) {
    fl_z = t2325 == 0; fl_s = ((int32_t)t2325 < 0);
    fl_r = t2325;
    goto L_47cdea_0;
    }
    fl_z = t2325 == 0; fl_s = ((int32_t)t2325 < 0);
    fl_r = t2325;
    goto L_47cdd1_0;
    L_48bdca_0: COVX(0x48bdca);
    /* 48bdca mov ecx, dword ptr [ecx] */
    ecx = rd32(g + (uint32_t)(ecx));
    /* 48bdcc xor edi, edi */
    edi = 0u;
    /* 48bdce cmp ecx, edi */
    const uint32_t t2326 = ecx;
    const uint32_t t2327 = edi;
    /* 48bdd0 jne 0x48bb5f */
    if (t2326 != t2327) {
    fl_z = (uint32_t)t2326 == (uint32_t)t2327; fl_s = ((int32_t)(uint32_t)(t2326 - t2327) < 0);
    goto L_48bb5f_0;
    }
    fl_z = (uint32_t)t2326 == (uint32_t)t2327; fl_s = ((int32_t)(uint32_t)(t2326 - t2327) < 0);
    fl_a = t2326; fl_b = t2327;
    goto L_48bdd6_0;
    L_48bb74_0: COVX(0x48bb74);
    /* 48bb74 mov edx, dword ptr [0x1a5a2dc] */
    edx = rd32(g + (uint32_t)(0x1a5a2dcu));
    /* 48bb7a mov esi, dword ptr [ecx + 8] */
    esi = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 48bb7d add edx, 4 */
    const uint32_t t2328 = (uint32_t)(edx + 0x4u);
    edx = t2328;
    fl_z = t2328 == 0; fl_s = ((int32_t)t2328 < 0);
    goto L_48bb80_0;
    L_4efc2c_0: COVX(0x4efc2c);
    /* 4efc2c mov dword ptr [edx + 0x138], 0xffffffff */
    wr32(g + (uint32_t)(edx + 0x138u), 0xffffffffu);
    /* 4efc36 xor eax, eax */
    eax = 0u;
    /* 4efc38 pop edi */
    const uint32_t t2329 = rd32(g + esp);
    esp += 4;
    edi = t2329;
    /* 4efc39 pop esi */
    const uint32_t t2330 = rd32(g + esp);
    esp += 4;
    esi = t2330;
    /* 4efc3a pop ebp */
    const uint32_t t2331 = rd32(g + esp);
    esp += 4;
    ebp = t2331;
    /* 4efc3b pop ebx */
    const uint32_t t2332 = rd32(g + esp);
    esp += 4;
    ebx = t2332;
    /* 4efc3c add esp, 0x90 */
    const uint32_t t2333 = (uint32_t)(esp + 0x90u);
    esp = t2333;
    /* 4efc42 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efc43_0: COVX(0x4efc43);
    /* 4efc43 mov ebx, dword ptr [esp + 0x8c] */
    ebx = rd32(g + (uint32_t)(esp + 0x8cu));
    /* 4efc4a mov eax, dword ptr [0x1a5a794] */
    eax = rd32(g + (uint32_t)(0x1a5a794u));
    /* 4efc4f mov edx, ebx */
    edx = ebx;
    /* 4efc51 imul edx, edx, 0x7c */
    const uint32_t t2334 = (uint32_t)(edx * 0x7cu);
    edx = t2334;
    /* 4efc54 fld dword ptr [edx + eax + 0x58] */
    const double t2335 = (double)ldf(g + (uint32_t)(edx + eax + 0x58u));
    /* 4efc58 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t2335);
    /* 4efc5c fld dword ptr [edx + eax + 0x5c] */
    const double t2336 = (double)ldf(g + (uint32_t)(edx + eax + 0x5cu));
    /* 4efc60 fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2336);
    /* 4efc64 fld dword ptr [edx + eax + 0x60] */
    const double t2337 = (double)ldf(g + (uint32_t)(edx + eax + 0x60u));
    /* 4efc68 fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t2337);
    /* 4efc6c fld dword ptr [edx + eax + 8] */
    const double t2338 = (double)ldf(g + (uint32_t)(edx + eax + 0x8u));
    /* 4efc70 lea edi, [edx + eax] */
    edi = (uint32_t)(edx + eax);
    /* 4efc73 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t2338);
    /* 4efc77 lea esi, [esp + 0x40] */
    esi = (uint32_t)(esp + 0x40u);
    /* 4efc7b fld dword ptr [edi + 0xc] */
    const double t2339 = (double)ldf(g + (uint32_t)(edi + 0xcu));
    /* 4efc7e fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t2339);
    /* 4efc82 fld dword ptr [edi + 0x10] */
    const double t2340 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 4efc85 fstp dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t2340);
    /* 4efc89 call 0x77f3a0 */
    esp -= 4; wr32(g + esp, 0x4efc8eu);
    goto L_77f3a0_0;
    L_4efd22_0: COVX(0x4efd22);
    /* 4efd22 mov dword ptr [edx + 0x138], ecx */
    wr32(g + (uint32_t)(edx + 0x138u), ecx);
    goto L_4efd28_0;
    L_4ef8f7_0: COVX(0x4ef8f7);
    /* 4ef8f7 cmp ecx, dword ptr [edx + 0x138] */
    const uint32_t t2341 = ecx;
    const uint32_t t2342 = rd32(g + (uint32_t)(edx + 0x138u));
    /* 4ef8fd je 0x4efbf2 */
    if (t2341 == t2342) {
    fl_z = (uint32_t)t2341 == (uint32_t)t2342; fl_s = ((int32_t)(uint32_t)(t2341 - t2342) < 0);
    goto L_4efbf2_0;
    }
    fl_z = (uint32_t)t2341 == (uint32_t)t2342; fl_s = ((int32_t)(uint32_t)(t2341 - t2342) < 0);
    fl_a = t2341; fl_b = t2342;
    goto L_4ef903_0;
    L_4efdb7_0: COVX(0x4efdb7);
    /* 4efdb7 mov eax, ebx */
    eax = ebx;
    /* 4efdb9 pop edi */
    const uint32_t t2343 = rd32(g + esp);
    esp += 4;
    edi = t2343;
    /* 4efdba pop ebx */
    const uint32_t t2344 = rd32(g + esp);
    esp += 4;
    ebx = t2344;
    /* 4efdbb add esp, 0x1c */
    const uint32_t t2345 = (uint32_t)(esp + 0x1cu);
    esp = t2345;
    /* 4efdbe ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef620_0: COVX(0x4ef620);
    /* 4ef620 sub esp, 0x14 */
    const uint32_t t2346 = (uint32_t)(esp - 0x14u);
    const uint32_t t2347 = esp;
    esp = t2346;
    /* 4ef623 push ebx */
    const uint32_t t2348 = ebx;
    esp -= 4; wr32(g + esp, t2348);
    /* 4ef624 push ebp */
    const uint32_t t2349 = ebp;
    esp -= 4; wr32(g + esp, t2349);
    /* 4ef625 xor eax, eax */
    eax = 0u;
    /* 4ef627 push esi */
    const uint32_t t2350 = esi;
    esp -= 4; wr32(g + esp, t2350);
    /* 4ef628 push edi */
    const uint32_t t2351 = edi;
    esp -= 4; wr32(g + esp, t2351);
    /* 4ef629 mov dword ptr [esp + 0x14], 0 */
    wr32(g + (uint32_t)(esp + 0x14u), 0x0u);
    /* 4ef631 cmp ax, word ptr [0x1dcfd68] */
    const uint32_t t2352 = (eax & 0xFFFFu);
    const uint32_t t2353 = rd16z(g + (uint32_t)(0x1dcfd68u));
    /* 4ef638 jae 0x4ef73d */
    if ((uint16_t)t2352 >= (uint16_t)t2353) {
    fl_z = (uint16_t)t2352 == (uint16_t)t2353; fl_s = ((int16_t)(uint16_t)(t2352 - t2353) < 0);
    goto L_4ef73d_0;
    }
    fl_z = (uint16_t)t2352 == (uint16_t)t2353; fl_s = ((int16_t)(uint16_t)(t2352 - t2353) < 0);
    fl_a = t2352; fl_b = t2353;
    goto L_4ef63e_0;
    L_425350_0: COVX(0x425350);
    /* 425350 fld dword ptr [esp + 4] */
    const double t2354 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 425354 lea ecx, [eax + 8] */
    ecx = (uint32_t)(eax + 0x8u);
    /* 425357 mov edx, 2 */
    edx = 0x2u;
    { const double n0_ = t2354; x[0] = n0_; }
    goto L_42535c_0;
    L_425334_0: COVX(0x425334);
    /* 425334 mov esi, eax */
    esi = eax;
    /* 425336 mov ecx, 0x10 */
    ecx = 0x10u;
    /* 42533b mov edi, ebx */
    edi = ebx;
    /* 42533d rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 42533f pop edi */
    const uint32_t t2355 = rd32(g + esp);
    esp += 4;
    edi = t2355;
    /* 425340 mov eax, ebx */
    eax = ebx;
    /* 425342 pop esi */
    const uint32_t t2356 = rd32(g + esp);
    esp += 4;
    esi = t2356;
    /* 425343 add esp, 0x74 */
    const uint32_t t2357 = (uint32_t)(esp + 0x74u);
    esp = t2357;
    /* 425346 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4f0477_0: COVX(0x4f0477);
    /* 4f0477 fld dword ptr [esi + 4] */
    const double t2358 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4f047a fchs  */
    const double t2359 = -t2358;
    /* 4f047c fcompp  */
    fccv = cmpcc(t2359, x[0]);
    /* 4f047e fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f0480 test ah, 0x41 */
    /* 4f0483 je 0x4f0451 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4f0451_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4f0485_0;
    L_4ee092_0: COVX(0x4ee092);
    /* 4ee092 add esi, 5 */
    const uint32_t t2360 = (uint32_t)(esi + 0x5u);
    esi = t2360;
    /* 4ee095 lea eax, [esi - 2] */
    eax = (uint32_t)(esi + 0xfffffffeu);
    /* 4ee098 add ecx, 0x3c */
    const uint32_t t2361 = (uint32_t)(ecx + 0x3cu);
    ecx = t2361;
    /* 4ee09b cmp eax, 0xa */
    const uint32_t t2362 = eax;
    const uint32_t t2363 = 0xau;
    /* 4ee09e jl 0x4eddb0 */
    if ((int32_t)t2362 < (int32_t)t2363) {
    fl_z = (uint32_t)t2362 == (uint32_t)t2363; fl_s = ((int32_t)(uint32_t)(t2362 - t2363) < 0);
    goto L_4eddb0_0;
    }
    fl_z = (uint32_t)t2362 == (uint32_t)t2363; fl_s = ((int32_t)(uint32_t)(t2362 - t2363) < 0);
    fl_a = t2362; fl_b = t2363;
    goto L_4ee0a4_0;
    L_4ee008_0: COVX(0x4ee008);
    /* 4ee008 fld dword ptr [esp + 8] */
    const double t2364 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4ee00c fld dword ptr [ecx + 0x2c] */
    const double t2365 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 4ee00f fcompp  */
    fccv = cmpcc(t2365, t2364);
    /* 4ee011 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee013 test ah, 0x41 */
    /* 4ee016 jne 0x4ee01f */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ee01f_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee018_0;
    L_4edf8a_0: COVX(0x4edf8a);
    /* 4edf8a fld dword ptr [esp + 0xc] */
    const double t2366 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4edf8e fld dword ptr [ecx + 0x24] */
    const double t2367 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4edf91 fcompp  */
    fccv = cmpcc(t2367, t2366);
    /* 4edf93 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf95 test ah, 0x41 */
    /* 4edf98 jne 0x4edfa1 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edfa1_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edf9a_0;
    L_4edf83_0: COVX(0x4edf83);
    /* 4edf83 fld dword ptr [ecx + 0x20] */
    const double t2368 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4edf86 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2368);
    goto L_4edf8a_0;
    L_4edf0c_0: COVX(0x4edf0c);
    /* 4edf0c fld dword ptr [esp + 0x10] */
    const double t2369 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4edf10 fld dword ptr [ecx + 0x1c] */
    const double t2370 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 4edf13 fcompp  */
    fccv = cmpcc(t2370, t2369);
    /* 4edf15 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf17 test ah, 0x41 */
    /* 4edf1a jne 0x4edf23 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edf23_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edf1c_0;
    L_4edf05_0: COVX(0x4edf05);
    /* 4edf05 fld dword ptr [ecx + 0x18] */
    const double t2371 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4edf08 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2371);
    goto L_4edf0c_0;
    L_4ede91_0: COVX(0x4ede91);
    /* 4ede91 fld dword ptr [esp + 0x14] */
    const double t2372 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ede95 fld dword ptr [ecx + 8] */
    const double t2373 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4ede98 fcompp  */
    fccv = cmpcc(t2373, t2372);
    /* 4ede9a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede9c test ah, 5 */
    /* 4ede9f jp 0x4edea8 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edea8_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edea1_0;
    L_4ede8a_0: COVX(0x4ede8a);
    /* 4ede8a fld dword ptr [ecx + 0x10] */
    const double t2374 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4ede8d fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2374);
    goto L_4ede91_0;
    L_4ede15_0: COVX(0x4ede15);
    /* 4ede15 fld dword ptr [esp + 0x18] */
    const double t2375 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ede19 fld dword ptr [ecx] */
    const double t2376 = (double)ldf(g + (uint32_t)(ecx));
    /* 4ede1b fcompp  */
    fccv = cmpcc(t2376, t2375);
    /* 4ede1d fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede1f test ah, 5 */
    /* 4ede22 jp 0x4ede2a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ede2a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ede24_0;
    L_4ede0e_0: COVX(0x4ede0e);
    /* 4ede0e fld dword ptr [ecx - 4] */
    const double t2377 = (double)ldf(g + (uint32_t)(ecx + 0xfffffffcu));
    /* 4ede11 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2377);
    goto L_4ede15_0;
    L_47d143_0: COVX(0x47d143);
    /* 47d143 fstp st(2) */
    /* 47d145 fstp st(1) */
    /* 47d147 fstp st(0) */
    goto L_47d149_0;
    L_47cff7_0: COVX(0x47cff7);
    /* 47cff7 xor ebx, ebx */
    ebx = 0u;
    /* 47cff9 cmp dword ptr [0x19459dc], ebx */
    const uint32_t t2378 = rd32(g + (uint32_t)(0x19459dcu));
    const uint32_t t2379 = ebx;
    /* 47cfff je 0x47d143 */
    if (t2378 == t2379) {
    fl_z = (uint32_t)t2378 == (uint32_t)t2379; fl_s = ((int32_t)(uint32_t)(t2378 - t2379) < 0);
    goto L_47d143_0;
    }
    fl_z = (uint32_t)t2378 == (uint32_t)t2379; fl_s = ((int32_t)(uint32_t)(t2378 - t2379) < 0);
    fl_a = t2378; fl_b = t2379;
    goto L_47d005_0;
    L_47cdea_0: COVX(0x47cdea);
    /* 47cdea test eax, 0x10000000 */
    const uint32_t t2380 = (eax & 0x10000000u);
    /* 47cdef jne 0x47ce23 */
    if (t2380 != 0) {
    fl_z = t2380 == 0; fl_s = ((int32_t)t2380 < 0);
    fl_r = t2380;
    goto L_47ce23_0;
    }
    fl_z = t2380 == 0; fl_s = ((int32_t)t2380 < 0);
    fl_r = t2380;
    goto L_47cdf1_0;
    L_47cdd1_0: COVX(0x47cdd1);
    /* 47cdd1 mov eax, dword ptr [edi + 4] */
    eax = rd32(g + (uint32_t)(edi + 0x4u));
    /* 47cdd4 fld st(1) */
    /* 47cdd6 fld dword ptr [eax + 0x18] */
    const double t2381 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 47cdd9 fadd dword ptr [edi + 8] */
    const double t2382 = R(t2381 + (double)ldf(g + (uint32_t)(edi + 0x8u)));
    /* 47cddc fsubp st(1) */
    const double t2383 = R(x[1] - t2382);
    /* 47cdde fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2383);
    /* 47cde2 fld dword ptr [0x8af004] */
    const double t2384 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 47cde8 jmp 0x47ce0c */
    { const double n0_ = t2384; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_47ce0c_0;
    L_48bdd6_0: COVX(0x48bdd6);
    /* 48bdd6 pop edi */
    const uint32_t t2385 = rd32(g + esp);
    esp += 4;
    edi = t2385;
    /* 48bdd7 fstp st(1) */
    /* 48bdd9 pop esi */
    const uint32_t t2386 = rd32(g + esp);
    esp += 4;
    esi = t2386;
    /* 48bdda fstp st(0) */
    /* 48bddc mov eax, ebp */
    eax = ebp;
    /* 48bdde pop ebp */
    const uint32_t t2387 = rd32(g + esp);
    esp += 4;
    ebp = t2387;
    /* 48bddf pop ebx */
    const uint32_t t2388 = rd32(g + esp);
    esp += 4;
    ebx = t2388;
    /* 48bde0 add esp, 0x10 */
    const uint32_t t2389 = (uint32_t)(esp + 0x10u);
    esp = t2389;
    /* 48bde3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_48bb80_0: COVX(0x48bb80);
    /* 48bb80 cmp dword ptr [edx], esi */
    const uint32_t t2390 = rd32(g + (uint32_t)(edx));
    const uint32_t t2391 = esi;
    /* 48bb82 je 0x48bb91 */
    if (t2390 == t2391) {
    fl_z = (uint32_t)t2390 == (uint32_t)t2391; fl_s = ((int32_t)(uint32_t)(t2390 - t2391) < 0);
    fl_a = t2390; fl_b = t2391;
    goto L_48bb91_0;
    }
    fl_z = (uint32_t)t2390 == (uint32_t)t2391; fl_s = ((int32_t)(uint32_t)(t2390 - t2391) < 0);
    fl_a = t2390; fl_b = t2391;
    goto L_48bb84_0;
    L_77f3a0_0: COVX(0x77f3a0);
    /* 77f3a0 push ebp */
    const uint32_t t2392 = ebp;
    esp -= 4; wr32(g + esp, t2392);
    /* 77f3a1 mov ebp, esp */
    ebp = esp;
    /* 77f3a3 and esp, 0xfffffff8 */
    const uint32_t t2393 = (uint32_t)(esp & 0xfffffff8u);
    esp = t2393;
    /* 77f3a6 fld dword ptr [esi + 4] */
    const double t2394 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 77f3a9 sub esp, 8 */
    const uint32_t t2395 = (uint32_t)(esp - 0x8u);
    const uint32_t t2396 = esp;
    esp = t2395;
    /* 77f3ac fld dword ptr [esi] */
    const double t2397 = (double)ldf(g + (uint32_t)(esi));
    /* 77f3ae fld dword ptr [esi + 8] */
    const double t2398 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 77f3b1 fld st(1) */
    /* 77f3b3 fmulp st(2) */
    const double t2399 = R(t2397 * t2397);
    /* 77f3b5 fld st(2) */
    /* 77f3b7 fmulp st(3) */
    const double t2400 = R(t2394 * t2394);
    /* 77f3b9 fxch st(1) */
    /* 77f3bb faddp st(2) */
    const double t2401 = R(t2400 + t2399);
    /* 77f3bd fmul st(0), st(0) */
    const double t2402 = R(t2398 * t2398);
    /* 77f3bf faddp st(1) */
    const double t2403 = R(t2401 + t2402);
    /* 77f3c1 fldz  */
    /* 77f3c3 fcom st(1) */
    fccv = cmpcc(0.0, t2403);
    /* 77f3c5 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77f3c7 test ah, 5 */
    /* 77f3ca jp 0x77f3d0 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = 0.0; const double n1_ = t2403; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_77f3d0_0;
    }
    { const double n0_ = 0.0; const double n1_ = t2403; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_77f3cc_0;
    L_4efc8e_0: COVX(0x4efc8e);
    /* 4efc8e fstp st(0) */
    /* 4efc90 mov esi, dword ptr [esp + 0x9c] */
    esi = rd32(g + (uint32_t)(esp + 0x9cu));
    /* 4efc97 fld dword ptr [esp + 0x40] */
    const double t2404 = (double)ldf(g + (uint32_t)(esp + 0x40u));
    /* 4efc9b mov ecx, dword ptr [esp + 0x40] */
    ecx = rd32(g + (uint32_t)(esp + 0x40u));
    /* 4efc9f fld dword ptr [esp + 0x5c] */
    const double t2405 = (double)ldf(g + (uint32_t)(esp + 0x5cu));
    /* 4efca3 mov edx, dword ptr [esp + 0x44] */
    edx = rd32(g + (uint32_t)(esp + 0x44u));
    /* 4efca7 fld st(0) */
    /* 4efca9 mov eax, dword ptr [esp + 0x48] */
    eax = rd32(g + (uint32_t)(esp + 0x48u));
    /* 4efcad fmulp st(2) */
    const double t2406 = R(t2404 * t2405);
    /* 4efcaf mov ebp, dword ptr [esp + 0xac] */
    ebp = rd32(g + (uint32_t)(esp + 0xacu));
    /* 4efcb6 fld dword ptr [esp + 0x34] */
    const double t2407 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 4efcba mov dword ptr [esi + 0x24], ecx */
    wr32(g + (uint32_t)(esi + 0x24u), ecx);
    /* 4efcbd mov ecx, dword ptr [esp + 0xa8] */
    ecx = rd32(g + (uint32_t)(esp + 0xa8u));
    /* 4efcc4 faddp st(2) */
    const double t2408 = R(t2406 + t2407);
    /* 4efcc6 mov dword ptr [esi + 0x28], edx */
    wr32(g + (uint32_t)(esi + 0x28u), edx);
    /* 4efcc9 fxch st(1) */
    /* 4efccb mov dword ptr [esi + 0x2c], eax */
    wr32(g + (uint32_t)(esi + 0x2cu), eax);
    /* 4efcce lea edx, [ebp + 0x20] */
    edx = (uint32_t)(ebp + 0x20u);
    /* 4efcd1 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t2408);
    /* 4efcd5 lea eax, [esp + 0x34] */
    eax = (uint32_t)(esp + 0x34u);
    /* 4efcd9 fld dword ptr [esp + 0x44] */
    const double t2409 = (double)ldf(g + (uint32_t)(esp + 0x44u));
    /* 4efcdd fmul st(1) */
    const double t2410 = R(t2409 * t2405);
    /* 4efcdf fadd dword ptr [esp + 0x38] */
    const double t2411 = R(t2410 + (double)ldf(g + (uint32_t)(esp + 0x38u)));
    /* 4efce3 fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2411);
    /* 4efce7 fmul dword ptr [esp + 0x48] */
    const double t2412 = R(t2405 * (double)ldf(g + (uint32_t)(esp + 0x48u)));
    /* 4efceb fadd dword ptr [esp + 0x3c] */
    const double t2413 = R(t2412 + (double)ldf(g + (uint32_t)(esp + 0x3cu)));
    /* 4efcef fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t2413);
    /* 4efcf3 call 0x780310 */
    esp -= 4; wr32(g + esp, 0x4efcf8u);
    goto L_780310_0;
    L_4efd28_0: COVX(0x4efd28);
    /* 4efd28 pop edi */
    const uint32_t t2414 = rd32(g + esp);
    esp += 4;
    edi = t2414;
    /* 4efd29 pop esi */
    const uint32_t t2415 = rd32(g + esp);
    esp += 4;
    esi = t2415;
    /* 4efd2a pop ebp */
    const uint32_t t2416 = rd32(g + esp);
    esp += 4;
    ebp = t2416;
    /* 4efd2b pop ebx */
    const uint32_t t2417 = rd32(g + esp);
    esp += 4;
    ebx = t2417;
    /* 4efd2c add esp, 0x90 */
    const uint32_t t2418 = (uint32_t)(esp + 0x90u);
    esp = t2418;
    /* 4efd32 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efbf2_0: COVX(0x4efbf2);
    /* 4efbf2 mov ecx, dword ptr [esp + 0x18] */
    ecx = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4efbf6 inc ecx */
    const uint32_t t2419 = (uint32_t)(ecx + 1u);
    ecx = t2419;
    /* 4efbf7 add eax, 0x7c */
    const uint32_t t2420 = (uint32_t)(eax + 0x7cu);
    eax = t2420;
    /* 4efbfa cmp ecx, dword ptr [0x1dcfd24] */
    const uint32_t t2421 = ecx;
    const uint32_t t2422 = rd32(g + (uint32_t)(0x1dcfd24u));
    /* 4efc00 mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4efc04 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 4efc08 jl 0x4ef8f0 */
    if ((int32_t)t2421 < (int32_t)t2422) {
    fl_z = (uint32_t)t2421 == (uint32_t)t2422; fl_s = ((int32_t)(uint32_t)(t2421 - t2422) < 0);
    fl_a = t2421; fl_b = t2422;
    goto L_4ef8f0_0;
    }
    fl_z = (uint32_t)t2421 == (uint32_t)t2422; fl_s = ((int32_t)(uint32_t)(t2421 - t2422) < 0);
    fl_a = t2421; fl_b = t2422;
    goto L_4efc0e_0;
    L_4ef903_0: COVX(0x4ef903);
    /* 4ef903 fld dword ptr [eax - 8] */
    const double t2423 = (double)ldf(g + (uint32_t)(eax + 0xfffffff8u));
    /* 4ef906 lea esi, [esp + 0x90] */
    esi = (uint32_t)(esp + 0x90u);
    /* 4ef90d fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t2423);
    /* 4ef911 fld dword ptr [eax - 4] */
    const double t2424 = (double)ldf(g + (uint32_t)(eax + 0xfffffffcu));
    /* 4ef914 fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2424);
    /* 4ef918 fld dword ptr [eax] */
    const double t2425 = (double)ldf(g + (uint32_t)(eax));
    /* 4ef91a fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t2425);
    /* 4ef91e fld dword ptr [eax - 0x58] */
    const double t2426 = (double)ldf(g + (uint32_t)(eax + 0xffffffa8u));
    /* 4ef921 fstp dword ptr [esp + 0x40] */
    stf(g + (uint32_t)(esp + 0x40u), (float)t2426);
    /* 4ef925 fld dword ptr [eax - 0x54] */
    const double t2427 = (double)ldf(g + (uint32_t)(eax + 0xffffffacu));
    /* 4ef928 fstp dword ptr [esp + 0x44] */
    stf(g + (uint32_t)(esp + 0x44u), (float)t2427);
    /* 4ef92c fld dword ptr [eax - 0x50] */
    const double t2428 = (double)ldf(g + (uint32_t)(eax + 0xffffffb0u));
    /* 4ef92f mov eax, dword ptr [esp + 0xa8] */
    eax = rd32(g + (uint32_t)(esp + 0xa8u));
    /* 4ef936 mov ecx, dword ptr [eax] */
    ecx = rd32(g + (uint32_t)(eax));
    /* 4ef938 fstp dword ptr [esp + 0x48] */
    stf(g + (uint32_t)(esp + 0x48u), (float)t2428);
    /* 4ef93c fld dword ptr [ebp] */
    const double t2429 = (double)ldf(g + (uint32_t)(ebp));
    /* 4ef93f mov edx, dword ptr [eax + 4] */
    edx = rd32(g + (uint32_t)(eax + 0x4u));
    /* 4ef942 mov eax, dword ptr [eax + 8] */
    eax = rd32(g + (uint32_t)(eax + 0x8u));
    /* 4ef945 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2429);
    /* 4ef949 fld dword ptr [ebp + 4] */
    const double t2430 = (double)ldf(g + (uint32_t)(ebp + 0x4u));
    /* 4ef94c mov dword ptr [esp + 0x28], ecx */
    wr32(g + (uint32_t)(esp + 0x28u), ecx);
    /* 4ef950 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t2430);
    /* 4ef954 mov dword ptr [esp + 0x2c], edx */
    wr32(g + (uint32_t)(esp + 0x2cu), edx);
    /* 4ef958 fld dword ptr [ebp + 8] */
    const double t2431 = (double)ldf(g + (uint32_t)(ebp + 0x8u));
    /* 4ef95b mov dword ptr [esp + 0x30], eax */
    wr32(g + (uint32_t)(esp + 0x30u), eax);
    /* 4ef95f fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t2431);
    /* 4ef963 fld dword ptr [esp + 0x28] */
    const double t2432 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 4ef967 fsub dword ptr [ebp] */
    const double t2433 = R(t2432 - (double)ldf(g + (uint32_t)(ebp)));
    /* 4ef96a fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2433);
    /* 4ef96e mov ecx, dword ptr [esp + 0x28] */
    ecx = rd32(g + (uint32_t)(esp + 0x28u));
    /* 4ef972 fld dword ptr [esp + 0x2c] */
    const double t2434 = (double)ldf(g + (uint32_t)(esp + 0x2cu));
    /* 4ef976 mov dword ptr [esp + 0x90], ecx */
    wr32(g + (uint32_t)(esp + 0x90u), ecx);
    /* 4ef97d fsub dword ptr [ebp + 4] */
    const double t2435 = R(t2434 - (double)ldf(g + (uint32_t)(ebp + 0x4u)));
    /* 4ef980 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t2435);
    /* 4ef984 mov edx, dword ptr [esp + 0x2c] */
    edx = rd32(g + (uint32_t)(esp + 0x2cu));
    /* 4ef988 fld dword ptr [esp + 0x30] */
    const double t2436 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 4ef98c mov dword ptr [esp + 0x94], edx */
    wr32(g + (uint32_t)(esp + 0x94u), edx);
    /* 4ef993 fsub dword ptr [ebp + 8] */
    const double t2437 = R(t2436 - (double)ldf(g + (uint32_t)(ebp + 0x8u)));
    /* 4ef996 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t2437);
    /* 4ef99a mov eax, dword ptr [esp + 0x30] */
    eax = rd32(g + (uint32_t)(esp + 0x30u));
    /* 4ef99e mov dword ptr [esp + 0x98], eax */
    wr32(g + (uint32_t)(esp + 0x98u), eax);
    /* 4ef9a5 call 0x77f3a0 */
    esp -= 4; wr32(g + esp, 0x4ef9aau);
    goto L_77f3a0_0;
    L_4ef73d_0: COVX(0x4ef73d);
    /* 4ef73d xor eax, eax */
    eax = 0u;
    /* 4ef73f pop edi */
    const uint32_t t2438 = rd32(g + esp);
    esp += 4;
    edi = t2438;
    /* 4ef740 pop esi */
    const uint32_t t2439 = rd32(g + esp);
    esp += 4;
    esi = t2439;
    /* 4ef741 pop ebp */
    const uint32_t t2440 = rd32(g + esp);
    esp += 4;
    ebp = t2440;
    /* 4ef742 pop ebx */
    const uint32_t t2441 = rd32(g + esp);
    esp += 4;
    ebx = t2441;
    /* 4ef743 add esp, 0x14 */
    const uint32_t t2442 = (uint32_t)(esp + 0x14u);
    esp = t2442;
    /* 4ef746 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef63e_0: COVX(0x4ef63e);
    /* 4ef63e fld qword ptr [0x904f48] */
    const double t2443 = ldd(g + (uint32_t)(0x904f48u));
    /* 4ef644 mov edx, dword ptr [0x1dcfd24] */
    edx = rd32(g + (uint32_t)(0x1dcfd24u));
    /* 4ef64a mov ebx, 0x1dda460 */
    ebx = 0x1dda460u;
    /* 4ef64f mov ebp, 0x1ddb660 */
    ebp = 0x1ddb660u;
    { const double n0_ = t2443; x[0] = n0_; }
    fl_z = (uint16_t)fl_a == (uint16_t)fl_b; fl_s = ((int16_t)(uint16_t)(fl_a - fl_b) < 0);
    goto L_4ef654_0;
    L_42535c_0: COVX(0x42535c);
    /* 42535c fld dword ptr [ecx - 8] */
    const double t2444 = (double)ldf(g + (uint32_t)(ecx + 0xfffffff8u));
    /* 42535f add ecx, 0x20 */
    const uint32_t t2445 = (uint32_t)(ecx + 0x20u);
    ecx = t2445;
    /* 425362 sub edx, 1 */
    const uint32_t t2446 = (uint32_t)(edx - 0x1u);
    const uint32_t t2447 = edx;
    edx = t2446;
    /* 425365 fmul st(1) */
    const double t2448 = R(t2444 * x[0]);
    /* 425367 fstp dword ptr [ecx - 0x28] */
    stf(g + (uint32_t)(ecx + 0xffffffd8u), (float)t2448);
    /* 42536a fld st(0) */
    /* 42536c fmul dword ptr [ecx - 0x24] */
    const double t2449 = R(x[0] * (double)ldf(g + (uint32_t)(ecx + 0xffffffdcu)));
    /* 42536f fstp dword ptr [ecx - 0x24] */
    stf(g + (uint32_t)(ecx + 0xffffffdcu), (float)t2449);
    /* 425372 fld dword ptr [ecx - 0x20] */
    const double t2450 = (double)ldf(g + (uint32_t)(ecx + 0xffffffe0u));
    /* 425375 fmul st(1) */
    const double t2451 = R(t2450 * x[0]);
    /* 425377 fstp dword ptr [ecx - 0x20] */
    stf(g + (uint32_t)(ecx + 0xffffffe0u), (float)t2451);
    /* 42537a fld dword ptr [ecx - 0x1c] */
    const double t2452 = (double)ldf(g + (uint32_t)(ecx + 0xffffffe4u));
    /* 42537d fmul st(1) */
    const double t2453 = R(t2452 * x[0]);
    /* 42537f fstp dword ptr [ecx - 0x1c] */
    stf(g + (uint32_t)(ecx + 0xffffffe4u), (float)t2453);
    /* 425382 fld dword ptr [ecx - 0x18] */
    const double t2454 = (double)ldf(g + (uint32_t)(ecx + 0xffffffe8u));
    /* 425385 fmul st(1) */
    const double t2455 = R(t2454 * x[0]);
    /* 425387 fstp dword ptr [ecx - 0x18] */
    stf(g + (uint32_t)(ecx + 0xffffffe8u), (float)t2455);
    /* 42538a fld dword ptr [ecx - 0x14] */
    const double t2456 = (double)ldf(g + (uint32_t)(ecx + 0xffffffecu));
    /* 42538d fmul st(1) */
    const double t2457 = R(t2456 * x[0]);
    /* 42538f fstp dword ptr [ecx - 0x14] */
    stf(g + (uint32_t)(ecx + 0xffffffecu), (float)t2457);
    /* 425392 fld st(0) */
    /* 425394 fmul dword ptr [ecx - 0x10] */
    const double t2458 = R(x[0] * (double)ldf(g + (uint32_t)(ecx + 0xfffffff0u)));
    /* 425397 fstp dword ptr [ecx - 0x10] */
    stf(g + (uint32_t)(ecx + 0xfffffff0u), (float)t2458);
    /* 42539a fld dword ptr [ecx - 0xc] */
    const double t2459 = (double)ldf(g + (uint32_t)(ecx + 0xfffffff4u));
    /* 42539d fmul st(1) */
    const double t2460 = R(t2459 * x[0]);
    /* 42539f fstp dword ptr [ecx - 0xc] */
    stf(g + (uint32_t)(ecx + 0xfffffff4u), (float)t2460);
    /* 4253a2 jne 0x42535c */
    if (t2446 != 0) {
    fl_z = t2446 == 0; fl_s = ((int32_t)t2446 < 0);
    goto L_42535c_0;
    }
    fl_z = t2446 == 0; fl_s = ((int32_t)t2446 < 0);
    fl_a = t2447; fl_b = 0x1u; fl_r = t2446;
    goto L_4253a4_0;
    L_4f0485_0: COVX(0x4f0485);
    /* 4f0485 fld dword ptr [esp + 0x18] */
    const double t2461 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4f0489 fld dword ptr [esi + 8] */
    const double t2462 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4f048c fcomp st(1) */
    fccv = cmpcc(t2462, t2461);
    /* 4f048e fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f0490 test ah, 5 */
    /* 4f0493 jnp 0x4f044f */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2461; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f044f_0;
    }
    { const double n0_ = t2461; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4f0495_0;
    L_4ee0a4_0: COVX(0x4ee0a4);
    /* 4ee0a4 fld dword ptr [edi] */
    const double t2463 = (double)ldf(g + (uint32_t)(edi));
    /* 4ee0a6 fld dword ptr [esp + 8] */
    const double t2464 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4ee0aa fcompp  */
    fccv = cmpcc(t2464, t2463);
    /* 4ee0ac fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee0ae test ah, 1 */
    /* 4ee0b1 jne 0x4edca7 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4ee0b7_0;
    L_4ee01f_0: COVX(0x4ee01f);
    /* 4ee01f fld dword ptr [esp + 0xc] */
    const double t2465 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ee023 fld dword ptr [ecx + 0x30] */
    const double t2466 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 4ee026 fcompp  */
    fccv = cmpcc(t2466, t2465);
    /* 4ee028 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee02a test ah, 0x41 */
    /* 4ee02d jne 0x4ee036 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ee036_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee02f_0;
    L_4ee018_0: COVX(0x4ee018);
    /* 4ee018 fld dword ptr [ecx + 0x2c] */
    const double t2467 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 4ee01b fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2467);
    goto L_4ee01f_0;
    L_4edfa1_0: COVX(0x4edfa1);
    /* 4edfa1 fld dword ptr [esp + 0x10] */
    const double t2468 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4edfa5 fld dword ptr [ecx + 0x28] */
    const double t2469 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4edfa8 fcompp  */
    fccv = cmpcc(t2469, t2468);
    /* 4edfaa fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edfac test ah, 0x41 */
    /* 4edfaf jne 0x4edfb8 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4edfb8_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4edfb1_0;
    L_4edf9a_0: COVX(0x4edf9a);
    /* 4edf9a fld dword ptr [ecx + 0x24] */
    const double t2470 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4edf9d fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2470);
    goto L_4edfa1_0;
    L_4edf23_0: COVX(0x4edf23);
    /* 4edf23 fld dword ptr [esp + 0x14] */
    const double t2471 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4edf27 fld dword ptr [ecx + 0x14] */
    const double t2472 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 4edf2a fcompp  */
    fccv = cmpcc(t2472, t2471);
    /* 4edf2c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf2e test ah, 5 */
    /* 4edf31 jp 0x4edf3a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edf3a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edf33_0;
    L_4edf1c_0: COVX(0x4edf1c);
    /* 4edf1c fld dword ptr [ecx + 0x1c] */
    const double t2473 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 4edf1f fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2473);
    goto L_4edf23_0;
    L_4edea8_0: COVX(0x4edea8);
    /* 4edea8 fld dword ptr [esp + 0x18] */
    const double t2474 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4edeac fld dword ptr [ecx + 0xc] */
    const double t2475 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 4edeaf fcompp  */
    fccv = cmpcc(t2475, t2474);
    /* 4edeb1 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edeb3 test ah, 5 */
    /* 4edeb6 jp 0x4edebf */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edebf_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edeb8_0;
    L_4edea1_0: COVX(0x4edea1);
    /* 4edea1 fld dword ptr [ecx + 8] */
    const double t2476 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4edea4 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2476);
    goto L_4edea8_0;
    L_4ede2a_0: COVX(0x4ede2a);
    /* 4ede2a fld dword ptr [esp + 0x1c] */
    const double t2477 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ede2e fld dword ptr [ecx + 4] */
    const double t2478 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4ede31 fcompp  */
    fccv = cmpcc(t2478, t2477);
    /* 4ede33 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ede35 test ah, 5 */
    /* 4ede38 jp 0x4ede41 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ede41_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ede3a_0;
    L_4ede24_0: COVX(0x4ede24);
    /* 4ede24 fld dword ptr [ecx] */
    const double t2479 = (double)ldf(g + (uint32_t)(ecx));
    /* 4ede26 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2479);
    goto L_4ede2a_0;
    L_47d149_0: COVX(0x47d149);
    /* 47d149 pop edi */
    const uint32_t t2480 = rd32(g + esp);
    esp += 4;
    edi = t2480;
    /* 47d14a pop esi */
    const uint32_t t2481 = rd32(g + esp);
    esp += 4;
    esi = t2481;
    /* 47d14b pop ebp */
    const uint32_t t2482 = rd32(g + esp);
    esp += 4;
    ebp = t2482;
    /* 47d14c pop ebx */
    const uint32_t t2483 = rd32(g + esp);
    esp += 4;
    ebx = t2483;
    /* 47d14d add esp, 0x1c */
    const uint32_t t2484 = (uint32_t)(esp + 0x1cu);
    esp = t2484;
    /* 47d150 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_47d005_0: COVX(0x47d005);
    /* 47d005 mov eax, dword ptr [0x1a5a2cc] */
    eax = rd32(g + (uint32_t)(0x1a5a2ccu));
    /* 47d00a cmp ax, bx */
    const uint32_t t2485 = (eax & 0xFFFFu);
    const uint32_t t2486 = (ebx & 0xFFFFu);
    /* 47d00d mov esi, dword ptr [0x1a5a2d4] */
    esi = rd32(g + (uint32_t)(0x1a5a2d4u));
    /* 47d013 movzx ecx, ax */
    ecx = (eax & 0xFFFFu);
    /* 47d016 mov dword ptr [esp + 0x1c], ecx */
    wr32(g + (uint32_t)(esp + 0x1cu), ecx);
    /* 47d01a jle 0x47d143 */
    if ((int16_t)(uint16_t)t2485 <= (int16_t)(uint16_t)t2486) {
    fl_z = (uint16_t)t2485 == (uint16_t)t2486; fl_s = ((int16_t)(uint16_t)(t2485 - t2486) < 0);
    goto L_47d143_0;
    }
    fl_z = (uint16_t)t2485 == (uint16_t)t2486; fl_s = ((int16_t)(uint16_t)(t2485 - t2486) < 0);
    fl_a = t2485; fl_b = t2486;
    goto L_47d020_0;
    L_47ce23_0: COVX(0x47ce23);
    /* 47ce23 fstp st(3) */
    /* 47ce25 fstp st(0) */
    /* 47ce27 fstp st(0) */
    /* 47ce29 fstp st(0) */
    /* 47ce2b test ebx, ebx */
    const uint32_t t2487 = (ebx & ebx);
    /* 47ce2d je 0x47ce46 */
    if (t2487 == 0) {
    fl_z = t2487 == 0; fl_s = ((int32_t)t2487 < 0);
    fl_r = t2487;
    goto L_47ce46_0;
    }
    fl_z = t2487 == 0; fl_s = ((int32_t)t2487 < 0);
    fl_r = t2487;
    goto L_47ce2f_0;
    L_47cdf1_0: COVX(0x47cdf1);
    /* 47cdf1 mov eax, dword ptr [edi + 4] */
    eax = rd32(g + (uint32_t)(edi + 0x4u));
    /* 47cdf4 fld st(1) */
    /* 47cdf6 fld dword ptr [eax + 0x18] */
    const double t2488 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 47cdf9 fadd dword ptr [edi + 8] */
    const double t2489 = R(t2488 + (double)ldf(g + (uint32_t)(edi + 0x8u)));
    /* 47cdfc fsubp st(1) */
    const double t2490 = R(x[1] - t2489);
    /* 47cdfe fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2490);
    /* 47ce02 fld st(2) */
    /* 47ce04 fld dword ptr [eax + 0x1c] */
    const double t2491 = (double)ldf(g + (uint32_t)(eax + 0x1cu));
    /* 47ce07 fadd dword ptr [edi + 0xc] */
    const double t2492 = R(t2491 + (double)ldf(g + (uint32_t)(edi + 0xcu)));
    /* 47ce0a fsubp st(1) */
    const double t2493 = R(x[2] - t2492);
    { const double n0_ = t2493; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_47ce0c_0;
    L_47ce0c_0: COVX(0x47ce0c);
    /* 47ce0c fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)x[0]);
    /* 47ce10 fld st(3) */
    /* 47ce12 fld dword ptr [eax + 0x20] */
    const double t2494 = (double)ldf(g + (uint32_t)(eax + 0x20u));
    /* 47ce15 fadd dword ptr [edi + 0x10] */
    const double t2495 = R(t2494 + (double)ldf(g + (uint32_t)(edi + 0x10u)));
    /* 47ce18 fsubp st(1) */
    const double t2496 = R(x[4] - t2495);
    /* 47ce1a fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2496);
    /* 47ce1e jmp 0x47cf0b */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_47cf0b_0;
    L_48bb91_0: COVX(0x48bb91);
    /* 48bb91 mov eax, dword ptr [esp + 0x24] */
    eax = rd32(g + (uint32_t)(esp + 0x24u));
    /* 48bb95 fld dword ptr [eax + 0xc] */
    const double t2497 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 48bb98 mov edx, dword ptr [ecx + 0x10] */
    edx = rd32(g + (uint32_t)(ecx + 0x10u));
    /* 48bb9b fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2497);
    /* 48bb9f mov edi, dword ptr [ecx + 0x14] */
    edi = rd32(g + (uint32_t)(ecx + 0x14u));
    /* 48bba2 fld dword ptr [esp + 0x18] */
    const double t2498 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 48bba6 fld st(0) */
    /* 48bba8 fsub dword ptr [ecx + 0x28] */
    const double t2499 = R(t2498 - (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 48bbab fsub st(2) */
    const double t2500 = R(t2499 - x[0]);
    /* 48bbad fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2500);
    /* 48bbb1 fadd dword ptr [ecx + 0x28] */
    const double t2501 = R(t2498 + (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 48bbb4 fadd st(1) */
    const double t2502 = R(t2501 + x[0]);
    /* 48bbb6 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2502);
    /* 48bbba fld dword ptr [edx + 0x10] */
    const double t2503 = (double)ldf(g + (uint32_t)(edx + 0x10u));
    /* 48bbbd fld dword ptr [esp + 0x18] */
    const double t2504 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 48bbc1 fcom st(1) */
    fccv = cmpcc(t2504, t2503);
    /* 48bbc3 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bbc5 fstp st(1) */
    /* 48bbc7 fld dword ptr [esp + 0x14] */
    const double t2505 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48bbcb test ah, 0x41 */
    /* 48bbce jne 0x48bc02 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t2505; const double n1_ = t2504; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bc02_0;
    }
    { const double n0_ = t2505; const double n1_ = t2504; const double n2_ = x[0]; const double n3_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bbd0_0;
    L_48bb84_0: COVX(0x48bb84);
    /* 48bb84 dec eax */
    const uint32_t t2506 = (uint32_t)(eax - 1u);
    eax = t2506;
    /* 48bb85 add edx, 0xc */
    const uint32_t t2507 = (uint32_t)(edx + 0xcu);
    edx = t2507;
    /* 48bb88 cmp eax, edi */
    const uint32_t t2508 = eax;
    const uint32_t t2509 = edi;
    /* 48bb8a jg 0x48bb80 */
    if ((int32_t)t2508 > (int32_t)t2509) {
    fl_z = (uint32_t)t2508 == (uint32_t)t2509; fl_s = ((int32_t)(uint32_t)(t2508 - t2509) < 0);
    goto L_48bb80_0;
    }
    fl_z = (uint32_t)t2508 == (uint32_t)t2509; fl_s = ((int32_t)(uint32_t)(t2508 - t2509) < 0);
    fl_a = t2508; fl_b = t2509;
    goto L_48bb8c_0;
    L_77f3d0_0: COVX(0x77f3d0);
    /* 77f3d0 fstp st(1) */
    goto L_77f3d2_0;
    L_77f3cc_0: COVX(0x77f3cc);
    /* 77f3cc fstp st(0) */
    /* 77f3ce jmp 0x77f3d2 */
    { const double n0_ = x[1]; x[0] = n0_; }
    goto L_77f3d2_0;
    L_780310_0: COVX(0x780310);
    /* 780310 sub esp, 8 */
    const uint32_t t2510 = (uint32_t)(esp - 0x8u);
    const uint32_t t2511 = esp;
    esp = t2510;
    /* 780313 fld dword ptr [eax + 4] */
    const double t2512 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 780316 fmul dword ptr [eax + 0x10] */
    const double t2513 = R(t2512 * (double)ldf(g + (uint32_t)(eax + 0x10u)));
    /* 780319 fld dword ptr [eax + 0xc] */
    const double t2514 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 78031c fmul dword ptr [eax] */
    const double t2515 = R(t2514 * (double)ldf(g + (uint32_t)(eax)));
    /* 78031e faddp st(1) */
    const double t2516 = R(t2513 + t2515);
    /* 780320 fld dword ptr [eax + 8] */
    const double t2517 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 780323 fmul dword ptr [eax + 0x14] */
    const double t2518 = R(t2517 * (double)ldf(g + (uint32_t)(eax + 0x14u)));
    /* 780326 faddp st(1) */
    const double t2519 = R(t2516 + t2518);
    /* 780328 fchs  */
    const double t2520 = -t2519;
    /* 78032a fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t2520);
    /* 78032d fld dword ptr [esp] */
    const double t2521 = (double)ldf(g + (uint32_t)(esp));
    /* 780330 fld dword ptr [ecx] */
    const double t2522 = (double)ldf(g + (uint32_t)(ecx));
    /* 780332 fmul dword ptr [eax + 0xc] */
    const double t2523 = R(t2522 * (double)ldf(g + (uint32_t)(eax + 0xcu)));
    /* 780335 fld dword ptr [ecx + 4] */
    const double t2524 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 780338 fmul dword ptr [eax + 0x10] */
    const double t2525 = R(t2524 * (double)ldf(g + (uint32_t)(eax + 0x10u)));
    /* 78033b faddp st(1) */
    const double t2526 = R(t2523 + t2525);
    /* 78033d fld dword ptr [ecx + 8] */
    const double t2527 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 780340 fmul dword ptr [eax + 0x14] */
    const double t2528 = R(t2527 * (double)ldf(g + (uint32_t)(eax + 0x14u)));
    /* 780343 faddp st(1) */
    const double t2529 = R(t2526 + t2528);
    /* 780345 faddp st(1) */
    const double t2530 = R(t2521 + t2529);
    /* 780347 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t2530);
    /* 78034a fld dword ptr [eax + 0x10] */
    const double t2531 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 78034d fld dword ptr [eax + 0xc] */
    const double t2532 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 780350 fld dword ptr [eax + 0x14] */
    const double t2533 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 780353 fld st(1) */
    /* 780355 fmulp st(2) */
    const double t2534 = R(t2532 * t2532);
    /* 780357 fld st(2) */
    /* 780359 fmulp st(3) */
    const double t2535 = R(t2531 * t2531);
    /* 78035b fxch st(1) */
    /* 78035d faddp st(2) */
    const double t2536 = R(t2535 + t2534);
    /* 78035f fmul st(0), st(0) */
    const double t2537 = R(t2533 * t2533);
    /* 780361 faddp st(1) */
    const double t2538 = R(t2536 + t2537);
    /* 780363 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2538);
    /* 780367 fld dword ptr [esp + 4] */
    const double t2539 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 78036b test edx, edx */
    const uint32_t t2540 = (edx & edx);
    /* 78036d je 0x7803a1 */
    if (t2540 == 0) {
    { const double n0_ = t2539; x[0] = n0_; }
    fl_z = t2540 == 0; fl_s = ((int32_t)t2540 < 0);
    goto L_7803a1_0;
    }
    { const double n0_ = t2539; x[0] = n0_; }
    fl_z = t2540 == 0; fl_s = ((int32_t)t2540 < 0);
    fl_r = t2540;
    goto L_78036f_0;
    L_4efcf8_0: COVX(0x4efcf8);
    /* 4efcf8 mov ecx, dword ptr [edi] */
    ecx = rd32(g + (uint32_t)(edi));
    /* 4efcfa fstp st(0) */
    /* 4efcfc mov dword ptr [esi + 0x30], ecx */
    wr32(g + (uint32_t)(esi + 0x30u), ecx);
    /* 4efcff mov dword ptr [esi + 0x34], 0 */
    wr32(g + (uint32_t)(esi + 0x34u), 0x0u);
    /* 4efd06 mov edx, dword ptr [edi + 4] */
    edx = rd32(g + (uint32_t)(edi + 0x4u));
    /* 4efd09 mov dword ptr [esi + 0x38], edx */
    wr32(g + (uint32_t)(esi + 0x38u), edx);
    /* 4efd0c mov dword ptr [ebp + 0x138], ebx */
    wr32(g + (uint32_t)(ebp + 0x138u), ebx);
    /* 4efd12 mov eax, 1 */
    eax = 0x1u;
    /* 4efd17 pop edi */
    const uint32_t t2541 = rd32(g + esp);
    esp += 4;
    edi = t2541;
    /* 4efd18 pop esi */
    const uint32_t t2542 = rd32(g + esp);
    esp += 4;
    esi = t2542;
    /* 4efd19 pop ebp */
    const uint32_t t2543 = rd32(g + esp);
    esp += 4;
    ebp = t2543;
    /* 4efd1a pop ebx */
    const uint32_t t2544 = rd32(g + esp);
    esp += 4;
    ebx = t2544;
    /* 4efd1b add esp, 0x90 */
    const uint32_t t2545 = (uint32_t)(esp + 0x90u);
    esp = t2545;
    /* 4efd21 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef8f0_0: COVX(0x4ef8f0);
    /* 4ef8f0 mov edx, dword ptr [esp + 0xac] */
    edx = rd32(g + (uint32_t)(esp + 0xacu));
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4ef8f7_0;
    L_4efc0e_0: COVX(0x4efc0e);
    /* 4efc0e mov eax, dword ptr [esp + 0x88] */
    eax = rd32(g + (uint32_t)(esp + 0x88u));
    /* 4efc15 cmp eax, 3 */
    const uint32_t t2546 = eax;
    const uint32_t t2547 = 0x3u;
    /* 4efc18 ja 0x4efd28 */
    if (t2546 > t2547) {
    fl_z = (uint32_t)t2546 == (uint32_t)t2547; fl_s = ((int32_t)(uint32_t)(t2546 - t2547) < 0);
    goto L_4efd28_0;
    }
    fl_z = (uint32_t)t2546 == (uint32_t)t2547; fl_s = ((int32_t)(uint32_t)(t2546 - t2547) < 0);
    fl_a = t2546; fl_b = t2547;
    goto L_4efc1e_0;
    L_4ef9aa_0: COVX(0x4ef9aa);
    /* 4ef9aa fstp st(0) */
    /* 4ef9ac fld dword ptr [esp + 0x90] */
    const double t2548 = (double)ldf(g + (uint32_t)(esp + 0x90u));
    /* 4ef9b3 lea ebx, [esp + 0x4c] */
    ebx = (uint32_t)(esp + 0x4cu);
    /* 4ef9b7 fld dword ptr [esp + 0x5c] */
    const double t2549 = (double)ldf(g + (uint32_t)(esp + 0x5cu));
    /* 4ef9bb lea edi, [esp + 0x34] */
    edi = (uint32_t)(esp + 0x34u);
    /* 4ef9bf fld st(0) */
    /* 4ef9c1 lea esi, [esp + 0x1c] */
    esi = (uint32_t)(esp + 0x1cu);
    /* 4ef9c5 fmulp st(2) */
    const double t2550 = R(t2548 * t2549);
    /* 4ef9c7 fld dword ptr [esp + 0x28] */
    const double t2551 = (double)ldf(g + (uint32_t)(esp + 0x28u));
    /* 4ef9cb faddp st(2) */
    const double t2552 = R(t2550 + t2551);
    /* 4ef9cd fxch st(1) */
    /* 4ef9cf fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2552);
    /* 4ef9d3 fld dword ptr [esp + 0x94] */
    const double t2553 = (double)ldf(g + (uint32_t)(esp + 0x94u));
    /* 4ef9da fmul st(1) */
    const double t2554 = R(t2553 * t2549);
    /* 4ef9dc fadd dword ptr [esp + 0x2c] */
    const double t2555 = R(t2554 + (double)ldf(g + (uint32_t)(esp + 0x2cu)));
    /* 4ef9e0 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t2555);
    /* 4ef9e4 fmul dword ptr [esp + 0x98] */
    const double t2556 = R(t2549 * (double)ldf(g + (uint32_t)(esp + 0x98u)));
    /* 4ef9eb fadd dword ptr [esp + 0x30] */
    const double t2557 = R(t2556 + (double)ldf(g + (uint32_t)(esp + 0x30u)));
    /* 4ef9ef fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t2557);
    /* 4ef9f3 call 0x781860 */
    esp -= 4; wr32(g + esp, 0x4ef9f8u);
    goto L_781860_0;
    L_4ef654_0: COVX(0x4ef654);
    /* 4ef654 cmp edx, 0x80 */
    const uint32_t t2558 = edx;
    const uint32_t t2559 = 0x80u;
    /* 4ef65a jge 0x4ef747 */
    if ((int32_t)t2558 >= (int32_t)t2559) {
    fl_z = (uint32_t)t2558 == (uint32_t)t2559; fl_s = ((int32_t)(uint32_t)(t2558 - t2559) < 0);
    fl_a = t2558; fl_b = t2559;
    goto L_4ef747_0;
    }
    fl_z = (uint32_t)t2558 == (uint32_t)t2559; fl_s = ((int32_t)(uint32_t)(t2558 - t2559) < 0);
    fl_a = t2558; fl_b = t2559;
    goto L_4ef660_0;
    L_4253a4_0: COVX(0x4253a4);
    /* 4253a4 fstp st(0) */
    /* 4253a6 ret 4 */
    ra_ = rd32(g + esp); esp += 4 + 4;
    goto ret_dispatch;
    L_4f0495_0: COVX(0x4f0495);
    /* 4f0495 fld dword ptr [esi + 8] */
    const double t2560 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4f0498 fchs  */
    const double t2561 = -t2560;
    /* 4f049a fcompp  */
    fccv = cmpcc(t2561, x[0]);
    /* 4f049c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4f049e test ah, 0x41 */
    /* 4f04a1 je 0x4f0451 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4f0451_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4f04a3_0;
    L_4ee0b7_0: COVX(0x4ee0b7);
    /* 4ee0b7 fld dword ptr [edi + 4] */
    const double t2562 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 4ee0ba fld dword ptr [esp + 0xc] */
    const double t2563 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4ee0be fcompp  */
    fccv = cmpcc(t2563, t2562);
    /* 4ee0c0 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee0c2 test ah, 1 */
    /* 4ee0c5 jne 0x4edca7 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4ee0cb_0;
    L_4ee036_0: COVX(0x4ee036);
    /* 4ee036 fld dword ptr [esp + 0x10] */
    const double t2564 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee03a fld dword ptr [ecx + 0x34] */
    const double t2565 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4ee03d fcompp  */
    fccv = cmpcc(t2565, t2564);
    /* 4ee03f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee041 test ah, 0x41 */
    /* 4ee044 jne 0x4ee04d */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ee04d_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee046_0;
    L_4ee02f_0: COVX(0x4ee02f);
    /* 4ee02f fld dword ptr [ecx + 0x30] */
    const double t2566 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 4ee032 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2566);
    goto L_4ee036_0;
    L_4edfb8_0: COVX(0x4edfb8);
    /* 4edfb8 fld dword ptr [esp + 0x14] */
    const double t2567 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4edfbc fld dword ptr [ecx + 0x20] */
    const double t2568 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4edfbf fcompp  */
    fccv = cmpcc(t2568, t2567);
    /* 4edfc1 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edfc3 test ah, 5 */
    /* 4edfc6 jp 0x4edfcf */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edfcf_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edfc8_0;
    L_4edfb1_0: COVX(0x4edfb1);
    /* 4edfb1 fld dword ptr [ecx + 0x28] */
    const double t2569 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4edfb4 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2569);
    goto L_4edfb8_0;
    L_4edf3a_0: COVX(0x4edf3a);
    /* 4edf3a fld dword ptr [esp + 0x18] */
    const double t2570 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4edf3e fld dword ptr [ecx + 0x18] */
    const double t2571 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4edf41 fcompp  */
    fccv = cmpcc(t2571, t2570);
    /* 4edf43 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf45 test ah, 5 */
    /* 4edf48 jp 0x4edf51 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edf51_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edf4a_0;
    L_4edf33_0: COVX(0x4edf33);
    /* 4edf33 fld dword ptr [ecx + 0x14] */
    const double t2572 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 4edf36 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2572);
    goto L_4edf3a_0;
    L_4edebf_0: COVX(0x4edebf);
    /* 4edebf fld dword ptr [esp + 0x1c] */
    const double t2573 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4edec3 fld dword ptr [ecx + 0x10] */
    const double t2574 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4edec6 fcompp  */
    fccv = cmpcc(t2574, t2573);
    /* 4edec8 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edeca test ah, 5 */
    /* 4edecd jp 0x4eded6 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eded6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edecf_0;
    L_4edeb8_0: COVX(0x4edeb8);
    /* 4edeb8 fld dword ptr [ecx + 0xc] */
    const double t2575 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 4edebb fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2575);
    goto L_4edebf_0;
    L_4ede3a_0: COVX(0x4ede3a);
    /* 4ede3a fld dword ptr [ecx + 4] */
    const double t2576 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4ede3d fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2576);
    goto L_4ede41_0;
    L_47d020_0: COVX(0x47d020);
    /* 47d020 fldz  */
    { const double n0_ = 0.0; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = (uint16_t)fl_a == (uint16_t)fl_b; fl_s = ((int16_t)(uint16_t)(fl_a - fl_b) < 0);
    goto L_47d022_0;
    L_47ce46_0: COVX(0x47ce46);
    /* 47ce46 test byte ptr [edi], 0x20 */
    const uint32_t t2577 = ((uint32_t)g[(uint32_t)(edi)] & 0x20u);
    /* 47ce49 je 0x47ce7a */
    if (t2577 == 0) {
    fl_z = t2577 == 0; fl_s = ((int8_t)t2577 < 0);
    fl_r = t2577;
    goto L_47ce7a_0;
    }
    fl_z = t2577 == 0; fl_s = ((int8_t)t2577 < 0);
    fl_r = t2577;
    goto L_47ce4b_0;
    L_47ce2f_0: COVX(0x47ce2f);
    /* 47ce2f push 0x30 */
    const uint32_t t2578 = 0x30u;
    esp -= 4; wr32(g + esp, t2578);
    /* 47ce31 push 0 */
    const uint32_t t2579 = 0x0u;
    esp -= 4; wr32(g + esp, t2579);
    /* 47ce33 push ebx */
    const uint32_t t2580 = ebx;
    esp -= 4; wr32(g + esp, t2580);
    /* 47ce34 call 0x7acde0 */
    CALL(sub_7acde0, 0x7acde0u, 0x47ce39u, 0, 0);
    /* 47ce39 fld1  */
    /* 47ce3b fst dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)1.0);
    /* 47ce3d add esp, 0xc */
    const uint32_t t2581 = (uint32_t)(esp + 0xcu);
    esp = t2581;
    /* 47ce40 fst dword ptr [ebx + 0x14] */
    stf(g + (uint32_t)(ebx + 0x14u), (float)1.0);
    /* 47ce43 fstp dword ptr [ebx + 0x28] */
    stf(g + (uint32_t)(ebx + 0x28u), (float)1.0);
    fl_z = t2581 == 0; fl_s = ((int32_t)t2581 < 0);
    fl_r = t2581;
    goto L_47ce46_0;
    L_47cf0b_0: COVX(0x47cf0b);
    /* 47cf0b test byte ptr [edi], 4 */
    const uint32_t t2582 = ((uint32_t)g[(uint32_t)(edi)] & 0x4u);
    /* 47cf0e fld dword ptr [esp + 0x14] */
    const double t2583 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 47cf12 fld dword ptr [esp + 0x10] */
    const double t2584 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 47cf16 fld dword ptr [esp + 0x18] */
    const double t2585 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 47cf1a fld st(1) */
    /* 47cf1c fmulp st(2) */
    const double t2586 = R(t2584 * t2584);
    /* 47cf1e fld st(2) */
    /* 47cf20 fmulp st(3) */
    const double t2587 = R(t2583 * t2583);
    /* 47cf22 fxch st(1) */
    /* 47cf24 faddp st(2) */
    const double t2588 = R(t2587 + t2586);
    /* 47cf26 fmul st(0), st(0) */
    const double t2589 = R(t2585 * t2585);
    /* 47cf28 faddp st(1) */
    const double t2590 = R(t2588 + t2589);
    /* 47cf2a fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2590);
    /* 47cf2e je 0x47cf38 */
    if (t2582 == 0) {
    fl_z = t2582 == 0; fl_s = ((int8_t)t2582 < 0);
    fl_r = t2582;
    goto L_47cf38_0;
    }
    fl_z = t2582 == 0; fl_s = ((int8_t)t2582 < 0);
    fl_r = t2582;
    goto L_47cf30_0;
    L_48bc02_0: COVX(0x48bc02);
    /* 48bc02 fld dword ptr [edx + 0x10] */
    const double t2591 = (double)ldf(g + (uint32_t)(edx + 0x10u));
    /* 48bc05 fcomp st(2) */
    fccv = cmpcc(t2591, x[1]);
    /* 48bc07 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bc09 test ah, 0x41 */
    /* 48bc0c jne 0x48bcf1 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_48bcf1_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bc12_0;
    L_48bbd0_0: COVX(0x48bbd0);
    /* 48bbd0 fld dword ptr [edi + 0x10] */
    const double t2592 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 48bbd3 fcomp st(1) */
    fccv = cmpcc(t2592, x[0]);
    /* 48bbd5 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bbd7 test ah, 0x41 */
    /* 48bbda jne 0x48bc02 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_48bc02_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bbdc_0;
    L_48bb8c_0: COVX(0x48bb8c);
    /* 48bb8c jmp 0x48bdca */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bdca_0;
    L_77f3d2_0: COVX(0x77f3d2);
    /* 77f3d2 call 0x8290a0 */
    CALL(sub_8290a0, 0x8290a0u, 0x77f3d7u, 1, 1);
    /* 77f3d7 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 77f3db fld dword ptr [esp + 4] */
    const double t2593 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 77f3df fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2593);
    /* 77f3e3 fld dword ptr [esp + 4] */
    const double t2594 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 77f3e7 fcom qword ptr [0x904e00] */
    fccv = cmpcc(t2594, ldd(g + (uint32_t)(0x904e00u)));
    /* 77f3ed fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 77f3ef test ah, 0x41 */
    /* 77f3f2 jne 0x77f41a */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t2594; x[0] = n0_; }
    goto L_77f41a_0;
    }
    { const double n0_ = t2594; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_77f3f4_0;
    L_7803a1_0: COVX(0x7803a1);
    /* 7803a1 call 0x8290a0 */
    CALL(sub_8290a0, 0x8290a0u, 0x7803a6u, 1, 1);
    /* 7803a6 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)x[0]);
    /* 7803aa fld dword ptr [esp + 4] */
    const double t2595 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 7803ae fld1  */
    /* 7803b0 fdivrp st(1) */
    const double t2596 = R(1.0 / t2595);
    /* 7803b2 fld dword ptr [esp] */
    const double t2597 = (double)ldf(g + (uint32_t)(esp));
    /* 7803b5 fabs  */
    const double t2598 = __builtin_fabs(t2597);
    /* 7803b7 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2598);
    /* 7803bb fmul dword ptr [esp + 4] */
    const double t2599 = R(t2596 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 7803bf fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2599);
    /* 7803c3 fld dword ptr [esp + 4] */
    const double t2600 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 7803c7 add esp, 8 */
    const uint32_t t2601 = (uint32_t)(esp + 0x8u);
    esp = t2601;
    /* 7803ca ret  */
    { const double n0_ = t2600; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_78036f_0: COVX(0x78036f);
    /* 78036f fld dword ptr [esp] */
    const double t2602 = (double)ldf(g + (uint32_t)(esp));
    /* 780372 fchs  */
    const double t2603 = -t2602;
    /* 780374 fdiv st(1) */
    const double t2604 = R(t2603 / x[0]);
    /* 780376 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2604);
    /* 78037a fld dword ptr [eax + 0xc] */
    const double t2605 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 78037d fld dword ptr [esp + 4] */
    const double t2606 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 780381 fld st(0) */
    /* 780383 fmulp st(2) */
    const double t2607 = R(t2605 * t2606);
    /* 780385 fld dword ptr [ecx] */
    const double t2608 = (double)ldf(g + (uint32_t)(ecx));
    /* 780387 faddp st(2) */
    const double t2609 = R(t2607 + t2608);
    /* 780389 fxch st(1) */
    /* 78038b fstp dword ptr [edx] */
    stf(g + (uint32_t)(edx), (float)t2609);
    /* 78038d fld st(0) */
    /* 78038f fmul dword ptr [eax + 0x10] */
    const double t2610 = R(t2606 * (double)ldf(g + (uint32_t)(eax + 0x10u)));
    /* 780392 fadd dword ptr [ecx + 4] */
    const double t2611 = R(t2610 + (double)ldf(g + (uint32_t)(ecx + 0x4u)));
    /* 780395 fstp dword ptr [edx + 4] */
    stf(g + (uint32_t)(edx + 0x4u), (float)t2611);
    /* 780398 fmul dword ptr [eax + 0x14] */
    const double t2612 = R(t2606 * (double)ldf(g + (uint32_t)(eax + 0x14u)));
    /* 78039b fadd dword ptr [ecx + 8] */
    const double t2613 = R(t2612 + (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 78039e fstp dword ptr [edx + 8] */
    stf(g + (uint32_t)(edx + 0x8u), (float)t2613);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_7803a1_0;
    L_4efc1e_0: COVX(0x4efc1e);
    /* 4efc1e mov edx, dword ptr [esp + 0xac] */
    edx = rd32(g + (uint32_t)(esp + 0xacu));
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4efc25_0;
    L_781860_0: COVX(0x781860);
    /* 781860 sub esp, 0x14 */
    const uint32_t t2614 = (uint32_t)(esp - 0x14u);
    const uint32_t t2615 = esp;
    esp = t2614;
    /* 781863 mov eax, edi */
    eax = edi;
    /* 781865 mov ecx, esi */
    ecx = esi;
    /* 781867 call 0x784bc0 */
    esp -= 4; wr32(g + esp, 0x78186cu);
    goto L_784bc0_0;
    L_4ef9f8_0: COVX(0x4ef9f8);
    /* 4ef9f8 mov edi, dword ptr [esp + 0x14] */
    edi = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4ef9fc fstp st(0) */
    /* 4ef9fe add edi, -8 */
    const uint32_t t2616 = (uint32_t)(edi + 0xfffffff8u);
    edi = t2616;
    /* 4efa01 mov eax, esi */
    eax = esi;
    /* 4efa03 mov ecx, ebx */
    ecx = ebx;
    /* 4efa05 mov edx, edi */
    edx = edi;
    /* 4efa07 call 0x4eef90 */
    esp -= 4; wr32(g + esp, 0x4efa0cu);
    goto L_4eef90_0;
    L_4ef747_0: COVX(0x4ef747);
    /* 4ef747 pop edi */
    const uint32_t t2617 = rd32(g + esp);
    esp += 4;
    edi = t2617;
    /* 4ef748 fstp st(0) */
    /* 4ef74a pop esi */
    const uint32_t t2618 = rd32(g + esp);
    esp += 4;
    esi = t2618;
    /* 4ef74b pop ebp */
    const uint32_t t2619 = rd32(g + esp);
    esp += 4;
    ebp = t2619;
    /* 4ef74c or eax, 0xffffffff */
    const uint32_t t2620 = (uint32_t)(eax | 0xffffffffu);
    eax = t2620;
    /* 4ef74f pop ebx */
    const uint32_t t2621 = rd32(g + esp);
    esp += 4;
    ebx = t2621;
    /* 4ef750 add esp, 0x14 */
    const uint32_t t2622 = (uint32_t)(esp + 0x14u);
    esp = t2622;
    /* 4ef753 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef660_0: COVX(0x4ef660);
    /* 4ef660 fld dword ptr [0x8af004] */
    const double t2623 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 4ef666 fcomp dword ptr [ebp + 0x50] */
    fccv = cmpcc(t2623, (double)ldf(g + (uint32_t)(ebp + 0x50u)));
    /* 4ef669 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef66b test ah, 0x41 */
    /* 4ef66e je 0x4ef71d */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    goto L_4ef71d_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ef674_0;
    L_4f04a3_0: COVX(0x4f04a3);
    /* 4f04a3 pop edi */
    const uint32_t t2624 = rd32(g + esp);
    esp += 4;
    edi = t2624;
    /* 4f04a4 pop esi */
    const uint32_t t2625 = rd32(g + esp);
    esp += 4;
    esi = t2625;
    /* 4f04a5 mov eax, 1 */
    eax = 0x1u;
    /* 4f04aa pop ebx */
    const uint32_t t2626 = rd32(g + esp);
    esp += 4;
    ebx = t2626;
    /* 4f04ab add esp, 0x10 */
    const uint32_t t2627 = (uint32_t)(esp + 0x10u);
    esp = t2627;
    /* 4f04ae ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ee0cb_0: COVX(0x4ee0cb);
    /* 4ee0cb fld dword ptr [edi + 8] */
    const double t2628 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 4ee0ce fld dword ptr [esp + 0x10] */
    const double t2629 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 4ee0d2 fcompp  */
    fccv = cmpcc(t2629, t2628);
    /* 4ee0d4 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee0d6 test ah, 1 */
    /* 4ee0d9 jne 0x4edca7 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4ee0df_0;
    L_4ee04d_0: COVX(0x4ee04d);
    /* 4ee04d fld dword ptr [esp + 0x14] */
    const double t2630 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ee051 fld dword ptr [ecx + 0x2c] */
    const double t2631 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 4ee054 fcompp  */
    fccv = cmpcc(t2631, t2630);
    /* 4ee056 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee058 test ah, 5 */
    /* 4ee05b jp 0x4ee064 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ee064_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ee05d_0;
    L_4ee046_0: COVX(0x4ee046);
    /* 4ee046 fld dword ptr [ecx + 0x34] */
    const double t2632 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4ee049 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2632);
    goto L_4ee04d_0;
    L_4edfcf_0: COVX(0x4edfcf);
    /* 4edfcf fld dword ptr [esp + 0x18] */
    const double t2633 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4edfd3 fld dword ptr [ecx + 0x24] */
    const double t2634 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4edfd6 fcompp  */
    fccv = cmpcc(t2634, t2633);
    /* 4edfd8 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edfda test ah, 5 */
    /* 4edfdd jp 0x4edfe6 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edfe6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edfdf_0;
    L_4edfc8_0: COVX(0x4edfc8);
    /* 4edfc8 fld dword ptr [ecx + 0x20] */
    const double t2635 = (double)ldf(g + (uint32_t)(ecx + 0x20u));
    /* 4edfcb fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2635);
    goto L_4edfcf_0;
    L_4edf51_0: COVX(0x4edf51);
    /* 4edf51 fld dword ptr [esp + 0x1c] */
    const double t2636 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4edf55 fld dword ptr [ecx + 0x1c] */
    const double t2637 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 4edf58 fcompp  */
    fccv = cmpcc(t2637, t2636);
    /* 4edf5a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edf5c test ah, 5 */
    /* 4edf5f jp 0x4edf68 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edf68_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edf61_0;
    L_4edf4a_0: COVX(0x4edf4a);
    /* 4edf4a fld dword ptr [ecx + 0x18] */
    const double t2638 = (double)ldf(g + (uint32_t)(ecx + 0x18u));
    /* 4edf4d fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2638);
    goto L_4edf51_0;
    L_4edecf_0: COVX(0x4edecf);
    /* 4edecf fld dword ptr [ecx + 0x10] */
    const double t2639 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4eded2 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2639);
    goto L_4eded6_0;
    L_47d022_0: COVX(0x47d022);
    /* 47d022 mov edi, dword ptr [esi + 0x1c] */
    edi = rd32(g + (uint32_t)(esi + 0x1cu));
    /* 47d025 test edi, 0x2003 */
    const uint32_t t2640 = (edi & 0x2003u);
    /* 47d02b je 0x47d12c */
    if (t2640 == 0) {
    fl_z = t2640 == 0; fl_s = ((int32_t)t2640 < 0);
    goto L_47d12c_0;
    }
    fl_z = t2640 == 0; fl_s = ((int32_t)t2640 < 0);
    fl_r = t2640;
    goto L_47d031_0;
    L_47ce7a_0: COVX(0x47ce7a);
    /* 47ce7a mov eax, dword ptr [edi + 0x1c] */
    eax = rd32(g + (uint32_t)(edi + 0x1cu));
    /* 47ce7d test eax, eax */
    const uint32_t t2641 = (eax & eax);
    /* 47ce7f je 0x47ce8a */
    if (t2641 == 0) {
    fl_z = t2641 == 0; fl_s = ((int32_t)t2641 < 0);
    fl_r = t2641;
    goto L_47ce8a_0;
    }
    fl_z = t2641 == 0; fl_s = ((int32_t)t2641 < 0);
    fl_r = t2641;
    goto L_47ce81_0;
    L_47ce4b_0: COVX(0x47ce4b);
    /* 47ce4b mov eax, dword ptr [edi + 0x18] */
    eax = rd32(g + (uint32_t)(edi + 0x18u));
    /* 47ce4e test eax, eax */
    const uint32_t t2642 = (eax & eax);
    /* 47ce50 je 0x47ce5b */
    if (t2642 == 0) {
    fl_z = t2642 == 0; fl_s = ((int32_t)t2642 < 0);
    fl_r = t2642;
    goto L_47ce5b_0;
    }
    fl_z = t2642 == 0; fl_s = ((int32_t)t2642 < 0);
    fl_r = t2642;
    goto L_47ce52_0;
    L_47cf38_0: COVX(0x47cf38);
    /* 47cf38 fld dword ptr [edi + 0x20] */
    const double t2643 = (double)ldf(g + (uint32_t)(edi + 0x20u));
    /* 47cf3b fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2643);
    /* 47cf3f fld dword ptr [esp + 0x10] */
    const double t2644 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 47cf43 fld dword ptr [edi + 0x24] */
    const double t2645 = (double)ldf(g + (uint32_t)(edi + 0x24u));
    /* 47cf46 fcompp  */
    fccv = cmpcc(t2645, t2644);
    /* 47cf48 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 47cf4a test ah, 5 */
    /* 47cf4d jp 0x47cf56 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_47cf56_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_47cf4f_0;
    L_47cf30_0: COVX(0x47cf30);
    /* 47cf30 mov eax, dword ptr [edi + 4] */
    eax = rd32(g + (uint32_t)(edi + 0x4u));
    /* 47cf33 fld dword ptr [eax + 0x24] */
    const double t2646 = (double)ldf(g + (uint32_t)(eax + 0x24u));
    /* 47cf36 jmp 0x47cf77 */
    { const double n0_ = t2646; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_z = fl_r == 0; fl_s = ((int8_t)fl_r < 0);
    goto L_47cf77_0;
    L_48bcf1_0: COVX(0x48bcf1);
    /* 48bcf1 fstp st(0) */
    /* 48bcf3 fld dword ptr [edi + 0x10] */
    const double t2647 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 48bcf6 fcomp st(1) */
    fccv = cmpcc(t2647, x[1]);
    /* 48bcf8 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bcfa test ah, 0x41 */
    /* 48bcfd jne 0x48bdc8 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_48bdc8_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bd03_0;
    L_48bc12_0: COVX(0x48bc12);
    /* 48bc12 fstp st(1) */
    { const double n1_ = x[2]; const double n2_ = x[3]; x[1] = n1_; x[2] = n2_; }
    goto L_48bc14_0;
    L_48bbdc_0: COVX(0x48bbdc);
    /* 48bbdc fld st(1) */
    /* 48bbde fld dword ptr [edx + 0x10] */
    const double t2648 = (double)ldf(g + (uint32_t)(edx + 0x10u));
    /* 48bbe1 fcomp st(1) */
    fccv = cmpcc(t2648, x[1]);
    /* 48bbe3 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bbe5 test ah, 0x41 */
    /* 48bbe8 jp 0x48bc00 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bc00_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bbea_0;
    L_77f41a_0: COVX(0x77f41a);
    /* 77f41a mov esp, ebp */
    esp = ebp;
    /* 77f41c pop ebp */
    const uint32_t t2649 = rd32(g + esp);
    esp += 4;
    ebp = t2649;
    /* 77f41d ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_77f3f4_0: COVX(0x77f3f4);
    /* 77f3f4 fld st(0) */
    /* 77f3f6 fld1  */
    /* 77f3f8 fdivrp st(1) */
    const double t2650 = R(1.0 / x[0]);
    /* 77f3fa fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2650);
    /* 77f3fe fld dword ptr [esi] */
    const double t2651 = (double)ldf(g + (uint32_t)(esi));
    /* 77f400 fld dword ptr [esp + 4] */
    const double t2652 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 77f404 fld st(0) */
    /* 77f406 fmulp st(2) */
    const double t2653 = R(t2651 * t2652);
    /* 77f408 fxch st(1) */
    /* 77f40a fstp dword ptr [esi] */
    stf(g + (uint32_t)(esi), (float)t2653);
    /* 77f40c fld st(0) */
    /* 77f40e fmul dword ptr [esi + 4] */
    const double t2654 = R(t2652 * (double)ldf(g + (uint32_t)(esi + 0x4u)));
    /* 77f411 fstp dword ptr [esi + 4] */
    stf(g + (uint32_t)(esi + 0x4u), (float)t2654);
    /* 77f414 fmul dword ptr [esi + 8] */
    const double t2655 = R(t2652 * (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 77f417 fstp dword ptr [esi + 8] */
    stf(g + (uint32_t)(esi + 0x8u), (float)t2655);
    goto L_77f41a_0;
    L_784bc0_0: COVX(0x784bc0);
    /* 784bc0 sub esp, 0x2c */
    const uint32_t t2656 = (uint32_t)(esp - 0x2cu);
    const uint32_t t2657 = esp;
    esp = t2656;
    /* 784bc3 fld dword ptr [ecx + 0x10] */
    const double t2658 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 784bc6 fld dword ptr [ecx + 0xc] */
    const double t2659 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 784bc9 fld dword ptr [ecx + 0x14] */
    const double t2660 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 784bcc fld dword ptr [eax + 0x10] */
    const double t2661 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 784bcf fstp qword ptr [esp + 0x10] */
    std_(g + (uint32_t)(esp + 0x10u), t2661);
    /* 784bd3 fld dword ptr [eax + 0xc] */
    const double t2662 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 784bd6 fstp qword ptr [esp + 8] */
    std_(g + (uint32_t)(esp + 0x8u), t2662);
    /* 784bda fld dword ptr [eax + 0x14] */
    const double t2663 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 784bdd fstp qword ptr [esp + 0x18] */
    std_(g + (uint32_t)(esp + 0x18u), t2663);
    /* 784be1 fld dword ptr [ecx + 0xc] */
    const double t2664 = (double)ldf(g + (uint32_t)(ecx + 0xcu));
    /* 784be4 fmul dword ptr [eax + 0xc] */
    const double t2665 = R(t2664 * (double)ldf(g + (uint32_t)(eax + 0xcu)));
    /* 784be7 fld dword ptr [ecx + 0x10] */
    const double t2666 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 784bea fmul dword ptr [eax + 0x10] */
    const double t2667 = R(t2666 * (double)ldf(g + (uint32_t)(eax + 0x10u)));
    /* 784bed faddp st(1) */
    const double t2668 = R(t2665 + t2667);
    /* 784bef fld dword ptr [ecx + 0x14] */
    const double t2669 = (double)ldf(g + (uint32_t)(ecx + 0x14u));
    /* 784bf2 fmul dword ptr [eax + 0x14] */
    const double t2670 = R(t2669 * (double)ldf(g + (uint32_t)(eax + 0x14u)));
    /* 784bf5 faddp st(1) */
    const double t2671 = R(t2668 + t2670);
    /* 784bf7 fstp qword ptr [esp + 0x20] */
    std_(g + (uint32_t)(esp + 0x20u), t2671);
    /* 784bfb fld st(1) */
    /* 784bfd fmulp st(2) */
    const double t2672 = R(t2659 * t2659);
    /* 784bff fld st(2) */
    /* 784c01 fmulp st(3) */
    const double t2673 = R(t2658 * t2658);
    /* 784c03 fxch st(1) */
    /* 784c05 faddp st(2) */
    const double t2674 = R(t2673 + t2672);
    /* 784c07 fmul st(0), st(0) */
    const double t2675 = R(t2660 * t2660);
    /* 784c09 faddp st(1) */
    const double t2676 = R(t2674 + t2675);
    /* 784c0b call 0x8290a0 */
    { const double n0_ = t2676; x[0] = n0_; }
    CALL(sub_8290a0, 0x8290a0u, 0x784c10u, 1, 1);
    /* 784c10 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 784c13 fld dword ptr [esp] */
    const double t2677 = (double)ldf(g + (uint32_t)(esp));
    /* 784c16 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2677);
    /* 784c1a fld qword ptr [esp + 8] */
    const double t2678 = ldd(g + (uint32_t)(esp + 0x8u));
    /* 784c1e fmul st(0), st(0) */
    const double t2679 = R(t2678 * t2678);
    /* 784c20 fld qword ptr [esp + 0x10] */
    const double t2680 = ldd(g + (uint32_t)(esp + 0x10u));
    /* 784c24 fmul st(0), st(0) */
    const double t2681 = R(t2680 * t2680);
    /* 784c26 faddp st(1) */
    const double t2682 = R(t2679 + t2681);
    /* 784c28 fld qword ptr [esp + 0x18] */
    const double t2683 = ldd(g + (uint32_t)(esp + 0x18u));
    /* 784c2c fmul st(0), st(0) */
    const double t2684 = R(t2683 * t2683);
    /* 784c2e faddp st(1) */
    const double t2685 = R(t2682 + t2684);
    /* 784c30 call 0x8290a0 */
    { const double n0_ = t2685; x[0] = n0_; }
    CALL(sub_8290a0, 0x8290a0u, 0x784c35u, 1, 1);
    /* 784c35 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)x[0]);
    /* 784c38 fld dword ptr [esp] */
    const double t2686 = (double)ldf(g + (uint32_t)(esp));
    /* 784c3b fmul dword ptr [esp + 4] */
    const double t2687 = R(t2686 * (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 784c3f fdivr qword ptr [esp + 0x20] */
    const double t2688 = R(ldd(g + (uint32_t)(esp + 0x20u)) / t2687);
    /* 784c43 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2688);
    /* 784c47 fld dword ptr [esp + 4] */
    const double t2689 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 784c4b fabs  */
    const double t2690 = __builtin_fabs(t2689);
    /* 784c4d fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2690);
    /* 784c51 fld dword ptr [esp + 4] */
    const double t2691 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 784c55 fcomp qword ptr [0x904de0] */
    fccv = cmpcc(t2691, ldd(g + (uint32_t)(0x904de0u)));
    /* 784c5b fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 784c5d test ah, 5 */
    /* 784c60 jp 0x784c6b */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_784c6b_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_784c62_0;
    L_78186c_0: COVX(0x78186c);
    /* 78186c test eax, eax */
    const uint32_t t2692 = (eax & eax);
    /* 78186e je 0x781895 */
    if (t2692 == 0) {
    fl_z = t2692 == 0; fl_s = ((int32_t)t2692 < 0);
    fl_r = t2692;
    goto L_781895_0;
    }
    fl_z = t2692 == 0; fl_s = ((int32_t)t2692 < 0);
    fl_r = t2692;
    goto L_781870_0;
    L_4eef90_0: COVX(0x4eef90);
    /* 4eef90 sub esp, 0x2c */
    const uint32_t t2693 = (uint32_t)(esp - 0x2cu);
    const uint32_t t2694 = esp;
    esp = t2693;
    /* 4eef93 fld dword ptr [eax + 0xc] */
    const double t2695 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 4eef96 push ebx */
    const uint32_t t2696 = ebx;
    esp -= 4; wr32(g + esp, t2696);
    /* 4eef97 fld qword ptr [0x904e98] */
    const double t2697 = ldd(g + (uint32_t)(0x904e98u));
    /* 4eef9d push ebp */
    const uint32_t t2698 = ebp;
    esp -= 4; wr32(g + esp, t2698);
    /* 4eef9e fmul st(1), st(0) */
    const double t2699 = R(t2695 * t2697);
    /* 4eefa0 push esi */
    const uint32_t t2700 = esi;
    esp -= 4; wr32(g + esp, t2700);
    /* 4eefa1 fld dword ptr [eax] */
    const double t2701 = (double)ldf(g + (uint32_t)(eax));
    /* 4eefa3 mov esi, ecx */
    esi = ecx;
    /* 4eefa5 mov ecx, dword ptr [esi + 4] */
    ecx = rd32(g + (uint32_t)(esi + 0x4u));
    /* 4eefa8 fadd st(2) */
    const double t2702 = R(t2701 + t2699);
    /* 4eefaa mov dword ptr [esp + 0x18], ecx */
    wr32(g + (uint32_t)(esp + 0x18u), ecx);
    /* 4eefae mov ebx, edx */
    ebx = edx;
    /* 4eefb0 mov edx, dword ptr [esi + 8] */
    edx = rd32(g + (uint32_t)(esi + 0x8u));
    /* 4eefb3 fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t2702);
    /* 4eefb7 mov dword ptr [esp + 0x1c], edx */
    wr32(g + (uint32_t)(esp + 0x1cu), edx);
    /* 4eefbb fld dword ptr [eax + 0x10] */
    const double t2703 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 4eefbe push edi */
    const uint32_t t2704 = edi;
    esp -= 4; wr32(g + esp, t2704);
    /* 4eefbf fmul st(1) */
    const double t2705 = R(t2703 * t2697);
    /* 4eefc1 fld dword ptr [eax + 4] */
    const double t2706 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4eefc4 fadd st(1) */
    const double t2707 = R(t2706 + t2705);
    /* 4eefc6 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2707);
    /* 4eefca fld dword ptr [eax + 0x14] */
    const double t2708 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 4eefcd fmulp st(2) */
    const double t2709 = R(t2697 * t2708);
    /* 4eefcf fld dword ptr [eax + 8] */
    const double t2710 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4eefd2 mov eax, dword ptr [esi] */
    eax = rd32(g + (uint32_t)(esi));
    /* 4eefd4 mov dword ptr [esp + 0x18], eax */
    wr32(g + (uint32_t)(esp + 0x18u), eax);
    /* 4eefd8 fadd st(2) */
    const double t2711 = R(t2710 + t2709);
    /* 4eefda fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t2711);
    /* 4eefde fxch st(2) */
    /* 4eefe0 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t2699);
    /* 4eefe4 fxch st(1) */
    /* 4eefe6 fstp dword ptr [esp + 0x34] */
    stf(g + (uint32_t)(esp + 0x34u), (float)t2705);
    /* 4eefea fstp dword ptr [esp + 0x38] */
    stf(g + (uint32_t)(esp + 0x38u), (float)t2709);
    /* 4eefee fld dword ptr [esp + 0x18] */
    const double t2712 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4eeff2 fsub dword ptr [esp + 0x24] */
    const double t2713 = R(t2712 - (double)ldf(g + (uint32_t)(esp + 0x24u)));
    /* 4eeff6 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2713);
    /* 4eeffa fld dword ptr [esp + 0x1c] */
    const double t2714 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4eeffe fsub dword ptr [esp + 0x28] */
    const double t2715 = R(t2714 - (double)ldf(g + (uint32_t)(esp + 0x28u)));
    /* 4ef002 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2715);
    /* 4ef006 fld dword ptr [esp + 0x20] */
    const double t2716 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 4ef00a fsub dword ptr [esp + 0x2c] */
    const double t2717 = R(t2716 - (double)ldf(g + (uint32_t)(esp + 0x2cu)));
    /* 4ef00e fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t2717);
    /* 4ef012 fld dword ptr [esp + 0x18] */
    const double t2718 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ef016 fld dword ptr [esp + 0x1c] */
    const double t2719 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ef01a fld dword ptr [esp + 0x20] */
    const double t2720 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 4ef01e fld dword ptr [esp + 0x34] */
    const double t2721 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 4ef022 fld dword ptr [esp + 0x30] */
    const double t2722 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 4ef026 fld dword ptr [esp + 0x38] */
    const double t2723 = (double)ldf(g + (uint32_t)(esp + 0x38u));
    /* 4ef02a fld st(4) */
    /* 4ef02c fmulp st(5) */
    const double t2724 = R(t2719 * t2719);
    /* 4ef02e fxch st(4) */
    /* 4ef030 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2724);
    /* 4ef034 fld dword ptr [esp + 0x14] */
    const double t2725 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef038 fld st(5) */
    /* 4ef03a fmulp st(6) */
    const double t2726 = R(t2718 * t2718);
    /* 4ef03c fxch st(5) */
    /* 4ef03e fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2726);
    /* 4ef042 fld dword ptr [esp + 0x14] */
    const double t2727 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef046 faddp st(5) */
    const double t2728 = R(t2725 + t2727);
    /* 4ef048 fld st(2) */
    /* 4ef04a fmulp st(3) */
    const double t2729 = R(t2720 * t2720);
    /* 4ef04c fxch st(2) */
    /* 4ef04e fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2729);
    /* 4ef052 fld dword ptr [esp + 0x14] */
    const double t2730 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef056 faddp st(4) */
    const double t2731 = R(t2728 + t2730);
    /* 4ef058 fxch st(3) */
    /* 4ef05a fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2731);
    /* 4ef05e fld dword ptr [esp + 0x14] */
    const double t2732 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef062 fld st(1) */
    /* 4ef064 fmulp st(2) */
    const double t2733 = R(t2722 * t2722);
    /* 4ef066 fxch st(1) */
    /* 4ef068 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2733);
    /* 4ef06c fld dword ptr [esp + 0x14] */
    const double t2734 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef070 fld st(3) */
    /* 4ef072 fmulp st(4) */
    const double t2735 = R(t2721 * t2721);
    /* 4ef074 fxch st(3) */
    /* 4ef076 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2735);
    /* 4ef07a fld dword ptr [esp + 0x14] */
    const double t2736 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef07e faddp st(3) */
    const double t2737 = R(t2734 + t2736);
    /* 4ef080 fld st(1) */
    /* 4ef082 fmulp st(2) */
    const double t2738 = R(t2723 * t2723);
    /* 4ef084 fxch st(1) */
    /* 4ef086 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2738);
    /* 4ef08a fld dword ptr [esp + 0x14] */
    const double t2739 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef08e faddp st(2) */
    const double t2740 = R(t2737 + t2739);
    /* 4ef090 fxch st(1) */
    /* 4ef092 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2740);
    /* 4ef096 fld dword ptr [esp + 0x14] */
    const double t2741 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef09a fcompp  */
    fccv = cmpcc(t2741, t2732);
    /* 4ef09c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef09e test ah, 5 */
    /* 4ef0a1 jp 0x4ef0ad */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef0ad_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef0a3_0;
    L_4efa0c_0: COVX(0x4efa0c);
    /* 4efa0c test eax, eax */
    const uint32_t t2742 = (eax & eax);
    /* 4efa0e je 0x4efac5 */
    if (t2742 == 0) {
    fl_z = t2742 == 0; fl_s = ((int32_t)t2742 < 0);
    fl_r = t2742;
    goto L_4efac5_0;
    }
    fl_z = t2742 == 0; fl_s = ((int32_t)t2742 < 0);
    fl_r = t2742;
    goto L_4efa14_0;
    L_4ef71d_0: COVX(0x4ef71d);
    /* 4ef71d mov eax, dword ptr [esp + 0x14] */
    eax = rd32(g + (uint32_t)(esp + 0x14u));
    /* 4ef721 movzx ecx, word ptr [0x1dcfd68] */
    ecx = rd16z(g + (uint32_t)(0x1dcfd68u));
    /* 4ef728 inc eax */
    const uint32_t t2743 = (uint32_t)(eax + 1u);
    eax = t2743;
    /* 4ef729 add ebp, 0x58 */
    const uint32_t t2744 = (uint32_t)(ebp + 0x58u);
    ebp = t2744;
    /* 4ef72c add ebx, 0x24 */
    const uint32_t t2745 = (uint32_t)(ebx + 0x24u);
    ebx = t2745;
    /* 4ef72f cmp eax, ecx */
    const uint32_t t2746 = eax;
    const uint32_t t2747 = ecx;
    /* 4ef731 mov dword ptr [esp + 0x14], eax */
    wr32(g + (uint32_t)(esp + 0x14u), eax);
    /* 4ef735 jl 0x4ef654 */
    if ((int32_t)t2746 < (int32_t)t2747) {
    fl_z = (uint32_t)t2746 == (uint32_t)t2747; fl_s = ((int32_t)(uint32_t)(t2746 - t2747) < 0);
    goto L_4ef654_0;
    }
    fl_z = (uint32_t)t2746 == (uint32_t)t2747; fl_s = ((int32_t)(uint32_t)(t2746 - t2747) < 0);
    fl_a = t2746; fl_b = t2747;
    goto L_4ef73b_0;
    L_4ef674_0: COVX(0x4ef674);
    /* 4ef674 mov eax, dword ptr [0x1a5a794] */
    eax = rd32(g + (uint32_t)(0x1a5a794u));
    /* 4ef679 mov ecx, edx */
    ecx = edx;
    /* 4ef67b imul ecx, ecx, 0x7c */
    const uint32_t t2748 = (uint32_t)(ecx * 0x7cu);
    ecx = t2748;
    /* 4ef67e add eax, ecx */
    const uint32_t t2749 = (uint32_t)(eax + ecx);
    eax = t2749;
    /* 4ef680 mov ecx, 0x16 */
    ecx = 0x16u;
    /* 4ef685 mov esi, ebp */
    esi = ebp;
    /* 4ef687 mov edi, eax */
    edi = eax;
    /* 4ef689 rep movsd  */
    while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }
    /* 4ef68b mov ecx, dword ptr [ebx] */
    ecx = rd32(g + (uint32_t)(ebx));
    /* 4ef68d mov dword ptr [eax + 0x58], ecx */
    wr32(g + (uint32_t)(eax + 0x58u), ecx);
    /* 4ef690 mov ecx, dword ptr [ebx + 4] */
    ecx = rd32(g + (uint32_t)(ebx + 0x4u));
    /* 4ef693 mov dword ptr [eax + 0x5c], ecx */
    wr32(g + (uint32_t)(eax + 0x5cu), ecx);
    /* 4ef696 mov ecx, dword ptr [ebx + 8] */
    ecx = rd32(g + (uint32_t)(ebx + 0x8u));
    /* 4ef699 mov dword ptr [eax + 0x60], ecx */
    wr32(g + (uint32_t)(eax + 0x60u), ecx);
    /* 4ef69c mov ecx, dword ptr [ebx + 0xc] */
    ecx = rd32(g + (uint32_t)(ebx + 0xcu));
    /* 4ef69f mov dword ptr [eax + 0x64], ecx */
    wr32(g + (uint32_t)(eax + 0x64u), ecx);
    /* 4ef6a2 mov ecx, dword ptr [ebx + 0x10] */
    ecx = rd32(g + (uint32_t)(ebx + 0x10u));
    /* 4ef6a5 mov dword ptr [eax + 0x68], ecx */
    wr32(g + (uint32_t)(eax + 0x68u), ecx);
    /* 4ef6a8 mov ecx, dword ptr [ebx + 0x14] */
    ecx = rd32(g + (uint32_t)(ebx + 0x14u));
    /* 4ef6ab mov dword ptr [eax + 0x6c], ecx */
    wr32(g + (uint32_t)(eax + 0x6cu), ecx);
    /* 4ef6ae mov ecx, dword ptr [ebx + 0x18] */
    ecx = rd32(g + (uint32_t)(ebx + 0x18u));
    /* 4ef6b1 mov dword ptr [eax + 0x70], ecx */
    wr32(g + (uint32_t)(eax + 0x70u), ecx);
    /* 4ef6b4 mov ecx, dword ptr [ebx + 0x1c] */
    ecx = rd32(g + (uint32_t)(ebx + 0x1cu));
    /* 4ef6b7 mov dword ptr [eax + 0x74], ecx */
    wr32(g + (uint32_t)(eax + 0x74u), ecx);
    /* 4ef6ba mov ecx, dword ptr [ebx + 0x20] */
    ecx = rd32(g + (uint32_t)(ebx + 0x20u));
    /* 4ef6bd inc edx */
    const uint32_t t2750 = (uint32_t)(edx + 1u);
    edx = t2750;
    /* 4ef6be cmp dword ptr [0x1a5a798], 0 */
    const uint32_t t2751 = rd32(g + (uint32_t)(0x1a5a798u));
    const uint32_t t2752 = 0x0u;
    /* 4ef6c5 mov dword ptr [eax + 0x78], ecx */
    wr32(g + (uint32_t)(eax + 0x78u), ecx);
    /* 4ef6c8 mov dword ptr [0x1dcfd24], edx */
    wr32(g + (uint32_t)(0x1dcfd24u), edx);
    /* 4ef6ce je 0x4ef71d */
    if (t2751 == t2752) {
    fl_z = (uint32_t)t2751 == (uint32_t)t2752; fl_s = ((int32_t)(uint32_t)(t2751 - t2752) < 0);
    goto L_4ef71d_0;
    }
    fl_z = (uint32_t)t2751 == (uint32_t)t2752; fl_s = ((int32_t)(uint32_t)(t2751 - t2752) < 0);
    fl_a = t2751; fl_b = t2752;
    goto L_4ef6d0_0;
    L_4ee0df_0: COVX(0x4ee0df);
    /* 4ee0df fld dword ptr [edi] */
    const double t2753 = (double)ldf(g + (uint32_t)(edi));
    /* 4ee0e1 fld dword ptr [esp + 0x14] */
    const double t2754 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ee0e5 fcompp  */
    fccv = cmpcc(t2754, t2753);
    /* 4ee0e7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee0e9 test ah, 0x41 */
    /* 4ee0ec jp 0x4edca7 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee0f2_0;
    L_4ee064_0: COVX(0x4ee064);
    /* 4ee064 fld dword ptr [esp + 0x18] */
    const double t2755 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ee068 fld dword ptr [ecx + 0x30] */
    const double t2756 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 4ee06b fcompp  */
    fccv = cmpcc(t2756, t2755);
    /* 4ee06d fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee06f test ah, 5 */
    /* 4ee072 jp 0x4ee07b */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ee07b_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ee074_0;
    L_4ee05d_0: COVX(0x4ee05d);
    /* 4ee05d fld dword ptr [ecx + 0x2c] */
    const double t2757 = (double)ldf(g + (uint32_t)(ecx + 0x2cu));
    /* 4ee060 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2757);
    goto L_4ee064_0;
    L_4edfe6_0: COVX(0x4edfe6);
    /* 4edfe6 fld dword ptr [esp + 0x1c] */
    const double t2758 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4edfea fld dword ptr [ecx + 0x28] */
    const double t2759 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4edfed fcompp  */
    fccv = cmpcc(t2759, t2758);
    /* 4edfef fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4edff1 test ah, 5 */
    /* 4edff4 jp 0x4edffd */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4edffd_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4edff6_0;
    L_4edfdf_0: COVX(0x4edfdf);
    /* 4edfdf fld dword ptr [ecx + 0x24] */
    const double t2760 = (double)ldf(g + (uint32_t)(ecx + 0x24u));
    /* 4edfe2 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2760);
    goto L_4edfe6_0;
    L_4edf61_0: COVX(0x4edf61);
    /* 4edf61 fld dword ptr [ecx + 0x1c] */
    const double t2761 = (double)ldf(g + (uint32_t)(ecx + 0x1cu));
    /* 4edf64 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2761);
    goto L_4edf68_0;
    L_47d12c_0: COVX(0x47d12c);
    /* 47d12c mov eax, dword ptr [esp + 0x1c] */
    eax = rd32(g + (uint32_t)(esp + 0x1cu));
    /* 47d130 dec eax */
    const uint32_t t2762 = (uint32_t)(eax - 1u);
    eax = t2762;
    /* 47d131 add esi, 0x20 */
    const uint32_t t2763 = (uint32_t)(esi + 0x20u);
    esi = t2763;
    /* 47d134 cmp ax, bx */
    const uint32_t t2764 = (eax & 0xFFFFu);
    const uint32_t t2765 = (ebx & 0xFFFFu);
    /* 47d137 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 47d13b jg 0x47d022 */
    if ((int16_t)(uint16_t)t2764 > (int16_t)(uint16_t)t2765) {
    fl_z = (uint16_t)t2764 == (uint16_t)t2765; fl_s = ((int16_t)(uint16_t)(t2764 - t2765) < 0);
    goto L_47d022_0;
    }
    fl_z = (uint16_t)t2764 == (uint16_t)t2765; fl_s = ((int16_t)(uint16_t)(t2764 - t2765) < 0);
    fl_a = t2764; fl_b = t2765;
    goto L_47d141_0;
    L_47d031_0: COVX(0x47d031);
    /* 47d031 fld dword ptr [esi] */
    const double t2766 = (double)ldf(g + (uint32_t)(esi));
    /* 47d033 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2766);
    /* 47d037 fld dword ptr [esi + 4] */
    const double t2767 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 47d03a fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2767);
    /* 47d03e fld dword ptr [esp + 0x14] */
    const double t2768 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 47d042 fsubrp st(2) */
    const double t2769 = R(t2768 - x[1]);
    /* 47d044 fxch st(1) */
    /* 47d046 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2769);
    /* 47d04a fld dword ptr [esi + 8] */
    const double t2770 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 47d04d fsubrp st(3) */
    const double t2771 = R(t2770 - x[3]);
    /* 47d04f fxch st(2) */
    /* 47d051 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2771);
    /* 47d055 fld dword ptr [esp + 0x14] */
    const double t2772 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 47d059 fmul st(0), st(0) */
    const double t2773 = R(t2772 * t2772);
    /* 47d05b fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2773);
    /* 47d05f test edi, 0x2002 */
    const uint32_t t2774 = (edi & 0x2002u);
    /* 47d065 je 0x47d095 */
    if (t2774 == 0) {
    { const double n0_ = x[2]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_z = t2774 == 0; fl_s = ((int32_t)t2774 < 0);
    fl_r = t2774;
    goto L_47d095_0;
    }
    { const double n0_ = x[2]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_z = t2774 == 0; fl_s = ((int32_t)t2774 < 0);
    fl_r = t2774;
    goto L_47d067_0;
    L_47ce8a_0: COVX(0x47ce8a);
    /* 47ce8a mov eax, dword ptr [edi + 0x18] */
    eax = rd32(g + (uint32_t)(edi + 0x18u));
    /* 47ce8d test eax, eax */
    const uint32_t t2775 = (eax & eax);
    /* 47ce8f je 0x47ce9a */
    if (t2775 == 0) {
    fl_z = t2775 == 0; fl_s = ((int32_t)t2775 < 0);
    fl_r = t2775;
    goto L_47ce9a_0;
    }
    fl_z = t2775 == 0; fl_s = ((int32_t)t2775 < 0);
    fl_r = t2775;
    goto L_47ce91_0;
    L_47ce81_0: COVX(0x47ce81);
    /* 47ce81 push eax */
    const uint32_t t2776 = eax;
    esp -= 4; wr32(g + esp, t2776);
    /* 47ce82 call 0x427680 */
    esp -= 4; wr32(g + esp, 0x47ce87u);
    goto L_427680_0;
    L_47ce5b_0: COVX(0x47ce5b);
    /* 47ce5b mov eax, dword ptr [edi + 0x14] */
    eax = rd32(g + (uint32_t)(edi + 0x14u));
    /* 47ce5e test eax, eax */
    const uint32_t t2777 = (eax & eax);
    /* 47ce60 je 0x47ce6b */
    if (t2777 == 0) {
    fl_z = t2777 == 0; fl_s = ((int32_t)t2777 < 0);
    fl_r = t2777;
    goto L_47ce6b_0;
    }
    fl_z = t2777 == 0; fl_s = ((int32_t)t2777 < 0);
    fl_r = t2777;
    goto L_47ce62_0;
    L_47ce52_0: COVX(0x47ce52);
    /* 47ce52 push eax */
    const uint32_t t2778 = eax;
    esp -= 4; wr32(g + esp, t2778);
    /* 47ce53 call 0x4275b0 */
    esp -= 4; wr32(g + esp, 0x47ce58u);
    goto L_4275b0_0;
    L_47cf56_0: COVX(0x47cf56);
    /* 47cf56 fld dword ptr [esp + 0x10] */
    const double t2779 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 47cf5a fld dword ptr [edi + 0x28] */
    const double t2780 = (double)ldf(g + (uint32_t)(edi + 0x28u));
    /* 47cf5d fcompp  */
    fccv = cmpcc(t2780, t2779);
    /* 47cf5f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 47cf61 test ah, 5 */
    /* 47cf64 jp 0x47cf6d */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_47cf6d_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_47cf66_0;
    L_47cf4f_0: COVX(0x47cf4f);
    /* 47cf4f fld dword ptr [edi + 0x24] */
    const double t2781 = (double)ldf(g + (uint32_t)(edi + 0x24u));
    /* 47cf52 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2781);
    goto L_47cf56_0;
    L_47cf77_0: COVX(0x47cf77);
    /* 47cf77 fadd dword ptr [esp + 0x3c] */
    const double t2782 = R(x[0] + (double)ldf(g + (uint32_t)(esp + 0x3cu)));
    /* 47cf7b fadd st(1) */
    const double t2783 = R(t2782 + x[1]);
    /* 47cf7d fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2783);
    /* 47cf81 fld dword ptr [esp + 0x18] */
    const double t2784 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 47cf85 fld dword ptr [esp + 0x1c] */
    const double t2785 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 47cf89 fld st(1) */
    /* 47cf8b fmulp st(2) */
    const double t2786 = R(t2784 * t2784);
    /* 47cf8d fxch st(1) */
    /* 47cf8f fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2786);
    /* 47cf93 fld dword ptr [esp + 0x1c] */
    const double t2787 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 47cf97 fcompp  */
    fccv = cmpcc(t2787, t2785);
    /* 47cf99 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 47cf9b test ah, 0x41 */
    /* 47cf9e jne 0x47cfcd */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_47cfcd_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_47cfa0_0;
    L_48bdc8_0: COVX(0x48bdc8);
    /* 48bdc8 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; x[0] = n0_; x[1] = n1_; }
    goto L_48bdca_0;
    L_48bd03_0: COVX(0x48bd03);
    /* 48bd03 fld dword ptr [edi + 0x14] */
    const double t2788 = (double)ldf(g + (uint32_t)(edi + 0x14u));
    /* 48bd06 mov esi, dword ptr [esp + 0x24] */
    esi = rd32(g + (uint32_t)(esp + 0x24u));
    /* 48bd0a fadd st(3) */
    const double t2789 = R(t2788 + x[2]);
    /* 48bd0c lea edx, [edi + 8] */
    edx = (uint32_t)(edi + 0x8u);
    /* 48bd0f add esi, 4 */
    const uint32_t t2790 = (uint32_t)(esi + 0x4u);
    esi = t2790;
    /* 48bd12 add esi, 4 */
    const uint32_t t2791 = (uint32_t)(esi + 0x4u);
    esi = t2791;
    /* 48bd15 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2789);
    /* 48bd19 add edx, 4 */
    const uint32_t t2792 = (uint32_t)(edx + 0x4u);
    edx = t2792;
    /* 48bd1c fld dword ptr [edx - 4] */
    const double t2793 = (double)ldf(g + (uint32_t)(edx + 0xfffffffcu));
    /* 48bd1f fsub dword ptr [esi - 4] */
    const double t2794 = R(t2793 - (double)ldf(g + (uint32_t)(esi + 0xfffffffcu)));
    /* 48bd22 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2794);
    /* 48bd26 fld dword ptr [esp + 0x1c] */
    const double t2795 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bd2a fmul st(0), st(0) */
    const double t2796 = R(t2795 * t2795);
    /* 48bd2c fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2796);
    /* 48bd30 fld dword ptr [esp + 0x14] */
    const double t2797 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48bd34 fld dword ptr [esp + 0x18] */
    const double t2798 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 48bd38 fcom st(1) */
    fccv = cmpcc(t2798, t2797);
    /* 48bd3a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bd3c test ah, 5 */
    /* 48bd3f jnp 0x48bdad */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2798; const double n1_ = t2797; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_48bdad_0;
    }
    { const double n0_ = t2798; const double n1_ = t2797; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_48bd41_0;
    L_48bc14_0: COVX(0x48bc14);
    /* 48bc14 fld dword ptr [edx + 0x10] */
    const double t2799 = (double)ldf(g + (uint32_t)(edx + 0x10u));
    /* 48bc17 fcomp st(1) */
    fccv = cmpcc(t2799, x[0]);
    /* 48bc19 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bc1b test ah, 5 */
    /* 48bc1e jp 0x48bdc8 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_48bdc8_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_48bc24_0;
    L_48bc00_0: COVX(0x48bc00);
    /* 48bc00 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bc02_0;
    L_48bbea_0: COVX(0x48bbea);
    /* 48bbea mov edx, dword ptr [edx] */
    edx = rd32(g + (uint32_t)(edx));
    /* 48bbec test edx, edx */
    const uint32_t t2800 = (edx & edx);
    /* 48bbee je 0x48bcef */
    if (t2800 == 0) {
    fl_z = t2800 == 0; fl_s = ((int32_t)t2800 < 0);
    fl_r = t2800;
    goto L_48bcef_0;
    }
    fl_z = t2800 == 0; fl_s = ((int32_t)t2800 < 0);
    fl_r = t2800;
    goto L_48bbf4_0;
    L_784c6b_0: COVX(0x784c6b);
    /* 784c6b xor eax, eax */
    eax = 0u;
    /* 784c6d add esp, 0x2c */
    const uint32_t t2801 = (uint32_t)(esp + 0x2cu);
    esp = t2801;
    /* 784c70 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_784c62_0: COVX(0x784c62);
    /* 784c62 mov eax, 1 */
    eax = 0x1u;
    /* 784c67 add esp, 0x2c */
    const uint32_t t2802 = (uint32_t)(esp + 0x2cu);
    esp = t2802;
    /* 784c6a ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_781895_0: COVX(0x781895);
    /* 781895 test ebx, ebx */
    const uint32_t t2803 = (ebx & ebx);
    /* 781897 je 0x781926 */
    if (t2803 == 0) {
    fl_z = t2803 == 0; fl_s = ((int32_t)t2803 < 0);
    goto L_781926_0;
    }
    fl_z = t2803 == 0; fl_s = ((int32_t)t2803 < 0);
    fl_r = t2803;
    goto L_78189d_0;
    L_781870_0: COVX(0x781870);
    /* 781870 fld dword ptr [esi] */
    const double t2804 = (double)ldf(g + (uint32_t)(esi));
    /* 781872 mov edx, ebx */
    edx = ebx;
    /* 781874 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2804);
    /* 781878 mov eax, edi */
    eax = edi;
    /* 78187a fld dword ptr [esi + 4] */
    const double t2805 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 78187d lea ecx, [esp + 8] */
    ecx = (uint32_t)(esp + 0x8u);
    /* 781881 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t2805);
    /* 781885 fld dword ptr [esi + 8] */
    const double t2806 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 781888 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2806);
    /* 78188c call 0x780310 */
    esp -= 4; wr32(g + esp, 0x781891u);
    goto L_780310_0;
    L_4ef0ad_0: COVX(0x4ef0ad);
    /* 4ef0ad fld dword ptr [ebx] */
    const double t2807 = (double)ldf(g + (uint32_t)(ebx));
    /* 4ef0af lea ebp, [ebx + 0xc] */
    ebp = (uint32_t)(ebx + 0xcu);
    /* 4ef0b2 fsub dword ptr [ebp] */
    const double t2808 = R(t2807 - (double)ldf(g + (uint32_t)(ebp)));
    /* 4ef0b5 fabs  */
    const double t2809 = __builtin_fabs(t2808);
    /* 4ef0b7 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2809);
    /* 4ef0bb fld dword ptr [esp + 0x14] */
    const double t2810 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef0bf fld qword ptr [0x904e60] */
    const double t2811 = ldd(g + (uint32_t)(0x904e60u));
    /* 4ef0c5 fcom st(1) */
    fccv = cmpcc(t2811, t2810);
    /* 4ef0c7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef0c9 test ah, 0x41 */
    /* 4ef0cc jne 0x4ef0fe */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t2811; const double n1_ = t2810; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ef0fe_0;
    }
    { const double n0_ = t2811; const double n1_ = t2810; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ef0ce_0;
    L_4ef0a3_0: COVX(0x4ef0a3);
    /* 4ef0a3 xor eax, eax */
    eax = 0u;
    /* 4ef0a5 pop edi */
    const uint32_t t2812 = rd32(g + esp);
    esp += 4;
    edi = t2812;
    /* 4ef0a6 pop esi */
    const uint32_t t2813 = rd32(g + esp);
    esp += 4;
    esi = t2813;
    /* 4ef0a7 pop ebp */
    const uint32_t t2814 = rd32(g + esp);
    esp += 4;
    ebp = t2814;
    /* 4ef0a8 pop ebx */
    const uint32_t t2815 = rd32(g + esp);
    esp += 4;
    ebx = t2815;
    /* 4ef0a9 add esp, 0x2c */
    const uint32_t t2816 = (uint32_t)(esp + 0x2cu);
    esp = t2816;
    /* 4ef0ac ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efac5_0: COVX(0x4efac5);
    /* 4efac5 mov esi, dword ptr [esp + 0xa8] */
    esi = rd32(g + (uint32_t)(esp + 0xa8u));
    /* 4efacc lea edx, [esp + 0x4c] */
    edx = (uint32_t)(esp + 0x4cu);
    /* 4efad0 lea eax, [esp + 0x34] */
    eax = (uint32_t)(esp + 0x34u);
    /* 4efad4 mov ecx, esi */
    ecx = esi;
    /* 4efad6 call 0x780310 */
    esp -= 4; wr32(g + esp, 0x4efadbu);
    goto L_780310_0;
    L_4efa14_0: COVX(0x4efa14);
    /* 4efa14 cmp dword ptr [esp + 0x88], 0 */
    const uint32_t t2817 = rd32(g + (uint32_t)(esp + 0x88u));
    const uint32_t t2818 = 0x0u;
    /* 4efa1c mov ecx, dword ptr [ebp] */
    ecx = rd32(g + (uint32_t)(ebp));
    /* 4efa1f mov edx, dword ptr [ebp + 4] */
    edx = rd32(g + (uint32_t)(ebp + 0x4u));
    /* 4efa22 mov eax, dword ptr [ebp + 8] */
    eax = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 4efa25 mov dword ptr [esp + 0x6c], ecx */
    wr32(g + (uint32_t)(esp + 0x6cu), ecx);
    /* 4efa29 fld dword ptr [esp + 0x6c] */
    const double t2819 = (double)ldf(g + (uint32_t)(esp + 0x6cu));
    /* 4efa2d fsub dword ptr [esp + 0x4c] */
    const double t2820 = R(t2819 - (double)ldf(g + (uint32_t)(esp + 0x4cu)));
    /* 4efa31 mov dword ptr [esp + 0x70], edx */
    wr32(g + (uint32_t)(esp + 0x70u), edx);
    /* 4efa35 mov dword ptr [esp + 0x74], eax */
    wr32(g + (uint32_t)(esp + 0x74u), eax);
    /* 4efa39 lea eax, [esp + 0x6c] */
    eax = (uint32_t)(esp + 0x6cu);
    /* 4efa3d fstp dword ptr [esp + 0x6c] */
    stf(g + (uint32_t)(esp + 0x6cu), (float)t2820);
    /* 4efa41 fld dword ptr [esp + 0x70] */
    const double t2821 = (double)ldf(g + (uint32_t)(esp + 0x70u));
    /* 4efa45 fsub dword ptr [esp + 0x50] */
    const double t2822 = R(t2821 - (double)ldf(g + (uint32_t)(esp + 0x50u)));
    /* 4efa49 fstp dword ptr [esp + 0x70] */
    stf(g + (uint32_t)(esp + 0x70u), (float)t2822);
    /* 4efa4d fld dword ptr [esp + 0x74] */
    const double t2823 = (double)ldf(g + (uint32_t)(esp + 0x74u));
    /* 4efa51 fsub dword ptr [esp + 0x54] */
    const double t2824 = R(t2823 - (double)ldf(g + (uint32_t)(esp + 0x54u)));
    /* 4efa55 fstp dword ptr [esp + 0x74] */
    stf(g + (uint32_t)(esp + 0x74u), (float)t2824);
    /* 4efa59 je 0x4efa9e */
    if (t2817 == t2818) {
    fl_z = (uint32_t)t2817 == (uint32_t)t2818; fl_s = ((int32_t)(uint32_t)(t2817 - t2818) < 0);
    fl_a = t2817; fl_b = t2818;
    goto L_4efa9e_0;
    }
    fl_z = (uint32_t)t2817 == (uint32_t)t2818; fl_s = ((int32_t)(uint32_t)(t2817 - t2818) < 0);
    fl_a = t2817; fl_b = t2818;
    goto L_4efa5b_0;
    L_4ef73b_0: COVX(0x4ef73b);
    /* 4ef73b fstp st(0) */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_4ef73d_0;
    L_4ef6d0_0: COVX(0x4ef6d0);
    /* 4ef6d0 mov edx, dword ptr [ebp + 8] */
    edx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 4ef6d3 mov eax, dword ptr [ebp + 0xc] */
    eax = rd32(g + (uint32_t)(ebp + 0xcu));
    /* 4ef6d6 mov ecx, dword ptr [ebp + 0x10] */
    ecx = rd32(g + (uint32_t)(ebp + 0x10u));
    /* 4ef6d9 mov dword ptr [esp + 0x18], edx */
    wr32(g + (uint32_t)(esp + 0x18u), edx);
    /* 4ef6dd fld dword ptr [esp + 0x18] */
    const double t2825 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ef6e1 fmul st(1) */
    const double t2826 = R(t2825 * x[0]);
    /* 4ef6e3 mov dword ptr [esp + 0x1c], eax */
    wr32(g + (uint32_t)(esp + 0x1cu), eax);
    /* 4ef6e7 mov dword ptr [esp + 0x20], ecx */
    wr32(g + (uint32_t)(esp + 0x20u), ecx);
    /* 4ef6eb push 0 */
    const uint32_t t2827 = 0x0u;
    esp -= 4; wr32(g + esp, t2827);
    /* 4ef6ed fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2826);
    /* 4ef6f1 lea edx, [esp + 0x1c] */
    edx = (uint32_t)(esp + 0x1cu);
    /* 4ef6f5 fld dword ptr [esp + 0x20] */
    const double t2828 = (double)ldf(g + (uint32_t)(esp + 0x20u));
    /* 4ef6f9 push edx */
    const uint32_t t2829 = edx;
    esp -= 4; wr32(g + esp, t2829);
    /* 4ef6fa fmul st(1) */
    const double t2830 = R(t2828 * x[0]);
    /* 4ef6fc push ebx */
    const uint32_t t2831 = ebx;
    esp -= 4; wr32(g + esp, t2831);
    /* 4ef6fd fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2830);
    /* 4ef701 fmul dword ptr [esp + 0x2c] */
    const double t2832 = R(x[0] * (double)ldf(g + (uint32_t)(esp + 0x2cu)));
    /* 4ef705 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t2832);
    /* 4ef709 call 0x4ee9b0 */
    esp -= 4; wr32(g + esp, 0x4ef70eu);
    goto L_4ee9b0_0;
    L_4ee0f2_0: COVX(0x4ee0f2);
    /* 4ee0f2 fld dword ptr [edi + 4] */
    const double t2833 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 4ee0f5 fld dword ptr [esp + 0x18] */
    const double t2834 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 4ee0f9 fcompp  */
    fccv = cmpcc(t2834, t2833);
    /* 4ee0fb fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee0fd test ah, 0x41 */
    /* 4ee100 jp 0x4edca7 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee106_0;
    L_4ee07b_0: COVX(0x4ee07b);
    /* 4ee07b fld dword ptr [esp + 0x1c] */
    const double t2835 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ee07f fld dword ptr [ecx + 0x34] */
    const double t2836 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4ee082 fcompp  */
    fccv = cmpcc(t2836, t2835);
    /* 4ee084 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee086 test ah, 5 */
    /* 4ee089 jp 0x4ee092 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ee092_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ee08b_0;
    L_4ee074_0: COVX(0x4ee074);
    /* 4ee074 fld dword ptr [ecx + 0x30] */
    const double t2837 = (double)ldf(g + (uint32_t)(ecx + 0x30u));
    /* 4ee077 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2837);
    goto L_4ee07b_0;
    L_4edff6_0: COVX(0x4edff6);
    /* 4edff6 fld dword ptr [ecx + 0x28] */
    const double t2838 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4edff9 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2838);
    goto L_4edffd_0;
    L_47d141_0: COVX(0x47d141);
    /* 47d141 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = (uint16_t)fl_a == (uint16_t)fl_b; fl_s = ((int16_t)(uint16_t)(fl_a - fl_b) < 0);
    goto L_47d143_0;
    L_47d095_0: COVX(0x47d095);
    /* 47d095 fsubr dword ptr [esp + 0x10] */
    const double t2839 = R((double)ldf(g + (uint32_t)(esp + 0x10u)) - x[0]);
    /* 47d099 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2839);
    /* 47d09d fld dword ptr [esp + 0x10] */
    const double t2840 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 47d0a1 fmul st(0), st(0) */
    const double t2841 = R(t2840 * t2840);
    { const double n0_ = t2841; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_47d0a3_0;
    L_47d067_0: COVX(0x47d067);
    /* 47d067 fstp st(0) */
    /* 47d069 fld dword ptr [0x8af004] */
    const double t2842 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 47d06f jmp 0x47d0a3 */
    { const double n0_ = t2842; x[0] = n0_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_47d0a3_0;
    L_47ce9a_0: COVX(0x47ce9a);
    /* 47ce9a mov eax, dword ptr [edi + 0x14] */
    eax = rd32(g + (uint32_t)(edi + 0x14u));
    /* 47ce9d test eax, eax */
    const uint32_t t2843 = (eax & eax);
    /* 47ce9f je 0x47ceaa */
    if (t2843 == 0) {
    fl_z = t2843 == 0; fl_s = ((int32_t)t2843 < 0);
    fl_r = t2843;
    goto L_47ceaa_0;
    }
    fl_z = t2843 == 0; fl_s = ((int32_t)t2843 < 0);
    fl_r = t2843;
    goto L_47cea1_0;
    L_47ce91_0: COVX(0x47ce91);
    /* 47ce91 push eax */
    const uint32_t t2844 = eax;
    esp -= 4; wr32(g + esp, t2844);
    /* 47ce92 call 0x4275b0 */
    esp -= 4; wr32(g + esp, 0x47ce97u);
    goto L_4275b0_0;
    L_47ce87_0: COVX(0x47ce87);
    /* 47ce87 add esp, 4 */
    const uint32_t t2845 = (uint32_t)(esp + 0x4u);
    esp = t2845;
    fl_z = t2845 == 0; fl_s = ((int32_t)t2845 < 0);
    fl_r = t2845;
    goto L_47ce8a_0;
    L_47ce6b_0: COVX(0x47ce6b);
    /* 47ce6b mov eax, dword ptr [edi + 0x1c] */
    eax = rd32(g + (uint32_t)(edi + 0x1cu));
    /* 47ce6e test eax, eax */
    const uint32_t t2846 = (eax & eax);
    /* 47ce70 je 0x47ceaa */
    if (t2846 == 0) {
    fl_z = t2846 == 0; fl_s = ((int32_t)t2846 < 0);
    fl_r = t2846;
    goto L_47ceaa_0;
    }
    fl_z = t2846 == 0; fl_s = ((int32_t)t2846 < 0);
    fl_r = t2846;
    goto L_47ce72_0;
    L_47ce62_0: COVX(0x47ce62);
    /* 47ce62 push eax */
    const uint32_t t2847 = eax;
    esp -= 4; wr32(g + esp, t2847);
    /* 47ce63 call 0x4274e0 */
    esp -= 4; wr32(g + esp, 0x47ce68u);
    goto L_4274e0_0;
    L_47ce58_0: COVX(0x47ce58);
    /* 47ce58 add esp, 4 */
    const uint32_t t2848 = (uint32_t)(esp + 0x4u);
    esp = t2848;
    fl_z = t2848 == 0; fl_s = ((int32_t)t2848 < 0);
    fl_r = t2848;
    goto L_47ce5b_0;
    L_47cf6d_0: COVX(0x47cf6d);
    /* 47cf6d mov edx, dword ptr [edi + 4] */
    edx = rd32(g + (uint32_t)(edi + 0x4u));
    /* 47cf70 fld dword ptr [edx + 0x24] */
    const double t2849 = (double)ldf(g + (uint32_t)(edx + 0x24u));
    /* 47cf73 fmul dword ptr [esp + 0x10] */
    const double t2850 = R(t2849 * (double)ldf(g + (uint32_t)(esp + 0x10u)));
    { const double n0_ = t2850; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; const double n4_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    goto L_47cf77_0;
    L_47cf66_0: COVX(0x47cf66);
    /* 47cf66 fld dword ptr [edi + 0x28] */
    const double t2851 = (double)ldf(g + (uint32_t)(edi + 0x28u));
    /* 47cf69 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2851);
    goto L_47cf6d_0;
    L_47cfcd_0: COVX(0x47cfcd);
    /* 47cfcd sub esi, 0xc */
    const uint32_t t2852 = (uint32_t)(esi - 0xcu);
    const uint32_t t2853 = esi;
    esi = t2852;
    /* 47cfd0 cmp esi, ecx */
    const uint32_t t2854 = esi;
    const uint32_t t2855 = ecx;
    /* 47cfd2 jae 0x47cdc5 */
    if (t2854 >= t2855) {
    fl_z = (uint32_t)t2854 == (uint32_t)t2855; fl_s = ((int32_t)(uint32_t)(t2854 - t2855) < 0);
    goto L_47cdc5_0;
    }
    fl_z = (uint32_t)t2854 == (uint32_t)t2855; fl_s = ((int32_t)(uint32_t)(t2854 - t2855) < 0);
    fl_a = t2854; fl_b = t2855;
    goto L_47cfd8_0;
    L_47cfa0_0: COVX(0x47cfa0);
    /* 47cfa0 mov dword ptr [ebp + 4], edi */
    wr32(g + (uint32_t)(ebp + 0x4u), edi);
    /* 47cfa3 mov eax, dword ptr [esi + 8] */
    eax = rd32(g + (uint32_t)(esi + 0x8u));
    /* 47cfa6 mov dword ptr [ebp + 8], eax */
    wr32(g + (uint32_t)(ebp + 0x8u), eax);
    /* 47cfa9 mov edx, dword ptr [esi] */
    edx = rd32(g + (uint32_t)(esi));
    /* 47cfab mov ax, word ptr [0x1de9484] */
    eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
    /* 47cfb1 mov dword ptr [ebp], edx */
    wr32(g + (uint32_t)(ebp), edx);
    /* 47cfb4 inc ax */
    const uint32_t t2856 = (uint32_t)((eax & 0xFFFFu) + 1u);
    eax = (eax & 0xFFFF0000u) | ((t2856) & 0xFFFFu);
    /* 47cfb6 mov edx, 0x400 */
    edx = 0x400u;
    /* 47cfbb add ebp, 0xc */
    const uint32_t t2857 = (uint32_t)(ebp + 0xcu);
    ebp = t2857;
    /* 47cfbe cmp ax, dx */
    const uint32_t t2858 = (eax & 0xFFFFu);
    const uint32_t t2859 = (edx & 0xFFFFu);
    /* 47cfc1 mov word ptr [0x1de9484], ax */
    wr16(g + (uint32_t)(0x1de9484u), (eax & 0xFFFFu));
    /* 47cfc7 jge 0x47d071 */
    if ((int16_t)(uint16_t)t2858 >= (int16_t)(uint16_t)t2859) {
    fl_z = (uint16_t)t2858 == (uint16_t)t2859; fl_s = ((int16_t)(uint16_t)(t2858 - t2859) < 0);
    fl_a = t2858; fl_b = t2859;
    goto L_47d071_0;
    }
    fl_z = (uint16_t)t2858 == (uint16_t)t2859; fl_s = ((int16_t)(uint16_t)(t2858 - t2859) < 0);
    goto L_47cfcd_0;
    L_48bdad_0: COVX(0x48bdad);
    /* 48bdad fstp st(0) */
    /* 48bdaf jmp 0x48bdb3 */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bdb3_0;
    L_48bd41_0: COVX(0x48bd41);
    /* 48bd41 fld dword ptr [edx] */
    const double t2860 = (double)ldf(g + (uint32_t)(edx));
    /* 48bd43 fsub dword ptr [esi] */
    const double t2861 = R(t2860 - (double)ldf(g + (uint32_t)(esi)));
    /* 48bd45 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2861);
    /* 48bd49 fld dword ptr [esp + 0x1c] */
    const double t2862 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bd4d fmul st(0), st(0) */
    const double t2863 = R(t2862 * t2862);
    /* 48bd4f faddp st(2) */
    const double t2864 = R(x[1] + t2863);
    /* 48bd51 fxch st(1) */
    /* 48bd53 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2864);
    /* 48bd57 fld dword ptr [esp + 0x14] */
    const double t2865 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48bd5b fcom st(1) */
    fccv = cmpcc(t2865, x[0]);
    /* 48bd5d fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bd5f test ah, 0x41 */
    /* 48bd62 je 0x48bdb1 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    { const double n0_ = t2865; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bdb1_0;
    }
    { const double n0_ = t2865; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bd64_0;
    L_48bc24_0: COVX(0x48bc24);
    /* 48bc24 fld dword ptr [edx + 0x14] */
    const double t2866 = (double)ldf(g + (uint32_t)(edx + 0x14u));
    /* 48bc27 mov edi, dword ptr [esp + 0x24] */
    edi = rd32(g + (uint32_t)(esp + 0x24u));
    /* 48bc2b fadd st(3) */
    const double t2867 = R(t2866 + x[2]);
    /* 48bc2d lea esi, [edx + 8] */
    esi = (uint32_t)(edx + 0x8u);
    /* 48bc30 add edi, 4 */
    const uint32_t t2868 = (uint32_t)(edi + 0x4u);
    edi = t2868;
    /* 48bc33 add edi, 4 */
    const uint32_t t2869 = (uint32_t)(edi + 0x4u);
    edi = t2869;
    /* 48bc36 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2867);
    /* 48bc3a add esi, 4 */
    const uint32_t t2870 = (uint32_t)(esi + 0x4u);
    esi = t2870;
    /* 48bc3d fld dword ptr [esi - 4] */
    const double t2871 = (double)ldf(g + (uint32_t)(esi + 0xfffffffcu));
    /* 48bc40 fsub dword ptr [edi - 4] */
    const double t2872 = R(t2871 - (double)ldf(g + (uint32_t)(edi + 0xfffffffcu)));
    /* 48bc43 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2872);
    /* 48bc47 fld dword ptr [esp + 0x18] */
    const double t2873 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 48bc4b fmul st(0), st(0) */
    const double t2874 = R(t2873 * t2873);
    /* 48bc4d fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2874);
    /* 48bc51 fld dword ptr [esp + 0x14] */
    const double t2875 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48bc55 fld dword ptr [esp + 0x1c] */
    const double t2876 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bc59 fcom st(1) */
    fccv = cmpcc(t2876, t2875);
    /* 48bc5b fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bc5d test ah, 5 */
    /* 48bc60 jnp 0x48bcd8 */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2876; const double n1_ = t2875; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_48bcd8_0;
    }
    { const double n0_ = t2876; const double n1_ = t2875; const double n2_ = x[0]; const double n3_ = x[1]; const double n4_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; x[4] = n4_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_48bc62_0;
    L_48bcef_0: COVX(0x48bcef);
    /* 48bcef fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_48bcf1_0;
    L_48bbf4_0: COVX(0x48bbf4);
    /* 48bbf4 fld dword ptr [edx + 0x10] */
    const double t2877 = (double)ldf(g + (uint32_t)(edx + 0x10u));
    /* 48bbf7 fcomp st(1) */
    fccv = cmpcc(t2877, x[0]);
    /* 48bbf9 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bbfb test ah, 0x41 */
    /* 48bbfe jnp 0x48bbea */
    if (par8(((ax_sw >> 8) & 0x41u))) {
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bbea_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bc00_0;
    L_781926_0: COVX(0x781926);
    /* 781926 fld dword ptr [0x8af004] */
    const double t2878 = (double)ldf(g + (uint32_t)(0x8af004u));
    /* 78192c add esp, 0x14 */
    const uint32_t t2879 = (uint32_t)(esp + 0x14u);
    esp = t2879;
    /* 78192f ret  */
    { const double n0_ = t2878; x[0] = n0_; }
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_78189d_0: COVX(0x78189d);
    /* 78189d fld dword ptr [edi + 4] */
    const double t2880 = (double)ldf(g + (uint32_t)(edi + 0x4u));
    /* 7818a0 fmul dword ptr [edi + 0x10] */
    const double t2881 = R(t2880 * (double)ldf(g + (uint32_t)(edi + 0x10u)));
    /* 7818a3 fld dword ptr [edi] */
    const double t2882 = (double)ldf(g + (uint32_t)(edi));
    /* 7818a5 fmul dword ptr [edi + 0xc] */
    const double t2883 = R(t2882 * (double)ldf(g + (uint32_t)(edi + 0xcu)));
    /* 7818a8 faddp st(1) */
    const double t2884 = R(t2881 + t2883);
    /* 7818aa fld dword ptr [edi + 8] */
    const double t2885 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 7818ad fmul dword ptr [edi + 0x14] */
    const double t2886 = R(t2885 * (double)ldf(g + (uint32_t)(edi + 0x14u)));
    /* 7818b0 faddp st(1) */
    const double t2887 = R(t2884 + t2886);
    /* 7818b2 fchs  */
    const double t2888 = -t2887;
    /* 7818b4 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2888);
    /* 7818b8 fld dword ptr [esp + 4] */
    const double t2889 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 7818bc fld dword ptr [esi] */
    const double t2890 = (double)ldf(g + (uint32_t)(esi));
    /* 7818be fmul dword ptr [edi + 0xc] */
    const double t2891 = R(t2890 * (double)ldf(g + (uint32_t)(edi + 0xcu)));
    /* 7818c1 fld dword ptr [esi + 4] */
    const double t2892 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 7818c4 fmul dword ptr [edi + 0x10] */
    const double t2893 = R(t2892 * (double)ldf(g + (uint32_t)(edi + 0x10u)));
    /* 7818c7 faddp st(1) */
    const double t2894 = R(t2891 + t2893);
    /* 7818c9 fld dword ptr [esi + 8] */
    const double t2895 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 7818cc fmul dword ptr [edi + 0x14] */
    const double t2896 = R(t2895 * (double)ldf(g + (uint32_t)(edi + 0x14u)));
    /* 7818cf faddp st(1) */
    const double t2897 = R(t2894 + t2896);
    /* 7818d1 faddp st(1) */
    const double t2898 = R(t2889 + t2897);
    /* 7818d3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2898);
    /* 7818d7 fld dword ptr [esp + 4] */
    const double t2899 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 7818db fchs  */
    const double t2900 = -t2899;
    /* 7818dd fld dword ptr [esi + 0xc] */
    const double t2901 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 7818e0 fmul dword ptr [edi + 0xc] */
    const double t2902 = R(t2901 * (double)ldf(g + (uint32_t)(edi + 0xcu)));
    /* 7818e3 fld dword ptr [edi + 0x10] */
    const double t2903 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 7818e6 fmul dword ptr [esi + 0x10] */
    const double t2904 = R(t2903 * (double)ldf(g + (uint32_t)(esi + 0x10u)));
    /* 7818e9 faddp st(1) */
    const double t2905 = R(t2902 + t2904);
    /* 7818eb fld dword ptr [edi + 0x14] */
    const double t2906 = (double)ldf(g + (uint32_t)(edi + 0x14u));
    /* 7818ee fmul dword ptr [esi + 0x14] */
    const double t2907 = R(t2906 * (double)ldf(g + (uint32_t)(esi + 0x14u)));
    /* 7818f1 faddp st(1) */
    const double t2908 = R(t2905 + t2907);
    /* 7818f3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2908);
    /* 7818f7 fdiv dword ptr [esp + 4] */
    const double t2909 = R(t2900 / (double)ldf(g + (uint32_t)(esp + 0x4u)));
    /* 7818fb fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2909);
    /* 7818ff fld dword ptr [esi + 0xc] */
    const double t2910 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 781902 fld dword ptr [esp + 4] */
    const double t2911 = (double)ldf(g + (uint32_t)(esp + 0x4u));
    /* 781906 fld st(0) */
    /* 781908 fmulp st(2) */
    const double t2912 = R(t2910 * t2911);
    /* 78190a fld dword ptr [esi] */
    const double t2913 = (double)ldf(g + (uint32_t)(esi));
    /* 78190c faddp st(2) */
    const double t2914 = R(t2912 + t2913);
    /* 78190e fxch st(1) */
    /* 781910 fstp dword ptr [ebx] */
    stf(g + (uint32_t)(ebx), (float)t2914);
    /* 781912 fld dword ptr [esi + 0x10] */
    const double t2915 = (double)ldf(g + (uint32_t)(esi + 0x10u));
    /* 781915 fmul st(1) */
    const double t2916 = R(t2915 * t2911);
    /* 781917 fadd dword ptr [esi + 4] */
    const double t2917 = R(t2916 + (double)ldf(g + (uint32_t)(esi + 0x4u)));
    /* 78191a fstp dword ptr [ebx + 4] */
    stf(g + (uint32_t)(ebx + 0x4u), (float)t2917);
    /* 78191d fmul dword ptr [esi + 0x14] */
    const double t2918 = R(t2911 * (double)ldf(g + (uint32_t)(esi + 0x14u)));
    /* 781920 fadd dword ptr [esi + 8] */
    const double t2919 = R(t2918 + (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 781923 fstp dword ptr [ebx + 8] */
    stf(g + (uint32_t)(ebx + 0x8u), (float)t2919);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_781926_0;
    L_781891_0: COVX(0x781891);
    /* 781891 add esp, 0x14 */
    const uint32_t t2920 = (uint32_t)(esp + 0x14u);
    esp = t2920;
    /* 781894 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef0fe_0: COVX(0x4ef0fe);
    /* 4ef0fe fld dword ptr [ebx + 4] */
    const double t2921 = (double)ldf(g + (uint32_t)(ebx + 0x4u));
    /* 4ef101 fsub dword ptr [ebx + 0x10] */
    const double t2922 = R(t2921 - (double)ldf(g + (uint32_t)(ebx + 0x10u)));
    /* 4ef104 fabs  */
    const double t2923 = __builtin_fabs(t2922);
    /* 4ef106 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2923);
    /* 4ef10a fld dword ptr [esp + 0x14] */
    const double t2924 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef10e fcom st(1) */
    fccv = cmpcc(t2924, x[0]);
    /* 4ef110 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef112 test ah, 5 */
    /* 4ef115 jp 0x4ef14a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2924; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef14a_0;
    }
    { const double n0_ = t2924; const double n1_ = x[0]; const double n2_ = x[1]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef117_0;
    L_4ef0ce_0: COVX(0x4ef0ce);
    /* 4ef0ce fld dword ptr [ebp] */
    const double t2925 = (double)ldf(g + (uint32_t)(ebp));
    /* 4ef0d1 lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef0d4 fsub dword ptr [edi] */
    const double t2926 = R(t2925 - (double)ldf(g + (uint32_t)(edi)));
    /* 4ef0d6 fabs  */
    const double t2927 = __builtin_fabs(t2926);
    /* 4ef0d8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2927);
    /* 4ef0dc fld dword ptr [esp + 0x14] */
    const double t2928 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef0e0 fcomp st(1) */
    fccv = cmpcc(t2928, x[0]);
    /* 4ef0e2 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef0e4 test ah, 5 */
    /* 4ef0e7 jp 0x4ef0fe */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef0fe_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef0e9_0;
    L_4efadb_0: COVX(0x4efadb);
    /* 4efadb fld dword ptr [esp + 0x5c] */
    const double t2929 = (double)ldf(g + (uint32_t)(esp + 0x5cu));
    /* 4efadf fcompp  */
    fccv = cmpcc(t2929, x[0]);
    /* 4efae1 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4efae3 test ah, 0x41 */
    /* 4efae6 jne 0x4efbee */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4efbee_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efaec_0;
    L_4efa9e_0: COVX(0x4efa9e);
    /* 4efa9e mov edx, dword ptr [esp + 0x18] */
    edx = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4efaa2 mov dword ptr [esp + 0x88], 1 */
    wr32(g + (uint32_t)(esp + 0x88u), 0x1u);
    /* 4efaad mov dword ptr [esp + 0x8c], edx */
    wr32(g + (uint32_t)(esp + 0x8cu), edx);
    /* 4efab4 call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4efab9u);
    goto L_77fc30_0;
    L_4efa5b_0: COVX(0x4efa5b);
    /* 4efa5b call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4efa60u);
    goto L_77fc30_0;
    L_4ee9b0_0: COVX(0x4ee9b0);
    /* 4ee9b0 sub esp, 0x30 */
    const uint32_t t2930 = (uint32_t)(esp - 0x30u);
    const uint32_t t2931 = esp;
    esp = t2930;
    /* 4ee9b3 mov edx, dword ptr [esp + 0x3c] */
    edx = rd32(g + (uint32_t)(esp + 0x3cu));
    /* 4ee9b7 mov ecx, dword ptr [esp + 0x38] */
    ecx = rd32(g + (uint32_t)(esp + 0x38u));
    /* 4ee9bb lea eax, [edx + 1] */
    eax = (uint32_t)(edx + 0x1u);
    /* 4ee9be mov dword ptr [esp + 0x3c], eax */
    wr32(g + (uint32_t)(esp + 0x3cu), eax);
    /* 4ee9c2 fild dword ptr [esp + 0x3c] */
    const double t2932 = (double)(int32_t)rd32(g + (uint32_t)(esp + 0x3cu));
    /* 4ee9c6 mov eax, dword ptr [esp + 0x34] */
    eax = rd32(g + (uint32_t)(esp + 0x34u));
    /* 4ee9ca fstp dword ptr [esp + 0x3c] */
    stf(g + (uint32_t)(esp + 0x3cu), (float)t2932);
    /* 4ee9ce fld dword ptr [ecx] */
    const double t2933 = (double)ldf(g + (uint32_t)(ecx));
    /* 4ee9d0 fld qword ptr [0x9060b0] */
    const double t2934 = ldd(g + (uint32_t)(0x9060b0u));
    /* 4ee9d6 fmul st(1), st(0) */
    const double t2935 = R(t2933 * t2934);
    /* 4ee9d8 fld dword ptr [esp + 0x3c] */
    const double t2936 = (double)ldf(g + (uint32_t)(esp + 0x3cu));
    /* 4ee9dc fld st(0) */
    /* 4ee9de fmulp st(3) */
    const double t2937 = R(t2935 * t2936);
    /* 4ee9e0 fld dword ptr [eax] */
    const double t2938 = (double)ldf(g + (uint32_t)(eax));
    /* 4ee9e2 fadd st(3) */
    const double t2939 = R(t2938 + t2937);
    /* 4ee9e4 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t2939);
    /* 4ee9e7 fld dword ptr [ecx + 4] */
    const double t2940 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4ee9ea fmul st(2) */
    const double t2941 = R(t2940 * t2934);
    /* 4ee9ec fmul st(1) */
    const double t2942 = R(t2941 * t2936);
    /* 4ee9ee fld dword ptr [eax + 4] */
    const double t2943 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4ee9f1 fadd st(1) */
    const double t2944 = R(t2943 + t2942);
    /* 4ee9f3 fstp dword ptr [esp + 4] */
    stf(g + (uint32_t)(esp + 0x4u), (float)t2944);
    /* 4ee9f7 fld dword ptr [ecx + 8] */
    const double t2945 = (double)ldf(g + (uint32_t)(ecx + 0x8u));
    /* 4ee9fa fmulp st(3) */
    const double t2946 = R(t2934 * t2945);
    /* 4ee9fc fxch st(2) */
    /* 4ee9fe fmulp st(1) */
    const double t2947 = R(t2936 * t2946);
    /* 4eea00 fld dword ptr [eax + 8] */
    const double t2948 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4eea03 fadd st(1) */
    const double t2949 = R(t2948 + t2947);
    /* 4eea05 fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t2949);
    /* 4eea09 fld dword ptr [eax + 0xc] */
    const double t2950 = (double)ldf(g + (uint32_t)(eax + 0xcu));
    /* 4eea0c fadd st(3) */
    const double t2951 = R(t2950 + t2937);
    /* 4eea0e fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t2951);
    /* 4eea12 fld dword ptr [eax + 0x10] */
    const double t2952 = (double)ldf(g + (uint32_t)(eax + 0x10u));
    /* 4eea15 fadd st(2) */
    const double t2953 = R(t2952 + t2942);
    /* 4eea17 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2953);
    /* 4eea1b fld dword ptr [eax + 0x14] */
    const double t2954 = (double)ldf(g + (uint32_t)(eax + 0x14u));
    /* 4eea1e fadd st(1) */
    const double t2955 = R(t2954 + t2947);
    /* 4eea20 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2955);
    /* 4eea24 fld dword ptr [eax + 0x18] */
    const double t2956 = (double)ldf(g + (uint32_t)(eax + 0x18u));
    /* 4eea27 faddp st(3) */
    const double t2957 = R(t2937 + t2956);
    /* 4eea29 fxch st(2) */
    /* 4eea2b fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t2957);
    /* 4eea2f fadd dword ptr [eax + 0x1c] */
    const double t2958 = R(t2942 + (double)ldf(g + (uint32_t)(eax + 0x1cu)));
    /* 4eea32 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t2958);
    /* 4eea36 fadd dword ptr [eax + 0x20] */
    const double t2959 = R(t2947 + (double)ldf(g + (uint32_t)(eax + 0x20u)));
    /* 4eea39 fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t2959);
    /* 4eea3d test edx, edx */
    const uint32_t t2960 = (edx & edx);
    /* 4eea3f je 0x4eea5b */
    if (t2960 == 0) {
    fl_z = t2960 == 0; fl_s = ((int32_t)t2960 < 0);
    fl_r = t2960;
    goto L_4eea5b_0;
    }
    fl_z = t2960 == 0; fl_s = ((int32_t)t2960 < 0);
    fl_r = t2960;
    goto L_4eea41_0;
    L_4ef70e_0: COVX(0x4ef70e);
    /* 4ef70e mov edx, dword ptr [0x1dcfd24] */
    edx = rd32(g + (uint32_t)(0x1dcfd24u));
    /* 4ef714 fld qword ptr [0x904f48] */
    const double t2961 = ldd(g + (uint32_t)(0x904f48u));
    /* 4ef71a add esp, 0xc */
    const uint32_t t2962 = (uint32_t)(esp + 0xcu);
    esp = t2962;
    { const double n0_ = t2961; x[0] = n0_; }
    fl_z = t2962 == 0; fl_s = ((int32_t)t2962 < 0);
    goto L_4ef71d_0;
    L_4ee106_0: COVX(0x4ee106);
    /* 4ee106 fld dword ptr [edi + 8] */
    const double t2963 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 4ee109 fld dword ptr [esp + 0x1c] */
    const double t2964 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 4ee10d fcompp  */
    fccv = cmpcc(t2964, t2963);
    /* 4ee10f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ee111 test ah, 0x41 */
    /* 4ee114 jp 0x4edca7 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4edca7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ee11a_0;
    L_4ee08b_0: COVX(0x4ee08b);
    /* 4ee08b fld dword ptr [ecx + 0x34] */
    const double t2965 = (double)ldf(g + (uint32_t)(ecx + 0x34u));
    /* 4ee08e fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2965);
    goto L_4ee092_0;
    L_47d0a3_0: COVX(0x47d0a3);
    /* 47d0a3 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)x[0]);
    /* 47d0a7 fld dword ptr [esp + 0x18] */
    const double t2966 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 47d0ab fmul st(0), st(0) */
    const double t2967 = R(t2966 * t2966);
    /* 47d0ad fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t2967);
    /* 47d0b1 fld dword ptr [esp + 0x10] */
    const double t2968 = (double)ldf(g + (uint32_t)(esp + 0x10u));
    /* 47d0b5 fadd dword ptr [esp + 0x14] */
    const double t2969 = R(t2968 + (double)ldf(g + (uint32_t)(esp + 0x14u)));
    /* 47d0b9 fadd dword ptr [esp + 0x18] */
    const double t2970 = R(t2969 + (double)ldf(g + (uint32_t)(esp + 0x18u)));
    /* 47d0bd fcom st(1) */
    fccv = cmpcc(t2970, x[1]);
    /* 47d0bf fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 47d0c1 test ah, 0x41 */
    /* 47d0c4 jne 0x47d0ca */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t2970; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_47d0ca_0;
    }
    { const double n0_ = t2970; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_47d0c6_0;
    L_47ceaa_0: COVX(0x47ceaa);
    /* 47ceaa mov ecx, dword ptr [edi + 4] */
    ecx = rd32(g + (uint32_t)(edi + 0x4u));
    /* 47cead push 0 */
    const uint32_t t2971 = 0x0u;
    esp -= 4; wr32(g + esp, t2971);
    /* 47ceaf add ecx, 0x18 */
    const uint32_t t2972 = (uint32_t)(ecx + 0x18u);
    ecx = t2972;
    /* 47ceb2 lea edx, [esp + 0x24] */
    edx = (uint32_t)(esp + 0x24u);
    /* 47ceb6 mov eax, ebx */
    eax = ebx;
    /* 47ceb8 call 0x426cc0 */
    esp -= 4; wr32(g + esp, 0x47cebdu);
    goto L_426cc0_0;
    L_47cea1_0: COVX(0x47cea1);
    /* 47cea1 push eax */
    const uint32_t t2973 = eax;
    esp -= 4; wr32(g + esp, t2973);
    /* 47cea2 call 0x4274e0 */
    esp -= 4; wr32(g + esp, 0x47cea7u);
    goto L_4274e0_0;
    L_47ce97_0: COVX(0x47ce97);
    /* 47ce97 add esp, 4 */
    const uint32_t t2974 = (uint32_t)(esp + 0x4u);
    esp = t2974;
    fl_z = t2974 == 0; fl_s = ((int32_t)t2974 < 0);
    fl_r = t2974;
    goto L_47ce9a_0;
    L_47ce72_0: COVX(0x47ce72);
    /* 47ce72 push eax */
    const uint32_t t2975 = eax;
    esp -= 4; wr32(g + esp, t2975);
    /* 47ce73 call 0x427680 */
    esp -= 4; wr32(g + esp, 0x47ce78u);
    goto L_427680_0;
    L_47ce68_0: COVX(0x47ce68);
    /* 47ce68 add esp, 4 */
    const uint32_t t2976 = (uint32_t)(esp + 0x4u);
    esp = t2976;
    fl_z = t2976 == 0; fl_s = ((int32_t)t2976 < 0);
    fl_r = t2976;
    goto L_47ce6b_0;
    L_47cfd8_0: COVX(0x47cfd8);
    /* 47cfd8 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_47cfda_0;
    L_47d071_0: COVX(0x47d071);
    /* 47d071 fstp st(3) */
    /* 47d073 lea eax, [ebx - 0x30] */
    eax = (uint32_t)(ebx + 0xffffffd0u);
    /* 47d076 fstp st(0) */
    /* 47d078 fstp st(0) */
    /* 47d07a fstp st(0) */
    /* 47d07c cmp eax, dword ptr [0x267053c] */
    const uint32_t t2977 = eax;
    const uint32_t t2978 = rd32(g + (uint32_t)(0x267053cu));
    /* 47d082 jb 0x47d149 */
    if (t2977 < t2978) {
    fl_z = (uint32_t)t2977 == (uint32_t)t2978; fl_s = ((int32_t)(uint32_t)(t2977 - t2978) < 0);
    goto L_47d149_0;
    }
    fl_z = (uint32_t)t2977 == (uint32_t)t2978; fl_s = ((int32_t)(uint32_t)(t2977 - t2978) < 0);
    fl_a = t2977; fl_b = t2978;
    goto L_47d088_0;
    L_48bdb3_0: COVX(0x48bdb3);
    /* 48bdb3 fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_48bdb5_0;
    L_48bdb1_0: COVX(0x48bdb1);
    /* 48bdb1 fstp st(1) */
    { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bdb3_0;
    L_48bd64_0: COVX(0x48bd64);
    /* 48bd64 fld dword ptr [edx + 4] */
    const double t2979 = (double)ldf(g + (uint32_t)(edx + 0x4u));
    /* 48bd67 fsub dword ptr [esi + 4] */
    const double t2980 = R(t2979 - (double)ldf(g + (uint32_t)(esi + 0x4u)));
    /* 48bd6a fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2980);
    /* 48bd6e fld dword ptr [esp + 0x1c] */
    const double t2981 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bd72 fmul st(0), st(0) */
    const double t2982 = R(t2981 * t2981);
    /* 48bd74 faddp st(1) */
    const double t2983 = R(x[0] + t2982);
    /* 48bd76 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2983);
    /* 48bd7a fld dword ptr [esp + 0x1c] */
    const double t2984 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bd7e fcompp  */
    fccv = cmpcc(t2984, x[1]);
    /* 48bd80 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bd82 test ah, 0x41 */
    /* 48bd85 je 0x48bdb5 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_48bdb5_0;
    }
    { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bd87_0;
    L_48bcd8_0: COVX(0x48bcd8);
    /* 48bcd8 fstp st(0) */
    /* 48bcda jmp 0x48bcde */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bcde_0;
    L_48bc62_0: COVX(0x48bc62);
    /* 48bc62 fld dword ptr [esi] */
    const double t2985 = (double)ldf(g + (uint32_t)(esi));
    /* 48bc64 fsub dword ptr [edi] */
    const double t2986 = R(t2985 - (double)ldf(g + (uint32_t)(edi)));
    /* 48bc66 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t2986);
    /* 48bc6a fld dword ptr [esp + 0x1c] */
    const double t2987 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bc6e fmul st(0), st(0) */
    const double t2988 = R(t2987 * t2987);
    /* 48bc70 faddp st(2) */
    const double t2989 = R(x[1] + t2988);
    /* 48bc72 fxch st(1) */
    /* 48bc74 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2989);
    /* 48bc78 fld dword ptr [esp + 0x14] */
    const double t2990 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 48bc7c fcom st(1) */
    fccv = cmpcc(t2990, x[0]);
    /* 48bc7e fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 5u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bc80 test ah, 0x41 */
    /* 48bc83 je 0x48bcdc */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    { const double n0_ = t2990; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bcdc_0;
    }
    { const double n0_ = t2990; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bc85_0;
    L_4ef14a_0: COVX(0x4ef14a);
    /* 4ef14a fld dword ptr [ebx + 8] */
    const double t2991 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 4ef14d fsub dword ptr [ebx + 0x14] */
    const double t2992 = R(t2991 - (double)ldf(g + (uint32_t)(ebx + 0x14u)));
    /* 4ef150 fabs  */
    const double t2993 = __builtin_fabs(t2992);
    /* 4ef152 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2993);
    /* 4ef156 fld dword ptr [esp + 0x14] */
    const double t2994 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef15a fcom st(2) */
    fccv = cmpcc(t2994, x[1]);
    /* 4ef15c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef15e test ah, 5 */
    /* 4ef161 jp 0x4ef198 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = t2994; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef198_0;
    }
    { const double n0_ = t2994; const double n1_ = x[0]; const double n2_ = x[1]; const double n3_ = x[2]; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef163_0;
    L_4ef117_0: COVX(0x4ef117);
    /* 4ef117 fld dword ptr [ebx + 0x10] */
    const double t2995 = (double)ldf(g + (uint32_t)(ebx + 0x10u));
    /* 4ef11a fsub dword ptr [ebx + 0x1c] */
    const double t2996 = R(t2995 - (double)ldf(g + (uint32_t)(ebx + 0x1cu)));
    /* 4ef11d fabs  */
    const double t2997 = __builtin_fabs(t2996);
    /* 4ef11f fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t2997);
    /* 4ef123 fld dword ptr [esp + 0x14] */
    const double t2998 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef127 fcomp st(2) */
    fccv = cmpcc(t2998, x[1]);
    /* 4ef129 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef12b test ah, 5 */
    /* 4ef12e jp 0x4ef14a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef14a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef130_0;
    L_4ef0e9_0: COVX(0x4ef0e9);
    /* 4ef0e9 fstp st(0) */
    /* 4ef0eb push ebp */
    const uint32_t t2999 = ebp;
    esp -= 4; wr32(g + esp, t2999);
    /* 4ef0ec fstp st(0) */
    /* 4ef0ee call 0x4eee70 */
    esp -= 4; wr32(g + esp, 0x4ef0f3u);
    goto L_4eee70_0;
    L_4efbee_0: COVX(0x4efbee);
    /* 4efbee mov eax, dword ptr [esp + 0x14] */
    eax = rd32(g + (uint32_t)(esp + 0x14u));
    goto L_4efbf2_0;
    L_4efaec_0: COVX(0x4efaec);
    /* 4efaec fld dword ptr [esi] */
    const double t3000 = (double)ldf(g + (uint32_t)(esi));
    /* 4efaee lea eax, [esp + 0x1c] */
    eax = (uint32_t)(esp + 0x1cu);
    /* 4efaf2 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t3000);
    /* 4efaf6 lea ecx, [esp + 0x4c] */
    ecx = (uint32_t)(esp + 0x4cu);
    /* 4efafa fld dword ptr [esi + 4] */
    const double t3001 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4efafd mov edx, edi */
    edx = edi;
    /* 4efaff fstp dword ptr [esp + 0x20] */
    stf(g + (uint32_t)(esp + 0x20u), (float)t3001);
    /* 4efb03 fld dword ptr [esi + 8] */
    const double t3002 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4efb06 fstp dword ptr [esp + 0x24] */
    stf(g + (uint32_t)(esp + 0x24u), (float)t3002);
    /* 4efb0a fld dword ptr [esp + 0x4c] */
    const double t3003 = (double)ldf(g + (uint32_t)(esp + 0x4cu));
    /* 4efb0e fsub dword ptr [esi] */
    const double t3004 = R(t3003 - (double)ldf(g + (uint32_t)(esi)));
    /* 4efb10 fld qword ptr [0x904f78] */
    const double t3005 = ldd(g + (uint32_t)(0x904f78u));
    /* 4efb16 fmul st(1), st(0) */
    const double t3006 = R(t3004 * t3005);
    /* 4efb18 fxch st(1) */
    /* 4efb1a fstp dword ptr [esp + 0x28] */
    stf(g + (uint32_t)(esp + 0x28u), (float)t3006);
    /* 4efb1e fld dword ptr [esp + 0x50] */
    const double t3007 = (double)ldf(g + (uint32_t)(esp + 0x50u));
    /* 4efb22 fsub dword ptr [esi + 4] */
    const double t3008 = R(t3007 - (double)ldf(g + (uint32_t)(esi + 0x4u)));
    /* 4efb25 fmul st(1) */
    const double t3009 = R(t3008 * t3005);
    /* 4efb27 fstp dword ptr [esp + 0x2c] */
    stf(g + (uint32_t)(esp + 0x2cu), (float)t3009);
    /* 4efb2b fld dword ptr [esp + 0x54] */
    const double t3010 = (double)ldf(g + (uint32_t)(esp + 0x54u));
    /* 4efb2f fsub dword ptr [esi + 8] */
    const double t3011 = R(t3010 - (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 4efb32 fmulp st(1) */
    const double t3012 = R(t3005 * t3011);
    /* 4efb34 fstp dword ptr [esp + 0x30] */
    stf(g + (uint32_t)(esp + 0x30u), (float)t3012);
    /* 4efb38 call 0x4eef90 */
    esp -= 4; wr32(g + esp, 0x4efb3du);
    goto L_4eef90_0;
    L_4efab9_0: COVX(0x4efab9);
    /* 4efab9 fstp dword ptr [esp + 0x84] */
    stf(g + (uint32_t)(esp + 0x84u), (float)x[0]);
    /* 4efac0 jmp 0x4efbee */
    goto L_4efbee_0;
    L_4efa60_0: COVX(0x4efa60);
    /* 4efa60 fstp dword ptr [esp + 0x58] */
    stf(g + (uint32_t)(esp + 0x58u), (float)x[0]);
    /* 4efa64 fld dword ptr [esp + 0x58] */
    const double t3013 = (double)ldf(g + (uint32_t)(esp + 0x58u));
    /* 4efa68 fld dword ptr [esp + 0x84] */
    const double t3014 = (double)ldf(g + (uint32_t)(esp + 0x84u));
    /* 4efa6f fcomp st(1) */
    fccv = cmpcc(t3014, t3013);
    /* 4efa71 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4efa73 test ah, 0x41 */
    /* 4efa76 jne 0x4efbec */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3013; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efbec_0;
    }
    { const double n0_ = t3013; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efa7c_0;
    L_4eea5b_0: COVX(0x4eea5b);
    /* 4eea5b mov dword ptr [esp + 0xc], 0xffff0000 */
    wr32(g + (uint32_t)(esp + 0xcu), 0xffff0000u);
    /* 4eea63 mov dword ptr [esp + 0x1c], 0xff00ff00 */
    wr32(g + (uint32_t)(esp + 0x1cu), 0xff00ff00u);
    /* 4eea6b mov dword ptr [esp + 0x2c], 0xff0000ff */
    wr32(g + (uint32_t)(esp + 0x2cu), 0xff0000ffu);
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4eea73_0;
    L_4eea41_0: COVX(0x4eea41);
    /* 4eea41 mov dword ptr [esp + 0xc], 0xffff00ff */
    wr32(g + (uint32_t)(esp + 0xcu), 0xffff00ffu);
    /* 4eea49 mov dword ptr [esp + 0x1c], 0xffffff00 */
    wr32(g + (uint32_t)(esp + 0x1cu), 0xffffff00u);
    /* 4eea51 mov dword ptr [esp + 0x2c], 0xff00ffff */
    wr32(g + (uint32_t)(esp + 0x2cu), 0xff00ffffu);
    /* 4eea59 jmp 0x4eea73 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_4eea73_0;
    L_4ee11a_0: COVX(0x4ee11a);
    /* 4ee11a pop edi */
    const uint32_t t3015 = rd32(g + esp);
    esp += 4;
    edi = t3015;
    /* 4ee11b mov eax, 1 */
    eax = 0x1u;
    /* 4ee120 pop esi */
    const uint32_t t3016 = rd32(g + esp);
    esp += 4;
    esi = t3016;
    /* 4ee121 add esp, 0x18 */
    const uint32_t t3017 = (uint32_t)(esp + 0x18u);
    esp = t3017;
    /* 4ee124 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_47d0ca_0: COVX(0x47d0ca);
    /* 47d0ca fstp st(0) */
    { const double n0_ = x[1]; x[0] = n0_; }
    goto L_47d0cc_0;
    L_47d0c6_0: COVX(0x47d0c6);
    /* 47d0c6 fstp st(1) */
    /* 47d0c8 jmp 0x47d0cc */
    goto L_47d0cc_0;
    L_47cebd_0: COVX(0x47cebd);
    /* 47cebd fld dword ptr [esp + 0x34] */
    const double t3018 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 47cec1 fld st(0) */
    /* 47cec3 mov ecx, dword ptr [0x1a5a2d0] */
    ecx = rd32(g + (uint32_t)(0x1a5a2d0u));
    /* 47cec9 fld dword ptr [edi + 8] */
    const double t3019 = (double)ldf(g + (uint32_t)(edi + 0x8u));
    /* 47cecc add esp, 4 */
    const uint32_t t3020 = (uint32_t)(esp + 0x4u);
    esp = t3020;
    /* 47cecf fadd dword ptr [esp + 0x20] */
    const double t3021 = R(t3019 + (double)ldf(g + (uint32_t)(esp + 0x20u)));
    /* 47ced3 fsubp st(1) */
    const double t3022 = R(t3018 - t3021);
    /* 47ced5 fstp dword ptr [esp + 0x10] */
    stf(g + (uint32_t)(esp + 0x10u), (float)t3022);
    /* 47ced9 fld dword ptr [esp + 0x34] */
    const double t3023 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 47cedd fld st(0) */
    /* 47cedf fld dword ptr [edi + 0xc] */
    const double t3024 = (double)ldf(g + (uint32_t)(edi + 0xcu));
    /* 47cee2 fadd dword ptr [esp + 0x24] */
    const double t3025 = R(t3024 + (double)ldf(g + (uint32_t)(esp + 0x24u)));
    /* 47cee6 fsubp st(1) */
    const double t3026 = R(t3023 - t3025);
    /* 47cee8 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3026);
    /* 47ceec fld dword ptr [esp + 0x38] */
    const double t3027 = (double)ldf(g + (uint32_t)(esp + 0x38u));
    /* 47cef0 fld st(0) */
    /* 47cef2 fld dword ptr [edi + 0x10] */
    const double t3028 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 47cef5 fadd dword ptr [esp + 0x28] */
    const double t3029 = R(t3028 + (double)ldf(g + (uint32_t)(esp + 0x28u)));
    /* 47cef9 fsubp st(1) */
    const double t3030 = R(t3027 - t3029);
    /* 47cefb fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t3030);
    /* 47ceff fld qword ptr [0x905090] */
    const double t3031 = ldd(g + (uint32_t)(0x905090u));
    /* 47cf05 fxch st(1) */
    /* 47cf07 fxch st(3) */
    /* 47cf09 fxch st(1) */
    { const double n0_ = t3031; const double n1_ = t3018; const double n2_ = t3023; const double n3_ = t3027; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    fl_z = t3020 == 0; fl_s = ((int32_t)t3020 < 0);
    goto L_47cf0b_0;
    L_47cea7_0: COVX(0x47cea7);
    /* 47cea7 add esp, 4 */
    const uint32_t t3032 = (uint32_t)(esp + 0x4u);
    esp = t3032;
    fl_z = t3032 == 0; fl_s = ((int32_t)t3032 < 0);
    fl_r = t3032;
    goto L_47ceaa_0;
    L_47ce78_0: COVX(0x47ce78);
    /* 47ce78 jmp 0x47cea7 */
    goto L_47cea7_0;
    L_47d088_0: COVX(0x47d088);
    /* 47d088 mov dword ptr [0x1a557fc], eax */
    wr32(g + (uint32_t)(0x1a557fcu), eax);
    /* 47d08d pop edi */
    const uint32_t t3033 = rd32(g + esp);
    esp += 4;
    edi = t3033;
    /* 47d08e pop esi */
    const uint32_t t3034 = rd32(g + esp);
    esp += 4;
    esi = t3034;
    /* 47d08f pop ebp */
    const uint32_t t3035 = rd32(g + esp);
    esp += 4;
    ebp = t3035;
    /* 47d090 pop ebx */
    const uint32_t t3036 = rd32(g + esp);
    esp += 4;
    ebx = t3036;
    /* 47d091 add esp, 0x1c */
    const uint32_t t3037 = (uint32_t)(esp + 0x1cu);
    esp = t3037;
    /* 47d094 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_48bdb5_0: COVX(0x48bdb5);
    /* 48bdb5 mov edi, dword ptr [edi + 4] */
    edi = rd32(g + (uint32_t)(edi + 0x4u));
    /* 48bdb8 fld dword ptr [edi + 0x10] */
    const double t3038 = (double)ldf(g + (uint32_t)(edi + 0x10u));
    /* 48bdbb fcomp st(1) */
    fccv = cmpcc(t3038, x[0]);
    /* 48bdbd fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bdbf test ah, 0x41 */
    /* 48bdc2 je 0x48bd03 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bd03_0;
    }
    goto L_48bdc8_0;
    L_48bd87_0: COVX(0x48bd87);
    /* 48bd87 cmp dword ptr [ecx + 0x1c], 0 */
    const uint32_t t3039 = rd32(g + (uint32_t)(ecx + 0x1cu));
    const uint32_t t3040 = 0x0u;
    /* 48bd8b jne 0x48bd90 */
    if (t3039 != t3040) {
    fl_z = (uint32_t)t3039 == (uint32_t)t3040; fl_s = ((int32_t)(uint32_t)(t3039 - t3040) < 0);
    goto L_48bd90_0;
    }
    fl_z = (uint32_t)t3039 == (uint32_t)t3040; fl_s = ((int32_t)(uint32_t)(t3039 - t3040) < 0);
    fl_a = t3039; fl_b = t3040;
    goto L_48bd8d_0;
    L_48bcde_0: COVX(0x48bcde);
    /* 48bcde fstp st(0) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[3]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_48bce0_0;
    L_48bcdc_0: COVX(0x48bcdc);
    /* 48bcdc fstp st(1) */
    { const double n1_ = x[2]; const double n2_ = x[3]; const double n3_ = x[4]; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_48bcde_0;
    L_48bc85_0: COVX(0x48bc85);
    /* 48bc85 fld dword ptr [esi + 4] */
    const double t3041 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 48bc88 fsub dword ptr [edi + 4] */
    const double t3042 = R(t3041 - (double)ldf(g + (uint32_t)(edi + 0x4u)));
    /* 48bc8b fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t3042);
    /* 48bc8f fld dword ptr [esp + 0x1c] */
    const double t3043 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bc93 fmul st(0), st(0) */
    const double t3044 = R(t3043 * t3043);
    /* 48bc95 faddp st(1) */
    const double t3045 = R(x[0] + t3044);
    /* 48bc97 fstp dword ptr [esp + 0x1c] */
    stf(g + (uint32_t)(esp + 0x1cu), (float)t3045);
    /* 48bc9b fld dword ptr [esp + 0x1c] */
    const double t3046 = (double)ldf(g + (uint32_t)(esp + 0x1cu));
    /* 48bc9f fcompp  */
    fccv = cmpcc(t3046, x[1]);
    /* 48bca1 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 48bca3 test ah, 0x41 */
    /* 48bca6 je 0x48bce0 */
    if (((ax_sw >> 8) & 0x41u) == 0) {
    { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_48bce0_0;
    }
    { const double n0_ = x[2]; const double n1_ = x[3]; const double n2_ = x[4]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_48bca8_0;
    L_4ef198_0: COVX(0x4ef198);
    /* 4ef198 fxch st(3) */
    /* 4ef19a fcom st(2) */
    fccv = cmpcc(x[3], x[2]);
    /* 4ef19c fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef19e test ah, 5 */
    /* 4ef1a1 jp 0x4ef1b0 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1b0_0;
    }
    { const double n0_ = x[3]; const double n3_ = x[0]; x[0] = n0_; x[3] = n3_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1a3_0;
    L_4ef163_0: COVX(0x4ef163);
    /* 4ef163 fld dword ptr [ebx + 0x14] */
    const double t3047 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 4ef166 fsub dword ptr [ebx + 0x20] */
    const double t3048 = R(t3047 - (double)ldf(g + (uint32_t)(ebx + 0x20u)));
    /* 4ef169 fabs  */
    const double t3049 = __builtin_fabs(t3048);
    /* 4ef16b fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3049);
    /* 4ef16f fld dword ptr [esp + 0x14] */
    const double t3050 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef173 fcomp st(3) */
    fccv = cmpcc(t3050, x[2]);
    /* 4ef175 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 4u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef177 test ah, 5 */
    /* 4ef17a jp 0x4ef198 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef198_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef17c_0;
    L_4ef130_0: COVX(0x4ef130);
    /* 4ef130 fstp st(1) */
    /* 4ef132 lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef135 fstp st(1) */
    /* 4ef137 push ebp */
    const uint32_t t3051 = ebp;
    esp -= 4; wr32(g + esp, t3051);
    /* 4ef138 fstp st(0) */
    /* 4ef13a call 0x4eec30 */
    esp -= 4; wr32(g + esp, 0x4ef13fu);
    goto L_4eec30_0;
    L_4eee70_0: COVX(0x4eee70);
    /* 4eee70 sub esp, 0x54 */
    const uint32_t t3052 = (uint32_t)(esp - 0x54u);
    const uint32_t t3053 = esp;
    esp = t3052;
    /* 4eee73 push ebp */
    const uint32_t t3054 = ebp;
    esp -= 4; wr32(g + esp, t3054);
    /* 4eee74 mov ebp, dword ptr [esp + 0x5c] */
    ebp = rd32(g + (uint32_t)(esp + 0x5cu));
    /* 4eee78 mov eax, ebp */
    eax = ebp;
    /* 4eee7a mov edx, ebx */
    edx = ebx;
    /* 4eee7c lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eee80 mov byte ptr [esp + 7], 0xff */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(0xffu));
    /* 4eee85 call 0x4eeb50 */
    esp -= 4; wr32(g + esp, 0x4eee8au);
    goto L_4eeb50_0;
    L_4ef0f3_0: COVX(0x4ef0f3);
    /* 4ef0f3 add esp, 4 */
    const uint32_t t3055 = (uint32_t)(esp + 0x4u);
    esp = t3055;
    /* 4ef0f6 pop edi */
    const uint32_t t3056 = rd32(g + esp);
    esp += 4;
    edi = t3056;
    /* 4ef0f7 pop esi */
    const uint32_t t3057 = rd32(g + esp);
    esp += 4;
    esi = t3057;
    /* 4ef0f8 pop ebp */
    const uint32_t t3058 = rd32(g + esp);
    esp += 4;
    ebp = t3058;
    /* 4ef0f9 pop ebx */
    const uint32_t t3059 = rd32(g + esp);
    esp += 4;
    ebx = t3059;
    /* 4ef0fa add esp, 0x2c */
    const uint32_t t3060 = (uint32_t)(esp + 0x2cu);
    esp = t3060;
    /* 4ef0fd ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4efb3d_0: COVX(0x4efb3d);
    /* 4efb3d test eax, eax */
    const uint32_t t3061 = (eax & eax);
    /* 4efb3f je 0x4efbee */
    if (t3061 == 0) {
    fl_z = t3061 == 0; fl_s = ((int32_t)t3061 < 0);
    goto L_4efbee_0;
    }
    fl_z = t3061 == 0; fl_s = ((int32_t)t3061 < 0);
    fl_r = t3061;
    goto L_4efb45_0;
    L_4efbec_0: COVX(0x4efbec);
    /* 4efbec fstp st(0) */
    goto L_4efbee_0;
    L_4efa7c_0: COVX(0x4efa7c);
    /* 4efa7c mov ecx, dword ptr [esp + 0x18] */
    ecx = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4efa80 fstp dword ptr [esp + 0x84] */
    stf(g + (uint32_t)(esp + 0x84u), (float)x[0]);
    /* 4efa87 mov dword ptr [esp + 0x88], 1 */
    wr32(g + (uint32_t)(esp + 0x88u), 0x1u);
    /* 4efa92 mov dword ptr [esp + 0x8c], ecx */
    wr32(g + (uint32_t)(esp + 0x8cu), ecx);
    /* 4efa99 jmp 0x4efbee */
    goto L_4efbee_0;
    L_4eea73_0: COVX(0x4eea73);
    /* 4eea73 push 0 */
    const uint32_t t3062 = 0x0u;
    esp -= 4; wr32(g + esp, t3062);
    /* 4eea75 call 0x780f60 */
    CALL(sub_780f60, 0x780f60u, 0x4eea7au, 0, 0);
    /* 4eea7a add esp, 4 */
    const uint32_t t3063 = (uint32_t)(esp + 0x4u);
    esp = t3063;
    /* 4eea7d mov ecx, 3 */
    ecx = 0x3u;
    /* 4eea82 lea eax, [esp] */
    eax = (uint32_t)(esp);
    /* 4eea85 call 0x781090 */
    CALL(sub_781090, 0x781090u, 0x4eea8au, 0, 0);
    /* 4eea8a add esp, 0x30 */
    const uint32_t t3064 = (uint32_t)(esp + 0x30u);
    esp = t3064;
    /* 4eea8d ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_47d0cc_0: COVX(0x47d0cc);
    /* 47d0cc call 0x8290a0 */
    CALL(sub_8290a0, 0x8290a0u, 0x47d0d1u, 1, 1);
    /* 47d0d1 fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)x[0]);
    /* 47d0d5 fld dword ptr [esp + 0x18] */
    const double t3065 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 47d0d9 fsub dword ptr [esp + 0x3c] */
    const double t3066 = R(t3065 - (double)ldf(g + (uint32_t)(esp + 0x3cu)));
    /* 47d0dd fstp dword ptr [esp + 0x18] */
    stf(g + (uint32_t)(esp + 0x18u), (float)t3066);
    /* 47d0e1 fld dword ptr [esp + 0x18] */
    const double t3067 = (double)ldf(g + (uint32_t)(esp + 0x18u));
    /* 47d0e5 fld dword ptr [esi + 0xc] */
    const double t3068 = (double)ldf(g + (uint32_t)(esi + 0xcu));
    /* 47d0e8 fcompp  */
    fccv = cmpcc(t3068, t3067);
    /* 47d0ea fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 47d0ec test ah, 0x41 */
    /* 47d0ef jne 0x47d118 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_47d118_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_47d0f1_0;
    L_48bd90_0: COVX(0x48bd90);
    /* 48bd90 inc dword ptr [ecx + 0x24] */
    const uint32_t t3069 = (uint32_t)(rd32(g + (uint32_t)(ecx + 0x24u)) + 1u);
    wr32(g + (uint32_t)(ecx + 0x24u), t3069);
    /* 48bd93 inc ebp */
    const uint32_t t3070 = (uint32_t)(ebp + 1u);
    ebp = t3070;
    /* 48bd94 mov dword ptr [ebx], edi */
    wr32(g + (uint32_t)(ebx), edi);
    /* 48bd96 add ebx, 4 */
    const uint32_t t3071 = (uint32_t)(ebx + 0x4u);
    ebx = t3071;
    /* 48bd99 mov dword ptr [0x194715c], ebp */
    wr32(g + (uint32_t)(0x194715cu), ebp);
    /* 48bd9f cmp ebp, 0xc0 */
    const uint32_t t3072 = ebp;
    const uint32_t t3073 = 0xc0u;
    /* 48bda5 je 0x48bcc8 */
    if (t3072 == t3073) {
    fl_z = (uint32_t)t3072 == (uint32_t)t3073; fl_s = ((int32_t)(uint32_t)(t3072 - t3073) < 0);
    fl_a = t3072; fl_b = t3073;
    goto L_48bcc8_0;
    }
    fl_z = (uint32_t)t3072 == (uint32_t)t3073; fl_s = ((int32_t)(uint32_t)(t3072 - t3073) < 0);
    fl_a = t3072; fl_b = t3073;
    goto L_48bdab_0;
    L_48bd8d_0: COVX(0x48bd8d);
    /* 48bd8d mov dword ptr [ecx + 0x1c], ebx */
    wr32(g + (uint32_t)(ecx + 0x1cu), ebx);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bd90_0;
    L_48bce0_0: COVX(0x48bce0);
    /* 48bce0 mov edx, dword ptr [edx] */
    edx = rd32(g + (uint32_t)(edx));
    /* 48bce2 test edx, edx */
    const uint32_t t3074 = (edx & edx);
    /* 48bce4 jne 0x48bc14 */
    if (t3074 != 0) {
    fl_z = t3074 == 0; fl_s = ((int32_t)t3074 < 0);
    goto L_48bc14_0;
    }
    fl_z = t3074 == 0; fl_s = ((int32_t)t3074 < 0);
    fl_r = t3074;
    goto L_48bcea_0;
    L_48bca8_0: COVX(0x48bca8);
    /* 48bca8 cmp dword ptr [ecx + 0x1c], 0 */
    const uint32_t t3075 = rd32(g + (uint32_t)(ecx + 0x1cu));
    const uint32_t t3076 = 0x0u;
    /* 48bcac jne 0x48bcb1 */
    if (t3075 != t3076) {
    fl_z = (uint32_t)t3075 == (uint32_t)t3076; fl_s = ((int32_t)(uint32_t)(t3075 - t3076) < 0);
    goto L_48bcb1_0;
    }
    fl_z = (uint32_t)t3075 == (uint32_t)t3076; fl_s = ((int32_t)(uint32_t)(t3075 - t3076) < 0);
    fl_a = t3075; fl_b = t3076;
    goto L_48bcae_0;
    L_4ef1b0_0: COVX(0x4ef1b0);
    /* 4ef1b0 fstp st(3) */
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    goto L_4ef1b2_0;
    L_4ef1a3_0: COVX(0x4ef1a3);
    /* 4ef1a3 fxch st(3) */
    /* 4ef1a5 fcomp st(2) */
    fccv = cmpcc(x[3], x[2]);
    /* 4ef1a7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef1a9 test ah, 5 */
    /* 4ef1ac jnp 0x4ef21e */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef21e_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[2]; const double n2_ = x[0]; x[0] = n0_; x[1] = n1_; x[2] = n2_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1ae_0;
    L_4ef17c_0: COVX(0x4ef17c);
    /* 4ef17c fstp st(2) */
    /* 4ef17e lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef181 fstp st(1) */
    /* 4ef183 push ebp */
    const uint32_t t3077 = ebp;
    esp -= 4; wr32(g + esp, t3077);
    /* 4ef184 fstp st(1) */
    /* 4ef186 fstp st(0) */
    /* 4ef188 call 0x4eed50 */
    esp -= 4; wr32(g + esp, 0x4ef18du);
    goto L_4eed50_0;
    L_4eec30_0: COVX(0x4eec30);
    /* 4eec30 sub esp, 0x54 */
    const uint32_t t3078 = (uint32_t)(esp - 0x54u);
    const uint32_t t3079 = esp;
    esp = t3078;
    /* 4eec33 push ebp */
    const uint32_t t3080 = ebp;
    esp -= 4; wr32(g + esp, t3080);
    /* 4eec34 mov ebp, dword ptr [esp + 0x5c] */
    ebp = rd32(g + (uint32_t)(esp + 0x5cu));
    /* 4eec38 mov eax, ebp */
    eax = ebp;
    /* 4eec3a mov edx, ebx */
    edx = ebx;
    /* 4eec3c lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eec40 mov byte ptr [esp + 7], 0xff */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(0xffu));
    /* 4eec45 call 0x4eea90 */
    esp -= 4; wr32(g + esp, 0x4eec4au);
    goto L_4eea90_0;
    L_4ef13f_0: COVX(0x4ef13f);
    /* 4ef13f add esp, 4 */
    const uint32_t t3081 = (uint32_t)(esp + 0x4u);
    esp = t3081;
    /* 4ef142 pop edi */
    const uint32_t t3082 = rd32(g + esp);
    esp += 4;
    edi = t3082;
    /* 4ef143 pop esi */
    const uint32_t t3083 = rd32(g + esp);
    esp += 4;
    esi = t3083;
    /* 4ef144 pop ebp */
    const uint32_t t3084 = rd32(g + esp);
    esp += 4;
    ebp = t3084;
    /* 4ef145 pop ebx */
    const uint32_t t3085 = rd32(g + esp);
    esp += 4;
    ebx = t3085;
    /* 4ef146 add esp, 0x2c */
    const uint32_t t3086 = (uint32_t)(esp + 0x2cu);
    esp = t3086;
    /* 4ef149 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeb50_0: COVX(0x4eeb50);
    /* 4eeb50 push ecx */
    const uint32_t t3087 = ecx;
    esp -= 4; wr32(g + esp, t3087);
    /* 4eeb51 fld dword ptr [edx + 8] */
    const double t3088 = (double)ldf(g + (uint32_t)(edx + 0x8u));
    /* 4eeb54 push esi */
    const uint32_t t3089 = esi;
    esp -= 4; wr32(g + esp, t3089);
    /* 4eeb55 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t3088);
    /* 4eeb57 fld dword ptr [edx + 4] */
    const double t3090 = (double)ldf(g + (uint32_t)(edx + 0x4u));
    /* 4eeb5a fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t3090);
    /* 4eeb5d fld dword ptr [eax + 8] */
    const double t3091 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4eeb60 fstp dword ptr [ecx + 8] */
    stf(g + (uint32_t)(ecx + 0x8u), (float)t3091);
    /* 4eeb63 fld dword ptr [eax + 4] */
    const double t3092 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4eeb66 fstp dword ptr [ecx + 0xc] */
    stf(g + (uint32_t)(ecx + 0xcu), (float)t3092);
    /* 4eeb69 fld dword ptr [edx + 8] */
    const double t3093 = (double)ldf(g + (uint32_t)(edx + 0x8u));
    /* 4eeb6c fld dword ptr [eax + 8] */
    const double t3094 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4eeb6f fcompp  */
    fccv = cmpcc(t3094, t3093);
    /* 4eeb71 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeb73 test ah, 5 */
    /* 4eeb76 jp 0x4eeb8e */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eeb8e_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eeb78_0;
    L_4eee8a_0: COVX(0x4eee8a);
    /* 4eee8a mov eax, edi */
    eax = edi;
    /* 4eee8c mov edx, ebp */
    edx = ebp;
    /* 4eee8e lea ecx, [esp + 0x28] */
    ecx = (uint32_t)(esp + 0x28u);
    /* 4eee92 call 0x4eeb50 */
    esp -= 4; wr32(g + esp, 0x4eee97u);
    goto L_4eeb50_0;
    L_4efb45_0: COVX(0x4efb45);
    /* 4efb45 cmp dword ptr [esp + 0x88], 0 */
    const uint32_t t3095 = rd32(g + (uint32_t)(esp + 0x88u));
    const uint32_t t3096 = 0x0u;
    /* 4efb4d mov eax, dword ptr [ebp] */
    eax = rd32(g + (uint32_t)(ebp));
    /* 4efb50 mov ecx, dword ptr [ebp + 4] */
    ecx = rd32(g + (uint32_t)(ebp + 0x4u));
    /* 4efb53 mov edx, dword ptr [ebp + 8] */
    edx = rd32(g + (uint32_t)(ebp + 0x8u));
    /* 4efb56 mov dword ptr [esp + 0x60], eax */
    wr32(g + (uint32_t)(esp + 0x60u), eax);
    /* 4efb5a fld dword ptr [esp + 0x60] */
    const double t3097 = (double)ldf(g + (uint32_t)(esp + 0x60u));
    /* 4efb5e fsub dword ptr [esp + 0x4c] */
    const double t3098 = R(t3097 - (double)ldf(g + (uint32_t)(esp + 0x4cu)));
    /* 4efb62 mov dword ptr [esp + 0x64], ecx */
    wr32(g + (uint32_t)(esp + 0x64u), ecx);
    /* 4efb66 mov dword ptr [esp + 0x68], edx */
    wr32(g + (uint32_t)(esp + 0x68u), edx);
    /* 4efb6a lea eax, [esp + 0x60] */
    eax = (uint32_t)(esp + 0x60u);
    /* 4efb6e fstp dword ptr [esp + 0x60] */
    stf(g + (uint32_t)(esp + 0x60u), (float)t3098);
    /* 4efb72 fld dword ptr [esp + 0x64] */
    const double t3099 = (double)ldf(g + (uint32_t)(esp + 0x64u));
    /* 4efb76 fsub dword ptr [esp + 0x50] */
    const double t3100 = R(t3099 - (double)ldf(g + (uint32_t)(esp + 0x50u)));
    /* 4efb7a fstp dword ptr [esp + 0x64] */
    stf(g + (uint32_t)(esp + 0x64u), (float)t3100);
    /* 4efb7e fld dword ptr [esp + 0x68] */
    const double t3101 = (double)ldf(g + (uint32_t)(esp + 0x68u));
    /* 4efb82 fsub dword ptr [esp + 0x54] */
    const double t3102 = R(t3101 - (double)ldf(g + (uint32_t)(esp + 0x54u)));
    /* 4efb86 fstp dword ptr [esp + 0x68] */
    stf(g + (uint32_t)(esp + 0x68u), (float)t3102);
    /* 4efb8a je 0x4efbc8 */
    if (t3095 == t3096) {
    fl_z = (uint32_t)t3095 == (uint32_t)t3096; fl_s = ((int32_t)(uint32_t)(t3095 - t3096) < 0);
    fl_a = t3095; fl_b = t3096;
    goto L_4efbc8_0;
    }
    fl_z = (uint32_t)t3095 == (uint32_t)t3096; fl_s = ((int32_t)(uint32_t)(t3095 - t3096) < 0);
    fl_a = t3095; fl_b = t3096;
    goto L_4efb8c_0;
    L_47d118_0: COVX(0x47d118);
    /* 47d118 fld dword ptr [esp + 0x34] */
    const double t3103 = (double)ldf(g + (uint32_t)(esp + 0x34u));
    /* 47d11c fld dword ptr [esp + 0x38] */
    const double t3104 = (double)ldf(g + (uint32_t)(esp + 0x38u));
    /* 47d120 fld dword ptr [esp + 0x30] */
    const double t3105 = (double)ldf(g + (uint32_t)(esp + 0x30u));
    /* 47d124 fldz  */
    /* 47d126 fxch st(2) */
    /* 47d128 fxch st(3) */
    /* 47d12a fxch st(2) */
    { const double n0_ = 0.0; const double n1_ = t3105; const double n2_ = t3103; const double n3_ = t3104; x[0] = n0_; x[1] = n1_; x[2] = n2_; x[3] = n3_; }
    goto L_47d12c_0;
    L_47d0f1_0: COVX(0x47d0f1);
    /* 47d0f1 mov ax, word ptr [0x1de9484] */
    eax = (eax & 0xFFFF0000u) | ((rd16z(g + (uint32_t)(0x1de9484u))) & 0xFFFFu);
    /* 47d0f7 mov dword ptr [ebp], edi */
    wr32(g + (uint32_t)(ebp), edi);
    /* 47d0fa mov dword ptr [ebp + 8], ebx */
    wr32(g + (uint32_t)(ebp + 0x8u), ebx);
    /* 47d0fd mov edx, dword ptr [esi + 0x10] */
    edx = rd32(g + (uint32_t)(esi + 0x10u));
    /* 47d100 inc ax */
    const uint32_t t3106 = (uint32_t)((eax & 0xFFFFu) + 1u);
    eax = (eax & 0xFFFF0000u) | ((t3106) & 0xFFFFu);
    /* 47d102 mov dword ptr [ebp + 4], edx */
    wr32(g + (uint32_t)(ebp + 0x4u), edx);
    /* 47d105 mov ecx, 0x400 */
    ecx = 0x400u;
    /* 47d10a add ebp, 0xc */
    const uint32_t t3107 = (uint32_t)(ebp + 0xcu);
    ebp = t3107;
    /* 47d10d cmp ax, cx */
    const uint32_t t3108 = (eax & 0xFFFFu);
    const uint32_t t3109 = (ecx & 0xFFFFu);
    /* 47d110 mov word ptr [0x1de9484], ax */
    wr16(g + (uint32_t)(0x1de9484u), (eax & 0xFFFFu));
    /* 47d116 jge 0x47d149 */
    if ((int16_t)(uint16_t)t3108 >= (int16_t)(uint16_t)t3109) {
    fl_z = (uint16_t)t3108 == (uint16_t)t3109; fl_s = ((int16_t)(uint16_t)(t3108 - t3109) < 0);
    goto L_47d149_0;
    }
    fl_z = (uint16_t)t3108 == (uint16_t)t3109; fl_s = ((int16_t)(uint16_t)(t3108 - t3109) < 0);
    goto L_47d118_0;
    L_48bcc8_0: COVX(0x48bcc8);
    /* 48bcc8 fstp st(0) */
    /* 48bcca fstp st(1) */
    /* 48bccc fstp st(0) */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bcce_0;
    L_48bdab_0: COVX(0x48bdab);
    /* 48bdab jmp 0x48bdb5 */
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bdb5_0;
    L_48bcea_0: COVX(0x48bcea);
    /* 48bcea jmp 0x48bdc8 */
    fl_z = fl_r == 0; fl_s = ((int32_t)fl_r < 0);
    goto L_48bdc8_0;
    L_48bcb1_0: COVX(0x48bcb1);
    /* 48bcb1 inc dword ptr [ecx + 0x24] */
    const uint32_t t3110 = (uint32_t)(rd32(g + (uint32_t)(ecx + 0x24u)) + 1u);
    wr32(g + (uint32_t)(ecx + 0x24u), t3110);
    /* 48bcb4 inc ebp */
    const uint32_t t3111 = (uint32_t)(ebp + 1u);
    ebp = t3111;
    /* 48bcb5 mov dword ptr [ebx], edx */
    wr32(g + (uint32_t)(ebx), edx);
    /* 48bcb7 add ebx, 4 */
    const uint32_t t3112 = (uint32_t)(ebx + 0x4u);
    ebx = t3112;
    /* 48bcba mov dword ptr [0x194715c], ebp */
    wr32(g + (uint32_t)(0x194715cu), ebp);
    /* 48bcc0 cmp ebp, 0xc0 */
    const uint32_t t3113 = ebp;
    const uint32_t t3114 = 0xc0u;
    /* 48bcc6 jne 0x48bce0 */
    if (t3113 != t3114) {
    fl_z = (uint32_t)t3113 == (uint32_t)t3114; fl_s = ((int32_t)(uint32_t)(t3113 - t3114) < 0);
    goto L_48bce0_0;
    }
    fl_z = (uint32_t)t3113 == (uint32_t)t3114; fl_s = ((int32_t)(uint32_t)(t3113 - t3114) < 0);
    fl_a = t3113; fl_b = t3114;
    goto L_48bcc8_0;
    L_48bcae_0: COVX(0x48bcae);
    /* 48bcae mov dword ptr [ecx + 0x1c], ebx */
    wr32(g + (uint32_t)(ecx + 0x1cu), ebx);
    fl_z = (uint32_t)fl_a == (uint32_t)fl_b; fl_s = ((int32_t)(uint32_t)(fl_a - fl_b) < 0);
    goto L_48bcb1_0;
    L_4ef1b2_0: COVX(0x4ef1b2);
    /* 4ef1b2 fld dword ptr [ebx] */
    const double t3115 = (double)ldf(g + (uint32_t)(ebx));
    /* 4ef1b4 lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef1b7 fsub dword ptr [edi] */
    const double t3116 = R(t3115 - (double)ldf(g + (uint32_t)(edi)));
    /* 4ef1b9 fabs  */
    const double t3117 = __builtin_fabs(t3116);
    /* 4ef1bb fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3117);
    /* 4ef1bf fld dword ptr [esp + 0x14] */
    const double t3118 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef1c3 fcomp st(2) */
    fccv = cmpcc(t3118, x[1]);
    /* 4ef1c5 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef1c7 test ah, 5 */
    /* 4ef1ca jp 0x4ef1e5 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1e5_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1cc_0;
    L_4ef21e_0: COVX(0x4ef21e);
    /* 4ef21e fxch st(2) */
    /* 4ef220 fcomp st(1) */
    fccv = cmpcc(x[2], x[1]);
    /* 4ef222 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef224 test ah, 5 */
    /* 4ef227 jp 0x4ef24a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef24a_0;
    }
    { const double n0_ = x[1]; const double n1_ = x[0]; x[0] = n0_; x[1] = n1_; }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef229_0;
    L_4ef1ae_0: COVX(0x4ef1ae);
    /* 4ef1ae jmp 0x4ef1b2 */
    goto L_4ef1b2_0;
    L_4eed50_0: COVX(0x4eed50);
    /* 4eed50 sub esp, 0x54 */
    const uint32_t t3119 = (uint32_t)(esp - 0x54u);
    const uint32_t t3120 = esp;
    esp = t3119;
    /* 4eed53 push ebp */
    const uint32_t t3121 = ebp;
    esp -= 4; wr32(g + esp, t3121);
    /* 4eed54 mov ebp, dword ptr [esp + 0x5c] */
    ebp = rd32(g + (uint32_t)(esp + 0x5cu));
    /* 4eed58 mov eax, ebp */
    eax = ebp;
    /* 4eed5a mov edx, ebx */
    edx = ebx;
    /* 4eed5c lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eed60 mov byte ptr [esp + 7], 0xff */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(0xffu));
    /* 4eed65 call 0x4eeaf0 */
    esp -= 4; wr32(g + esp, 0x4eed6au);
    goto L_4eeaf0_0;
    L_4ef18d_0: COVX(0x4ef18d);
    /* 4ef18d add esp, 4 */
    const uint32_t t3122 = (uint32_t)(esp + 0x4u);
    esp = t3122;
    /* 4ef190 pop edi */
    const uint32_t t3123 = rd32(g + esp);
    esp += 4;
    edi = t3123;
    /* 4ef191 pop esi */
    const uint32_t t3124 = rd32(g + esp);
    esp += 4;
    esi = t3124;
    /* 4ef192 pop ebp */
    const uint32_t t3125 = rd32(g + esp);
    esp += 4;
    ebp = t3125;
    /* 4ef193 pop ebx */
    const uint32_t t3126 = rd32(g + esp);
    esp += 4;
    ebx = t3126;
    /* 4ef194 add esp, 0x2c */
    const uint32_t t3127 = (uint32_t)(esp + 0x2cu);
    esp = t3127;
    /* 4ef197 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eea90_0: COVX(0x4eea90);
    /* 4eea90 push ecx */
    const uint32_t t3128 = ecx;
    esp -= 4; wr32(g + esp, t3128);
    /* 4eea91 fld dword ptr [edx] */
    const double t3129 = (double)ldf(g + (uint32_t)(edx));
    /* 4eea93 push esi */
    const uint32_t t3130 = esi;
    esp -= 4; wr32(g + esp, t3130);
    /* 4eea94 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t3129);
    /* 4eea96 fld dword ptr [edx + 8] */
    const double t3131 = (double)ldf(g + (uint32_t)(edx + 0x8u));
    /* 4eea99 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t3131);
    /* 4eea9c fld dword ptr [eax] */
    const double t3132 = (double)ldf(g + (uint32_t)(eax));
    /* 4eea9e fstp dword ptr [ecx + 8] */
    stf(g + (uint32_t)(ecx + 0x8u), (float)t3132);
    /* 4eeaa1 fld dword ptr [eax + 8] */
    const double t3133 = (double)ldf(g + (uint32_t)(eax + 0x8u));
    /* 4eeaa4 fstp dword ptr [ecx + 0xc] */
    stf(g + (uint32_t)(ecx + 0xcu), (float)t3133);
    /* 4eeaa7 fld dword ptr [edx] */
    const double t3134 = (double)ldf(g + (uint32_t)(edx));
    /* 4eeaa9 fld dword ptr [eax] */
    const double t3135 = (double)ldf(g + (uint32_t)(eax));
    /* 4eeaab fcompp  */
    fccv = cmpcc(t3135, t3134);
    /* 4eeaad fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeaaf test ah, 5 */
    /* 4eeab2 jp 0x4eeaca */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eeaca_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eeab4_0;
    L_4eec4a_0: COVX(0x4eec4a);
    /* 4eec4a mov eax, edi */
    eax = edi;
    /* 4eec4c mov edx, ebp */
    edx = ebp;
    /* 4eec4e lea ecx, [esp + 0x28] */
    ecx = (uint32_t)(esp + 0x28u);
    /* 4eec52 call 0x4eea90 */
    esp -= 4; wr32(g + esp, 0x4eec57u);
    goto L_4eea90_0;
    L_4eeb8e_0: COVX(0x4eeb8e);
    /* 4eeb8e fld dword ptr [ecx + 4] */
    const double t3136 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4eeb91 pop esi */
    const uint32_t t3137 = rd32(g + esp);
    esp += 4;
    esi = t3137;
    /* 4eeb92 fsub dword ptr [ecx + 0xc] */
    const double t3138 = R(t3136 - (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 4eeb95 fld dword ptr [ecx] */
    const double t3139 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eeb97 fsub dword ptr [ecx + 8] */
    const double t3140 = R(t3139 - (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4eeb9a fdivp st(1) */
    const double t3141 = R(t3138 / t3140);
    /* 4eeb9c fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3141);
    /* 4eeb9f fld dword ptr [esp] */
    const double t3142 = (double)ldf(g + (uint32_t)(esp));
    /* 4eeba2 fst dword ptr [ecx + 0x10] */
    stf(g + (uint32_t)(ecx + 0x10u), (float)t3142);
    /* 4eeba5 fld dword ptr [ecx] */
    const double t3143 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eeba7 fmulp st(1) */
    const double t3144 = R(t3142 * t3143);
    /* 4eeba9 fsubr dword ptr [ecx + 4] */
    const double t3145 = R((double)ldf(g + (uint32_t)(ecx + 0x4u)) - t3144);
    /* 4eebac fstp dword ptr [ecx + 0x14] */
    stf(g + (uint32_t)(ecx + 0x14u), (float)t3145);
    /* 4eebaf pop ecx */
    const uint32_t t3146 = rd32(g + esp);
    esp += 4;
    ecx = t3146;
    /* 4eebb0 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeb78_0: COVX(0x4eeb78);
    /* 4eeb78 mov esi, dword ptr [ecx + 8] */
    esi = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4eeb7b mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 4eeb7d mov edx, dword ptr [ecx + 4] */
    edx = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4eeb80 mov dword ptr [ecx], esi */
    wr32(g + (uint32_t)(ecx), esi);
    /* 4eeb82 mov esi, dword ptr [ecx + 0xc] */
    esi = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 4eeb85 mov dword ptr [ecx + 4], esi */
    wr32(g + (uint32_t)(ecx + 0x4u), esi);
    /* 4eeb88 mov dword ptr [ecx + 8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 4eeb8b mov dword ptr [ecx + 0xc], edx */
    wr32(g + (uint32_t)(ecx + 0xcu), edx);
    goto L_4eeb8e_0;
    L_4eee97_0: COVX(0x4eee97);
    /* 4eee97 mov eax, ebx */
    eax = ebx;
    /* 4eee99 mov edx, edi */
    edx = edi;
    /* 4eee9b lea ecx, [esp + 0x40] */
    ecx = (uint32_t)(esp + 0x40u);
    /* 4eee9f call 0x4eeb50 */
    esp -= 4; wr32(g + esp, 0x4eeea4u);
    goto L_4eeb50_0;
    L_4efbc8_0: COVX(0x4efbc8);
    /* 4efbc8 mov ecx, dword ptr [esp + 0x18] */
    ecx = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4efbcc mov dword ptr [esp + 0x88], 3 */
    wr32(g + (uint32_t)(esp + 0x88u), 0x3u);
    /* 4efbd7 mov dword ptr [esp + 0x8c], ecx */
    wr32(g + (uint32_t)(esp + 0x8cu), ecx);
    /* 4efbde call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4efbe3u);
    goto L_77fc30_0;
    L_4efb8c_0: COVX(0x4efb8c);
    /* 4efb8c call 0x77fc30 */
    esp -= 4; wr32(g + esp, 0x4efb91u);
    goto L_77fc30_0;
    L_4ef1e5_0: COVX(0x4ef1e5);
    /* 4ef1e5 fld dword ptr [ebp] */
    const double t3147 = (double)ldf(g + (uint32_t)(ebp));
    /* 4ef1e8 fsub dword ptr [edi] */
    const double t3148 = R(t3147 - (double)ldf(g + (uint32_t)(edi)));
    /* 4ef1ea fabs  */
    const double t3149 = __builtin_fabs(t3148);
    /* 4ef1ec fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3149);
    /* 4ef1f0 fld dword ptr [esp + 0x14] */
    const double t3150 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef1f4 fcomp st(2) */
    fccv = cmpcc(t3150, x[1]);
    /* 4ef1f6 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef1f8 test ah, 5 */
    /* 4ef1fb jp 0x4ef2d7 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef2d7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef201_0;
    L_4ef1cc_0: COVX(0x4ef1cc);
    /* 4ef1cc fld dword ptr [ebx + 8] */
    const double t3151 = (double)ldf(g + (uint32_t)(ebx + 0x8u));
    /* 4ef1cf fsub dword ptr [ebx + 0x20] */
    const double t3152 = R(t3151 - (double)ldf(g + (uint32_t)(ebx + 0x20u)));
    /* 4ef1d2 fabs  */
    const double t3153 = __builtin_fabs(t3152);
    /* 4ef1d4 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3153);
    /* 4ef1d8 fld dword ptr [esp + 0x14] */
    const double t3154 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef1dc fcomp st(2) */
    fccv = cmpcc(t3154, x[1]);
    /* 4ef1de fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef1e0 test ah, 5 */
    /* 4ef1e3 jnp 0x4ef21e */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef21e_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef1e5_0;
    L_4ef24a_0: COVX(0x4ef24a);
    /* 4ef24a fstp st(1) */
    goto L_4ef24c_0;
    L_4ef229_0: COVX(0x4ef229);
    /* 4ef229 fcom st(1) */
    fccv = cmpcc(x[0], x[1]);
    /* 4ef22b fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef22d fstp st(1) */
    /* 4ef22f test ah, 0x41 */
    /* 4ef232 jne 0x4ef24c */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4ef24c_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4ef234_0;
    L_4eeaf0_0: COVX(0x4eeaf0);
    /* 4eeaf0 push ecx */
    const uint32_t t3155 = ecx;
    esp -= 4; wr32(g + esp, t3155);
    /* 4eeaf1 fld dword ptr [edx] */
    const double t3156 = (double)ldf(g + (uint32_t)(edx));
    /* 4eeaf3 push esi */
    const uint32_t t3157 = esi;
    esp -= 4; wr32(g + esp, t3157);
    /* 4eeaf4 fstp dword ptr [ecx] */
    stf(g + (uint32_t)(ecx), (float)t3156);
    /* 4eeaf6 fld dword ptr [edx + 4] */
    const double t3158 = (double)ldf(g + (uint32_t)(edx + 0x4u));
    /* 4eeaf9 fstp dword ptr [ecx + 4] */
    stf(g + (uint32_t)(ecx + 0x4u), (float)t3158);
    /* 4eeafc fld dword ptr [eax] */
    const double t3159 = (double)ldf(g + (uint32_t)(eax));
    /* 4eeafe fstp dword ptr [ecx + 8] */
    stf(g + (uint32_t)(ecx + 0x8u), (float)t3159);
    /* 4eeb01 fld dword ptr [eax + 4] */
    const double t3160 = (double)ldf(g + (uint32_t)(eax + 0x4u));
    /* 4eeb04 fstp dword ptr [ecx + 0xc] */
    stf(g + (uint32_t)(ecx + 0xcu), (float)t3160);
    /* 4eeb07 fld dword ptr [edx] */
    const double t3161 = (double)ldf(g + (uint32_t)(edx));
    /* 4eeb09 fld dword ptr [eax] */
    const double t3162 = (double)ldf(g + (uint32_t)(eax));
    /* 4eeb0b fcompp  */
    fccv = cmpcc(t3162, t3161);
    /* 4eeb0d fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeb0f test ah, 5 */
    /* 4eeb12 jp 0x4eeb2a */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eeb2a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eeb14_0;
    L_4eed6a_0: COVX(0x4eed6a);
    /* 4eed6a mov eax, edi */
    eax = edi;
    /* 4eed6c mov edx, ebp */
    edx = ebp;
    /* 4eed6e lea ecx, [esp + 0x28] */
    ecx = (uint32_t)(esp + 0x28u);
    /* 4eed72 call 0x4eeaf0 */
    esp -= 4; wr32(g + esp, 0x4eed77u);
    goto L_4eeaf0_0;
    L_4eeaca_0: COVX(0x4eeaca);
    /* 4eeaca fld dword ptr [ecx + 4] */
    const double t3163 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4eeacd pop esi */
    const uint32_t t3164 = rd32(g + esp);
    esp += 4;
    esi = t3164;
    /* 4eeace fsub dword ptr [ecx + 0xc] */
    const double t3165 = R(t3163 - (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 4eead1 fld dword ptr [ecx] */
    const double t3166 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eead3 fsub dword ptr [ecx + 8] */
    const double t3167 = R(t3166 - (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4eead6 fdivp st(1) */
    const double t3168 = R(t3165 / t3167);
    /* 4eead8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3168);
    /* 4eeadb fld dword ptr [esp] */
    const double t3169 = (double)ldf(g + (uint32_t)(esp));
    /* 4eeade fst dword ptr [ecx + 0x10] */
    stf(g + (uint32_t)(ecx + 0x10u), (float)t3169);
    /* 4eeae1 fld dword ptr [ecx] */
    const double t3170 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eeae3 fmulp st(1) */
    const double t3171 = R(t3169 * t3170);
    /* 4eeae5 fsubr dword ptr [ecx + 4] */
    const double t3172 = R((double)ldf(g + (uint32_t)(ecx + 0x4u)) - t3171);
    /* 4eeae8 fstp dword ptr [ecx + 0x14] */
    stf(g + (uint32_t)(ecx + 0x14u), (float)t3172);
    /* 4eeaeb pop ecx */
    const uint32_t t3173 = rd32(g + esp);
    esp += 4;
    ecx = t3173;
    /* 4eeaec ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeab4_0: COVX(0x4eeab4);
    /* 4eeab4 mov esi, dword ptr [ecx + 8] */
    esi = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4eeab7 mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 4eeab9 mov edx, dword ptr [ecx + 4] */
    edx = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4eeabc mov dword ptr [ecx], esi */
    wr32(g + (uint32_t)(ecx), esi);
    /* 4eeabe mov esi, dword ptr [ecx + 0xc] */
    esi = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 4eeac1 mov dword ptr [ecx + 4], esi */
    wr32(g + (uint32_t)(ecx + 0x4u), esi);
    /* 4eeac4 mov dword ptr [ecx + 8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 4eeac7 mov dword ptr [ecx + 0xc], edx */
    wr32(g + (uint32_t)(ecx + 0xcu), edx);
    goto L_4eeaca_0;
    L_4eec57_0: COVX(0x4eec57);
    /* 4eec57 mov eax, ebx */
    eax = ebx;
    /* 4eec59 mov edx, edi */
    edx = edi;
    /* 4eec5b lea ecx, [esp + 0x40] */
    ecx = (uint32_t)(esp + 0x40u);
    /* 4eec5f call 0x4eea90 */
    esp -= 4; wr32(g + esp, 0x4eec64u);
    goto L_4eea90_0;
    L_4eeea4_0: COVX(0x4eeea4);
    /* 4eeea4 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eeea8 call 0x4eebc0 */
    esp -= 4; wr32(g + esp, 0x4eeeadu);
    goto L_4eebc0_0;
    L_4efbe3_0: COVX(0x4efbe3);
    /* 4efbe3 fstp dword ptr [esp + 0x84] */
    stf(g + (uint32_t)(esp + 0x84u), (float)x[0]);
    /* 4efbea jmp 0x4efbee */
    goto L_4efbee_0;
    L_4efb91_0: COVX(0x4efb91);
    /* 4efb91 fstp dword ptr [esp + 0x58] */
    stf(g + (uint32_t)(esp + 0x58u), (float)x[0]);
    /* 4efb95 fld dword ptr [esp + 0x58] */
    const double t3174 = (double)ldf(g + (uint32_t)(esp + 0x58u));
    /* 4efb99 fld dword ptr [esp + 0x84] */
    const double t3175 = (double)ldf(g + (uint32_t)(esp + 0x84u));
    /* 4efba0 fcomp st(1) */
    fccv = cmpcc(t3175, t3174);
    /* 4efba2 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4efba4 test ah, 0x41 */
    /* 4efba7 jne 0x4efbec */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3174; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efbec_0;
    }
    { const double n0_ = t3174; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4efba9_0;
    L_4ef2d7_0: COVX(0x4ef2d7);
    /* 4ef2d7 fstp st(1) */
    /* 4ef2d9 push ebp */
    const uint32_t t3176 = ebp;
    esp -= 4; wr32(g + esp, t3176);
    /* 4ef2da fstp st(1) */
    /* 4ef2dc fstp st(0) */
    /* 4ef2de call 0x4eec30 */
    esp -= 4; wr32(g + esp, 0x4ef2e3u);
    goto L_4eec30_0;
    L_4ef201_0: COVX(0x4ef201);
    /* 4ef201 fld dword ptr [ebx + 0x14] */
    const double t3177 = (double)ldf(g + (uint32_t)(ebx + 0x14u));
    /* 4ef204 fsub dword ptr [ebx + 0x20] */
    const double t3178 = R(t3177 - (double)ldf(g + (uint32_t)(ebx + 0x20u)));
    /* 4ef207 fabs  */
    const double t3179 = __builtin_fabs(t3178);
    /* 4ef209 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3179);
    /* 4ef20d fld dword ptr [esp + 0x14] */
    const double t3180 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef211 fcomp st(2) */
    fccv = cmpcc(t3180, x[1]);
    /* 4ef213 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 3u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef215 test ah, 5 */
    /* 4ef218 jp 0x4ef2d7 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef2d7_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef21e_0;
    L_4ef24c_0: COVX(0x4ef24c);
    /* 4ef24c fld dword ptr [ebx] */
    const double t3181 = (double)ldf(g + (uint32_t)(ebx));
    /* 4ef24e lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef251 fsub dword ptr [edi] */
    const double t3182 = R(t3181 - (double)ldf(g + (uint32_t)(edi)));
    /* 4ef253 fabs  */
    const double t3183 = __builtin_fabs(t3182);
    /* 4ef255 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3183);
    /* 4ef259 fld dword ptr [esp + 0x14] */
    const double t3184 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef25d fcomp st(1) */
    fccv = cmpcc(t3184, x[0]);
    /* 4ef25f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef261 test ah, 5 */
    /* 4ef264 jp 0x4ef27f */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef27f_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef266_0;
    L_4ef234_0: COVX(0x4ef234);
    /* 4ef234 lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef237 fstp st(0) */
    /* 4ef239 push ebp */
    const uint32_t t3185 = ebp;
    esp -= 4; wr32(g + esp, t3185);
    /* 4ef23a call 0x4eee70 */
    esp -= 4; wr32(g + esp, 0x4ef23fu);
    goto L_4eee70_0;
    L_4eeb2a_0: COVX(0x4eeb2a);
    /* 4eeb2a fld dword ptr [ecx + 4] */
    const double t3186 = (double)ldf(g + (uint32_t)(ecx + 0x4u));
    /* 4eeb2d pop esi */
    const uint32_t t3187 = rd32(g + esp);
    esp += 4;
    esi = t3187;
    /* 4eeb2e fsub dword ptr [ecx + 0xc] */
    const double t3188 = R(t3186 - (double)ldf(g + (uint32_t)(ecx + 0xcu)));
    /* 4eeb31 fld dword ptr [ecx] */
    const double t3189 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eeb33 fsub dword ptr [ecx + 8] */
    const double t3190 = R(t3189 - (double)ldf(g + (uint32_t)(ecx + 0x8u)));
    /* 4eeb36 fdivp st(1) */
    const double t3191 = R(t3188 / t3190);
    /* 4eeb38 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3191);
    /* 4eeb3b fld dword ptr [esp] */
    const double t3192 = (double)ldf(g + (uint32_t)(esp));
    /* 4eeb3e fst dword ptr [ecx + 0x10] */
    stf(g + (uint32_t)(ecx + 0x10u), (float)t3192);
    /* 4eeb41 fld dword ptr [ecx] */
    const double t3193 = (double)ldf(g + (uint32_t)(ecx));
    /* 4eeb43 fmulp st(1) */
    const double t3194 = R(t3192 * t3193);
    /* 4eeb45 fsubr dword ptr [ecx + 4] */
    const double t3195 = R((double)ldf(g + (uint32_t)(ecx + 0x4u)) - t3194);
    /* 4eeb48 fstp dword ptr [ecx + 0x14] */
    stf(g + (uint32_t)(ecx + 0x14u), (float)t3195);
    /* 4eeb4b pop ecx */
    const uint32_t t3196 = rd32(g + esp);
    esp += 4;
    ecx = t3196;
    /* 4eeb4c ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeb14_0: COVX(0x4eeb14);
    /* 4eeb14 mov esi, dword ptr [ecx + 8] */
    esi = rd32(g + (uint32_t)(ecx + 0x8u));
    /* 4eeb17 mov eax, dword ptr [ecx] */
    eax = rd32(g + (uint32_t)(ecx));
    /* 4eeb19 mov edx, dword ptr [ecx + 4] */
    edx = rd32(g + (uint32_t)(ecx + 0x4u));
    /* 4eeb1c mov dword ptr [ecx], esi */
    wr32(g + (uint32_t)(ecx), esi);
    /* 4eeb1e mov esi, dword ptr [ecx + 0xc] */
    esi = rd32(g + (uint32_t)(ecx + 0xcu));
    /* 4eeb21 mov dword ptr [ecx + 4], esi */
    wr32(g + (uint32_t)(ecx + 0x4u), esi);
    /* 4eeb24 mov dword ptr [ecx + 8], eax */
    wr32(g + (uint32_t)(ecx + 0x8u), eax);
    /* 4eeb27 mov dword ptr [ecx + 0xc], edx */
    wr32(g + (uint32_t)(ecx + 0xcu), edx);
    goto L_4eeb2a_0;
    L_4eed77_0: COVX(0x4eed77);
    /* 4eed77 mov eax, ebx */
    eax = ebx;
    /* 4eed79 mov edx, edi */
    edx = edi;
    /* 4eed7b lea ecx, [esp + 0x40] */
    ecx = (uint32_t)(esp + 0x40u);
    /* 4eed7f call 0x4eeaf0 */
    esp -= 4; wr32(g + esp, 0x4eed84u);
    goto L_4eeaf0_0;
    L_4eec64_0: COVX(0x4eec64);
    /* 4eec64 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eec68 call 0x4eebc0 */
    esp -= 4; wr32(g + esp, 0x4eec6du);
    goto L_4eebc0_0;
    L_4eebc0_0: COVX(0x4eebc0);
    /* 4eebc0 push ecx */
    const uint32_t t3197 = ecx;
    esp -= 4; wr32(g + esp, t3197);
    /* 4eebc1 fld dword ptr [ecx + 0x10] */
    const double t3198 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4eebc4 fsub dword ptr [ecx + 0x28] */
    const double t3199 = R(t3198 - (double)ldf(g + (uint32_t)(ecx + 0x28u)));
    /* 4eebc7 fabs  */
    const double t3200 = __builtin_fabs(t3199);
    /* 4eebc9 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3200);
    /* 4eebcc fld dword ptr [esp] */
    const double t3201 = (double)ldf(g + (uint32_t)(esp));
    /* 4eebcf fld dword ptr [0x109e000] */
    const double t3202 = (double)ldf(g + (uint32_t)(0x109e000u));
    /* 4eebd5 fcom st(1) */
    fccv = cmpcc(t3202, t3201);
    /* 4eebd7 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eebd9 fstp st(1) */
    /* 4eebdb test ah, 0x41 */
    /* 4eebde jne 0x4eec18 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3202; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eec18_0;
    }
    { const double n0_ = t3202; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eebe0_0;
    L_4eeead_0: COVX(0x4eeead);
    /* 4eeead xor dl, dl */
    edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
    /* 4eeeaf nop  */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4eeeb0_0;
    L_4efba9_0: COVX(0x4efba9);
    /* 4efba9 mov eax, dword ptr [esp + 0x18] */
    eax = rd32(g + (uint32_t)(esp + 0x18u));
    /* 4efbad fstp dword ptr [esp + 0x84] */
    stf(g + (uint32_t)(esp + 0x84u), (float)x[0]);
    /* 4efbb4 mov dword ptr [esp + 0x88], 3 */
    wr32(g + (uint32_t)(esp + 0x88u), 0x3u);
    /* 4efbbf mov dword ptr [esp + 0x8c], eax */
    wr32(g + (uint32_t)(esp + 0x8cu), eax);
    /* 4efbc6 jmp 0x4efbee */
    goto L_4efbee_0;
    L_4ef2e3_0: COVX(0x4ef2e3);
    /* 4ef2e3 add esp, 4 */
    const uint32_t t3203 = (uint32_t)(esp + 0x4u);
    esp = t3203;
    /* 4ef2e6 cmp dword ptr [0x19f3178], 0 */
    const uint32_t t3204 = rd32(g + (uint32_t)(0x19f3178u));
    const uint32_t t3205 = 0x0u;
    /* 4ef2ed je 0x4ef2f8 */
    if (t3204 == t3205) {
    fl_z = (uint32_t)t3204 == (uint32_t)t3205; fl_s = ((int32_t)(uint32_t)(t3204 - t3205) < 0);
    goto L_4ef2f8_0;
    }
    fl_z = (uint32_t)t3204 == (uint32_t)t3205; fl_s = ((int32_t)(uint32_t)(t3204 - t3205) < 0);
    goto L_4ef2ef_0;
    L_4ef27f_0: COVX(0x4ef27f);
    /* 4ef27f fld dword ptr [ebp] */
    const double t3206 = (double)ldf(g + (uint32_t)(ebp));
    /* 4ef282 fsub dword ptr [edi] */
    const double t3207 = R(t3206 - (double)ldf(g + (uint32_t)(edi)));
    /* 4ef284 fabs  */
    const double t3208 = __builtin_fabs(t3207);
    /* 4ef286 fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3208);
    /* 4ef28a fld dword ptr [esp + 0x14] */
    const double t3209 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef28e fcomp st(1) */
    fccv = cmpcc(t3209, x[0]);
    /* 4ef290 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef292 test ah, 5 */
    /* 4ef295 jp 0x4ef2c4 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef2c4_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef297_0;
    L_4ef266_0: COVX(0x4ef266);
    /* 4ef266 fld dword ptr [ebx + 4] */
    const double t3210 = (double)ldf(g + (uint32_t)(ebx + 0x4u));
    /* 4ef269 fsub dword ptr [ebx + 0x1c] */
    const double t3211 = R(t3210 - (double)ldf(g + (uint32_t)(ebx + 0x1cu)));
    /* 4ef26c fabs  */
    const double t3212 = __builtin_fabs(t3211);
    /* 4ef26e fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3212);
    /* 4ef272 fld dword ptr [esp + 0x14] */
    const double t3213 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef276 fcomp st(1) */
    fccv = cmpcc(t3213, x[0]);
    /* 4ef278 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef27a test ah, 5 */
    /* 4ef27d jnp 0x4ef234 */
    if (par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef234_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef27f_0;
    L_4ef23f_0: COVX(0x4ef23f);
    /* 4ef23f add esp, 4 */
    const uint32_t t3214 = (uint32_t)(esp + 0x4u);
    esp = t3214;
    /* 4ef242 pop edi */
    const uint32_t t3215 = rd32(g + esp);
    esp += 4;
    edi = t3215;
    /* 4ef243 pop esi */
    const uint32_t t3216 = rd32(g + esp);
    esp += 4;
    esi = t3216;
    /* 4ef244 pop ebp */
    const uint32_t t3217 = rd32(g + esp);
    esp += 4;
    ebp = t3217;
    /* 4ef245 pop ebx */
    const uint32_t t3218 = rd32(g + esp);
    esp += 4;
    ebx = t3218;
    /* 4ef246 add esp, 0x2c */
    const uint32_t t3219 = (uint32_t)(esp + 0x2cu);
    esp = t3219;
    /* 4ef249 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eed84_0: COVX(0x4eed84);
    /* 4eed84 lea ecx, [esp + 0x10] */
    ecx = (uint32_t)(esp + 0x10u);
    /* 4eed88 call 0x4eebc0 */
    esp -= 4; wr32(g + esp, 0x4eed8du);
    goto L_4eebc0_0;
    L_4eec6d_0: COVX(0x4eec6d);
    /* 4eec6d xor dl, dl */
    edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
    /* 4eec6f nop  */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4eec70_0;
    L_4eec18_0: COVX(0x4eec18);
    /* 4eec18 fstp st(0) */
    goto L_4eec1a_0;
    L_4eebe0_0: COVX(0x4eebe0);
    /* 4eebe0 fld dword ptr [ecx + 0x28] */
    const double t3220 = (double)ldf(g + (uint32_t)(ecx + 0x28u));
    /* 4eebe3 fsub dword ptr [ecx + 0x40] */
    const double t3221 = R(t3220 - (double)ldf(g + (uint32_t)(ecx + 0x40u)));
    /* 4eebe6 fabs  */
    const double t3222 = __builtin_fabs(t3221);
    /* 4eebe8 fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3222);
    /* 4eebeb fld dword ptr [esp] */
    const double t3223 = (double)ldf(g + (uint32_t)(esp));
    /* 4eebee fcomp st(1) */
    fccv = cmpcc(t3223, x[0]);
    /* 4eebf0 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 1u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eebf2 test ah, 5 */
    /* 4eebf5 jp 0x4eec18 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eec18_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eebf7_0;
    L_4eeeb0_0: COVX(0x4eeeb0);
    /* 4eeeb0 fld dword ptr [esi + 8] */
    const double t3224 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4eeeb3 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eeeb6 lea ecx, [eax + eax*2] */
    ecx = (uint32_t)(eax + 2*eax);
    /* 4eeeb9 add ecx, ecx */
    const uint32_t t3225 = (uint32_t)(ecx + ecx);
    ecx = t3225;
    /* 4eeebb add ecx, ecx */
    const uint32_t t3226 = (uint32_t)(ecx + ecx);
    ecx = t3226;
    /* 4eeebd add ecx, ecx */
    const uint32_t t3227 = (uint32_t)(ecx + ecx);
    ecx = t3227;
    /* 4eeebf fld dword ptr [esp + ecx + 0x10] */
    const double t3228 = (double)ldf(g + (uint32_t)(esp + ecx + 0x10u));
    /* 4eeec3 fcompp  */
    fccv = cmpcc(t3228, t3224);
    /* 4eeec5 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeec7 test ah, 0x41 */
    /* 4eeeca jp 0x4eeee8 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4eeee8_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eeecc_0;
    L_4ef2f8_0: COVX(0x4ef2f8);
    /* 4ef2f8 pop edi */
    const uint32_t t3229 = rd32(g + esp);
    esp += 4;
    edi = t3229;
    /* 4ef2f9 pop esi */
    const uint32_t t3230 = rd32(g + esp);
    esp += 4;
    esi = t3230;
    /* 4ef2fa pop ebp */
    const uint32_t t3231 = rd32(g + esp);
    esp += 4;
    ebp = t3231;
    /* 4ef2fb pop ebx */
    const uint32_t t3232 = rd32(g + esp);
    esp += 4;
    ebx = t3232;
    /* 4ef2fc add esp, 0x2c */
    const uint32_t t3233 = (uint32_t)(esp + 0x2cu);
    esp = t3233;
    /* 4ef2ff ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef2ef_0: COVX(0x4ef2ef);
    /* 4ef2ef push ebp */
    const uint32_t t3234 = ebp;
    esp -= 4; wr32(g + esp, t3234);
    /* 4ef2f0 call 0x4eed50 */
    esp -= 4; wr32(g + esp, 0x4ef2f5u);
    goto L_4eed50_0;
    L_4ef2c4_0: COVX(0x4ef2c4);
    /* 4ef2c4 push ebp */
    const uint32_t t3235 = ebp;
    esp -= 4; wr32(g + esp, t3235);
    /* 4ef2c5 fstp st(0) */
    /* 4ef2c7 call 0x4eed50 */
    esp -= 4; wr32(g + esp, 0x4ef2ccu);
    goto L_4eed50_0;
    L_4ef297_0: COVX(0x4ef297);
    /* 4ef297 fld dword ptr [ebx + 0x10] */
    const double t3236 = (double)ldf(g + (uint32_t)(ebx + 0x10u));
    /* 4ef29a fsub dword ptr [ebx + 0x1c] */
    const double t3237 = R(t3236 - (double)ldf(g + (uint32_t)(ebx + 0x1cu)));
    /* 4ef29d fabs  */
    const double t3238 = __builtin_fabs(t3237);
    /* 4ef29f fstp dword ptr [esp + 0x14] */
    stf(g + (uint32_t)(esp + 0x14u), (float)t3238);
    /* 4ef2a3 fld dword ptr [esp + 0x14] */
    const double t3239 = (double)ldf(g + (uint32_t)(esp + 0x14u));
    /* 4ef2a7 fcompp  */
    fccv = cmpcc(t3239, x[0]);
    /* 4ef2a9 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4ef2ab test ah, 5 */
    /* 4ef2ae jp 0x4ef2ef */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4ef2ef_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4ef2b0_0;
    L_4eed8d_0: COVX(0x4eed8d);
    /* 4eed8d xor dl, dl */
    edx = (edx & ~(0xFFu << 0)) | (((0u) & 0xFFu) << 0);
    /* 4eed8f nop  */
    fl_z = 0u == 0; fl_s = ((int32_t)0u < 0);
    goto L_4eed90_0;
    L_4eec70_0: COVX(0x4eec70);
    /* 4eec70 fld dword ptr [esi] */
    const double t3240 = (double)ldf(g + (uint32_t)(esi));
    /* 4eec72 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eec75 lea ecx, [eax + eax*2] */
    ecx = (uint32_t)(eax + 2*eax);
    /* 4eec78 add ecx, ecx */
    const uint32_t t3241 = (uint32_t)(ecx + ecx);
    ecx = t3241;
    /* 4eec7a add ecx, ecx */
    const uint32_t t3242 = (uint32_t)(ecx + ecx);
    ecx = t3242;
    /* 4eec7c add ecx, ecx */
    const uint32_t t3243 = (uint32_t)(ecx + ecx);
    ecx = t3243;
    /* 4eec7e fld dword ptr [esp + ecx + 0x10] */
    const double t3244 = (double)ldf(g + (uint32_t)(esp + ecx + 0x10u));
    /* 4eec82 fcompp  */
    fccv = cmpcc(t3244, t3240);
    /* 4eec84 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eec86 test ah, 0x41 */
    /* 4eec89 jp 0x4eeca6 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4eeca6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eec8b_0;
    L_4eec1a_0: COVX(0x4eec1a);
    /* 4eec1a mov dword ptr [0x19f3178], 0 */
    wr32(g + (uint32_t)(0x19f3178u), 0x0u);
    /* 4eec24 pop ecx */
    const uint32_t t3245 = rd32(g + esp);
    esp += 4;
    ecx = t3245;
    /* 4eec25 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eebf7_0: COVX(0x4eebf7);
    /* 4eebf7 fld dword ptr [ecx + 0x10] */
    const double t3246 = (double)ldf(g + (uint32_t)(ecx + 0x10u));
    /* 4eebfa fsub dword ptr [ecx + 0x40] */
    const double t3247 = R(t3246 - (double)ldf(g + (uint32_t)(ecx + 0x40u)));
    /* 4eebfd fabs  */
    const double t3248 = __builtin_fabs(t3247);
    /* 4eebff fstp dword ptr [esp] */
    stf(g + (uint32_t)(esp), (float)t3248);
    /* 4eec02 fcomp dword ptr [esp] */
    fccv = cmpcc(x[0], (double)ldf(g + (uint32_t)(esp)));
    /* 4eec05 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eec07 test ah, 0x41 */
    /* 4eec0a jne 0x4eec1a */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eec1a_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eec0c_0;
    L_4eeee8_0: COVX(0x4eeee8);
    /* 4eeee8 inc dl */
    const uint32_t t3249 = (uint32_t)(((edx >> 0) & 0xFFu) + 1u);
    edx = (edx & ~(0xFFu << 0)) | (((t3249) & 0xFFu) << 0);
    /* 4eeeea cmp dl, 3 */
    const uint32_t t3250 = ((edx >> 0) & 0xFFu);
    const uint32_t t3251 = 0x3u;
    /* 4eeeed jl 0x4eeeb0 */
    if ((int8_t)(uint8_t)t3250 < (int8_t)(uint8_t)t3251) {
    fl_z = (uint8_t)t3250 == (uint8_t)t3251; fl_s = ((int8_t)(uint8_t)(t3250 - t3251) < 0);
    goto L_4eeeb0_0;
    }
    fl_z = (uint8_t)t3250 == (uint8_t)t3251; fl_s = ((int8_t)(uint8_t)(t3250 - t3251) < 0);
    fl_a = t3250; fl_b = t3251;
    goto L_4eeeef_0;
    L_4eeecc_0: COVX(0x4eeecc);
    /* 4eeecc fld dword ptr [esi + 8] */
    const double t3252 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4eeecf fld dword ptr [esp + ecx + 0x18] */
    const double t3253 = (double)ldf(g + (uint32_t)(esp + ecx + 0x18u));
    /* 4eeed3 fcompp  */
    fccv = cmpcc(t3253, t3252);
    /* 4eeed5 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeed7 test ah, 0x41 */
    /* 4eeeda jne 0x4eeee8 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eeee8_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eeedc_0;
    L_4ef2f5_0: COVX(0x4ef2f5);
    /* 4ef2f5 add esp, 4 */
    const uint32_t t3254 = (uint32_t)(esp + 0x4u);
    esp = t3254;
    fl_z = t3254 == 0; fl_s = ((int32_t)t3254 < 0);
    goto L_4ef2f8_0;
    L_4ef2cc_0: COVX(0x4ef2cc);
    /* 4ef2cc add esp, 4 */
    const uint32_t t3255 = (uint32_t)(esp + 0x4u);
    esp = t3255;
    /* 4ef2cf pop edi */
    const uint32_t t3256 = rd32(g + esp);
    esp += 4;
    edi = t3256;
    /* 4ef2d0 pop esi */
    const uint32_t t3257 = rd32(g + esp);
    esp += 4;
    esi = t3257;
    /* 4ef2d1 pop ebp */
    const uint32_t t3258 = rd32(g + esp);
    esp += 4;
    ebp = t3258;
    /* 4ef2d2 pop ebx */
    const uint32_t t3259 = rd32(g + esp);
    esp += 4;
    ebx = t3259;
    /* 4ef2d3 add esp, 0x2c */
    const uint32_t t3260 = (uint32_t)(esp + 0x2cu);
    esp = t3260;
    /* 4ef2d6 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4ef2b0_0: COVX(0x4ef2b0);
    /* 4ef2b0 lea edi, [ebx + 0x18] */
    edi = (uint32_t)(ebx + 0x18u);
    /* 4ef2b3 push ebp */
    const uint32_t t3261 = ebp;
    esp -= 4; wr32(g + esp, t3261);
    /* 4ef2b4 call 0x4eee70 */
    esp -= 4; wr32(g + esp, 0x4ef2b9u);
    goto L_4eee70_0;
    L_4eed90_0: COVX(0x4eed90);
    /* 4eed90 fld dword ptr [esi] */
    const double t3262 = (double)ldf(g + (uint32_t)(esi));
    /* 4eed92 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eed95 lea ecx, [eax + eax*2] */
    ecx = (uint32_t)(eax + 2*eax);
    /* 4eed98 add ecx, ecx */
    const uint32_t t3263 = (uint32_t)(ecx + ecx);
    ecx = t3263;
    /* 4eed9a add ecx, ecx */
    const uint32_t t3264 = (uint32_t)(ecx + ecx);
    ecx = t3264;
    /* 4eed9c add ecx, ecx */
    const uint32_t t3265 = (uint32_t)(ecx + ecx);
    ecx = t3265;
    /* 4eed9e fld dword ptr [esp + ecx + 0x10] */
    const double t3266 = (double)ldf(g + (uint32_t)(esp + ecx + 0x10u));
    /* 4eeda2 fcompp  */
    fccv = cmpcc(t3266, t3262);
    /* 4eeda4 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eeda6 test ah, 0x41 */
    /* 4eeda9 jp 0x4eedc6 */
    if (!par8(((ax_sw >> 8) & 0x41u))) {
    goto L_4eedc6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eedab_0;
    L_4eeca6_0: COVX(0x4eeca6);
    /* 4eeca6 inc dl */
    const uint32_t t3267 = (uint32_t)(((edx >> 0) & 0xFFu) + 1u);
    edx = (edx & ~(0xFFu << 0)) | (((t3267) & 0xFFu) << 0);
    /* 4eeca8 cmp dl, 3 */
    const uint32_t t3268 = ((edx >> 0) & 0xFFu);
    const uint32_t t3269 = 0x3u;
    /* 4eecab jl 0x4eec70 */
    if ((int8_t)(uint8_t)t3268 < (int8_t)(uint8_t)t3269) {
    fl_z = (uint8_t)t3268 == (uint8_t)t3269; fl_s = ((int8_t)(uint8_t)(t3268 - t3269) < 0);
    goto L_4eec70_0;
    }
    fl_z = (uint8_t)t3268 == (uint8_t)t3269; fl_s = ((int8_t)(uint8_t)(t3268 - t3269) < 0);
    fl_a = t3268; fl_b = t3269;
    goto L_4eecad_0;
    L_4eec8b_0: COVX(0x4eec8b);
    /* 4eec8b fld dword ptr [esi] */
    const double t3270 = (double)ldf(g + (uint32_t)(esi));
    /* 4eec8d fld dword ptr [esp + ecx + 0x18] */
    const double t3271 = (double)ldf(g + (uint32_t)(esp + ecx + 0x18u));
    /* 4eec91 fcompp  */
    fccv = cmpcc(t3271, t3270);
    /* 4eec93 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eec95 test ah, 0x41 */
    /* 4eec98 jne 0x4eeca6 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eeca6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eec9a_0;
    L_4eec0c_0: COVX(0x4eec0c);
    /* 4eec0c mov dword ptr [0x19f3178], 1 */
    wr32(g + (uint32_t)(0x19f3178u), 0x1u);
    /* 4eec16 pop ecx */
    const uint32_t t3272 = rd32(g + esp);
    esp += 4;
    ecx = t3272;
    /* 4eec17 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeeef_0: COVX(0x4eeeef);
    /* 4eeeef xor eax, eax */
    eax = 0u;
    /* 4eeef1 pop ebp */
    const uint32_t t3273 = rd32(g + esp);
    esp += 4;
    ebp = t3273;
    /* 4eeef2 add esp, 0x54 */
    const uint32_t t3274 = (uint32_t)(esp + 0x54u);
    esp = t3274;
    /* 4eeef5 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeedc_0: COVX(0x4eeedc);
    /* 4eeedc mov al, byte ptr [esp + 7] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x7u)]) & 0xFFu) << 0);
    /* 4eeee0 test al, al */
    const uint32_t t3275 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
    /* 4eeee2 jge 0x4eeef6 */
    if (!((int8_t)t3275 < 0)) {
    fl_z = t3275 == 0; fl_s = ((int8_t)t3275 < 0);
    fl_r = t3275;
    goto L_4eeef6_0;
    }
    fl_z = t3275 == 0; fl_s = ((int8_t)t3275 < 0);
    fl_r = t3275;
    goto L_4eeee4_0;
    L_4ef2b9_0: COVX(0x4ef2b9);
    /* 4ef2b9 add esp, 4 */
    const uint32_t t3276 = (uint32_t)(esp + 0x4u);
    esp = t3276;
    /* 4ef2bc pop edi */
    const uint32_t t3277 = rd32(g + esp);
    esp += 4;
    edi = t3277;
    /* 4ef2bd pop esi */
    const uint32_t t3278 = rd32(g + esp);
    esp += 4;
    esi = t3278;
    /* 4ef2be pop ebp */
    const uint32_t t3279 = rd32(g + esp);
    esp += 4;
    ebp = t3279;
    /* 4ef2bf pop ebx */
    const uint32_t t3280 = rd32(g + esp);
    esp += 4;
    ebx = t3280;
    /* 4ef2c0 add esp, 0x2c */
    const uint32_t t3281 = (uint32_t)(esp + 0x2cu);
    esp = t3281;
    /* 4ef2c3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eedc6_0: COVX(0x4eedc6);
    /* 4eedc6 inc dl */
    const uint32_t t3282 = (uint32_t)(((edx >> 0) & 0xFFu) + 1u);
    edx = (edx & ~(0xFFu << 0)) | (((t3282) & 0xFFu) << 0);
    /* 4eedc8 cmp dl, 3 */
    const uint32_t t3283 = ((edx >> 0) & 0xFFu);
    const uint32_t t3284 = 0x3u;
    /* 4eedcb jl 0x4eed90 */
    if ((int8_t)(uint8_t)t3283 < (int8_t)(uint8_t)t3284) {
    fl_z = (uint8_t)t3283 == (uint8_t)t3284; fl_s = ((int8_t)(uint8_t)(t3283 - t3284) < 0);
    goto L_4eed90_0;
    }
    fl_z = (uint8_t)t3283 == (uint8_t)t3284; fl_s = ((int8_t)(uint8_t)(t3283 - t3284) < 0);
    fl_a = t3283; fl_b = t3284;
    goto L_4eedcd_0;
    L_4eedab_0: COVX(0x4eedab);
    /* 4eedab fld dword ptr [esi] */
    const double t3285 = (double)ldf(g + (uint32_t)(esi));
    /* 4eedad fld dword ptr [esp + ecx + 0x18] */
    const double t3286 = (double)ldf(g + (uint32_t)(esp + ecx + 0x18u));
    /* 4eedb1 fcompp  */
    fccv = cmpcc(t3286, t3285);
    /* 4eedb3 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eedb5 test ah, 0x41 */
    /* 4eedb8 jne 0x4eedc6 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    goto L_4eedc6_0;
    }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eedba_0;
    L_4eecad_0: COVX(0x4eecad);
    /* 4eecad xor eax, eax */
    eax = 0u;
    /* 4eecaf pop ebp */
    const uint32_t t3287 = rd32(g + esp);
    esp += 4;
    ebp = t3287;
    /* 4eecb0 add esp, 0x54 */
    const uint32_t t3288 = (uint32_t)(esp + 0x54u);
    esp = t3288;
    /* 4eecb3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eec9a_0: COVX(0x4eec9a);
    /* 4eec9a mov al, byte ptr [esp + 7] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x7u)]) & 0xFFu) << 0);
    /* 4eec9e test al, al */
    const uint32_t t3289 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
    /* 4eeca0 jge 0x4eecb4 */
    if (!((int8_t)t3289 < 0)) {
    fl_z = t3289 == 0; fl_s = ((int8_t)t3289 < 0);
    fl_r = t3289;
    goto L_4eecb4_0;
    }
    fl_z = t3289 == 0; fl_s = ((int8_t)t3289 < 0);
    fl_r = t3289;
    goto L_4eeca2_0;
    L_4eeef6_0: COVX(0x4eeef6);
    /* 4eeef6 test dl, dl */
    const uint32_t t3290 = (((edx >> 0) & 0xFFu) & ((edx >> 0) & 0xFFu));
    /* 4eeef8 jl 0x4eef86 */
    if (((int8_t)t3290 < 0)) {
    fl_z = t3290 == 0; fl_s = ((int8_t)t3290 < 0);
    goto L_4eef86_0;
    }
    fl_z = t3290 == 0; fl_s = ((int8_t)t3290 < 0);
    fl_r = t3290;
    goto L_4eeefe_0;
    L_4eeee4_0: COVX(0x4eeee4);
    /* 4eeee4 mov byte ptr [esp + 7], dl */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(((edx >> 0) & 0xFFu)));
    fl_z = fl_r == 0; fl_s = ((int8_t)fl_r < 0);
    goto L_4eeee8_0;
    L_4eedcd_0: COVX(0x4eedcd);
    /* 4eedcd xor eax, eax */
    eax = 0u;
    /* 4eedcf pop ebp */
    const uint32_t t3291 = rd32(g + esp);
    esp += 4;
    ebp = t3291;
    /* 4eedd0 add esp, 0x54 */
    const uint32_t t3292 = (uint32_t)(esp + 0x54u);
    esp = t3292;
    /* 4eedd3 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eedba_0: COVX(0x4eedba);
    /* 4eedba mov al, byte ptr [esp + 7] */
    eax = (eax & ~(0xFFu << 0)) | ((((uint32_t)g[(uint32_t)(esp + 0x7u)]) & 0xFFu) << 0);
    /* 4eedbe test al, al */
    const uint32_t t3293 = (((eax >> 0) & 0xFFu) & ((eax >> 0) & 0xFFu));
    /* 4eedc0 jge 0x4eedd4 */
    if (!((int8_t)t3293 < 0)) {
    fl_z = t3293 == 0; fl_s = ((int8_t)t3293 < 0);
    fl_r = t3293;
    goto L_4eedd4_0;
    }
    fl_z = t3293 == 0; fl_s = ((int8_t)t3293 < 0);
    fl_r = t3293;
    goto L_4eedc2_0;
    L_4eecb4_0: COVX(0x4eecb4);
    /* 4eecb4 test dl, dl */
    const uint32_t t3294 = (((edx >> 0) & 0xFFu) & ((edx >> 0) & 0xFFu));
    /* 4eecb6 jl 0x4eed42 */
    if (((int8_t)t3294 < 0)) {
    fl_z = t3294 == 0; fl_s = ((int8_t)t3294 < 0);
    goto L_4eed42_0;
    }
    fl_z = t3294 == 0; fl_s = ((int8_t)t3294 < 0);
    fl_r = t3294;
    goto L_4eecbc_0;
    L_4eeca2_0: COVX(0x4eeca2);
    /* 4eeca2 mov byte ptr [esp + 7], dl */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(((edx >> 0) & 0xFFu)));
    fl_z = fl_r == 0; fl_s = ((int8_t)fl_r < 0);
    goto L_4eeca6_0;
    L_4eef86_0: COVX(0x4eef86);
    /* 4eef86 xor eax, eax */
    eax = 0u;
    /* 4eef88 pop ebp */
    const uint32_t t3295 = rd32(g + esp);
    esp += 4;
    ebp = t3295;
    /* 4eef89 add esp, 0x54 */
    const uint32_t t3296 = (uint32_t)(esp + 0x54u);
    esp = t3296;
    /* 4eef8c ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeefe_0: COVX(0x4eeefe);
    /* 4eeefe movsx eax, al */
    eax = (uint32_t)(int32_t)(int8_t)((eax >> 0) & 0xFFu);
    /* 4eef01 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eef04 add eax, eax */
    const uint32_t t3297 = (uint32_t)(eax + eax);
    eax = t3297;
    /* 4eef06 add eax, eax */
    const uint32_t t3298 = (uint32_t)(eax + eax);
    eax = t3298;
    /* 4eef08 add eax, eax */
    const uint32_t t3299 = (uint32_t)(eax + eax);
    eax = t3299;
    /* 4eef0a fld dword ptr [esp + eax + 0x20] */
    const double t3300 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eef0e fmul dword ptr [esi + 8] */
    const double t3301 = R(t3300 * (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 4eef11 fadd dword ptr [esp + eax + 0x24] */
    const double t3302 = R(t3301 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eef15 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eef18 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eef1b add eax, eax */
    const uint32_t t3303 = (uint32_t)(eax + eax);
    eax = t3303;
    /* 4eef1d fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t3302);
    /* 4eef21 add eax, eax */
    const uint32_t t3304 = (uint32_t)(eax + eax);
    eax = t3304;
    /* 4eef23 add eax, eax */
    const uint32_t t3305 = (uint32_t)(eax + eax);
    eax = t3305;
    /* 4eef25 fld dword ptr [esp + eax + 0x20] */
    const double t3306 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eef29 fmul dword ptr [esi + 8] */
    const double t3307 = R(t3306 * (double)ldf(g + (uint32_t)(esi + 0x8u)));
    /* 4eef2c fadd dword ptr [esp + eax + 0x24] */
    const double t3308 = R(t3307 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eef30 fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t3308);
    /* 4eef34 fld dword ptr [esp + 8] */
    const double t3309 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eef38 fld dword ptr [esp + 0xc] */
    const double t3310 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4eef3c fcom st(1) */
    fccv = cmpcc(t3310, t3309);
    /* 4eef3e fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eef40 fld dword ptr [esi + 4] */
    const double t3311 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eef43 fcomp st(2) */
    fccv = cmpcc(t3311, t3309);
    /* 4eef45 test ah, 0x41 */
    /* 4eef48 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eef4a fstp st(1) */
    /* 4eef4c jne 0x4eef69 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3310; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eef69_0;
    }
    { const double n0_ = t3310; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eef4e_0;
    L_4eedd4_0: COVX(0x4eedd4);
    /* 4eedd4 test dl, dl */
    const uint32_t t3312 = (((edx >> 0) & 0xFFu) & ((edx >> 0) & 0xFFu));
    /* 4eedd6 jl 0x4eee62 */
    if (((int8_t)t3312 < 0)) {
    fl_z = t3312 == 0; fl_s = ((int8_t)t3312 < 0);
    goto L_4eee62_0;
    }
    fl_z = t3312 == 0; fl_s = ((int8_t)t3312 < 0);
    fl_r = t3312;
    goto L_4eeddc_0;
    L_4eedc2_0: COVX(0x4eedc2);
    /* 4eedc2 mov byte ptr [esp + 7], dl */
    wr8(g + (uint32_t)(esp + 0x7u), (u8)(((edx >> 0) & 0xFFu)));
    fl_z = fl_r == 0; fl_s = ((int8_t)fl_r < 0);
    goto L_4eedc6_0;
    L_4eed42_0: COVX(0x4eed42);
    /* 4eed42 xor eax, eax */
    eax = 0u;
    /* 4eed44 pop ebp */
    const uint32_t t3313 = rd32(g + esp);
    esp += 4;
    ebp = t3313;
    /* 4eed45 add esp, 0x54 */
    const uint32_t t3314 = (uint32_t)(esp + 0x54u);
    esp = t3314;
    /* 4eed48 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eecbc_0: COVX(0x4eecbc);
    /* 4eecbc movsx eax, al */
    eax = (uint32_t)(int32_t)(int8_t)((eax >> 0) & 0xFFu);
    /* 4eecbf lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eecc2 add eax, eax */
    const uint32_t t3315 = (uint32_t)(eax + eax);
    eax = t3315;
    /* 4eecc4 add eax, eax */
    const uint32_t t3316 = (uint32_t)(eax + eax);
    eax = t3316;
    /* 4eecc6 add eax, eax */
    const uint32_t t3317 = (uint32_t)(eax + eax);
    eax = t3317;
    /* 4eecc8 fld dword ptr [esp + eax + 0x20] */
    const double t3318 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eeccc fmul dword ptr [esi] */
    const double t3319 = R(t3318 * (double)ldf(g + (uint32_t)(esi)));
    /* 4eecce fadd dword ptr [esp + eax + 0x24] */
    const double t3320 = R(t3319 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eecd2 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eecd5 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eecd8 add eax, eax */
    const uint32_t t3321 = (uint32_t)(eax + eax);
    eax = t3321;
    /* 4eecda fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t3320);
    /* 4eecde add eax, eax */
    const uint32_t t3322 = (uint32_t)(eax + eax);
    eax = t3322;
    /* 4eece0 add eax, eax */
    const uint32_t t3323 = (uint32_t)(eax + eax);
    eax = t3323;
    /* 4eece2 fld dword ptr [esp + eax + 0x20] */
    const double t3324 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eece6 fmul dword ptr [esi] */
    const double t3325 = R(t3324 * (double)ldf(g + (uint32_t)(esi)));
    /* 4eece8 fadd dword ptr [esp + eax + 0x24] */
    const double t3326 = R(t3325 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eecec fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t3326);
    /* 4eecf0 fld dword ptr [esp + 8] */
    const double t3327 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eecf4 fld dword ptr [esp + 0xc] */
    const double t3328 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4eecf8 fcom st(1) */
    fccv = cmpcc(t3328, t3327);
    /* 4eecfa fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eecfc fld dword ptr [esi + 8] */
    const double t3329 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4eecff fcomp st(2) */
    fccv = cmpcc(t3329, t3327);
    /* 4eed01 test ah, 0x41 */
    /* 4eed04 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eed06 fstp st(1) */
    /* 4eed08 jne 0x4eed25 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3328; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eed25_0;
    }
    { const double n0_ = t3328; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eed0a_0;
    L_4eef69_0: COVX(0x4eef69);
    /* 4eef69 test ah, 5 */
    /* 4eef6c jp 0x4eef84 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eef84_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eef6e_0;
    L_4eef4e_0: COVX(0x4eef4e);
    /* 4eef4e test ah, 1 */
    /* 4eef51 jne 0x4eef84 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eef84_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eef53_0;
    L_4eee62_0: COVX(0x4eee62);
    /* 4eee62 xor eax, eax */
    eax = 0u;
    /* 4eee64 pop ebp */
    const uint32_t t3330 = rd32(g + esp);
    esp += 4;
    ebp = t3330;
    /* 4eee65 add esp, 0x54 */
    const uint32_t t3331 = (uint32_t)(esp + 0x54u);
    esp = t3331;
    /* 4eee68 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eeddc_0: COVX(0x4eeddc);
    /* 4eeddc movsx eax, al */
    eax = (uint32_t)(int32_t)(int8_t)((eax >> 0) & 0xFFu);
    /* 4eeddf lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eede2 add eax, eax */
    const uint32_t t3332 = (uint32_t)(eax + eax);
    eax = t3332;
    /* 4eede4 add eax, eax */
    const uint32_t t3333 = (uint32_t)(eax + eax);
    eax = t3333;
    /* 4eede6 add eax, eax */
    const uint32_t t3334 = (uint32_t)(eax + eax);
    eax = t3334;
    /* 4eede8 fld dword ptr [esp + eax + 0x20] */
    const double t3335 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eedec fmul dword ptr [esi] */
    const double t3336 = R(t3335 * (double)ldf(g + (uint32_t)(esi)));
    /* 4eedee fadd dword ptr [esp + eax + 0x24] */
    const double t3337 = R(t3336 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eedf2 movsx eax, dl */
    eax = (uint32_t)(int32_t)(int8_t)((edx >> 0) & 0xFFu);
    /* 4eedf5 lea eax, [eax + eax*2] */
    eax = (uint32_t)(eax + 2*eax);
    /* 4eedf8 add eax, eax */
    const uint32_t t3338 = (uint32_t)(eax + eax);
    eax = t3338;
    /* 4eedfa fstp dword ptr [esp + 8] */
    stf(g + (uint32_t)(esp + 0x8u), (float)t3337);
    /* 4eedfe add eax, eax */
    const uint32_t t3339 = (uint32_t)(eax + eax);
    eax = t3339;
    /* 4eee00 add eax, eax */
    const uint32_t t3340 = (uint32_t)(eax + eax);
    eax = t3340;
    /* 4eee02 fld dword ptr [esp + eax + 0x20] */
    const double t3341 = (double)ldf(g + (uint32_t)(esp + eax + 0x20u));
    /* 4eee06 fmul dword ptr [esi] */
    const double t3342 = R(t3341 * (double)ldf(g + (uint32_t)(esi)));
    /* 4eee08 fadd dword ptr [esp + eax + 0x24] */
    const double t3343 = R(t3342 + (double)ldf(g + (uint32_t)(esp + eax + 0x24u)));
    /* 4eee0c fstp dword ptr [esp + 0xc] */
    stf(g + (uint32_t)(esp + 0xcu), (float)t3343);
    /* 4eee10 fld dword ptr [esp + 8] */
    const double t3344 = (double)ldf(g + (uint32_t)(esp + 0x8u));
    /* 4eee14 fld dword ptr [esp + 0xc] */
    const double t3345 = (double)ldf(g + (uint32_t)(esp + 0xcu));
    /* 4eee18 fcom st(1) */
    fccv = cmpcc(t3345, t3344);
    /* 4eee1a fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eee1c fld dword ptr [esi + 4] */
    const double t3346 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eee1f fcomp st(2) */
    fccv = cmpcc(t3346, t3344);
    /* 4eee21 test ah, 0x41 */
    /* 4eee24 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 2u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eee26 fstp st(1) */
    /* 4eee28 jne 0x4eee45 */
    if (((ax_sw >> 8) & 0x41u) != 0) {
    { const double n0_ = t3345; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eee45_0;
    }
    { const double n0_ = t3345; x[0] = n0_; }
    fl_r = ((ax_sw >> 8) & 0x41u);
    goto L_4eee2a_0;
    L_4eed25_0: COVX(0x4eed25);
    /* 4eed25 test ah, 5 */
    /* 4eed28 jp 0x4eed40 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eed40_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eed2a_0;
    L_4eed0a_0: COVX(0x4eed0a);
    /* 4eed0a test ah, 1 */
    /* 4eed0d jne 0x4eed40 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eed40_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eed0f_0;
    L_4eef84_0: COVX(0x4eef84);
    /* 4eef84 fstp st(0) */
    goto L_4eef86_0;
    L_4eef6e_0: COVX(0x4eef6e);
    /* 4eef6e fld dword ptr [esi + 4] */
    const double t3347 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eef71 fcompp  */
    fccv = cmpcc(t3347, x[0]);
    /* 4eef73 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eef75 test ah, 1 */
    /* 4eef78 jne 0x4eef86 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4eef86_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eef7a_0;
    L_4eef53_0: COVX(0x4eef53);
    /* 4eef53 fld dword ptr [esi + 4] */
    const double t3348 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eef56 fcompp  */
    fccv = cmpcc(t3348, x[0]);
    /* 4eef58 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eef5a test ah, 5 */
    /* 4eef5d jp 0x4eef86 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eef86_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eef5f_0;
    L_4eee45_0: COVX(0x4eee45);
    /* 4eee45 test ah, 5 */
    /* 4eee48 jp 0x4eee60 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eee60_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eee4a_0;
    L_4eee2a_0: COVX(0x4eee2a);
    /* 4eee2a test ah, 1 */
    /* 4eee2d jne 0x4eee60 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eee60_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eee2f_0;
    L_4eed40_0: COVX(0x4eed40);
    /* 4eed40 fstp st(0) */
    goto L_4eed42_0;
    L_4eed2a_0: COVX(0x4eed2a);
    /* 4eed2a fld dword ptr [esi + 8] */
    const double t3349 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4eed2d fcompp  */
    fccv = cmpcc(t3349, x[0]);
    /* 4eed2f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eed31 test ah, 1 */
    /* 4eed34 jne 0x4eed42 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4eed42_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eed36_0;
    L_4eed0f_0: COVX(0x4eed0f);
    /* 4eed0f fld dword ptr [esi + 8] */
    const double t3350 = (double)ldf(g + (uint32_t)(esi + 0x8u));
    /* 4eed12 fcompp  */
    fccv = cmpcc(t3350, x[0]);
    /* 4eed14 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eed16 test ah, 5 */
    /* 4eed19 jp 0x4eed42 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eed42_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eed1b_0;
    L_4eef7a_0: COVX(0x4eef7a);
    /* 4eef7a mov eax, 1 */
    eax = 0x1u;
    /* 4eef7f pop ebp */
    const uint32_t t3351 = rd32(g + esp);
    esp += 4;
    ebp = t3351;
    /* 4eef80 add esp, 0x54 */
    const uint32_t t3352 = (uint32_t)(esp + 0x54u);
    esp = t3352;
    /* 4eef83 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eef5f_0: COVX(0x4eef5f);
    /* 4eef5f mov eax, 1 */
    eax = 0x1u;
    /* 4eef64 pop ebp */
    const uint32_t t3353 = rd32(g + esp);
    esp += 4;
    ebp = t3353;
    /* 4eef65 add esp, 0x54 */
    const uint32_t t3354 = (uint32_t)(esp + 0x54u);
    esp = t3354;
    /* 4eef68 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eee60_0: COVX(0x4eee60);
    /* 4eee60 fstp st(0) */
    goto L_4eee62_0;
    L_4eee4a_0: COVX(0x4eee4a);
    /* 4eee4a fld dword ptr [esi + 4] */
    const double t3355 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eee4d fcompp  */
    fccv = cmpcc(t3355, x[0]);
    /* 4eee4f fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eee51 test ah, 1 */
    /* 4eee54 jne 0x4eee62 */
    if (((ax_sw >> 8) & 0x1u) != 0) {
    goto L_4eee62_0;
    }
    fl_r = ((ax_sw >> 8) & 0x1u);
    goto L_4eee56_0;
    L_4eee2f_0: COVX(0x4eee2f);
    /* 4eee2f fld dword ptr [esi + 4] */
    const double t3356 = (double)ldf(g + (uint32_t)(esi + 0x4u));
    /* 4eee32 fcompp  */
    fccv = cmpcc(t3356, x[0]);
    /* 4eee34 fnstsw ax */
    ax_sw = X86C_FNSTSW(fccv, 0u);
    eax = (eax & 0xFFFF0000u) | ax_sw;
    /* 4eee36 test ah, 5 */
    /* 4eee39 jp 0x4eee62 */
    if (!par8(((ax_sw >> 8) & 0x5u))) {
    goto L_4eee62_0;
    }
    fl_r = ((ax_sw >> 8) & 0x5u);
    goto L_4eee3b_0;
    L_4eed36_0: COVX(0x4eed36);
    /* 4eed36 mov eax, 1 */
    eax = 0x1u;
    /* 4eed3b pop ebp */
    const uint32_t t3357 = rd32(g + esp);
    esp += 4;
    ebp = t3357;
    /* 4eed3c add esp, 0x54 */
    const uint32_t t3358 = (uint32_t)(esp + 0x54u);
    esp = t3358;
    /* 4eed3f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eed1b_0: COVX(0x4eed1b);
    /* 4eed1b mov eax, 1 */
    eax = 0x1u;
    /* 4eed20 pop ebp */
    const uint32_t t3359 = rd32(g + esp);
    esp += 4;
    ebp = t3359;
    /* 4eed21 add esp, 0x54 */
    const uint32_t t3360 = (uint32_t)(esp + 0x54u);
    esp = t3360;
    /* 4eed24 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eee56_0: COVX(0x4eee56);
    /* 4eee56 mov eax, 1 */
    eax = 0x1u;
    /* 4eee5b pop ebp */
    const uint32_t t3361 = rd32(g + esp);
    esp += 4;
    ebp = t3361;
    /* 4eee5c add esp, 0x54 */
    const uint32_t t3362 = (uint32_t)(esp + 0x54u);
    esp = t3362;
    /* 4eee5f ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    L_4eee3b_0: COVX(0x4eee3b);
    /* 4eee3b mov eax, 1 */
    eax = 0x1u;
    /* 4eee40 pop ebp */
    const uint32_t t3363 = rd32(g + esp);
    esp += 4;
    ebp = t3363;
    /* 4eee41 add esp, 0x54 */
    const uint32_t t3364 = (uint32_t)(esp + 0x54u);
    esp = t3364;
    /* 4eee44 ret  */
    ra_ = rd32(g + esp); esp += 4;
    goto ret_dispatch;
    ret_dispatch:
    switch (ra_) {
    case 0x41f52bu: goto L_41f52b_0;
    case 0x41f5d6u: goto L_41f5d6_0;
    case 0x41fe87u: goto L_41fe87_0;
    case 0x41fe92u: goto L_41fe92_0;
    case 0x420306u: goto L_420306_0;
    case 0x4240eeu: goto L_4240ee_0;
    case 0x425334u: goto L_425334_0;
    case 0x426deau: goto L_426dea_0;
    case 0x426df5u: goto L_426df5_0;
    case 0x427058u: goto L_427058_0;
    case 0x427063u: goto L_427063_0;
    case 0x42707cu: goto L_42707c_0;
    case 0x42730cu: goto L_42730c_0;
    case 0x42738du: goto L_42738d_0;
    case 0x42739cu: goto L_42739c_0;
    case 0x42750eu: goto L_42750e_0;
    case 0x427519u: goto L_427519_0;
    case 0x4275deu: goto L_4275de_0;
    case 0x4275e9u: goto L_4275e9_0;
    case 0x4276aeu: goto L_4276ae_0;
    case 0x4276b9u: goto L_4276b9_0;
    case 0x427ad4u: goto L_427ad4_0;
    case 0x427b27u: goto L_427b27_0;
    case 0x427cc8u: goto L_427cc8_0;
    case 0x42a944u: goto L_42a944_0;
    case 0x42a9f0u: goto L_42a9f0_0;
    case 0x42b291u: goto L_42b291_0;
    case 0x42b29bu: goto L_42b29b_0;
    case 0x42b310u: goto L_42b310_0;
    case 0x42b32cu: goto L_42b32c_0;
    case 0x458dcdu: goto L_458dcd_0;
    case 0x458dd9u: goto L_458dd9_0;
    case 0x458e3cu: goto L_458e3c_0;
    case 0x458e63u: goto L_458e63_0;
    case 0x458e8eu: goto L_458e8e_0;
    case 0x47ce58u: goto L_47ce58_0;
    case 0x47ce68u: goto L_47ce68_0;
    case 0x47ce78u: goto L_47ce78_0;
    case 0x47ce87u: goto L_47ce87_0;
    case 0x47ce97u: goto L_47ce97_0;
    case 0x47cea7u: goto L_47cea7_0;
    case 0x47cebdu: goto L_47cebd_0;
    case 0x4870b2u: goto L_4870b2_0;
    case 0x487116u: goto L_487116_0;
    case 0x487152u: goto L_487152_0;
    case 0x4871aau: goto L_4871aa_0;
    case 0x4871ceu: goto L_4871ce_0;
    case 0x487238u: goto L_487238_0;
    case 0x48bb12u: goto L_48bb12_0;
    case 0x48bb46u: goto L_48bb46_0;
    case 0x4eb55bu: goto L_4eb55b_0;
    case 0x4eb635u: goto L_4eb635_0;
    case 0x4eb8fau: goto L_4eb8fa_0;
    case 0x4eb915u: goto L_4eb915_0;
    case 0x4eb91au: goto L_4eb91a_0;
    case 0x4eb924u: goto L_4eb924_0;
    case 0x4eb929u: goto L_4eb929_0;
    case 0x4eb92eu: goto L_4eb92e_0;
    case 0x4eb933u: goto L_4eb933_0;
    case 0x4eb976u: goto L_4eb976_0;
    case 0x4eb97bu: goto L_4eb97b_0;
    case 0x4eb992u: goto L_4eb992_0;
    case 0x4eb997u: goto L_4eb997_0;
    case 0x4eb9a2u: goto L_4eb9a2_0;
    case 0x4eb9a7u: goto L_4eb9a7_0;
    case 0x4eb9acu: goto L_4eb9ac_0;
    case 0x4eb9b1u: goto L_4eb9b1_0;
    case 0x4eba2du: goto L_4eba2d_0;
    case 0x4ebbfeu: goto L_4ebbfe_0;
    case 0x4ebd5du: goto L_4ebd5d_0;
    case 0x4ec59fu: goto L_4ec59f_0;
    case 0x4ec5b9u: goto L_4ec5b9_0;
    case 0x4ec5d1u: goto L_4ec5d1_0;
    case 0x4ec678u: goto L_4ec678_0;
    case 0x4ec682u: goto L_4ec682_0;
    case 0x4ec69cu: goto L_4ec69c_0;
    case 0x4ec6e7u: goto L_4ec6e7_0;
    case 0x4ec6f1u: goto L_4ec6f1_0;
    case 0x4eca24u: goto L_4eca24_0;
    case 0x4ecad5u: goto L_4ecad5_0;
    case 0x4eccc1u: goto L_4eccc1_0;
    case 0x4ee174u: goto L_4ee174_0;
    case 0x4ee180u: goto L_4ee180_0;
    case 0x4ee1e3u: goto L_4ee1e3_0;
    case 0x4ee20au: goto L_4ee20a_0;
    case 0x4ee235u: goto L_4ee235_0;
    case 0x4ee258u: goto L_4ee258_0;
    case 0x4ee293u: goto L_4ee293_0;
    case 0x4ee29fu: goto L_4ee29f_0;
    case 0x4ee302u: goto L_4ee302_0;
    case 0x4ee329u: goto L_4ee329_0;
    case 0x4ee354u: goto L_4ee354_0;
    case 0x4ee37fu: goto L_4ee37f_0;
    case 0x4ee386u: goto L_4ee386_0;
    case 0x4ee392u: goto L_4ee392_0;
    case 0x4ee3adu: goto L_4ee3ad_0;
    case 0x4ee3b2u: goto L_4ee3b2_0;
    case 0x4ee3f4u: goto L_4ee3f4_0;
    case 0x4ee406u: goto L_4ee406_0;
    case 0x4ee468u: goto L_4ee468_0;
    case 0x4ee47au: goto L_4ee47a_0;
    case 0x4ee4fdu: goto L_4ee4fd_0;
    case 0x4ee50du: goto L_4ee50d_0;
    case 0x4ee51cu: goto L_4ee51c_0;
    case 0x4ee9a2u: goto L_4ee9a2_0;
    case 0x4eec4au: goto L_4eec4a_0;
    case 0x4eec57u: goto L_4eec57_0;
    case 0x4eec64u: goto L_4eec64_0;
    case 0x4eec6du: goto L_4eec6d_0;
    case 0x4eed6au: goto L_4eed6a_0;
    case 0x4eed77u: goto L_4eed77_0;
    case 0x4eed84u: goto L_4eed84_0;
    case 0x4eed8du: goto L_4eed8d_0;
    case 0x4eee8au: goto L_4eee8a_0;
    case 0x4eee97u: goto L_4eee97_0;
    case 0x4eeea4u: goto L_4eeea4_0;
    case 0x4eeeadu: goto L_4eeead_0;
    case 0x4ef0f3u: goto L_4ef0f3_0;
    case 0x4ef13fu: goto L_4ef13f_0;
    case 0x4ef18du: goto L_4ef18d_0;
    case 0x4ef23fu: goto L_4ef23f_0;
    case 0x4ef2b9u: goto L_4ef2b9_0;
    case 0x4ef2ccu: goto L_4ef2cc_0;
    case 0x4ef2e3u: goto L_4ef2e3_0;
    case 0x4ef2f5u: goto L_4ef2f5_0;
    case 0x4ef70eu: goto L_4ef70e_0;
    case 0x4ef9aau: goto L_4ef9aa_0;
    case 0x4ef9f8u: goto L_4ef9f8_0;
    case 0x4efa0cu: goto L_4efa0c_0;
    case 0x4efa60u: goto L_4efa60_0;
    case 0x4efab9u: goto L_4efab9_0;
    case 0x4efadbu: goto L_4efadb_0;
    case 0x4efb3du: goto L_4efb3d_0;
    case 0x4efb91u: goto L_4efb91_0;
    case 0x4efbe3u: goto L_4efbe3_0;
    case 0x4efc8eu: goto L_4efc8e_0;
    case 0x4efcf8u: goto L_4efcf8_0;
    case 0x4efd94u: goto L_4efd94_0;
    case 0x4efdf9u: goto L_4efdf9_0;
    case 0x4efe6au: goto L_4efe6a_0;
    case 0x4efec9u: goto L_4efec9_0;
    case 0x4efee5u: goto L_4efee5_0;
    case 0x4f03d4u: goto L_4f03d4_0;
    case 0x4f03e7u: goto L_4f03e7_0;
    case 0x4f03f9u: goto L_4f03f9_0;
    case 0x4f040cu: goto L_4f040c_0;
    case 0x4f0417u: goto L_4f0417_0;
    case 0x4f042au: goto L_4f042a_0;
    case 0x4f06ebu: goto L_4f06eb_0;
    case 0x4f0718u: goto L_4f0718_0;
    case 0x4f0725u: goto L_4f0725_0;
    case 0x4f0968u: goto L_4f0968_0;
    case 0x4f0978u: goto L_4f0978_0;
    case 0x4f0986u: goto L_4f0986_0;
    case 0x77e127u: goto L_77e127_0;
    case 0x77e135u: goto L_77e135_0;
    case 0x77e144u: goto L_77e144_0;
    case 0x77e1a5u: goto L_77e1a5_0;
    case 0x78186cu: goto L_78186c_0;
    case 0x781891u: goto L_781891_0;
    default: X86I_BADRET(ra_);
    }
