/* ==== end of the generated section ==== */

/* ---- tools/n41c9b0/tail.c: the entries, the key, the verify engine, the NE 41c9b0 line (hand-written) ---- */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
int sa2v_ne_41c9b0;   /* run.cfg ne_41c9b0= (main.c) / host env SA2V_NE_41C9B0: 0 translated (default), 1 native, 2 verify */
static uint32_t n41_calls[3];   /* calls in mode 1 / 2 / through sa2v_41c9b0() (statistics, main thread) */
static uint32_t n41_flag[2];    /* of those: cache flag [0x93BEB3] 0 (draw at once: the queued deformed models) / 1 (cache build or hit) */

static __attribute__((noinline)) void n41_nat(u8 *s, u8 *g) { MARK(0x41C9B0u); n41_flag[g[0x0093BEB3u] != 0]++; body_41c9b0(s, g, 0x41C9B0u, 0); }
static __attribute__((noinline)) void n41_nat_rec(u8 *s, u8 *g) { MARK(0x41C9B0u); n41_flag[g[0x0093BEB3u] != 0]++; body_41c9b0(s, g, 0x41C9B0u, 1); }

/* ---- verify (ne_41c9b0=2): callee-boundary lockstep of the native (real callees, recorded) and the translated copy (replayed) ----
 * Tracked memory = regions: 0 the stack window [E-0x800, E+0x10) (E = ESP at entry, at the return address), 1 the staging globals
 * [1933EF8, 1933F60), 2 the TEB's SEH head fs:[0] (0x421030 / 0x4225D0 link and unlink their frames), 3 the staging-buffer window
 * [vb + c0, vb + c0 + 32 * size + 64) (vb = [1933EF8], c0 = [1933F0C] at entry; a vertex writes at most 32 bytes and takes at least
 * one list byte), 4.. the heap blocks the call obtains (registered after the callee that returns them, see nv_post_reg).
 * A record per callee call of the native: target, the eight registers (ESP = the return-address slot), SW, CW, the memory hash before
 * it (all regions registered so far; region 3 only up to the cursor), the registers / SW / CW after it, and for a callee that must not
 * run twice (heap, map, draw, list) an image of every region but 3 after it (region 3 is written only by the body and 0x41BC60).
 * Re-run in the replay (deterministic on tracked memory, writes only tracked memory): 0x41BC60, 0x7AB860 (nv_rerun_va). */
