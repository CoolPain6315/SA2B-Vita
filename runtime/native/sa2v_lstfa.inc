/* sa2v_lstfa.inc (branch native-lst, 2026-11-24; docs/NATIVE_LST.md section 8). Included by sa2v_chunkdraw.c right after sa2v_ln3.inc.
 *
 * lst_fa: the game's 0x41FA60 (material render states: texture + 7 sampler states of one stage, then the second texture 0x4243F0) for
 * EVERY caller (the land lights 0x495EB0 at 0x495F86 / 0x4960F2, the chunk materials 0x42C4D0, 0x42D6D0, Chao, effects), computed by
 * land_nat3's state-8 tail (l3_fa in sa2v_ln3.inc: the guest words written as the guest writes them, the wrapper's 0x867540 caches, the
 * front-end calls made straight into the FE bodies) instead of today's route (chunk_fuse >= 5: cf_hook -> full register file in and out ->
 * cdw_41fa60 -> the generic COM call helper per changed state; else the hand transcription in sa2v_native_ninja2.c).
 *   Left: ESP + 4 (plain ret), EBX / EBP / ESI / EDI / ECX as at entry. EAX / EDX are left as at entry: they are volatile across 0x41FA60
 *   (cdecl; the chunk_fuse route already leaves values other than the guest's there: its verify counts them as "vol", not as a mismatch).
 *   NOT reproduced: the dead stack frame below ESP (as land_nat3 and lst_sel).
 * Taken only when all hold, else the old path (each refusal counted in the LSTFA line):
 *   - the calling thread is the land_nat3 thread (L3's owner: the context is a global) and the last land model passed land_nat3's
 *     preconditions (wrapper methods, tables, the front end's direct-call conditions): L3.d / L3.rt are those;
 *   - no trap / trace / glue clock now, the wrapper's +ECh is 0x867540 now;
 *   - the material record does not overlap the words written before its [+18h] is read (the render-state block, the wrapper's caches);
 *   - no second texture and bit 4 of [0x1AF1960] clear (the single-texture case: the only one the host runs reach; see lfa_ok).
 * run.cfg lst_fa= (host env SA2V_LST_FA): 0 off, 1 lean, 2 verify (the lean runs as a prediction: guest writes to L3's overlay, FE calls to
 * a predicted state; then the old path runs; every predicted guest word, the whole FE state and the registers are compared).
 * With nl_time > 0 every call of 0x41FA60 is timed, whichever path runs, split light callers / others (LSTFA line). ab_live key lst_fa 0/1. */
CDW_GLOBAL uint32_t sa2v_lfa_n[20];
enum { LFA_CALLS, LFA_LIGHT, LFA_LEAN, LFA_D_THREAD, LFA_D_CTX, LFA_D_NOW, LFA_D_OVERLAP, LFA_D_TEX2, LFA_D_BIT4, LFA_PAIR, LFA_VOK, LFA_VBAD, LFA_VFIELDS, LFA_VSKIP, LFA_VPAIR, LFA_VVOL, LFA_TEXFAIL };
static int lfa_mut;                       /* host test mutants (env SA2V_LST_FA_MUT): 1 a wrong sampler key, 2 the neighbouring stage */
static sa2v_gfx_state lfa_P;              /* verify: the predicted front-end state (not l3_P: a land_nat3=2 model may be open) */
static uint64_t lfa_t_sum[2], lfa_t_cnt[2], lfa_t_cal;
extern int sa2v_chunk_fuse;
extern int sa2v_lst_fa;                   /* sa2v_native_ninja2.c (the key lives beside the entry it guards) */
void *sa2v_41fa60_old(void *state, uint32_t pc, void *memory);
#if !defined(__arm__)
__attribute__((constructor)) static void lfa_env(void) { const char *e = getenv("SA2V_LST_FA"); if (e) sa2v_lst_fa = atoi(e); e = getenv("SA2V_LST_FA_MUT"); if (e) lfa_mut = atoi(e);
    e = getenv("SA2V_CHUNK_FUSE"); if (e) sa2v_chunk_fuse = atoi(e); }   /* (the documented host env of chunk_fuse had no reader in the objd / nland harnesses: the Vita's old path of 0x41FA60 is the chunk_fuse=5 route) */
