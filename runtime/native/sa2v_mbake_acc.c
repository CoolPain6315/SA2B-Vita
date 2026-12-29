/* sa2v_mbake_acc.c: HOST ONLY research tool (ce60-mbake, docs/MBAKE_DESIGN_20261205.md s.4): word-exact read / write census of the model
 * draw 0x42BED0 per (caller class, model), for the model bake's key and replay design. Not in the Vita build (no CMake / Makefile entry):
 * linked into the host harness through OW_MODS (tools/mbake/build_host.sh).
 *
 * SA2V_MBK_ACC=1: for sampled calls (calls 2..4 of each model, then every 150th, at most 8 per model and SA2V_MBK_ACC_MAX in all, default
 * 3000) every guest page 0x400000..0x0A000000 except the main stack is protected for the duration of 0x42BED0; each main-thread fault
 * records the word (read or write) and the instruction is stepped once (TF) with the page open (tools/threecore/census.c's method).
 * After the call: the value of each written word is noted; per model the words whose written value differs between samples are counted.
 * Report (MBKA lines) every 400 display passes: per model the reads by region and the writes; the union of words read outside the model's
 * own data with the number of models reading them (the key candidates), and the written words. */
#if !defined(__vita__)
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

#define W_LO 0x00400000u
#define W_HI 0x0A000000u
#define NPAGE ((W_HI - W_LO) >> 12)
static uint8_t *G; static int on = -1, trap_ready, trap_on; static pthread_t main_th; static uint32_t st_lo, st_hi;
static unsigned long long nfault, nstep, nother, ncalls_traced;
static unsigned maxcalls = 3000;
/* per-call word set */
#define WS_BITS 16
static uint32_t ws_a[1u << WS_BITS], ws_v[1u << WS_BITS]; static uint8_t ws_f[1u << WS_BITS];   /* f: 1 read, 2 write, 4 the first access was a read (upward-exposed), ws_v = its value */ static uint32_t ws_list[1u << WS_BITS]; static unsigned ws_n, ws_lost;
static void ws_add(uint32_t a, int f) {
    uint32_t h = (a >> 2) * 2654435761u >> (32 - WS_BITS);
    for (unsigned k = 0; k < (1u << WS_BITS); k++, h = (h + 1) & ((1u << WS_BITS) - 1)) {
        if (ws_a[h] == a) { ws_f[h] |= (uint8_t)f; return; }
        if (!ws_a[h]) { if (ws_n >= (1u << WS_BITS) / 2) { ws_lost++; return; } ws_a[h] = a; ws_f[h] = (uint8_t)(f | (f == 1 ? 4 : 0)); ws_list[ws_n++] = h;
            if (f == 1) memcpy(&ws_v[h], G + a, 4); return; }   /* (the page is open: on_segv calls this after opening it) */
    }
}
/* post-call liveness (SA2V_MBK_ACC_POST=1): after a sampled call, the words it wrote are watched (their pages trapped) until the END of the next
 * 0x42BED0 call: per word the first access by anyone (read = the written value is live, write = dead), or none */
#define PW_BITS 12
static uint32_t pw_a[1u << PW_BITS]; static uint8_t pw_s[1u << PW_BITS]; static unsigned pw_n; static int post_on, post_want = -1;
static uint32_t pw_pages[1024]; static unsigned pw_np;
static int pw_find(uint32_t a, int make) {
    uint32_t h = (a >> 2) * 2654435761u >> (32 - PW_BITS);
    for (unsigned k = 0; k < (1u << PW_BITS); k++, h = (h + 1) & ((1u << PW_BITS) - 1)) {
        if (pw_a[h] == a) return (int)h;
        if (!pw_a[h]) { if (!make || pw_n >= (1u << PW_BITS) / 2) return -1; pw_a[h] = a; pw_s[h] = 0; pw_n++; return (int)h; }
    }
    return -1;
}
/* aggregate per address: read-first / write-first / untouched */
#define PA_BITS 14
static uint32_t pa_a[1u << PA_BITS], pa_n[1u << PA_BITS][3];
static void pa_add(uint32_t a, int st) {
    uint32_t h = (a >> 2) * 2654435761u >> (32 - PA_BITS);
    for (unsigned k = 0; k < (1u << PA_BITS); k++, h = (h + 1) & ((1u << PA_BITS) - 1)) {
        if (pa_a[h] == a) { pa_n[h][st]++; return; }
        if (!pa_a[h]) { pa_a[h] = a; pa_n[h][st] = 1; return; }
    }
}
static __thread int step_pg = -1;
static void pprot(uint32_t pg, int prot) { mprotect(G + W_LO + ((size_t)pg << 12), 4096, prot); }
static struct sigaction old_segv, old_bus;
static void on_trap(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; (void)sig; (void)si;
    uc->uc_mcontext->__ss.__rflags &= ~0x100ull;
    if (step_pg >= 0) { const uint32_t pg = (uint32_t)step_pg; step_pg = -1; if (trap_on) pprot(pg, PROT_NONE); }
}
static void on_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; const uintptr_t a = (uintptr_t)si->si_addr;
    if (G && trap_on && a >= (uintptr_t)G + W_LO && a < (uintptr_t)G + W_HI) {
        const uint32_t ga = (uint32_t)(a - (uintptr_t)G), pg = (ga - W_LO) >> 12;
        const int wr = (uc->uc_mcontext->__es.__err & 2) != 0;
        nfault++;
        pprot(pg, PROT_READ | PROT_WRITE);
        if (!pthread_equal(pthread_self(), main_th)) nother++;
        if (trap_on == 2) { const int h = pw_find(ga & ~3u, 0); if (h >= 0 && !pw_s[h]) pw_s[h] = wr ? 2 : 1; }
        else if (!pthread_equal(pthread_self(), main_th)) { }
        else ws_add(ga & ~3u, wr ? 2 : 1);
        nstep++; step_pg = (int)pg; uc->uc_mcontext->__ss.__rflags |= 0x100; return;
    }
    struct sigaction *o = sig == SIGSEGV ? &old_segv : &old_bus;
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, ucv); else { signal(sig, SIG_DFL); raise(sig); }
}