enum { NV_STK_LO = 0x800, NV_STK_HI = 0x10, NV_GLB = 0x01933EF8u, NV_GLBN = 0x68, NV_MAXR = 256, NV_VBMAX = 0x200000 };
typedef struct { uint32_t a, n; } nv_reg;
typedef struct {
    uint32_t va, r[8], o[8], img, nrb, nra, vbc;   /* vbc: the staging cursor ([1933F0C]) at the call (region 3's hashed length) */
    uint32_t dimg, dpost;                          /* host debug (SA2V_N41_DBG=1): offsets of the full pre-call / post-call images in nv_dbgi */
    uint16_t sw, cw, osw, ocw;
    uint64_t h;
    uint8_t rerun;
} nv_rec;
static nv_reg nv_r[NV_MAXR]; static uint32_t nv_nr, nv_vb0, nv_c0, nv_over;
static nv_rec *nv_rec_p; static uint32_t nv_rn, nv_rcap, nv_rp;
static u8 *nv_img; static uint32_t nv_in, nv_icap;
static int nv_busy;
#if !defined(__arm__)
static void *nv_grow(void *p, uint32_t *cap, uint32_t need, uint32_t el);
static int nv_dbg; static u8 *nv_dbgi; static uint32_t nv_dn, nv_dcap;
static uint32_t nv_rlen(uint32_t i, uint32_t vbc);
static void nv_dbg_save(nv_rec *r, const u8 *g, int post) {
    uint32_t t = 0; for (uint32_t i = 0; i < nv_nr; i++) t += nv_rlen(i, r->vbc);
    u8 *p = nv_grow(nv_dbgi, &nv_dcap, nv_dn + t, 1); if (!p) return; nv_dbgi = p; if (post) r->dpost = nv_dn; else r->dimg = nv_dn;
    for (uint32_t i = 0; i < nv_nr; i++) { const uint32_t n = nv_rlen(i, r->vbc); memcpy(nv_dbgi + nv_dn, g + nv_r[i].a, n); nv_dn += n; }
}
static void nv_dbg_cmp(const nv_rec *r, const u8 *g, uint32_t k, int post) {
    const u8 *p = nv_dbgi + (post ? r->dpost : r->dimg);
    for (uint32_t i = 0; i < nv_nr; i++) {
        const uint32_t n = nv_rlen(i, r->vbc);
        for (uint32_t o = 0; o < n; o += 4) if (rd32(p + o) != rd32(g + nv_r[i].a + o)) {
            fprintf(stderr, "N41DBG %s call #%u va %06x: region %u [%08x] native %08x translated %08x (region base %08x len %x)\n", post ? "after" : "before", (unsigned)k, (unsigned)r->va, (unsigned)i,
                    (unsigned)(nv_r[i].a + o), (unsigned)rd32(p + o), (unsigned)rd32(g + nv_r[i].a + o), (unsigned)nv_r[i].a, (unsigned)n);
            for (uint32_t q = 0; q <= k; q++) fprintf(stderr, "   rec %u va %06x nrb %u nra %u rerun %d\n", (unsigned)q, (unsigned)nv_rec_p[q].va, (unsigned)nv_rec_p[q].nrb, (unsigned)nv_rec_p[q].nra, nv_rec_p[q].rerun);
            for (uint32_t q = 0; q < nv_nr; q++) fprintf(stderr, "   region %u %08x +%x\n", (unsigned)q, (unsigned)nv_r[q].a, (unsigned)nv_r[q].n);
            return;
        }
        p += n;
    }
}
#endif
static jmp_buf nv_jb;
static uint32_t nv_ver, nv_mism, nv_skip, nv_desync, nv_mfield, nv_first_call = 0xFFFFFFFFu, nv_first_f, nv_first_k, nv_deadst,
                nv_rerun, nv_stub, nv_cur_mism, nv_maxrec, nv_maxblk;