#endif
/* 0 = refused (nothing written); the reason is counted when `count` */
static inline __attribute__((always_inline)) int lfa_ok(const u8 *g, uint32_t mat, int count) {
    if (__builtin_expect(sa2v_self_tp() != sa2v_lfa_owner, 0)) { sa2v_lfa_n[LFA_D_THREAD] += (uint32_t)count; return 0; }
    const sa2v_rt *rt = L3.rt;
    if (__builtin_expect(L3.why != 0u || !L3.d || !rt, 0)) { sa2v_lfa_n[LFA_D_CTX] += (uint32_t)count; return 0; }
    if (__builtin_expect((rt->trapped | rt->trace) || sa2v_glue_clock || !cdw_dev_is(g, 0xECu, 0x00867540u), 0)) { sa2v_lfa_n[LFA_D_NOW] += (uint32_t)count; return 0; }
    const uint32_t rs = rd32(g + 0x01A557BCu), dev = rd32(g + 0x01A557C0u);
    if (__builtin_expect(mat + 0x18u - (rs + 0x620u) < 0x20u || mat + 0x18u - dev < 0x400u, 0)) { sa2v_lfa_n[LFA_D_OVERLAP] += (uint32_t)count; return 0; }
    /* rv1215e: l3_fa handles tex2 and bit4 natively (431k calls recovered from CHUNKFUSE on Chao Race) */
    return 1;
}
/* the lean body: 1 = done (ESP popped) */
static inline __attribute__((always_inline)) int lfa_live(u8 *s, u8 *g, uint32_t E) {
    const uint32_t mat = rd32(s + N_EDI);
    if (!lfa_ok(g, mat, 1)) return 0;
    const uint32_t w = rd32(g + mat), k1m = rd32(g + mat + 4u), k2m = rd32(g + mat + 8u);
    uint32_t k3m = rd32(g + mat + 0x0Cu), arg = rd32(g + E + 4u);
    const uint32_t k4m = rd32(g + mat + 0x10u), ti = rd32(g + mat + 0x18u);
    if (__builtin_expect(lfa_mut != 0, 0)) { if (lfa_mut == 1) k3m ^= 1u; else if (lfa_mut == 2) arg ^= 1u; }
    const int live0 = L3.live; u8 *const g0 = L3.g; const u8 *const s0 = L3.s;
    const uint32_t tf0 = sa2v_ln3_n[L3N_TEXFAIL];
    L3.g = g; L3.s = s; L3.live = 1;
    uint32_t old79c;
    const uint32_t ret2 = l3_fa(w, k1m, k2m, k3m, k4m, ti, arg, &old79c);
    sa2v_lfa_n[LFA_TEXFAIL] += sa2v_ln3_n[L3N_TEXFAIL] - tf0;
    if (__builtin_expect(ret2 != 0u, 0)) {       /* bit 4 of [0x1AF1960] changed: stock two-call 0x41B1F0(1) then 0x41B1F0(old79c) so [0x1A5579C] always rebinds VS+PS */
        regs r; get_regs(s, &r);
        const uint32_t eax0 = r.eax, edx0 = r.edx;
        sa2v_lfa_n[LFA_PAIR]++;
        r.eax = 1u; dcall(s, g, &r, E - 0x30u, ret2, sub_41b1f0, 0x41B1F0u);
        r.eax = old79c; dcall(s, g, &r, E - 0x30u, ret2, sub_41b1f0, 0x41B1F0u);
        r.eax = eax0; r.edx = edx0;              /* (0x41B1F0 keeps ECX / EBX / EBP / ESI / EDI) */
        put_regs(s, &r);
    }
    L3.g = g0; L3.s = s0; L3.live = live0;
    wr32(s + N_ESP, E + 4u);
    return 1;
}
static __attribute__((noinline)) void *lfa_verify(u8 *s, uint32_t pc, u8 *g, uint32_t E) {
    const uint32_t mat = rd32(s + N_EDI);
    if (!lfa_ok(g, mat, 1)) { sa2v_lfa_n[LFA_VSKIP]++; return sa2v_41fa60_old(s, pc, g); }
    static const unsigned F[5] = {N_ECX, N_EBX, N_EBP, N_ESI, N_EDI};
    uint32_t pre[5]; for (unsigned i = 0; i < 5; i++) pre[i] = rd32(s + F[i]);
    const uint32_t eax0 = rd32(s + N_EAX), edx0 = rd32(s + N_EDX);
    const uint32_t w = rd32(g + mat), k1m = rd32(g + mat + 4u), k2m = rd32(g + mat + 8u), k3m = rd32(g + mat + 0x0Cu), k4m = rd32(g + mat + 0x10u);
    const uint32_t ti = rd32(g + mat + 0x18u), arg = rd32(g + E + 4u);
    const int live0 = L3.live; u8 *const g0 = L3.g; const u8 *const s0 = L3.s; sa2v_gfx_state *const P0 = L3.P;
    L3.gen++; if (!L3.gen) { memset(L3.og, 0, sizeof L3.og); L3.gen = 1; }
    const uint32_t gen = L3.gen;
    lfa_P = L3.d->st;
    L3.g = g; L3.s = s; L3.live = 0; L3.P = &lfa_P;
    uint32_t old79c;
    const uint32_t ret2 = l3_fa(w, k1m, k2m, k3m, k4m, ti, arg, &old79c);
    L3.g = g0; L3.s = s0; L3.live = live0; L3.P = P0;
    sa2v_41fa60_old(s, pc, g);
    if (ret2) { sa2v_lfa_n[LFA_VPAIR]++; return g; }   /* the shader-select pair is not predicted: not compared (counted) */
    unsigned bad = 0;
    for (uint32_t i = 0; i < L3_OV; i++) if (L3.og[i] == gen && rd32(g + L3.oa[i]) != L3.ov[i]) bad |= 1u;
    const sa2v_gfx_state *a = &L3.d->st, *b = &lfa_P;
    if (memcmp(a->tex, b->tex, sizeof a->tex)) bad |= 2u;
    for (int i = 0; i < SA2V_GFX_SAMPLERS; i++) if (memcmp(&a->ss[i][1], &b->ss[i][1], 4u * (SA2V_GFX_SS_TYPES - 1u))) bad |= 4u;
    if (memcmp(a->rs, b->rs, sizeof a->rs) || a->vs != b->vs || a->ps != b->ps || memcmp(a->vsf, b->vsf, sizeof a->vsf) || memcmp(a->psf, b->psf, 16u * 224u)) bad |= 8u;
    if (rd32(s + N_ESP) != E + 4u) bad |= 0x10u;
    for (unsigned i = 0; i < 5; i++) if (rd32(s + F[i]) != pre[i]) bad |= 0x20u << i;
    if (rd32(s + N_EAX) != eax0 || rd32(s + N_EDX) != edx0) sa2v_lfa_n[LFA_VVOL]++;
    sa2v_lfa_n[bad ? LFA_VBAD : LFA_VOK]++; sa2v_lfa_n[LFA_VFIELDS] |= bad;
#if !defined(__arm__)
    { static int shown; if (bad && shown++ < 5) { printf("LSTFA VERIFY FAIL fields 0x%x ret %08x mat %08x arg %u\n", bad, rd32(g + E), mat, arg); fflush(stdout); } }
#endif
    return g;
}
static inline __attribute__((always_inline)) void *lfa_entry(u8 *s, uint32_t pc, u8 *g, uint32_t E, int light) {
    const int m = sa2v_lst_fa;
    if (m) {
        sa2v_lfa_n[LFA_CALLS]++; sa2v_lfa_n[LFA_LIGHT] += (uint32_t)light;
        if (__builtin_expect(m == 2, 0)) return lfa_verify(s, pc, g, E);
        if (__builtin_expect(lfa_live(s, g, E), 1)) { sa2v_lfa_n[LFA_LEAN]++; return g; }
    }
    return sa2v_41fa60_old(s, pc, g);
}
/* sub_41fa60's entry when lst_fa != 0 or nl_time > 0 (sa2v_native_ninja2.c) */
void *sa2v_lfa_41fa60(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t E = rd32(s + N_ESP), ret = rd32(g + E);
    const int light = ret == 0x00495F8Bu || ret == 0x004960F7u;
    if (__builtin_expect(sa2v_nl_time > 0, 0)) {
        if (!lfa_t_cal) { uint64_t c = 0; for (int i = 0; i < 64; i++) { const uint64_t a = sa2v_nlt_now(); c += sa2v_nlt_now() - a; } lfa_t_cal = c / 64u + 1u; }
        const uint64_t t0 = sa2v_nlt_now();
        void *r = lfa_entry(s, pc, g, E, light);
        lfa_t_sum[light] += sa2v_nlt_now() - t0; lfa_t_cnt[light]++;
        return r;
    }
    return lfa_entry(s, pc, g, E, light);
}
int sa2v_lfa_line(char *b, int n, int part) {   /* two lines (the Vita log line holds 600 characters) */
    const uint32_t *c = sa2v_lfa_n;
    if (part == 0)
        return snprintf(b, (size_t)n, "LSTFA mode %d (chunk_fuse %d): calls %u (light callers %u) lean %u, 41B1F0 pairs %u, texture resolve failures %u | declined: thread %u ctx %u now %u overlap %u tex2 %u bit4 %u | "
                        "verify ok %u BAD %u fields 0x%x not compared %u, pair (not compared) %u, EAX/EDX differ (volatile, info) %u",
                        sa2v_lst_fa, sa2v_chunk_fuse, c[LFA_CALLS], c[LFA_LIGHT], c[LFA_LEAN], c[LFA_PAIR], c[LFA_TEXFAIL], c[LFA_D_THREAD], c[LFA_D_CTX], c[LFA_D_NOW], c[LFA_D_OVERLAP], c[LFA_D_TEX2], c[LFA_D_BIT4],
                        c[LFA_VOK], c[LFA_VBAD], c[LFA_VFIELDS], c[LFA_VSKIP], c[LFA_VPAIR], c[LFA_VVOL]);
    double per[2];
    for (int i = 0; i < 2; i++) per[i] = lfa_t_cnt[i] ? (double)lfa_t_sum[i] / (double)lfa_t_cnt[i] - (double)(lfa_t_cal - 1u) : 0.0;
    return snprintf(b, (size_t)n, "LSTFAT 0x41FA60 timed (nl_time, lst_fa %d): light callers %llu calls %.0f ns per call, others %llu calls %.0f ns per call, total %.1f ms (timer pair %llu ns removed)",
                    sa2v_lst_fa, (unsigned long long)lfa_t_cnt[1], per[1], (unsigned long long)lfa_t_cnt[0], per[0], (per[0] * (double)lfa_t_cnt[0] + per[1] * (double)lfa_t_cnt[1]) / 1e6,
                    (unsigned long long)(lfa_t_cal ? lfa_t_cal - 1u : 0u));
}