/* per-model aggregate */
#define MD_N 1024u
typedef struct { uint32_t cls, model, calls, sampled, nr_img, nr_data, nr_heap, nw, nw_var, nr_var, lo, hi; } mdl;
static mdl md[MD_N]; static unsigned nmd;
/* per (model index, word): first written value, flags */
#define MW_BITS 18
typedef struct { uint32_t a; uint16_t m; uint8_t f, var; uint32_t v, vs[4]; uint8_t nv; } mw;
static mw mws[1u << MW_BITS]; static unsigned mw_n, mw_lost;
static mw *mw_get(unsigned mi, uint32_t a) {
    uint32_t h = ((a >> 2) * 2654435761u ^ mi * 40503u) >> (32 - MW_BITS);
    for (unsigned k = 0; k < (1u << MW_BITS); k++, h = (h + 1) & ((1u << MW_BITS) - 1)) {
        mw *e = &mws[h];
        if (e->f && e->a == a && e->m == mi) return e;
        if (!e->f) { if (mw_n >= (1u << MW_BITS) * 3u / 4u) { mw_lost++; return NULL; } e->a = a; e->m = (uint16_t)mi; mw_n++; return e; }
    }
    return NULL;
}
/* union of read words outside the image (data / bss / heap) over all models: how many models read it */
#define RU_BITS 20
static uint32_t ru_a[1u << RU_BITS], ru_n[1u << RU_BITS], ru_cnt; static uint8_t ru_w[1u << RU_BITS];
static void ru_add(uint32_t a, int w) {
    uint32_t h = (a >> 2) * 2654435761u >> (32 - RU_BITS);
    for (unsigned k = 0; k < (1u << RU_BITS); k++, h = (h + 1) & ((1u << RU_BITS) - 1)) {
        if (ru_a[h] == a) { ru_n[h]++; ru_w[h] |= (uint8_t)w; return; }
        if (!ru_a[h]) { if (ru_cnt >= (1u << RU_BITS) / 2) return; ru_a[h] = a; ru_n[h] = 1; ru_w[h] = (uint8_t)w; ru_cnt++; return; }
    }
}
static int cur = -1;
/* image .text/.rdata end, data start: the PE layout of sonic2app (HYPOTHESIS: 0x8A0000; the report prints the split it used) */
static uint32_t img_end = 0x008A0000u, data_end = 0x01E00000u;