static const char *const nv_fname[8] = {"call-target", "call-regs", "call-sw", "call-mem", "rerun-out", "end-regs", "end-sw", "end-mem"};
static void nv_note(int f, uint32_t k) {
    nv_mfield |= 1u << f;
    if (!nv_cur_mism) { nv_cur_mism = 1; if (nv_first_call == 0xFFFFFFFFu) { nv_first_call = nv_ver; nv_first_f = (uint32_t)f; nv_first_k = k; } }
}
static void nv_add(uint32_t a, uint32_t n) {
    n = (n + 3u) & ~3u;
    if (!a || !n) return;
    if (n > 0x100000u || a < 0x10000u || a > 0xFFFFFFFFu - n) { nv_over = 1; return; }
    for (uint32_t i = 4; i < nv_nr; i++) if (nv_r[i].a == a && nv_r[i].n >= n) return;   /* (entries never change: records hash by index) */
    if (nv_nr >= NV_MAXR) { nv_over = 1; return; }
    nv_r[nv_nr].a = a; nv_r[nv_nr].n = n; nv_nr++;
    if (nv_nr > nv_maxblk) nv_maxblk = nv_nr;
}
static inline uint64_t nv_h(uint64_t h, const u8 *p, uint32_t n) {   /* n: a multiple of 4 */
    for (uint32_t i = 0; i < n; i += 4) { h ^= rd32(p + i); h *= 0x100000001B3ull; h ^= h >> 29; }
    return h;
}
static uint32_t nv_rlen(uint32_t i, uint32_t vbc) {   /* region 3 is hashed up to the cursor */
    const uint32_t n = nv_r[i].n;
    return i == 3 && vbc - nv_c0 <= n ? (vbc - nv_c0 + 3u) & ~3u : n;
}
static uint64_t nv_hash(const u8 *g, uint32_t vbc) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < nv_nr; i++) { h = nv_h(h, g + nv_r[i].a, nv_rlen(i, vbc)); h ^= i; }
    return h;
}
static void *nv_grow(void *p, uint32_t *cap, uint32_t need, uint32_t el) {
    if (need <= *cap) return p;
    uint32_t c = *cap ? *cap : 1024u; while (c < need) c *= 2u;
    if ((uint64_t)c * el > 64u * 1024u * 1024u) return NULL;
    void *q = realloc(p, (size_t)c * el); if (q) *cap = c; return q;
}
static uint32_t nv_imgsize(void) { uint32_t t = 0; for (uint32_t i = 0; i < nv_nr; i++) if (i != 3) t += nv_r[i].n; return t; }
static void nv_save(const u8 *g, u8 *d) { for (uint32_t i = 0; i < nv_nr; i++) if (i != 3) { memcpy(d, g + nv_r[i].a, nv_r[i].n); d += nv_r[i].n; } }
static void nv_load(u8 *g, const u8 *d) { for (uint32_t i = 0; i < nv_nr; i++) if (i != 3) { memcpy(g + nv_r[i].a, d, nv_r[i].n); d += nv_r[i].n; } }
static const unsigned nv_ro[8] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
/* heap blocks a callee hands back (E: ESP at the call = the return-address slot, arguments above it) */
static void nv_post_reg(const u8 *s, const u8 *g, uint32_t va, uint32_t a0) {   /* a0: the first argument, read BEFORE the call (MSVC
                                                                                   callees reuse their argument slots as locals) */
    const uint32_t eax = rd32(s + N_EAX);
    switch (va) {
    case 0x421030u: nv_add(rd32(g + a0), 4); nv_add(rd32(g + a0 + 0x14u), 0x24); break;   /* list ctor: proxy (1 dword), head node */
    case 0x422590u: nv_add(eax, 0x24); break;                                             /* node: next, prev, 7-dword element */
    case 0x7a4b64u: nv_add(eax, a0); break;                                               /* operator new(size) */
    case 0x4210a0u: nv_add(eax, 0x20); if (eax) nv_add(rd32(g + eax + 0x14u), 0x24); break;   /* map value: a list (proxy, head) + [+1Ch] */
    case 0x41be30u: {                                                                     /* element (desc, flag): its vertex array */
        const uint32_t d = a0, c = rd32(g + d + 0x0Cu), st = rd32(g + d + 0x10u);   /* desc +0Ch count, +10h stride, +14h data */
        const uint64_t n = (uint64_t)(c ? c : 1u) * st;   /* (a strip join copies one vertex of it even when the count is 0) */
        if (n && n <= 0x100000u) nv_add(rd32(g + d + 0x14u), (uint32_t)n);
        break; }
    default: break;
    }
}
/* re-run in the replay: 0x41BC60 (reads the UV array and the staging globals), 0x7AB860 (memcpy between tracked blocks). Not 0x421240:
 * the map lookup walks the tree at 0x1AF10C4, which the native's later insert (0x4210A0) has changed by the time the replay runs */
