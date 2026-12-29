
/* ==== White Jungle exec natives (ov26-tick1 2026-11-27, m114 Vita per-task profile; hand-written; tools/ticknat/tail3.c) ====
 * run.cfg wj_nat= (host SA2V_WJ_NAT): bit 1 0x6337F0 (+ its mode-1 tail 0x633A40, x86c), 2 0x62F740 (+ 0x62F950, x86c), 4 0x62F6A0, 8 0x6B9D60, 16 verify.
 * m114 (inflated us/frame, calls/frame): 6337F0 210 (12.1), 62F740 182 (10.1), 62F6A0 176 (98.5), 6B9D60 169 (48.6).
 *   0x6337F0 / 0x62F740  dispatch on Data1->+0 (signed): 0 = MainSub / DisplaySub set, then a tail jump to the init (= the translated dispatcher, once);
 *                        1 = the tail jump to the step body (here its x86c native on the same frame); else Data1->+0 = 0
 *   0x62F6A0  ClipObject(task, [0x905EB8]), then AddToCollisionList unless clipped or Data1->+2C is 0
 *   0x6B9D60  parent ([task+8]) deleted -> nothing; Data1->+0 bit 4: ClipObject (clipped -> nothing); Data1->+6 == 0 and a record: the list
 * The step bodies' sound / vibration / CRT-format / 0x5F29E0 calls are side effects (verify does not rerun those calls). */
