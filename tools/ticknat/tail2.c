
/* ==== Aquatic Mine / City Escape exec natives (ov26-tick1 2026-11-27, m111 Vita per-task profiles; hand-written; tools/ticknat/tail2.c) ====
 * run.cfg am_nat= (host SA2V_AM_NAT): bit 1 0x4D6AD0, 2 0x4D8790, 4 0x6D0AD0, 8 0x4DA7A0, 32 0x4DA1E0 (hand C), 64 0x4D7670 (x86c), 16 = verify; ce_nat= (SA2V_CE_NAT): bit 1 0x754DF0, 16 verify.
 * m111 (inflated us/frame, calls/frame): AM 0x4DA7A0 824 (9.6), 0x4D6AD0 305 (88.7), 0x6D0AD0 297 (89.0), 0x4D8790 228 (43.4); CE 0x754DF0 65 (34.6).
 *   0x4D6AD0  ClipObject, then AddToCollisionList unless clipped or Data1->+2C is 0                         hand C (all paths)
 *   0x4D8790  (Data1->+1 == 0: ClipObject); Data2->+4: player-in-range 0x46C730 (EAX = Data2+38h, float r+K)
 *             sets / clears Data1->+4 bit 100h; [task+4C]: clear the bit, MainSub = DeleteObject; else the list    hand C (all paths)
 *   0x6D0AD0  the emerald piece (also --wrap'd by sa2v_emeraldgem.c): steady state only (Data1->+0 not 4/5, +1 >= 2,
 *             +1 == 2 with an untouched record): (mode 0: ClipObject), +1 == 2: the list and [task+4C] += [0xB43264];
 *             anything else = the translated body from the start (conditions read before any store)               hand C
 *   0x4DA7A0  x86c body (+ 0x4DA4A0 / 0x4D5930 x86c, called natively; _ftol inline); 0x4DA730 (sound + effect) real    generated
 *   0x754DF0  x86c body (call-free particle step)                                                                   generated
 * The lists use coll_register (0x47E750 + 0x47E6C0 as memory effects, the registers are dead in these callers). */