static int nv_rerun_va(uint32_t va) { return va == 0x41bc60u || va == 0x7ab860u; }
/* the native's side: the real callee, recorded */
static void n41_rec_call(u8 *s, u8 *g, uint32_t va, gfn *fn) {
    if (nv_over) { fn(s, va, g); return; }
    nv_rec *nr = nv_grow(nv_rec_p, &nv_rcap, nv_rn + 1u, sizeof(nv_rec));
    if (!nr) { nv_over = 1; fn(s, va, g); return; }
    nv_rec_p = nr; nv_rec *r = &nv_rec_p[nv_rn++];
    r->va = va; for (int i = 0; i < 8; i++) r->r[i] = rd32(s + nv_ro[i]);
    memcpy(&r->sw, s + N_SW, 2); memcpy(&r->cw, s + N_CW, 2);
    r->vbc = rd32(g + 0x01933F0Cu); r->nrb = nv_nr; r->h = nv_hash(g, r->vbc);
    const uint32_t a0 = rd32(g + r->r[7] + 4u);
#if !defined(__arm__)
    if (nv_dbg) nv_dbg_save(r, g, 0);
#endif
    fn(s, va, g);
    for (int i = 0; i < 8; i++) r->o[i] = rd32(s + nv_ro[i]);
    memcpy(&r->osw, s + N_SW, 2); memcpy(&r->ocw, s + N_CW, 2);
    nv_post_reg(s, g, va, a0);
#if !defined(__arm__)
    if (nv_dbg) nv_dbg_save(r, g, 1);
#endif
    r->nra = nv_nr; r->rerun = (uint8_t)nv_rerun_va(va); r->img = nv_in;
    if (!r->rerun) {
        const uint32_t n = nv_imgsize();
        u8 *ni = nv_grow(nv_img, &nv_icap, nv_in + n, 1);
        if (!ni) { nv_over = 1; return; }
        nv_img = ni; nv_save(g, nv_img + nv_in); nv_in += n;
    }
}
/* the translated copy's side: v41_X */
static void *nv_replay(u8 *s, u8 *g, uint32_t va, gfn *fn) {
    if (nv_rp >= nv_rn || nv_rec_p[nv_rp].va != va) { nv_note(0, nv_rp); longjmp(nv_jb, 1); }
    const uint32_t k = nv_rp++; const nv_rec *r = &nv_rec_p[k];
    for (int i = 0; i < 8; i++) if (rd32(s + nv_ro[i]) != r->r[i]) { nv_note(1, k); break; }
    { uint16_t sw, cw; memcpy(&sw, s + N_SW, 2); memcpy(&cw, s + N_CW, 2); if (sw != r->sw || cw != r->cw) nv_note(2, k); }
    nv_nr = r->nrb;
    if (nv_hash(g, r->vbc) != r->h) {
        nv_note(3, k);
#if !defined(__arm__)
        if (nv_dbg) nv_dbg_cmp(r, g, k, 0);
#endif
    }
    if (r->rerun) {
        nv_rerun++;
        fn(s, va, g);
        for (int i = 0; i < 8; i++) if (rd32(s + nv_ro[i]) != r->o[i]) { nv_note(4, k); break; }
#if !defined(__arm__)
        if (nv_dbg) { nv_nr = r->nra; nv_dbg_cmp(r, g, k, 1); }
#endif
    } else {
        nv_stub++;
        for (int i = 0; i < 8; i++) wr32(s + nv_ro[i], r->o[i]);
        memcpy(s + N_SW, &r->osw, 2); memcpy(s + N_CW, &r->ocw, 2);
        nv_nr = r->nra; nv_load(g, nv_img + r->img);
    }
    nv_nr = r->nra;
    return g;
}
#define V41(va) void *v41_##va(void *st, uint32_t pc, void *mem) { (void)pc; return nv_replay((u8 *)st, (u8 *)mem, 0x##va##u, sub_##va); }
V41(41c8a0) V41(421030) V41(41bc60) V41(41be30) V41(422590) V41(4225d0) V41(41c070) V41(421240)
V41(7a7e65) V41(7a4b64) V41(7ab860) V41(7a613f) V41(7a5974) V41(4210a0) V41(70a520) V41(423920)
enum { NV_CPU = 32 + 2 + 2 + 20 };
static void nv_cpu_get(u8 *o, const u8 *s) {
    for (int i = 0; i < 8; i++) memcpy(o + 4 * i, s + nv_ro[i], 4);
    memcpy(o + 32, s + N_SW, 2); memcpy(o + 34, s + N_CW, 2); memcpy(o + 36, s + N_SWF, 20);
}
static void nv_cpu_put(u8 *s, const u8 *o) {
    for (int i = 0; i < 8; i++) memcpy(s + nv_ro[i], o + 4 * i, 4);
    memcpy(s + N_SW, o + 32, 2); memcpy(s + N_CW, o + 34, 2); memcpy(s + N_SWF, o + 36, 20);
}
static u8 *nv_fin; static uint32_t nv_fcap;   /* the native's final image of every region (region 3 whole) */
static void nv_save_all(const u8 *g, u8 *d) { for (uint32_t i = 0; i < nv_nr; i++) { memcpy(d, g + nv_r[i].a, nv_r[i].n); d += nv_r[i].n; } }
static void nv_load_all(u8 *g, const u8 *d) { for (uint32_t i = 0; i < nv_nr; i++) { memcpy(g + nv_r[i].a, d, nv_r[i].n); d += nv_r[i].n; } }
static uint32_t nv_allsize(void) { uint32_t t = 0; for (uint32_t i = 0; i < nv_nr; i++) t += nv_r[i].n; return t; }
#if !defined(__arm__)
static int nv_mut;   /* host-only mutants (SA2V_N41_MUT): 1 a staging-buffer byte, 2 EAX, 3 a frame byte of the native's result (each must be caught) */
#endif
static __attribute__((noinline)) void *n41_verify(u8 *s, uint32_t pc, u8 *g) {
    const uint32_t E = rd32(s + N_ESP), size = rd32(g + E + 8u), vb = rd32(g + 0x01933EF8u), c0 = rd32(g + 0x01933F0Cu);
    const uint32_t vbn = size <= (NV_VBMAX - 64u) / 32u ? 32u * size + 64u : 0u;
    if (__atomic_exchange_n(&nv_busy, 1, __ATOMIC_ACQUIRE)) { nv_skip++; n41_nat(s, g); return g; }
    if (E < 0x10000u + NV_STK_LO || E > 0xFFFF0000u || !vbn || vb + c0 < 0x10000u || vb + c0 > 0xFFFFFFFFu - vbn) {
        nv_skip++; n41_nat(s, g); __atomic_store_n(&nv_busy, 0, __ATOMIC_RELEASE); return g;
    }
    nv_nr = 4; nv_over = 0; nv_rn = 0; nv_in = 0; nv_vb0 = vb; nv_c0 = c0;
#if !defined(__arm__)
    nv_dn = 0;
#endif
    nv_r[0].a = E - NV_STK_LO; nv_r[0].n = NV_STK_LO + NV_STK_HI;
    nv_r[1].a = NV_GLB; nv_r[1].n = NV_GLBN;
    nv_r[2].a = rd32(s + N_FSB); nv_r[2].n = 4;
    nv_r[3].a = vb + c0; nv_r[3].n = vbn;
    /* the state before: CPU block, regions 0..3 */
    u8 cpu0[NV_CPU], cpun[NV_CPU], cput[NV_CPU], st0[64];
    nv_cpu_get(cpu0, s); for (int i = 0; i < 8; i++) memcpy(st0 + 8 * i, s + N_ST0 + N_STS * i, 8);
    static u8 *pre; static uint32_t pcap;
    { u8 *p = nv_grow(pre, &pcap, nv_allsize(), 1); if (!p) { nv_skip++; n41_nat(s, g); __atomic_store_n(&nv_busy, 0, __ATOMIC_RELEASE); return g; } pre = p; }
    nv_save_all(g, pre);
    /* 1. the native, real callees, recorded */
    n41_nat_rec(s, g);
    if (nv_over) { nv_skip++; __atomic_store_n(&nv_busy, 0, __ATOMIC_RELEASE); return g; }   /* record too big: the native's result stands */
    nv_cpu_get(cpun, s);
#if !defined(__arm__)
    if (nv_mut == 1) g[vb + c0] ^= 1u; else if (nv_mut == 2) cpun[0] ^= 1u; else if (nv_mut == 3) g[E - 0x40u] ^= 1u;
#endif
    const uint32_t nfin = nv_nr;
    uint64_t hf[NV_MAXR];
    for (uint32_t i = 0; i < nfin; i++) hf[i] = nv_h(0, g + nv_r[i].a, nv_r[i].n);
    { u8 *f = nv_grow(nv_fin, &nv_fcap, nv_allsize(), 1); if (!f) { nv_skip++; __atomic_store_n(&nv_busy, 0, __ATOMIC_RELEASE); return g; } nv_fin = f; }
    nv_save_all(g, nv_fin);
    /* 2. back to the state before (regions 0..3; the heap blocks get their contents from the replayed callees), the translated copy */
    nv_nr = 4; nv_load_all(g, pre);
    nv_cpu_put(s, cpu0); for (int i = 0; i < 8; i++) memcpy(s + N_ST0 + N_STS * i, st0 + 8 * i, 8);
    nv_rp = 0; nv_cur_mism = 0; nv_ver++;
    if (nv_rn > nv_maxrec) nv_maxrec = nv_rn;
    if (!setjmp(nv_jb)) {
        vsx_41c9b0(s, pc, g);
        if (nv_rp != nv_rn) nv_note(0, nv_rp);
        nv_cpu_get(cput, s);
        cput[37] = cpun[37]; cput[41] = cpun[41]; cput[43] = cpun[43];   /* the C0 / C2 / C3 flag bytes: not compared (no FCOM here) */
        if (memcmp(cput, cpun, 32)) nv_note(5, nv_rn);
        else if (memcmp(cput + 32, cpun + 32, NV_CPU - 32)) nv_note(6, nv_rn);
        nv_nr = nfin;
        for (uint32_t i = 0; i < nfin; i++) if (nv_h(0, g + nv_r[i].a, nv_r[i].n) != hf[i]) { nv_note(7, i); break; }
        { u8 stt[64]; for (int i = 0; i < 8; i++) memcpy(stt + 8 * i, s + N_ST0 + N_STS * i, 8); if (memcmp(stt, st0, 64)) nv_deadst++; }
    } else nv_desync++;
    if (nv_cur_mism) nv_mism++;
    /* 3. the native's result back (the game continues with it) */
    nv_nr = nfin; nv_load_all(g, nv_fin); nv_cpu_put(s, cpun);
    __atomic_store_n(&nv_busy, 0, __ATOMIC_RELEASE);
    return g;
}