static unsigned md_find(uint32_t cls, uint32_t model) {
    for (unsigned i = 0; i < nmd; i++) if (md[i].cls == cls && md[i].model == model) return i;
    if (nmd < MD_N) { md[nmd].cls = cls; md[nmd].model = model; return nmd++; }
    return MD_N;
}
void sa2v_mbkf_begin(uint8_t *g, uint32_t cls, uint32_t model); void sa2v_mbkf_end(void);   /* sa2v_mbake_fe.c */
void sa2v_mbka_begin(uint8_t *g, uint32_t cls, uint32_t model, uint32_t esp) {
    sa2v_mbkf_begin(g, cls, model);
    if (on < 0) {
        const char *e = getenv("SA2V_MBK_ACC"); on = e && *e == '1';
        if (getenv("SA2V_MBK_ACC_MAX")) maxcalls = (unsigned)atoi(getenv("SA2V_MBK_ACC_MAX"));
        if (getenv("SA2V_MBK_ACC_IMG")) img_end = (uint32_t)strtoul(getenv("SA2V_MBK_ACC_IMG"), NULL, 16);
    }
    cur = -1;
    if (!on) return;
    const unsigned mi = md_find(cls, model); if (mi >= MD_N) return;
    mdl *m = &md[mi]; const uint32_t c = ++m->calls;
    if (post_on) return;   /* the previous sampled call's liveness watch runs through this call */
    if (ncalls_traced >= maxcalls || m->sampled >= 8u || !(c >= 2u && (c <= 4u || c % 150u == 0u))) return;
    if (!trap_ready) {
        G = g; main_th = pthread_self();
        struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
        sigaction(SIGSEGV, &sa, &old_segv); sigaction(SIGBUS, &sa, &old_bus);
        struct sigaction st; memset(&st, 0, sizeof st); st.sa_sigaction = on_trap; st.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGTRAP, &st, NULL);
        trap_ready = 1;
    }
    if (g != G) return;
    st_lo = (esp - 0x100000u) & ~0xFFFu; st_hi = (esp + 0x10000u + 0xFFFu) & ~0xFFFu;
    ws_n = 0; cur = (int)mi; ncalls_traced++; m->sampled++;
    trap_on = 1;
    mprotect(G + W_LO, st_lo - W_LO, PROT_NONE);
    mprotect(G + st_hi, W_HI - st_hi, PROT_NONE);
}
void sa2v_mbka_end(void) {
    sa2v_mbkf_end();
    if (post_on) {   /* the watch ends with this (next) call */
        trap_on = 0; post_on = 0;
        for (unsigned i = 0; i < pw_np; i++) mprotect(G + pw_pages[i], 4096, PROT_READ | PROT_WRITE);
        for (unsigned h = 0; h < (1u << PW_BITS); h++) if (pw_a[h]) { pa_add(pw_a[h], pw_s[h] == 1 ? 0 : pw_s[h] == 2 ? 1 : 2); pw_a[h] = 0; }
        pw_n = 0; pw_np = 0;
    }
    if (cur < 0) return;
    trap_on = 0;
    mprotect(G + W_LO, W_HI - W_LO, PROT_READ | PROT_WRITE);
    if (post_want < 0) { const char *e = getenv("SA2V_MBK_ACC_POST"); post_want = e && *e == '1'; }
    mdl *m = &md[cur]; uint32_t nr_img = 0, nr_data = 0, nr_heap = 0, nw = 0;
    for (unsigned i = 0; i < ws_n; i++) {
        const uint32_t h = ws_list[i], a = ws_a[h], f = ws_f[h];
        if ((f & 2) && post_want > 0 && pw_find(a, 1) >= 0) {
            const uint32_t pg = a & ~0xFFFu; unsigned k = 0; while (k < pw_np && pw_pages[k] != pg) k++;
            if (k == pw_np && pw_np < 1024u) pw_pages[pw_np++] = pg;
        }
        if (f & 2) {
            nw++; uint32_t v; memcpy(&v, G + a, 4);
            mw *e = mw_get((unsigned)cur, a);
            if (e) { if (e->nv < 4) e->vs[e->nv++] = v; if (!(e->f & 2)) { e->f |= 2; e->v = v; } else if (e->v != v && !e->var) { e->var = 1; m->nw_var++;
                    static unsigned nscan; if (nscan < 24u && a >= 0x01E00000u) { nscan++;   /* where does a varying value come from: data words equal to it now */
                        fprintf(stderr, "MBKA source scan word %08x value %08x (model %08x): data words equal:", a, v, m->model); unsigned k = 0;
                        for (uint32_t q = 0x00900000u; q < 0x01E00000u && k < 12u; q += 4) { uint32_t w; memcpy(&w, G + q, 4); if (w == v) { fprintf(stderr, " %08x", q); k++; } }
                        fputc('\n', stderr); } } }
            ru_add(a, e && e->var ? 6 : 2);
        }
        if (f & 4) {   /* upward-exposed read: per model, does its value vary between samples */
            mw *e = mw_get((unsigned)cur | 0x8000u, a);
            if (e) { if (!(e->f & 8)) { e->f |= 8; e->v = ws_v[h]; } else if (e->v != ws_v[h] && !e->var) { e->var = 1; m->nr_var++; } if (e->nv < 4) e->vs[e->nv++] = ws_v[h]; }
        }
        if (!(f & 2)) {
            if (a < img_end) nr_img++; else if (a < data_end) { nr_data++; ru_add(a, 1); } else { nr_heap++; ru_add(a, 1); }
            if (!m->lo || a < m->lo) m->lo = a; if (a > m->hi) m->hi = a;
        }
        ws_a[h] = 0; ws_f[h] = 0;
    }
    if (post_want > 0) {   /* watch the words this call wrote (outside its stack) until the end of the next call */
        trap_on = 2; post_on = 1;
        for (unsigned i = 0; i < pw_np; i++) mprotect(G + pw_pages[i], 4096, PROT_NONE);
    }
    ws_n = 0;
    if (nr_img > m->nr_img) m->nr_img = nr_img; if (nr_data > m->nr_data) m->nr_data = nr_data; if (nr_heap > m->nr_heap) m->nr_heap = nr_heap;
    if (nw > m->nw) m->nw = nw;
    cur = -1;
}
void sa2v_mbka_report(void) {
    if (on <= 0) return;
    static const char *const nm[5] = { "qflush", "objhelp", "deform", "land", "other" };
    fprintf(stderr, "MBKA traced calls %llu, faults %llu (other thread %llu), word-set lost %u, model-word table %u lost %u, image end %08x data end %08x\n",
            ncalls_traced, nfault, nother, ws_lost, mw_n, mw_lost, img_end, data_end);
    for (unsigned i = 0; i < nmd; i++) if (md[i].sampled)
        fprintf(stderr, "MBKA model %s %08x calls %u sampled %u: reads image %u data %u heap %u (max/call), writes %u (words whose value differs between samples %u), exposed reads whose value differs %u\n",
                nm[md[i].cls < 5 ? md[i].cls : 4], md[i].model, md[i].calls, md[i].sampled, md[i].nr_img, md[i].nr_data, md[i].nr_heap, md[i].nw, md[i].nw_var, md[i].nr_var);
    /* words read by >= 2 models outside the image, ranked; and every written word */
    unsigned shown = 0;
    for (unsigned th = 64; th >= 2 && shown < 200; th /= 2)
        for (unsigned h = 0; h < (1u << RU_BITS) && shown < 200; h++)
            if (ru_a[h] && ru_n[h] >= th && ru_n[h] < th * 2 && !(ru_w[h] & 2)) { fprintf(stderr, "MBKA read %08x by %u sampled calls\n", ru_a[h], ru_n[h]); shown++; }
    { const char *op = getenv("SA2V_MBK_ACC_OUT"); FILE *f = op ? fopen(op, "w") : NULL;   /* every word: address, models x samples touching it, r/w */
      if (f) { for (unsigned h = 0; h < (1u << RU_BITS); h++) if (ru_a[h]) fprintf(f, "%08x %u %c%c", ru_a[h], ru_n[h], ru_w[h] & 1 ? 'r' : '-', ru_w[h] & 2 ? 'w' : '-'), fputc(ru_w[h] & 4 ? 'v' : '-', f), fputc('\n', f); fclose(f); } }
    { const char *op = getenv("SA2V_MBK_ACC_VAR"); FILE *f = op ? fopen(op, "w") : NULL;   /* every (model, word) whose written value varied: up to 4 sampled values */
      if (f) { for (unsigned h = 0; h < (1u << MW_BITS); h++) { const mw *e = &mws[h]; if (!e->f || !e->var) continue;
                 const unsigned mi_ = e->m & 0x7FFFu; fprintf(f, "%s %s %08x %08x", e->m & 0x8000u ? "R" : "W", nm[md[mi_].cls < 5 ? md[mi_].cls : 4], md[mi_].model, e->a); for (unsigned k = 0; k < e->nv; k++) fprintf(f, " %08x", e->vs[k]); fputc('\n', f); }
               fclose(f); } }
    unsigned nwr = 0;
    for (unsigned h = 0; h < (1u << RU_BITS); h++) if (ru_a[h] && (ru_w[h] & 2)) { if (nwr < 300) fprintf(stderr, "MBKA write %08x (%s) in %u sampled calls\n", ru_a[h], ru_w[h] & 1 ? "read too" : "write only", ru_n[h]); nwr++; }
    fprintf(stderr, "MBKA written words in all %u\n", nwr);
    if (post_want > 0) {   /* liveness: per written word, how often the next access after the call was a read (LIVE), a write (dead), or none until the next call ended */
        unsigned nl = 0, nd = 0, nu = 0;
        for (unsigned h = 0; h < (1u << PA_BITS); h++) if (pa_a[h]) {
            if (pa_n[h][0]) nl++; else if (pa_n[h][1]) nd++; else nu++;
            if (pa_n[h][0] || (pa_a[h] >= 0x02C42E00u && pa_a[h] < 0x02C42F00u)) fprintf(stderr, "MBKA post %08x read-first %u write-first %u untouched %u\n", pa_a[h], pa_n[h][0], pa_n[h][1], pa_n[h][2]); }
        fprintf(stderr, "MBKA post summary: words ever read first after the call %u, only overwritten %u, never touched %u\n", nl, nd, nu);
    }
}
#endif