int sa2v_am_nat, sa2v_ce_nat, sa2v_dl_nat;   /* dl_nat= (host SA2V_DL_NAT): bit 1 0x6E7170 (DL exec row, m102 239 us/f, 49 calls/f; x86c; 0x6BA760 / 0x470C80 = side effects), 16 verify */
gfn tsx_4d6ad0, tsx_4d8790, tsx_6d0ad0, tsx_4da1e0;
enum { TA_6AD0, TA_8790, TA_D0AD0, TA_A7A0, TA_4DF0, TA_E7170, TA_A1E0, TA_7670, TA_D0AD0_FB, TA_N };
uint32_t sa2v_ticknat_a[TA_N];             /* native calls (6d0ad0: + translated fallbacks) */
uint32_t sa2v_ticknat_av[TA_N][4];         /* verify: calls, mismatch, skipped (impure / busy / buffer), -- */
static const char *const ta_name[TA_N] = { "4d6ad0", "4d8790", "6d0ad0", "4da7a0", "754df0", "6e7170", "4da1e0", "4d7670", "-" };
static inline __attribute__((always_inline)) float clip_range_(const u8 *g, uint32_t task) {
    const uint32_t ocp = rd32(GA(task + 0x30));
    return ldf(GA(ocp ? ocp + 0xC : 0x905BA0u));
}
static inline __attribute__((always_inline)) int clip_(u8 *s, u8 *g, uint32_t E, uint32_t task) {
    ne_ctx c; memset(&c, 0, sizeof c); c.s = s; c.g = g; c.sp = E - 0x40u;
    return ne_clip_object(&c, task, clip_range_(g, task));
}
/* a usercall guest call with EAX and one stack dword (caller-popped), callee-saved registers and ESP put back; returns EAX */
static uint32_t tn_call_eax1(u8 *s, u8 *g, uint32_t sp, uint32_t va, uint32_t eax, uint32_t arg) {
    const uint32_t sv[5] = { rd32(s + N_EBX), rd32(s + N_EBP), rd32(s + N_ESI), rd32(s + N_EDI), rd32(s + N_ESP) };
    wr32(GA(sp - 4), arg); wr32(GA(sp - 8), 0x00FFFFF0u);
    wr32(s + N_ESP, sp - 8); wr32(s + N_EAX, eax);
    __remill_function_call(s, va, g);
    const uint32_t r = rd32(s + N_EAX);
    wr32(s + N_EBX, sv[0]); wr32(s + N_EBP, sv[1]); wr32(s + N_ESI, sv[2]); wr32(s + N_EDI, sv[3]); wr32(s + N_ESP, sv[4]);
    return r;
}
static void am_6ad0(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    const int clipped = clip_(s, g, E, task); MARK(0x4D6AD0u);
    if (!clipped && rd32(GA(d1 + 0x2C)) && !TN_MUT(10)) coll_register(g, task);
    wr32(s + N_ESP, E + 4);
}
static void am_8790(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    if (*GA(d1 + 1) == 0) { const int clipped = clip_(s, g, E, task); MARK(0x4D8790u); if (clipped) { wr32(s + N_ESP, E + 4); return; } }
    const uint32_t d2 = rd32(GA(task + 0x38)), c = rd32(GA(d2 + 4));
    if (c) {
        const double sum = (double)ldf(GA(c + 0x24)) + ldd(GA(0x904E70u));
        u8 tmp[4]; stf(tmp, (float)(pc24(s) ? r24(sum) : sum));     /* fstp [esp+10h]; fld; fstp [esp] */
        const uint32_t r = tn_call_eax1(s, g, E - 0x40u, 0x46C730u, d2 + 0x38, rd32(tmp)); MARK(0x4D8790u);
        const uint16_t f = rd16_(GA(d1 + 4));
        wr16_(GA(d1 + 4), r ? (uint16_t)(f | 0x100u) : (uint16_t)(f & (TN_MUT(6) ? 0xFFFFu : 0xFEFFu)));
    }
    if (rd32(GA(task + 0x4C))) {
        wr16_(GA(d1 + 4), (uint16_t)(rd16_(GA(d1 + 4)) & 0xFEFFu));
        wr32(GA(task + 0x10), 0x46F720u);
        wr32(s + N_ESP, E + 4); return;
    }
    if (rd32(GA(d1 + 0x2C))) coll_register(g, task);
    wr32(s + N_ESP, E + 4);
}
/* 0x4DA1E0: ClipObject; Data2->+4: player-in-range 0x46C730 sets bit 100h (and returns after Data1->+6 += 1) or clears it; Data1->+6 += 1 */
static void am_a1e0(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    const int clipped = clip_(s, g, E, task); MARK(0x4DA1E0u);
    if (clipped) { wr32(s + N_ESP, E + 4); return; }
    const uint32_t d2 = rd32(GA(task + 0x38)), c = rd32(GA(d2 + 4));
    if (c) {
        const double sum = (double)ldf(GA(c + 0x24)) + ldd(GA(0x904E70u));
        u8 tmp[4]; stf(tmp, (float)(pc24(s) ? r24(sum) : sum));
        const uint32_t r = tn_call_eax1(s, g, E - 0x40u, 0x46C730u, d2 + 0x38, rd32(tmp)); MARK(0x4DA1E0u);
        if (r) { wr16_(GA(d1 + 4), (uint16_t)(rd16_(GA(d1 + 4)) | 0x100u)); wr16_(GA(d1 + 6), (uint16_t)(rd16_(GA(d1 + 6)) + 1u)); wr32(s + N_ESP, E + 4); return; }
        wr16_(GA(d1 + 4), (uint16_t)(rd16_(GA(d1 + 4)) & 0xFEFFu));
    }
    wr16_(GA(d1 + 6), (uint16_t)(rd16_(GA(d1 + 6)) + (TN_MUT(12) ? 2u : 1u)));
    wr32(s + N_ESP, E + 4);
}
static void am_7670(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t d2_ = rd32(GA(rd32(GA(rd32(s + N_ESP) + 4)) + 0x38)); (void)d2_;
    if (pc24(s)) body_4d7670(s, g, 0x4D7670u, 1); else body_4d7670(s, g, 0x4D7670u, 0);
    if (TN_MUT(13)) *GA(d2_ + 0x14) ^= 1u;   /* host mutant: last bit of Data2->+14 (PC53 is equivalent on this data) */
}
static int am_d0ad0_ok(const u8 *g, uint32_t task) {   /* the steady-state conditions, all reads */
    const uint32_t d1 = rd32(GA(task + 0x34));
    const uint8_t mode = *GA(d1); const int8_t s1 = (int8_t)*GA(d1 + 1);
    if (mode == 4 || mode == 5 || s1 < 2) return 0;
    if (s1 == 2) { const uint32_t rec = rd32(GA(d1 + 0x2C)); if (!rec || (*GA(rec + 4) & 1u)) return 0; }
    return 1;
}
static void am_d0ad0(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    if (*GA(d1) == 0) { const int clipped = clip_(s, g, E, task); MARK(0x6D0AD0u); if (clipped) { wr32(s + N_ESP, E + 4); return; } }
    if (*GA(d1 + 1) == 2) { coll_register(g, task); wr32(GA(task + 0x4C), rd32(GA(task + 0x4C)) + rd32(GA(0xB43264u)) + (TN_MUT(7) ? 1u : 0u)); }
    wr32(s + N_ESP, E + 4);
}
static void am_a7a0(u8 *s, u8 *g, void *ctx) { (void)ctx; if (pc24(s) && !TN_MUT(9)) body_4da7a0(s, g, 0x4DA7A0u, 1); else body_4da7a0(s, g, 0x4DA7A0u, 0); }
static void dl_e7170(u8 *s, u8 *g, void *ctx) {
    (void)ctx;
    const uint32_t d1_ = rd32(GA(rd32(GA(rd32(s + N_ESP) + 4)) + 0x34)); (void)d1_;
    if (pc24(s)) body_6e7170(s, g, 0x6E7170u, 1); else body_6e7170(s, g, 0x6E7170u, 0);
    if (TN_MUT(11)) *GA(d1_ + 0x28) ^= 1u;   /* host mutant: last bit of Data1->+28 (PC53 is equivalent on this data) */
}
static void ce_4df0(u8 *s, u8 *g, void *ctx) {
    (void)ctx;
#if !defined(__arm__)
    const uint32_t p_ = rd32(GA(rd32(GA(rd32(s + N_ESP) + 4)) + 0x40));
#endif
    if (pc24(s)) body_754df0(s, g, 0x754DF0u, 1); else body_754df0(s, g, 0x754DF0u, 0);
#if !defined(__arm__)
    if (TN_MUT(8)) *GA(p_ + 8) ^= 1u;   /* mutant: the last bit of the particle's x (PC53 is equivalent here: one rounding per op either way) */
#endif
}