/* ---- the NE 41c9b0 line (Vita: main.c's cpu_callback_line every 4096 verify / 65536 native calls; host: stderr every 1024 calls) ---- */
void (*sa2v_n41_log)(const char *);
int sa2v_n41_line(char *b, int cap) {
    if (!sa2v_ne_41c9b0 && !n41_calls[2]) return 0;
    char ff[96] = "";
    if (nv_first_call != 0xFFFFFFFFu) snprintf(ff, sizeof ff, " first: %s (#%u) at verified call %u", nv_fname[nv_first_f], (unsigned)nv_first_k, (unsigned)nv_first_call);
    return snprintf(b, (size_t)cap, "NE 41c9b0 mode %d calls native %u verify %u api %u (flag 0 %u flag 1 %u) | verified %u mismatches %u fields 0x%x%s | skipped %u desync %u | callees re-run %u replayed %u | max rec %u regions %u deadST %u",
        sa2v_ne_41c9b0, (unsigned)n41_calls[0], (unsigned)n41_calls[1], (unsigned)n41_calls[2], (unsigned)n41_flag[0], (unsigned)n41_flag[1], (unsigned)nv_ver, (unsigned)nv_mism, (unsigned)nv_mfield, ff,
        (unsigned)nv_skip, (unsigned)nv_desync, (unsigned)nv_rerun, (unsigned)nv_stub, (unsigned)nv_maxrec, (unsigned)nv_maxblk, (unsigned)nv_deadst);
}
static __attribute__((noinline, cold)) void n41_periodic(void) {
    char b[400];
    if (sa2v_n41_line(b, sizeof b) <= 0) return;
#if !defined(__arm__)
    fprintf(stderr, "%s\n", b);
#else
    if (sa2v_n41_log) sa2v_n41_log(b);
#endif
}
#if !defined(__arm__)
static void n41_exit_dump(void) { n41_periodic(); }
__attribute__((constructor)) static void n41_env(void) {
    const char *e = getenv("SA2V_NE_41C9B0"); if (e) sa2v_ne_41c9b0 = atoi(e);
    e = getenv("SA2V_N41_MUT"); if (e) nv_mut = atoi(e);
    e = getenv("SA2V_N41_DBG"); if (e) nv_dbg = atoi(e);
    if (sa2v_ne_41c9b0) atexit(n41_exit_dump);
}
#endif

