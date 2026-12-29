/* sa2v_mbake_inp.inc: HOST-ONLY research census of mb_ready's input check (docs/MBAKE_INPUTS_20261210.md, branch neon28-dec6).
 * Compiled only with -DSA2V_MBK_INP_BUILD on a non-Vita build (tools/mbake/build_host.sh with MBK_INP=1 -> build/native/ne_glue_mbki); off at run
 * time unless SA2V_MBK_INP=1 (SA2V_MBK_INP_OUT=file). The production build and the default host harness never contain this file.
 * At every mb_ready (before the real check, same call) for every recorded input (address, size, value) of the entry:
 *   - per input address and caller class: checks / changes (value != the value at the previous check of the SAME entry) / mismatches (value != recorded)
 *   - per caller and coarse region (stack, exe image, heap, Data_DLL, other): words, calls with >= 1 changed word, calls with >= 1 mismatching word,
 *     and the region of the first mismatching word in check order (= the word the real check stops at)
 *   - per frame: distinct input words checked (dedup potential)
 * SA2V_MBK_INP_TRAP=F (+ SA2V_MBK_INP_TRAPN=N frames, default 600; SA2V_MBK_INP_BUDGET=B faults per page per frame, default 400): from FrameCount F every
 * page holding an input byte is write-protected. A write fault copies the page, opens it for one instruction (TF single step, tools/dljob/census.c's
 * method) and the trap diffs the page: every changed INPUT byte is logged per (input word, writer sa2v_cur_fn). A page that uses up its budget in a
 * frame stays open until the next frame (counted per page: frames fully watched vs cut short). Dump format: tools/mbake/inputs.py. */