/* write sets (verify compare + host trace): k = the TA_ index */
static unsigned ta_regions(const u8 *g, int k, uint32_t task, tv_reg *r) {
    unsigned n = 0; const uint32_t d1 = rd32(GA(task + 0x34));
    tv_add(r, &n, task, 0x50);
    if (k == TA_4DF0) { tv_add(r, &n, rd32(GA(task + 0x40)), 0x20); return n; }
    tv_add(r, &n, d1, 0x40);
    if (k == TA_7670) {
        tv_add(r, &n, rd32(GA(task + 0x38)), 0x60); tv_add(r, &n, rd32(GA(task + 0x3C)), 0x100);
        const uint32_t mp = rd32(GA(0x1A557FCu)); tv_add(r, &n, 0x1A557FCu, 4); tv_add(r, &n, mp - 0x30u, 0x90);
        return n;
    }
    if (k == TA_A1E0) return n;
    if (k == TA_A7A0) {
        tv_add(r, &n, rd32(GA(task + 0x38)), 0x60); tv_add(r, &n, rd32(GA(task + 0x3C)), 0x50);
        const uint32_t mp = rd32(GA(0x1A557FCu)); tv_add(r, &n, 0x1A557FCu, 4); tv_add(r, &n, mp - 0x30u, 0x90);
        return n;
    }
    const uint32_t rec = rd32(GA(d1 + 0x2C));
    if (rec && tv_ok(rec, 0xA8)) {
        tv_add(r, &n, rec, 0xA8);
        { const uint32_t ni = rd16_(GA(rec + 6)), it = rd32(GA(rec + 0xC)); if (ni) tv_add(r, &n, it, ni * 0x30u < 8192u ? ni * 0x30u : 8192u); }
        const unsigned kind = rd16_(GA(rec));
        if (kind <= 9) { const uint16_t c = rd16_(GA(coll_lists[kind].cnt)); tv_add(r, &n, coll_lists[kind].cnt, 2); if (c < coll_lists[kind].cap) tv_add(r, &n, coll_lists[kind].arr + 4u * c, 4); }
    }
    return n;
}
#if !defined(__arm__)
static uint64_t ta_h[TA_N]; static uint32_t ta_c[TA_N];
static void ta_trace(int k, const u8 *g, const tv_reg *r, unsigned n) {
    if (tn_trace < 0) tn_trace = getenv("SA2V_TICKNAT_TRACE") ? 1 : 0;
    if (!tn_trace) return;
    uint64_t h = ta_h[k] ? ta_h[k] : 1469598103934665603ull;
    for (unsigned i = 0; i < n; i++) h = tn_fnv(h, g + r[i].a, r[i].n);
    ta_h[k] = h;
    if ((++ta_c[k] & 63u) == 0) fprintf(stderr, "TNTR %s %u %016llx\n", ta_name[k], ta_c[k], (unsigned long long)h);
}
#endif
/* one call: key off = translated; on = native (verify: native, restore, translated kept, compare) */
static void *ta_step(int k, int key, void (*nat)(u8 *, u8 *, void *), gfn *trn, void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t task = rd32(GA(rd32(s + N_ESP) + 4));
#if !defined(__arm__)
    tv_reg rr[TV_NR]; const unsigned rn = ta_regions(g, k, task, rr);   /* addresses before the call (the trace hashes their bytes after it) */
#endif
    if (!key) trn(state, pc, memory);
    else {
        if (__builtin_expect(sa2v_preempt_flag != 0, 0)) sa2v_preempt(state);
        { uint16_t cw; memcpy(&cw, s + N_CW, 2); if (__builtin_expect((cw & 0xC00u) != 0, 0)) { trn(state, pc, memory); goto done; } }
        if (k == TA_D0AD0 && !am_d0ad0_ok(g, task)) { TNC(sa2v_ticknat_a[TA_D0AD0_FB]); trn(state, pc, memory); goto done; }
        if (__builtin_expect((key & 16) != 0, 0) && !tv_busy) {
            tv_busy = 1;
            tv_reg r[TV_NR]; const unsigned n = ta_regions(g, k, task, r);
            /* the return address + argument slots: restored, not compared (a translated body may store a temp over its own argument,
             * 0x4D7670 / 0x4D8790 / 0x4DA1E0 do: dead for the caller; the hand natives do not make that dead store) */
            const uint32_t Ea = rd32(s + N_ESP); u8 arg0[16]; memcpy(arg0, g + Ea, 16);
            if (!tv_get(g, r, n, tv_pre)) { sa2v_ticknat_av[k][2]++; trn(state, pc, memory); tv_busy = 0; goto done; }
            static const unsigned ro[6] = { N_EBX, N_EBP, N_ESI, N_EDI, N_ESP, N_EAX };
            uint32_t r0[6], rn_[6], rt[6]; uint8_t sw0[2];
            for (int i = 0; i < 6; i++) r0[i] = rd32(s + ro[i]);
            memcpy(sw0, s + N_SW, 2);
            const uint32_t c0 = rd32(s + N_ECX), e0 = rd32(s + N_EDX);
            tn_impure = 0;
            nat(s, g, NULL);
            if (tn_impure) { sa2v_ticknat_av[k][2]++; tv_busy = 0; goto done; }   /* the native made a call with side effects (kept, not rerun) */
            for (int i = 0; i < 5; i++) rn_[i] = rd32(s + ro[i]);
            tv_get(g, r, n, tv_nat); tv_put(g, r, n, tv_pre); memcpy(g + Ea, arg0, 16);
            for (int i = 0; i < 6; i++) wr32(s + ro[i], r0[i]);
            memcpy(s + N_SW, sw0, 2); wr32(s + N_ECX, c0); wr32(s + N_EDX, e0);
            trn(state, pc, memory);
            for (int i = 0; i < 5; i++) rt[i] = rd32(s + ro[i]);
            sa2v_ticknat_av[k][0]++;
            unsigned o = 0, bad = 0;
            for (unsigned i = 0; i < n; i++) { if (memcmp(g + r[i].a, tv_nat + o, r[i].n)) bad++; o += r[i].n; }
            if (bad || memcmp(rn_, rt, 5 * sizeof(uint32_t))) sa2v_ticknat_av[k][1]++;
            tv_busy = 0;
        } else {
            if (key & 16) sa2v_ticknat_av[k][2]++;
            TNC(sa2v_ticknat_a[k]);
            nat(s, g, NULL);
        }
    }
done:
#if !defined(__arm__)
    ta_trace(k, g, rr, rn);
    if (((sa2v_ticknat_a[0] + sa2v_ticknat_a[1] + sa2v_ticknat_a[2] + sa2v_ticknat_a[3] + sa2v_ticknat_a[4] + sa2v_ticknat_av[0][0] + sa2v_ticknat_av[4][0] + sa2v_ticknat_a[5] + sa2v_ticknat_av[5][0] + sa2v_ticknat_a[6] + sa2v_ticknat_a[7] + sa2v_ticknat_av[6][0] + sa2v_ticknat_av[7][0]) & 2047u) == 1) tn_exit_dump();
#endif
    return memory;
}
void *sub_4d6ad0(void *s, uint32_t pc, void *g) { return ta_step(TA_6AD0, (sa2v_am_nat & 1) ? sa2v_am_nat : 0, am_6ad0, tsx_4d6ad0, s, pc, g); }
void *sub_4d8790(void *s, uint32_t pc, void *g) { return ta_step(TA_8790, (sa2v_am_nat & 2) ? sa2v_am_nat : 0, am_8790, tsx_4d8790, s, pc, g); }
void *sub_6d0ad0(void *s, uint32_t pc, void *g) { return ta_step(TA_D0AD0, (sa2v_am_nat & 4) ? sa2v_am_nat : 0, am_d0ad0, tsx_6d0ad0, s, pc, g); }
void *sub_4da7a0(void *s, uint32_t pc, void *g) { return ta_step(TA_A7A0, (sa2v_am_nat & 8) ? sa2v_am_nat : 0, am_a7a0, tsx_4da7a0, s, pc, g); }
void *sub_6e7170(void *s, uint32_t pc, void *g) { return ta_step(TA_E7170, (sa2v_dl_nat & 1) ? sa2v_dl_nat : 0, dl_e7170, tsx_6e7170, s, pc, g); }
void *sub_4da1e0(void *s, uint32_t pc, void *g) { return ta_step(TA_A1E0, (sa2v_am_nat & 32) ? sa2v_am_nat : 0, am_a1e0, tsx_4da1e0, s, pc, g); }
void *sub_4d7670(void *s, uint32_t pc, void *g) { return ta_step(TA_7670, (sa2v_am_nat & 64) ? sa2v_am_nat : 0, am_7670, tsx_4d7670, s, pc, g); }
void *sub_754df0(void *s, uint32_t pc, void *g) { return ta_step(TA_4DF0, (sa2v_ce_nat & 1) ? sa2v_ce_nat : 0, ce_4df0, tsx_754df0, s, pc, g); }
int sa2v_ticknata_line(char *b, int n) {
    int o = snprintf(b, (size_t)n, "TICKNATA am_nat=%d ce_nat=%d dl_nat=%d |", sa2v_am_nat, sa2v_ce_nat, sa2v_dl_nat);
    for (int k = 0; k < TA_7670 + 1 && o < n; k++)
        o += snprintf(b + o, (size_t)(n - o), " %s native %u%s verify %u mismatch %u skipped %u |", ta_name[k], sa2v_ticknat_a[k],
                      k == TA_D0AD0 ? "" : "", sa2v_ticknat_av[k][0], sa2v_ticknat_av[k][1], sa2v_ticknat_av[k][2]);
    if (o < n) o += snprintf(b + o, (size_t)(n - o), " 6d0ad0 translated (not steady) %u", sa2v_ticknat_a[TA_D0AD0_FB]);
    return o;
}

/* tick_nat= composite (run.cfg / ab_live): 1 ring, 2 fish, 4 verify (all selected), 8 acl_nat, 16 am_nat (all four), 32 ce_nat, 64 dl_nat */
void sa2v_tick_nat_apply(int v) {
    const int m = (v & 4) ? 2 : 1;
    sa2v_ring_nat = (v & 1) * m; sa2v_fish_nat = ((v >> 1) & 1) * m; sa2v_acl_nat = ((v >> 3) & 1) * m;
    sa2v_am_nat = (v & 16) ? (0x6F | ((v & 4) ? 16 : 0)) : 0; sa2v_ce_nat = (v & 32) ? (1 | ((v & 4) ? 16 : 0)) : 0;
    sa2v_dl_nat = (v & 64) ? (1 | ((v & 4) ? 16 : 0)) : 0;
    { extern int sa2v_wj_nat; sa2v_wj_nat = (v & 128) ? (15 | ((v & 4) ? 16 : 0)) : 0; }
}