/* ---- lst_dev (sa2v_objdraw.c lst_stage): the lean shader-select chain's device call (SetVertexShader / SetPixelShader on [w + 38h]) made
 * straight into the FE body sa2v_d3d9_fe_set_shader instead of through the dispatcher and the COM thunk. Taken under cdw_fe_call's
 * conditions (chunkdraw bit 4096's: the device object and thunk resolved, the object live, its vtable entry the thunk of that slot of the
 * device type, no trap / trace / glue clock; own-core mode: the method unlocked-eligible and no `after` hook; otherwise the runtime
 * bookkeeping of the COM fast path and the `after` hook, so the host recorder sees the call). What the thunk leaves (sa2v_com_call_rt /
 * sa2v_com_call_unlocked_inl, by source: EAX = the method's result, ESP + 12, nothing else; checked at run time by lst_dev=2) is the
 * caller's to reproduce. mode 1: make the call (1 = made, 0 = not taken: nothing done); 2: dry (would it be taken); 3: after a thunk
 * call, 1 = the front end's bound shader is `addr`'s (-1 = not checkable: a job-bound thread). */
int sa2v_d3d9_fe_shader_is(sa2v_d3d9 *d, int ps, uint32_t addr);
static struct lsd_dc { uint32_t self, target; sa2v_com_obj *o; struct sa2v_com_fast *f; sa2v_rt *rt; uint8_t type, slot; } lsd_dc[2];
/* as cdw_dc_resolve, with the host harness's runtime (cdw_rt_of) */
static __attribute__((noinline)) int lsd_resolve(const u8 *g, struct lsd_dc *e, uint32_t self, uint32_t vo) {
    sa2v_rt *rt = cdw_rt_of();
    sa2v_com *c = rt ? (sa2v_com *)rt->com : NULL;
    if (!c) return 0;
    const uint32_t target = rd32(g + rd32(g + self) + vo), idx = target - SA2V_COM_BASE;
    if (idx >= SA2V_COM_END - SA2V_COM_BASE || (idx & (SA2V_COM_STRIDE - 1u))) return 0;
    struct sa2v_com_fast *f = &c->fast[0][0] + idx / SA2V_COM_STRIDE;
    const unsigned type = idx / SA2V_COM_STRIDE / SA2V_COM_SLOTS, slot = idx / SA2V_COM_STRIDE % SA2V_COM_SLOTS;
    if (!f->fn || f->argoff != 8u || f->argc != 1u || f->ret64) return 0;      /* resolved by the slow path's first call */
    const uint32_t off = self - c->obj_base, oi = off / SA2V_COM_OBJ_STRIDE;
    if ((off & (SA2V_COM_OBJ_STRIDE - 1u)) || oi >= c->nobjs) return 0;
    sa2v_com_obj *o = &c->objs[oi];
    const sa2v_d3d9 *d = (const sa2v_d3d9 *)c->d3d9;
    if (!d || !o->live || o->type != type || (int)type != d->ty[SA2V_T_DEVICE] || slot != (vo >> 2) || rd32(g + self + 4u) != SA2V_COM_TAG) return 0;
    e->self = self; e->target = target; e->o = o; e->f = f; e->rt = rt; e->type = (uint8_t)type; e->slot = (uint8_t)slot;
    return 1;
}
int sa2v_lst_setsh(void *state, void *memory, uint32_t dev, uint32_t m, int ps, uint32_t addr, uint32_t ret, int mode) {
    const u8 *g = (const u8 *)memory;
    struct lsd_dc *e = &lsd_dc[ps];
    const int no = mode == 3 ? -1 : 0;
    if (e->self != dev && !lsd_resolve(g, e, dev, ps ? 0x1ACu : 0x170u)) return no;
    sa2v_rt *rt = e->rt;
    sa2v_com *c = (sa2v_com *)rt->com;
    sa2v_com_obj *o = e->o;
    if (!o->live || rd32(g + dev + 4u) != SA2V_COM_TAG || m != e->target) { e->self = 0; return no; }
    sa2v_d3d9 *d = (sa2v_d3d9 *)c->d3d9;
    if (mode == 3) return sa2v_d3d9_fe_shader_is(d, ps, addr);
    if ((rt->trapped | rt->trace) || sa2v_glue_clock) return 0;
    const int own = rt->hooks.rt_enter != NULL;
    if (own && (!e->f->unlocked || sa2v_com_unlocked_off || c->after[e->type])) return 0;
    if (mode == 2) return 1;
    void *saved = NULL;
    if (!own) {
        rt->mem = (u8 *)memory; rt->cur_slot = e->target;
        saved = rt->state; rt->state = state; rt->cur_caller = ret;
        c->calls++; e->f->n++; c->ret_hi = 0;
    }
    const uint32_t res = sa2v_d3d9_fe_set_shader(d, ps, addr);
    if (!own) {
        if (c->after[e->type] && !rt->trapped) { const uint32_t a[1] = {addr}; c->after[e->type](c, o, e->slot, c->mcache[e->type][e->slot], a, res); }
        rt->state = saved;
    }
    if (rt->trapped) sa2v_glue_fatal(rt->trap_msg);
    return 1;
}