/* ---- the guest entry: every caller of 0x41C9B0 (the translated / x86c 0x42BED0, sa2v_chunkdraw.c's dcall) reaches it through
 * this symbol; the translated body is linked renamed tsx_41c9b0 (CMake sa2v_tsx_gen; host: tools/n41c9b0/run.sh's patch). Main thread only. */
#if !defined(__arm__)
/* host timing (SA2V_N41_TIME=1): inclusive ns per call by cache flag, for the key's path (0 translated, 1 native); N41TIME line every 1024 calls */
#include <time.h>
static int nt_on = -1; static double nt_ns[2]; static uint32_t nt_n[2];
static __attribute__((noinline)) void *n41_timed(void *state, uint32_t pc, void *memory, int m) {
    const int f = ((u8 *)memory)[0x0093BEB3u] != 0;
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    void *r;
    if (m == 1) { n41_nat((u8 *)state, (u8 *)memory); r = memory; } else r = tsx_41c9b0(state, pc, memory);
    clock_gettime(CLOCK_MONOTONIC, &b);
    nt_ns[f] += (b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec); nt_n[f]++;
    if (((nt_n[0] + nt_n[1]) & 0x3FFu) == 0)
        fprintf(stderr, "N41TIME key %d flag0 %u calls %.0f ns/call | flag1 %u calls %.0f ns/call\n", m, (unsigned)nt_n[0], nt_n[0] ? nt_ns[0] / nt_n[0] : 0.0,
                (unsigned)nt_n[1], nt_n[1] ? nt_ns[1] / nt_n[1] : 0.0);
    return r;
}
#endif
void *sub_41c9b0(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_ne_41c9b0;
#if !defined(__arm__)
    if (nt_on < 0) nt_on = getenv("SA2V_N41_TIME") != NULL;
    if (nt_on && m != 2) return n41_timed(state, pc, memory, m);
#endif
    if (__builtin_expect(!m, 1)) return tsx_41c9b0(state, pc, memory);
    if (m == 2) {
#if defined(__arm__)
        if (__builtin_expect((++n41_calls[1] & 0xFFFu) == 0, 0)) n41_periodic();
#else
        if (__builtin_expect((++n41_calls[1] & 0x3FFu) == 0, 0)) n41_periodic();
#endif
        return n41_verify((u8 *)state, pc, (u8 *)memory);
    }
#if defined(__arm__)
    if (__builtin_expect((++n41_calls[0] & 0xFFFFu) == 0, 0)) n41_periodic();
#else
    if (__builtin_expect((++n41_calls[0] & 0x3FFu) == 0, 0)) n41_periodic();   /* (the host harness leaves through _exit) */
#endif
    n41_nat((u8 *)state, (u8 *)memory);
    return memory;
}