#include <signal.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
extern volatile uint32_t sa2v_cur_fn;
extern uint32_t sa2v_mbake_ret;
#define MBI_NC 5   /* caller: 0 qflush 0x493DE7, 1 objhelp 0x49348D, 2 objhelp 0x493406, 3 H2 0x42D9BA, 4 other */
#define MBI_NK 5   /* region: 0 stack, 1 exe image, 2 heap, 3 Data_DLL, 4 other (scratch / arena) */
#define MBI_WLO 0x00400000u
#define MBI_WHI 0x0A000000u
#define MBI_HEAP_LO 0x02C40000u
#define MBI_HEAP_HI 0x08000000u
#define MBI_NP ((MBI_WHI - MBI_WLO) >> 12)
static int mbi_k(uint32_t a) {
    if (a >= 0x02780000u && a < 0x02A80000u) return 0;
    if (a >= 0x00400000u && a < 0x02775000u) return 1;
    if (a >= MBI_HEAP_LO && a < MBI_HEAP_HI) return 2;
    if (a >= 0x08100000u && a < MBI_WHI) return 3;
    return 4;
}
typedef struct { uint32_t k; uint32_t chk[MBI_NC], chg[MBI_NC], mis[MBI_NC]; uint32_t first_fc, chg_fc, last_fc, fstamp; } mbi_a;
#define MBI_AB 16
static mbi_a mbi_t[1u << MBI_AB]; static uint32_t mbi_na;
static struct { uint64_t calls, words, bytes, runs, kw[MBI_NK], kchg[MBI_NK], kmis[MBI_NK], kfirst[MBI_NK], allok; } mbi_c[MBI_NC];
typedef struct { const void *e; uint32_t n; uint32_t *last; } mbi_s;
#define MBI_SB 13
static mbi_s mbi_st[1u << MBI_SB];
static int mbi_on = -1; static uint64_t mbi_ncalls; static const char *mbi_out; static uint8_t *mbi_g;
static uint32_t mbi_trap_from = 0xFFFFFFFFu, mbi_trap_n = 600, mbi_budget = 400, mbi_fc_now, mbi_fc_last = 0xFFFFFFFFu, mbi_nframes, mbi_tframes;
static uint64_t mbi_funiq;   /* sum over frames of the distinct input words checked in that frame */
/* pages */
static uint8_t mbi_pg_in[MBI_NP], mbi_pg_prot[MBI_NP]; static uint16_t mbi_pg_ff[MBI_NP];   /* holds an input byte / protected now / faults this frame */
static uint32_t mbi_pg_full[MBI_NP], mbi_pg_cut[MBI_NP], mbi_pg_nf[MBI_NP];               /* trap frames watched fully / cut short; faults */
static uint32_t mbi_pglist[MBI_NP], mbi_npg;
static uint8_t mbi_ib[(MBI_WHI - MBI_WLO) >> 3];   /* input byte bitmap */
static int mbi_isin(uint32_t a) { return a >= MBI_WLO && a < MBI_WHI && (mbi_ib[(a - MBI_WLO) >> 3] >> ((a - MBI_WLO) & 7u) & 1u); }
/* write rows: page 0 = (input word, writer) with a value-changing write to an input byte; page 1 = (page, writer) faults that changed no input byte */
typedef struct { uint32_t a, fn, page; uint64_t n; uint32_t first_fc, last_fc; } mbi_w;
#define MBI_WN 16384
static mbi_w mbi_wt[MBI_WN]; static uint32_t mbi_nw; static volatile int mbi_lock; static uint64_t mbi_nfault, mbi_nrow_drop;
static __thread int mbi_step = -1; static __thread uint32_t mbi_sfn; static __thread uint8_t mbi_spg[4096];
static volatile int mbi_active; static struct sigaction mbi_old_segv, mbi_old_bus;
static void mbi_L(void) { while (__sync_lock_test_and_set(&mbi_lock, 1)) {} }
static void mbi_U(void) { __sync_lock_release(&mbi_lock); }
static void mbi_prot(uint32_t pg, int on) { mprotect(mbi_g + MBI_WLO + ((size_t)pg << 12), 4096, on ? PROT_READ : PROT_READ | PROT_WRITE); mbi_pg_prot[pg] = (uint8_t)on; }
static void mbi_row(uint32_t a, uint32_t fn, uint32_t page) {   /* under mbi_lock */
    uint32_t i; for (i = 0; i < mbi_nw; i++) if (mbi_wt[i].a == a && mbi_wt[i].fn == fn && mbi_wt[i].page == page) break;
    if (i == mbi_nw) { if (mbi_nw >= MBI_WN) { mbi_nrow_drop++; return; } mbi_wt[i].a = a; mbi_wt[i].fn = fn; mbi_wt[i].page = page; mbi_wt[i].first_fc = mbi_fc_now; mbi_nw++; }
    mbi_wt[i].n++; mbi_wt[i].last_fc = mbi_fc_now;
}
static void mbi_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; const uintptr_t a = (uintptr_t)si->si_addr;
    if (mbi_g && a >= (uintptr_t)mbi_g + MBI_WLO && a < (uintptr_t)mbi_g + MBI_WHI) {
        const uint32_t ga = (uint32_t)(a - (uintptr_t)mbi_g), pg = (ga - MBI_WLO) >> 12;
        if (mbi_pg_in[pg]) {
            mbi_L();
            if (!mbi_pg_prot[pg]) { mbi_U(); return; }   /* another thread opened it meanwhile: retry the instruction */
            mbi_nfault++; mbi_pg_nf[pg]++;
            memcpy(mbi_spg, mbi_g + (ga & ~0xFFFu), 4096); mbi_sfn = sa2v_cur_fn;
            mbi_prot(pg, 0);
            mbi_U();
            mbi_step = (int)pg; uc->uc_mcontext->__ss.__rflags |= 0x100;
            return;
        }
    }
    struct sigaction *o = sig == SIGSEGV ? &mbi_old_segv : &mbi_old_bus;
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, ucv); else { signal(sig, SIG_DFL); raise(sig); }
}
static void mbi_trap(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; (void)sig; (void)si;
    uc->uc_mcontext->__ss.__rflags &= ~0x100ull;
    if (mbi_step < 0) return;
    const uint32_t pg = (uint32_t)mbi_step, base = MBI_WLO + (pg << 12); mbi_step = -1;
    mbi_L();
    const uint8_t *now = mbi_g + base; int hit = 0;
    for (uint32_t o = 0; o < 4096u; o += 4u) {
        if (!memcmp(now + o, mbi_spg + o, 4)) continue;
        for (uint32_t j = 0; j < 4u; j++) if (now[o + j] != mbi_spg[o + j] && mbi_isin(base + o + j)) { mbi_row(base + o, mbi_sfn, 0); hit = 1; break; }
    }
    if (!hit) mbi_row(base, mbi_sfn, 1);
    if (mbi_active && ++mbi_pg_ff[pg] <= mbi_budget) mbi_prot(pg, 1);
    mbi_U();
}
static void mbi_install(void) {
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = mbi_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, &mbi_old_segv); sigaction(SIGBUS, &sa, &mbi_old_bus);
    struct sigaction st; memset(&st, 0, sizeof st); st.sa_sigaction = mbi_trap; st.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGTRAP, &st, NULL);
}
static mbi_a *mbi_addr(uint32_t k) {
    uint32_t h = (k * 2654435761u) >> (32 - MBI_AB);
    for (;;) { mbi_a *x = &mbi_t[h]; if (!x->k) { if (mbi_na >= (3u << MBI_AB) / 4u) return NULL; x->k = k; mbi_na++; return x; } if (x->k == k) return x; h = (h + 1u) & ((1u << MBI_AB) - 1u); }
}
/* the used heap blocks at the first check (replay start): header address, total, requested */
#define MBI_B0 400000u
static uint32_t (*mbi_b0)[3]; static uint32_t mbi_nb0;
static void mbi_walk0(const uint8_t *g) {
    mbi_b0 = malloc(MBI_B0 * sizeof *mbi_b0); if (!mbi_b0) return;
    uint32_t b = MBI_HEAP_LO;
    while (b + 16u < MBI_HEAP_HI && mbi_nb0 < MBI_B0) { uint32_t sz, rq; memcpy(&sz, g + b, 4); memcpy(&rq, g + b + 8, 4); const uint32_t tot = sz & ~1u; if (tot < 32u || b + tot > MBI_HEAP_HI) break;
        if (sz & 1u) { mbi_b0[mbi_nb0][0] = b; mbi_b0[mbi_nb0][1] = tot; mbi_b0[mbi_nb0][2] = rq; mbi_nb0++; } b += tot; }
}
static int mbi_in_b0(uint32_t b, uint32_t tot) {
    uint32_t lo = 0, hi = mbi_nb0; while (lo < hi) { uint32_t m = (lo + hi) / 2u; if (mbi_b0[m][0] < b) lo = m + 1u; else hi = m; }
    return lo < mbi_nb0 && mbi_b0[lo][0] == b && mbi_b0[lo][1] == tot;
}
#define MBI_NV 5
static const uint32_t mbi_va[MBI_NV] = { 0x193474Cu, 0x1AF1960u, 0x25EFE50u, 0x25F0020u, 0x25F02D8u };
static struct { uint32_t v[MBI_NV]; uint64_t n[MBI_NC], rec[MBI_NC]; } mbi_tp[256]; static uint32_t mbi_ntp;
static void mbi_dump(const uint8_t *g, uint32_t E) {
    FILE *f = fopen(mbi_out, "w"); if (!f) return;
    fprintf(f, "H calls %llu naddr %u E %08x fc %u frames %u funiq %llu trap_from %d trapn %u tframes %u budget %u faults %llu rowdrop %llu\n", (unsigned long long)mbi_ncalls, mbi_na, E, mbi_fc_now,
            mbi_nframes, (unsigned long long)mbi_funiq, (int)mbi_trap_from, mbi_trap_n, mbi_tframes, mbi_budget, (unsigned long long)mbi_nfault, (unsigned long long)mbi_nrow_drop);
    for (int c = 0; c < MBI_NC; c++) { fprintf(f, "C %d %llu %llu %llu %llu %llu", c, (unsigned long long)mbi_c[c].calls, (unsigned long long)mbi_c[c].words, (unsigned long long)mbi_c[c].bytes,
                                               (unsigned long long)mbi_c[c].runs, (unsigned long long)mbi_c[c].allok);
        for (int k = 0; k < MBI_NK; k++) fprintf(f, " %llu/%llu/%llu/%llu", (unsigned long long)mbi_c[c].kw[k], (unsigned long long)mbi_c[c].kchg[k], (unsigned long long)mbi_c[c].kmis[k], (unsigned long long)mbi_c[c].kfirst[k]);
        fprintf(f, "\n"); }
    for (uint32_t i = 0; i < (1u << MBI_AB); i++) { const mbi_a *x = &mbi_t[i]; if (!x->k) continue;
        fprintf(f, "A %08x %u", x->k & 0x0FFFFFFFu, x->k >> 28);
        for (int c = 0; c < MBI_NC; c++) fprintf(f, " %u/%u/%u", x->chk[c], x->chg[c], x->mis[c]);
        fprintf(f, " %u %u %u\n", x->first_fc, x->chg_fc, x->last_fc); }
    for (uint32_t i = 0; i < mbi_npg; i++) { const uint32_t p = mbi_pglist[i]; fprintf(f, "P %08x %u %u %u\n", MBI_WLO + (p << 12), mbi_pg_full[p], mbi_pg_cut[p], mbi_pg_nf[p]); }
    for (uint32_t i = 0; i < mbi_ntp; i++) { fprintf(f, "T %08x %08x %08x %08x %08x", mbi_tp[i].v[0], mbi_tp[i].v[1], mbi_tp[i].v[2], mbi_tp[i].v[3], mbi_tp[i].v[4]); for (int c = 0; c < MBI_NC; c++) fprintf(f, " %llu/%llu", (unsigned long long)mbi_tp[i].n[c], (unsigned long long)mbi_tp[i].rec[c]); fprintf(f, "\n"); }
    for (uint32_t i = 0; i < mbi_nw; i++) fprintf(f, "W %08x %06x %u %llu %u %u\n", mbi_wt[i].a, mbi_wt[i].fn, mbi_wt[i].page, (unsigned long long)mbi_wt[i].n, mbi_wt[i].first_fc, mbi_wt[i].last_fc);
    /* heap blocks (arena walk) that hold input bytes: user address, requested, total, tag, alive (same header address + size) at the first check */
    { uint32_t b = MBI_HEAP_LO; unsigned nb = 0;
      while (b + 16u < MBI_HEAP_HI && nb < 4000000u) { uint32_t sz, rq, tag; memcpy(&sz, g + b, 4); memcpy(&rq, g + b + 8, 4); memcpy(&tag, g + b + 12, 4); const uint32_t tot = sz & ~1u; if (tot < 32u || b + tot > MBI_HEAP_HI) break;
        nb++;
        if (sz & 1u) { int any = 0; for (uint32_t p = b >> 12; p <= (b + tot - 1u) >> 12 && !any; p++) if (mbi_pg_in[p - (MBI_WLO >> 12)]) for (uint32_t q = b + 16u; q < b + tot && !any; q++) any = mbi_isin(q);
          if (any) fprintf(f, "B %08x %x %x %08x %d\n", b + 16u, rq, tot, tag, mbi_in_b0(b, tot)); }
        b += tot; }
      fprintf(f, "H2 heapblocks %u end %08x b0 %u\n", nb, b, mbi_nb0); }
    fclose(f);
}
static void mbi_tuple(const mb_ent *e, const uint8_t *g, int cl) {
    uint32_t v[MBI_NV], r[MBI_NV]; int have = 1;
    for (int j = 0; j < MBI_NV; j++) { v[j] = rd32g(g, mbi_va[j]); const uint32_t key = (4u << 28) | mbi_va[j]; uint32_t lo = 0, hi = e->nin; r[j] = 0;
        while (lo < hi) { uint32_t m = (lo + hi) / 2u; if (e->in[m].a < key) lo = m + 1u; else hi = m; }
        if (lo < e->nin && e->in[lo].a == key) r[j] = e->in[lo].v; else have = 0; }
    uint32_t i; for (i = 0; i < mbi_ntp; i++) if (!memcmp(mbi_tp[i].v, v, sizeof v)) break;
    if (i == mbi_ntp) { if (mbi_ntp >= 256u) return; memcpy(mbi_tp[i].v, v, sizeof v); mbi_ntp++; }
    mbi_tp[i].n[cl]++; if (have && !memcmp(r, v, sizeof v)) mbi_tp[i].rec[cl]++;
}
static void mbi_frame(uint32_t fc) {   /* FrameCount moved: close the last trap frame, re-arm (or start / stop the trap window) */
    mbi_nframes++;
    if (mbi_active) {
        mbi_L();
        for (uint32_t i = 0; i < mbi_npg; i++) { const uint32_t p = mbi_pglist[i]; if (mbi_pg_ff[p] > mbi_budget) mbi_pg_cut[p]++; else mbi_pg_full[p]++; mbi_pg_ff[p] = 0; if (!mbi_pg_prot[p]) mbi_prot(p, 1); }
        mbi_tframes++;
        if (fc >= mbi_trap_from + mbi_trap_n || fc < mbi_trap_from) { mbi_active = 0; for (uint32_t i = 0; i < mbi_npg; i++) if (mbi_pg_prot[mbi_pglist[i]]) mbi_prot(mbi_pglist[i], 0); }
        mbi_U();
    } else if (mbi_trap_from != 0xFFFFFFFFu && fc >= mbi_trap_from && fc < mbi_trap_from + mbi_trap_n && !mbi_tframes) {
        mbi_L(); mbi_active = 1; for (uint32_t i = 0; i < mbi_npg; i++) { mbi_pg_ff[mbi_pglist[i]] = 0; mbi_prot(mbi_pglist[i], 1); } mbi_U();
    }
}
static uint32_t mbi_lastE;
static void mbi_atexit(void) { if (mbi_g) { mbi_L(); mbi_active = 0; for (uint32_t i = 0; i < mbi_npg; i++) if (mbi_pg_prot[mbi_pglist[i]]) mbi_prot(mbi_pglist[i], 0); mbi_U(); mbi_dump(mbi_g, mbi_lastE); } }
static void mbi_check(const mb_ent *e, const uint8_t *g, uint32_t E) {
    if (mbi_on < 0) { const char *v = getenv("SA2V_MBK_INP"); mbi_on = v && *v == '1'; mbi_out = getenv("SA2V_MBK_INP_OUT"); if (!mbi_out) mbi_out = "build/mbk_inp.txt";
        v = getenv("SA2V_MBK_INP_TRAP"); if (v) mbi_trap_from = (uint32_t)atoi(v); v = getenv("SA2V_MBK_INP_TRAPN"); if (v) mbi_trap_n = (uint32_t)atoi(v);
        v = getenv("SA2V_MBK_INP_BUDGET"); if (v) mbi_budget = (uint32_t)atoi(v);
        if (mbi_on) { mbi_g = (uint8_t *)g; mbi_walk0(g); atexit(mbi_atexit); if (mbi_trap_from != 0xFFFFFFFFu) mbi_install(); } }
    if (!mbi_on) return;
    mbi_lastE = E;
    const uint32_t fc = rd32g(g, MB_FC); mbi_fc_now = fc;
    if (fc != mbi_fc_last) { mbi_fc_last = fc; mbi_frame(fc); }
    const uint32_t rt = sa2v_mbake_ret; const int cl = rt == 0x493DE7u ? 0 : rt == 0x49348Du ? 1 : rt == 0x493406u ? 2 : rt == MB_RA_H2 ? 3 : 4;
    uint32_t h = (uint32_t)(((uintptr_t)e >> 4) * 2654435761u) >> (32 - MBI_SB); mbi_s *s;
    for (;; h = (h + 1u) & ((1u << MBI_SB) - 1u)) { s = &mbi_st[h]; if (!s->e || s->e == e) break; }
    int fresh = 0;
    if (s->e != e || s->n != e->nin) { free(s->last); s->e = e; s->n = e->nin; s->last = malloc(e->nin * 4u + 4u); fresh = 1; }   /* first check of this (re)bake: no change counted */
    uint32_t runs = 0, bytes = 0, prev_end = 0xFFFFFFFFu, kchg = 0, kmis = 0; int first = -1;
    for (uint32_t i = 0; i < e->nin; i++) {
        const uint32_t a = e->in[i].a & PK_ADDR_MASK, n = e->in[i].a >> 28, cur = pk_rdn(g, a, n); const int k = mbi_k(a);
        if (a != prev_end) runs++; prev_end = a + n; bytes += n; mbi_c[cl].kw[k]++;
        if (fresh) s->last[i] = cur;
        mbi_a *x = mbi_addr(e->in[i].a);
        if (x && !x->chk[0] && !x->chk[1] && !x->chk[2] && !x->chk[3] && !x->chk[4]) {
            x->first_fc = fc;
            if (a >= MBI_WLO && a + n <= MBI_WHI) for (uint32_t j = 0; j < n; j++) {
                const uint32_t b = a + j - MBI_WLO, pg = b >> 12; mbi_ib[b >> 3] |= (uint8_t)(1u << (b & 7u));
                if (!mbi_pg_in[pg]) { mbi_L(); mbi_pg_in[pg] = 1; mbi_pglist[mbi_npg++] = pg; if (mbi_active) mbi_prot(pg, 1); mbi_U(); } }
        }
        if (x) { x->chk[cl]++; x->last_fc = fc; if (x->fstamp != mbi_nframes) { x->fstamp = mbi_nframes; mbi_funiq++; } }
        if (cur != s->last[i]) { if (x) { x->chg[cl]++; x->chg_fc = fc; } s->last[i] = cur; kchg |= 1u << k; }
        if (cur != e->in[i].v) { if (x) x->mis[cl]++; kmis |= 1u << k; if (first < 0) first = k; }
    }
    for (int k = 0; k < MBI_NK; k++) { if (kchg >> k & 1u) mbi_c[cl].kchg[k]++; if (kmis >> k & 1u) mbi_c[cl].kmis[k]++; }
    if (first >= 0) mbi_c[cl].kfirst[first]++; else mbi_c[cl].allok++;
    mbi_tuple(e, g, cl);
    mbi_c[cl].calls++; mbi_c[cl].words += e->nin; mbi_c[cl].bytes += bytes; mbi_c[cl].runs += runs;
    mbi_ncalls++;
    if ((mbi_ncalls & 8191u) == 0) mbi_dump(g, E);
}