int sa2v_wj_nat;
gfn tsx_6337f0, tsx_62f740, tsx_62f6a0, tsx_6b9d60;
enum { TW_37F0, TW_F740, TW_F6A0, TW_9D60, TW_N };
uint32_t sa2v_ticknat_w[TW_N], sa2v_ticknat_wv[TW_N][3];   /* native calls; verify calls, mismatch, skipped */
static const char *const tw_name[TW_N] = { "6337f0", "62f740", "62f6a0", "6b9d60" };
static void wj_dispatch(u8 *s, u8 *g, uint32_t init_va, uint32_t f18, uint32_t f14, int which) {
    const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    const int8_t mode = (int8_t)*GA(d1);
    if (mode == 0) {   /* the init is a tail-jump target, not a function entry of the dispatch table: the translated dispatcher does it (tw_step routes it) */
        (void)init_va; (void)f18; (void)f14; __builtin_trap();
    }
    if (mode == 1) {   /* the registers at the guest's tail jump (a target may read them): 6337F0 EDX = task, ECX = Data1; 62F740 ECX = task, EDX = Data1; EAX = 0 */
        wr32(s + N_EAX, 0); wr32(s + N_ECX, which ? task : d1); wr32(s + N_EDX, which ? d1 : task);
        if (!which) { wr32(GA(E + 4), task); if (pc24(s)) body_633a40(s, g, 0x633A40u, 1); else body_633a40(s, g, 0x633A40u, 0); if (TN_MUT(14)) *GA(d1 + 0x14) ^= 1u; }
        else { if (pc24(s)) body_62f950(s, g, 0x62F950u, 1); else body_62f950(s, g, 0x62F950u, 0); if (TN_MUT(16)) *GA(d1 + 0x14) ^= 1u; }
        return;
    }
    *GA(d1) = 0;
    wr32(s + N_ESP, E + 4);
}
static void wj_37f0(u8 *s, u8 *g, void *ctx) { (void)ctx; wj_dispatch(s, g, 0x633830u, 0x634120u, 0x633F30u, 0); }
static void wj_f740(u8 *s, u8 *g, void *ctx) { (void)ctx; wj_dispatch(s, g, 0x62F780u, 0x630180u, 0x630080u, 1); }
static void wj_f6a0(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34));
    ne_ctx c; memset(&c, 0, sizeof c); c.s = s; c.g = g; c.sp = E - 0x40u;
    const int clipped = ne_clip_object(&c, task, ldf(GA(0x905EB8u))); MARK(0x62F6A0u);
    if (!clipped && rd32(GA(d1 + 0x2C))) coll_register(g, task);
    wr32(s + N_ESP, E + 4);
}
static void wj_9d60(u8 *s, u8 *g, void *ctx) {
    (void)ctx; const uint32_t E = rd32(s + N_ESP), task = rd32(GA(E + 4)), d1 = rd32(GA(task + 0x34)), par = rd32(GA(task + 8));
    if (par && rd32(GA(par + 0x10)) == 0x46F720u) { wr32(s + N_ESP, E + 4); return; }
    if (*GA(d1) & 4u) { if (clip_(s, g, E, task)) { MARK(0x6B9D60u); wr32(s + N_ESP, E + 4); return; } MARK(0x6B9D60u); }
    if (rd16_(GA(d1 + 6)) == 0 && rd32(GA(d1 + 0x2C)) && !TN_MUT(15)) coll_register(g, task);
    wr32(s + N_ESP, E + 4);
}
static unsigned tw_regions(const u8 *g, int k, uint32_t task, tv_reg *r) {
    unsigned n = 0; const uint32_t d1 = rd32(GA(task + 0x34));
    tv_add(r, &n, task, 0x50); tv_add(r, &n, d1, 0x40);
    if (k == TW_37F0 || k == TW_F740) {
        tv_add(r, &n, rd32(GA(task + 0x38)), 0x60); tv_add(r, &n, rd32(GA(task + 0x3C)), 0x50); tv_add(r, &n, rd32(GA(task + 0x40)), 0x40);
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
static uint64_t tw_h[TW_N]; static uint32_t tw_c[TW_N];
#endif
static void *tw_step(int k, int key, void (*nat)(u8 *, u8 *, void *), gfn *trn, void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t task = rd32(GA(rd32(s + N_ESP) + 4));
#if !defined(__arm__)
    tv_reg rr[TV_NR]; const unsigned rn = tw_regions(g, k, task, rr);
#endif
    if (!key) trn(state, pc, memory);
    else {
        if (__builtin_expect(sa2v_preempt_flag != 0, 0)) sa2v_preempt(state);
        { uint16_t cw; memcpy(&cw, s + N_CW, 2); if (__builtin_expect((cw & 0xC00u) != 0, 0)) { trn(state, pc, memory); goto done; } }
        /* mode 0 of the dispatchers: MainSub / DisplaySub set, then a tail jump into the init, which is not a dispatch-table entry
         * (a guest call there would trap): the translated dispatcher runs that call, once per object */
        if ((k == TW_37F0 || k == TW_F740) && *GA(rd32(GA(task + 0x34))) == 0) { trn(state, pc, memory); goto done; }
        const int initcall = 0;
        if (__builtin_expect((key & 16) != 0, 0) && !tv_busy && !initcall) {
            tv_busy = 1;
            tv_reg r[TV_NR]; const unsigned n = tw_regions(g, k, task, r);
            const uint32_t Ea = rd32(s + N_ESP); u8 arg0[16]; memcpy(arg0, g + Ea, 16);
            if (!tv_get(g, r, n, tv_pre)) { sa2v_ticknat_wv[k][2]++; trn(state, pc, memory); tv_busy = 0; goto done; }
            static const unsigned ro[6] = { N_EBX, N_EBP, N_ESI, N_EDI, N_ESP, N_EAX };
            uint32_t r0[6], rn_[6], rt[6]; uint8_t sw0[2];
            for (int i = 0; i < 6; i++) r0[i] = rd32(s + ro[i]);
            memcpy(sw0, s + N_SW, 2);
            const uint32_t c0 = rd32(s + N_ECX), e0 = rd32(s + N_EDX);
            tn_impure = 0;
            nat(s, g, NULL);
            if (tn_impure) { sa2v_ticknat_wv[k][2]++; tv_busy = 0; goto done; }
            for (int i = 0; i < 5; i++) rn_[i] = rd32(s + ro[i]);
            tv_get(g, r, n, tv_nat); tv_put(g, r, n, tv_pre); memcpy(g + Ea, arg0, 16);
            for (int i = 0; i < 6; i++) wr32(s + ro[i], r0[i]);
            memcpy(s + N_SW, sw0, 2); wr32(s + N_ECX, c0); wr32(s + N_EDX, e0);
            trn(state, pc, memory);
            for (int i = 0; i < 5; i++) rt[i] = rd32(s + ro[i]);
            sa2v_ticknat_wv[k][0]++;
            unsigned o = 0, bad = 0;
            for (unsigned i = 0; i < n; i++) { if (memcmp(g + r[i].a, tv_nat + o, r[i].n)) bad++; o += r[i].n; }
            if (bad || memcmp(rn_, rt, 5 * sizeof(uint32_t))) sa2v_ticknat_wv[k][1]++;
            tv_busy = 0;
        } else { if (key & 16) sa2v_ticknat_wv[k][2]++; TNC(sa2v_ticknat_w[k]); nat(s, g, NULL); }
    }
done:
#if !defined(__arm__)
    if (tn_trace < 0) tn_trace = getenv("SA2V_TICKNAT_TRACE") ? 1 : 0;
    if (tn_trace) { uint64_t h = tw_h[k] ? tw_h[k] : 1469598103934665603ull; for (unsigned i = 0; i < rn; i++) h = tn_fnv(h, g + rr[i].a, rr[i].n); tw_h[k] = h;
        if ((++tw_c[k] & 63u) == 0) fprintf(stderr, "TNTR %s %u %016llx\n", tw_name[k], tw_c[k], (unsigned long long)h); }
    if (((sa2v_ticknat_w[0] + sa2v_ticknat_w[1] + sa2v_ticknat_w[2] + sa2v_ticknat_w[3] + sa2v_ticknat_wv[0][0] + sa2v_ticknat_wv[1][0] + sa2v_ticknat_wv[2][0] + sa2v_ticknat_wv[3][0]) & 2047u) == 1) tn_exit_dump();
#endif
    return memory;
}
void *sub_6337f0(void *s, uint32_t pc, void *g) { return tw_step(TW_37F0, (sa2v_wj_nat & 1) ? sa2v_wj_nat : 0, wj_37f0, tsx_6337f0, s, pc, g); }
void *sub_62f740(void *s, uint32_t pc, void *g) { return tw_step(TW_F740, (sa2v_wj_nat & 2) ? sa2v_wj_nat : 0, wj_f740, tsx_62f740, s, pc, g); }
void *sub_62f6a0(void *s, uint32_t pc, void *g) { return tw_step(TW_F6A0, (sa2v_wj_nat & 4) ? sa2v_wj_nat : 0, wj_f6a0, tsx_62f6a0, s, pc, g); }
void *sub_6b9d60(void *s, uint32_t pc, void *g) { return tw_step(TW_9D60, (sa2v_wj_nat & 8) ? sa2v_wj_nat : 0, wj_9d60, tsx_6b9d60, s, pc, g); }
int sa2v_ticknatw_line(char *b, int n) {
    int o = snprintf(b, (size_t)n, "TICKNATW wj_nat=%d |", sa2v_wj_nat);
    for (int k = 0; k < TW_N && o < n; k++) o += snprintf(b + o, (size_t)(n - o), " %s native %u verify %u mismatch %u skipped %u |", tw_name[k], sa2v_ticknat_w[k], sa2v_ticknat_wv[k][0], sa2v_ticknat_wv[k][1], sa2v_ticknat_wv[k][2]);
    return o;
}