/* ---- plain C entry for other natives (gc_direct's deformed-model path):
 *   uint32_t sa2v_41c9b0(uint8_t *s, uint8_t *g, uint32_t list, uint32_t size, uint32_t ret_va)
 * s = the guest CPU state (remill State), g = guest memory base. Does exactly what the guest sequence
 *   push size; push list; call 0x41C9B0 (return address ret_va); add esp, 8
 * does: [ESP-4] = size, [ESP-8] = list, [ESP-12] = ret_va are written, the native body runs (every callee through the guest stack as
 * the guest calls it), and ESP is back at its value on entry. EAX..EDI, SW / CW are as the guest function leaves them (EBX, EBP, ESI,
 * EDI = their values on entry; EAX / ECX / EDX = the last callee's, as the guest's). Returns EAX. The caller must have its live
 * registers in the state (they are read from it) and must not keep guest-memory values cached across the call (it draws, allocates
 * and frees through guest code). Main thread only. ne_41c9b0=2 runs the verify path here too (so a gc_direct verify run checks these
 * calls); any other key value runs the native (the key gates the guest symbol, not this entry). */
uint32_t sa2v_41c9b0(uint8_t *s, uint8_t *g, uint32_t list, uint32_t size, uint32_t ret_va) {
    const uint32_t e0 = rd32(s + N_ESP);
    wr32(g + e0 - 4u, size); wr32(g + e0 - 8u, list); wr32(g + e0 - 12u, ret_va);
    wr32(s + N_ESP, e0 - 12u);
    n41_calls[2]++;
    if (sa2v_ne_41c9b0 == 2) n41_verify(s, 0x41C9B0u, g); else n41_nat(s, g);
    wr32(s + N_ESP, rd32(s + N_ESP) + 8u);   /* the caller's add esp, 8 (the body's ret popped the return address) */
    return rd32(s + N_EAX);
}
