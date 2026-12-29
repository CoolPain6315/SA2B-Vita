/* sa2v_rv2.c: renderer v2 (see sa2v_rv2.h). Stage 0: key, counters, report. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "sa2v_rv2.h"
#include "sa2v_nce.h"

int sa2v_rv2_mode;
extern int sa2v_rv2f; extern uint32_t sa2v_rv2f_st[32];
sa2v_rv2_stats sa2v_rv2_st;

#if !defined(__arm__) && !defined(__vita__)
__attribute__((constructor)) static void rv2_env(void) {
    const char *e;
    if ((e = getenv("SA2V_RV2"))) sa2v_rv2_set(atoi(e));
    { extern int sa2v_rv2_pc, sa2v_rv2_prof; if ((e = getenv("SA2V_RV2PC"))) sa2v_rv2_pc = atoi(e); if ((e = getenv("SA2V_RV2V"))) sa2v_rv2_prof = atoi(e); }
}
#endif

static int s_rv2_seen;   /* a serve mode was ever on: the RV2S..RV2V lines print at the stop even when the last A/B segment ran rv2=0 (m149 lost them) */
int sa2v_rv2_set(int v) {
    if (v < 0 || v > 6) return -1;
    if (v >= 3) s_rv2_seen = 1;
    sa2v_rv2_mode = v;
    sa2v_rv2_acc_on = v >= 3;   /* the front end's sticky set for the serve's sparse puts (sa2v_d3d9.c rv2_acc) */
    sa2v_rv2_sync_reset();
    return 0;
}


/* ---- Stage 1a (all targets): COOK + PREDICT. At every served NCE strip draw (the hook in sa2v_d3d9.c nce_draw_static, one weak load + branch while rv2 = 0) the front end's
 * resolved material slots (sa2v_d1_slots) are the stock result of the walker + leaves. A section is keyed by (model, strip index, bound texture). The first sight cooks it (an image of
 * the slots); from then on every observation is PREDICTED from the image: all words except the per-draw / per-frame classes must equal it. The classes left out: the 31 light rows (VS c40-58,
 * c70-81, a function of the light leaf's inputs), VS c20 (camera position), VS c153 (a per-frame integer), VS c155.yzw and PS c0.yzw (dead lanes of 0x56E4D0), VS c66.xyz (a per-draw override: one DL key). The matrix registers
 * (VS c0-3, c12-15, PS c100-103) are not in the slots at all. A section that predicted exactly N_SEAL times in a row is SEALED: it is what rv2=1 will serve (Stage 1b: the worker applies
 * the image, core 0 writes the record). 98.3 % (DL) / 100 % (AM, SH) of served strips of the host census (docs/RV2_STAGE0.md) are in keys like that.
 * rv2=1 counts; rv2=2 additionally counts the mismatching words by class (RV2 line). Nothing is changed in either mode: the draw is the stock draw. */
#define CEN_W_ (sizeof(sa2v_d1_slots) / 4u)
#define RV2_SECT_MAX 384u
#define RV2_N_SEAL 3u
typedef struct { uint32_t model, key, tex0, nobs, run, state; uint32_t *img; } rv2_sect;
static rv2_sect s_sect[RV2_SECT_MAX]; static unsigned s_nsect, s_nsealed; static uint32_t s_models[64]; static unsigned s_nmodels;
static uint8_t s_static[CEN_W_];   /* 1 = compared */
static int s_static_init;
static uint32_t s_cls[16];         /* mismatching words by class: 0 rs 1 tex 2 ss 3 prog 4 va 5 vb 6 pf 7 pg */
static uint32_t s_light_diffs;     /* (informational: observations where a light row differed from the cooked image: the per-frame class at work) */
static uint32_t s_fb_why[4];
static uint32_t s_pred_ok, s_pred_bad, s_arena_fail;
static unsigned rv2_class(unsigned w) {
    const unsigned T = (unsigned)offsetof(sa2v_d1_slots, tex) / 4u, S = (unsigned)offsetof(sa2v_d1_slots, ss) / 4u, D = (unsigned)offsetof(sa2v_d1_slots, decl) / 4u,
                   A = (unsigned)offsetof(sa2v_d1_slots, va) / 4u, B = (unsigned)offsetof(sa2v_d1_slots, vb) / 4u, P = (unsigned)offsetof(sa2v_d1_slots, pf) / 4u;
    if (w < D1_RS) return 0; if (w < T + D1_ST) return 1; if (w < S + D1_ST * 16u) return 2; if (w < A) return 3; if (w < B) return 4; if (w < P) return 5; if (w < P + D1_PN * 4u) return 6; return 7;
}
static int rv2_is_static(unsigned w) {
    const unsigned B = (unsigned)offsetof(sa2v_d1_slots, vb) / 4u, P = (unsigned)offsetof(sa2v_d1_slots, pf) / 4u;
    if (w >= B && w < B + D1_VBN * 4u) { const unsigned r = D1_VB + (w - B) / 4u; if ((r - 40u) < 19u || (r - 70u) < 12u || r == 20u || r == 153u) return 0; if (r == 155u && ((w - B) & 3u)) return 0; if (r == 66u && ((w - B) & 3u) < 3u) return 0; return 1; }   /* VS c66.xyz: a per-draw override the record carries (varies per instance in one DL key, census) */
    if (w >= P && w < P + D1_PN * 4u && (w - P) / 4u == 0u && ((w - P) & 3u)) return 0;
    return 1;
}
static void rv2_models_note(uint32_t m) { for (unsigned i = 0; i < s_nmodels; i++) if (s_models[i] == m) return; if (s_nmodels < 64u) s_models[s_nmodels++] = m; sa2v_rv2_st.models_cooked = s_nmodels; }
extern uint64_t sa2v_plat_mono_us(void) __attribute__((weak));
void sa2v_rv2_strip(void) {
    if (sa2v_rv2_mode >= 3) { if (sa2v_rv2_capon) sa2v_rv2_cap(); return; }   /* Stage 1: only the cook / verify capture of a stock walker */
    sa2v_rv2_stats *st = &sa2v_rv2_st;
    const nce_ctx *c = sa2v_nce_top;
    if (!c || !c->model) { st->fallback[RV2_FB_INELIGIBLE]++; return; }
    static sa2v_d1_slots now; extern void sa2v_d3d9_d1_get(sa2v_d1_slots *o);
    const uint64_t t0 = sa2v_plat_mono_us ? sa2v_plat_mono_us() : 0;
    if (!s_static_init) { for (unsigned w = 0; w < CEN_W_; w++) s_static[w] = (uint8_t)rv2_is_static(w); s_static_init = 1; }
    sa2v_d3d9_d1_get(&now);
    st->calls++;
    const uint32_t *nw = (const uint32_t *)(const void *)&now, tex0 = now.tex[0], key = c->k;
    unsigned h = ((c->model * 2654435761u) ^ (key * 40503u) ^ (tex0 * 2246822519u)) % RV2_SECT_MAX; rv2_sect *e = NULL;
    for (unsigned n = 0; n < RV2_SECT_MAX; n++, h = (h + 1) % RV2_SECT_MAX) {
        rv2_sect *q = &s_sect[h];
        if (!q->state) { e = q; break; }
        if (q->model == c->model && q->key == key && q->tex0 == tex0) { e = q; break; }
    }
    if (!e) { st->fallback[RV2_FB_OTHER]++; s_fb_why[0]++; return; }
    if (!e->state) {   /* first sight: cook */
        e->img = (uint32_t *)malloc(sizeof(sa2v_d1_slots));
        if (!e->img) { s_arena_fail++; st->fallback[RV2_FB_OTHER]++; return; }
        memcpy(e->img, nw, sizeof(sa2v_d1_slots)); e->model = c->model; e->key = key; e->tex0 = tex0; e->state = 1; e->nobs = 1; e->run = 1; s_nsect++;
        st->sections_cooked = s_nsect; st->fallback[RV2_FB_NOT_COOKED]++;
    } else {
        uint32_t bad = 0, first = 0; uint32_t cls_here[8] = { 0 };
        const uint32_t *im = e->img;
        for (unsigned w = 0; w < CEN_W_; w++) { const uint32_t d = nw[w] ^ im[w]; if (d && s_static[w]) { if (!bad++) first = w; if (sa2v_rv2_mode == 2) cls_here[rv2_class(w)]++; } }
        e->nobs++;
        if (!bad) {
            e->run++; s_pred_ok++;
            if (e->state == 1 && e->run >= RV2_N_SEAL) { e->state = 2; s_nsealed++; rv2_models_note(e->model); }
            if (e->state == 2) { st->served++; st->served_draws++; }
        } else {
            s_pred_bad++; st->fallback[RV2_FB_KEY]++; (void)first;
            if (e->state == 2) { s_nsealed--; }
            e->state = 1; e->run = 1; memcpy(e->img, nw, sizeof(sa2v_d1_slots));   /* re-cook from this observation */
            if (sa2v_rv2_mode == 2) for (unsigned q = 0; q < 8; q++) s_cls[q] += cls_here[q];
        }
        { uint32_t ld = 0; for (unsigned w = 0; w < CEN_W_; w++) if (!s_static[w] && (nw[w] ^ im[w])) { ld = 1; break; } s_light_diffs += ld; }
    }
    if (t0) { const uint64_t t1 = sa2v_plat_mono_us(); if (t1 >= t0) st->cook_us += t1 - t0; }
    st->verify_ok = s_pred_ok; st->verify_bad = s_pred_bad;
}
void sa2v_rv2_strip_extra(char *buf, size_t n) {
    snprintf(buf, n, "RV2B sections %u sealed %u (seal after %u exact in a row) predicted exact %u wrong %u arena-fail %u | wrong words by class [rs %u tex %u ss %u prog %u va %u vb %u pf %u pg %u] | obs with a per-frame / light / override word changed %u",
             s_nsect, s_nsealed, RV2_N_SEAL, s_pred_ok, s_pred_bad, s_arena_fail, s_cls[0], s_cls[1], s_cls[2], s_cls[3], s_cls[4], s_cls[5], s_cls[6], s_cls[7], s_light_diffs);
}

extern int sa2v_rv2i; extern uint32_t sa2v_rv2i_st[12];
void sa2v_rv2_dump(void (*sink)(const char *)) {
    const sa2v_rv2_stats *s = &sa2v_rv2_st;
    char line[900];
    { if (sa2v_rv2_mode >= 3) s_rv2_seen = 1; if (s_rv2_seen) for (int pt = 0; pt < 8; pt++) { if (pt == 7) { extern int sa2v_rv2f_gap __attribute__((weak)); extern void sa2v_rv2fg_line(char *, size_t) __attribute__((weak)); if (!&sa2v_rv2f_gap || !sa2v_rv2f_gap || !sa2v_rv2fg_line) continue; sa2v_rv2fg_line(line, sizeof line); if (sink) sink(line); else fprintf(stderr, "%s\n", line); continue; } if (pt == 4 && !sa2v_rv2f && !sa2v_rv2f_st[0] && !sa2v_rv2f_st[25]) continue; if (pt == 6 && !sa2v_rv2i && !sa2v_rv2i_st[0]) continue; sa2v_rv2_serve_line(line, sizeof line, pt); if (sink) sink(line); else fprintf(stderr, "%s\n", line); } }
    if (!sa2v_rv2_mode && !s->calls) return;
    if (sa2v_rv2_mode >= 3 && !s->calls) return;
    snprintf(line, sizeof line, "RV2 mode %d: calls %u | models cooked %u sections %u (observer %.2f ms) | STAGE 1a, nothing is served yet: sealed + exact (would serve) %u of %u | fallbacks [not-cooked %u ineligible %u key %u refused %u verify %u other %u] | verify ok %u bad %u | dyn copies %u",
             sa2v_rv2_mode, s->calls, s->models_cooked, s->sections_cooked, (double)s->cook_us / 1000.0, s->served, s->calls,
             s->fallback[0], s->fallback[1], s->fallback[2], s->fallback[3], s->fallback[4], s->fallback[5], s->verify_ok, s->verify_bad, s->dyn_copies);
    if (sink) sink(line); else fprintf(stderr, "%s\n", line);
    { extern void sa2v_rv2_strip_extra(char *, size_t); sa2v_rv2_strip_extra(line, sizeof line); if (sink) sink(line); else fprintf(stderr, "%s\n", line); }   /* (the Vita log keeps ~590 characters a line: two lines) */
}

#if !defined(__arm__) && !defined(__vita__)
/* ---- HOST ONLY: Stage 0 (a) the E-read census (docs/RENDERER_V2.md s.3.3, open question Q1): does anything other than the picture functions read the guest
 * render caches ("E": the render-state block [0x1A557BC], the wrapper object [0x1A557C0], 0x1AF1900, 0x25EFE00.., 0x1A55780..)?
 * SA2V_RV2_ECEN=1: the pages of the E regions are PROT_NONE except while a 0x42D500 call runs (sa2v_rv2_enter / _leave, called by the hook); every access
 * from outside faults, is classified (phase 0 = outside a display pass = the ticks / play code, 1 = inside a display pass but outside 0x42D500, store or load),
 * single-stepped (TF) with the page open and closed again. Report at exit: RV2ECEN lines (phase, guest-image-relative RIP, E address, loads, stores). A
 * phase-0 LOAD of an E word is a play-code read: the answer to Q1 for that word. */
#define _XOPEN_SOURCE 600
#define _DARWIN_C_SOURCE 1
#include <signal.h>
#include <pthread.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <mach-o/dyld.h>
#include <dlfcn.h>
volatile int sa2v_rv2_phase;           /* 0 play / ticks, 1 display pass (set by tools/native/ne_host.c) */
int sa2v_rv2_ecen;                     /* SA2V_RV2_ECEN */
static uint8_t *ec_g; static int ec_depth, ec_armed, ec_prot;
static struct { uint32_t lo, n; } ec_reg[8]; static unsigned ec_nreg;
#define EC_N 16384u
static struct { uint32_t rip, addr; uint8_t phase, kind; uint32_t loads, stores; } ec_tab[EC_N]; static unsigned ec_cnt; static uint64_t ec_faults, ec_lost, ec_bypass;
static __thread uint32_t ec_pg[4]; static __thread int ec_npg;
static struct sigaction ec_old_segv, ec_old_bus, ec_old_trap;
static uintptr_t ec_base;
static int ec_in_pg(uint32_t a) { for (unsigned i = 0; i < ec_nreg; i++) if ((a & ~0xFFFu) >= (ec_reg[i].lo & ~0xFFFu) && (a & ~0xFFFu) < ((ec_reg[i].lo + ec_reg[i].n + 0xFFFu) & ~0xFFFu)) return 1; return 0; }
static int ec_in(uint32_t a) { for (unsigned i = 0; i < ec_nreg; i++) if (a >= ec_reg[i].lo && a < ec_reg[i].lo + ec_reg[i].n) return 1; return 0; }
static void ec_protect(int on) {
    if (!ec_armed || ec_prot == on) return;
    for (unsigned i = 0; i < ec_nreg; i++) {
        const uint32_t a0 = ec_reg[i].lo & ~0xFFFu, a1 = (ec_reg[i].lo + ec_reg[i].n + 0xFFFu) & ~0xFFFu;
        mprotect(ec_g + a0, a1 - a0, on ? PROT_NONE : (PROT_READ | PROT_WRITE));
    }
    ec_prot = on;
}
static int ec_pure_store(const uint8_t *p) {
    int k = 0;
    for (;; k++) { const uint8_t b = p[k]; if (b == 0x66 || b == 0x67 || b == 0xF2 || b == 0xF3 || b == 0x2E || b == 0x3E || b == 0x26 || b == 0x36 || b == 0x64 || b == 0x65) continue; break; }
    if (p[k] >= 0x40 && p[k] <= 0x4F) k++;
    const uint8_t o = p[k];
    if (o == 0xC5 || o == 0xC4) { const uint8_t op = o == 0xC5 ? p[k + 2] : p[k + 3]; return op == 0x11 || op == 0x29 || op == 0x7F || op == 0xD6 || op == 0xE7 || op == 0x2B || op == 0x13 || op == 0x17; }
    if (o == 0x88 || o == 0x89 || o == 0xC6 || o == 0xC7 || o == 0xA4 || o == 0xA5 || o == 0xAA || o == 0xAB) return 1;
    if (o == 0x0F) { const uint8_t o2 = p[k + 1]; return o2 == 0x11 || o2 == 0x29 || o2 == 0x7F || o2 == 0xD6 || o2 == 0xE7 || o2 == 0x2B || o2 == 0x13 || o2 == 0x17; }
    return 0;
}
static void ec_note(uint32_t rip, uint32_t addr, int store) {
    const unsigned ph = (unsigned)sa2v_rv2_phase;
    unsigned h = ((rip * 2654435761u) ^ (addr * 40503u) ^ ph) % EC_N;
    for (unsigned n = 0; n < EC_N; n++, h = (h + 1) % EC_N) {
        if (!ec_tab[h].loads && !ec_tab[h].stores) { ec_tab[h].rip = rip; ec_tab[h].addr = addr; ec_tab[h].phase = (uint8_t)ph; if (ec_cnt < EC_N) ec_cnt++; }
        if (ec_tab[h].rip == rip && ec_tab[h].addr == addr && ec_tab[h].phase == ph) { if (store) ec_tab[h].stores++; else ec_tab[h].loads++; return; }
    }
    ec_lost++;
}
static void ec_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv; const uintptr_t a = (uintptr_t)si->si_addr;
    if (ec_armed && ec_g && a >= (uintptr_t)ec_g && a < (uintptr_t)ec_g + 0x0C000000u && ec_in_pg((uint32_t)(a - (uintptr_t)ec_g))) {
        const uint32_t ga = (uint32_t)(a - (uintptr_t)ec_g), pg = ga & ~0xFFFu;
        ec_faults++;
        const uintptr_t rip = (uintptr_t)uc->uc_mcontext->__ss.__rip;
        const int w = (uc->uc_mcontext->__es.__err & 2) != 0;
        const int store = w && ec_pure_store((const uint8_t *)rip);
        if (ec_in(ga)) ec_note((uint32_t)(rip - ec_base), ga, store);
        mprotect(ec_g + pg, 4096, PROT_READ | PROT_WRITE);
        if (ec_npg < 4) ec_pg[ec_npg++] = pg;
        uc->uc_mcontext->__ss.__rflags |= 0x100;
        return;
    }
    struct sigaction *o = sig == SIGSEGV ? &ec_old_segv : &ec_old_bus;
    if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, ucv); else { signal(sig, SIG_DFL); raise(sig); }
}
static void ec_trap(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = (ucontext_t *)ucv;
    if (!ec_npg) { if (ec_old_trap.sa_flags & SA_SIGINFO) ec_old_trap.sa_sigaction(sig, si, ucv); return; }
    uc->uc_mcontext->__ss.__rflags &= ~0x100ull;
    for (int i = 0; i < ec_npg; i++) if (ec_prot) mprotect(ec_g + ec_pg[i], 4096, PROT_NONE);
    ec_npg = 0;
}
static const char *ec_sym(uint32_t rip_off, char *buf, size_t n) {
    Dl_info di; const void *p = (const void *)(ec_base + rip_off);
    if (dladdr(p, &di) && di.dli_sname) { snprintf(buf, n, "%s+%u", di.dli_sname, (unsigned)((const char *)p - (const char *)di.dli_saddr)); return buf; }
    snprintf(buf, n, "?"); return buf;
}
static int ec_cmp(const void *a, const void *b) {
    const typeof(ec_tab[0]) *x = a, *y = b;
    if (x->phase != y->phase) return x->phase < y->phase ? -1 : 1;
    if (x->rip != y->rip) return x->rip < y->rip ? -1 : 1;
    return x->addr < y->addr ? -1 : x->addr > y->addr;
}
static void ec_report_body(void);
static void ec_report(void) { ec_protect(0); ec_report_body(); }
void sa2v_rv2_cen_report(void);
void sa2v_rv2_ecen_report(void) { if (ec_armed) ec_report_body(); sa2v_rv2_cen_report(); }   /* periodic (tools/native/ne_host.c: every 40 display passes; the harness leaves with _exit) */
static void ec_report_body(void) {
    fprintf(stderr, "RV2ECEN-BEGIN faults %llu records %u lost %llu | regions", (unsigned long long)ec_faults, ec_cnt, (unsigned long long)ec_lost);
    for (unsigned i = 0; i < ec_nreg; i++) fprintf(stderr, " %x+%x", ec_reg[i].lo, ec_reg[i].n);
    fprintf(stderr, "\n");
    static typeof(ec_tab[0]) v[EC_N]; unsigned n = 0;
    for (unsigned i = 0; i < EC_N; i++) if (ec_tab[i].loads || ec_tab[i].stores) v[n++] = ec_tab[i];
    qsort(v, n, sizeof v[0], ec_cmp);
    for (unsigned i = 0; i < n; i++) { char sb[96]; fprintf(stderr, "RV2ECEN phase %u rip %x %s addr %08x loads %u stores %u\n", v[i].phase, v[i].rip, ec_sym(v[i].rip, sb, sizeof sb), v[i].addr, v[i].loads, v[i].stores); }
}
static void ec_arm(uint8_t *g) {
    if (ec_armed) return;
    ec_g = g; ec_base = (uintptr_t)_dyld_get_image_header(0);
    uint32_t rs = 0, dev = 0; memcpy(&rs, g + 0x01A557BCu, 4); memcpy(&dev, g + 0x01A557C0u, 4);
    if (rs < 0x10000u || dev < 0x10000u) return;
    ec_reg[ec_nreg].lo = rs; ec_reg[ec_nreg++].n = 0x800u; ec_reg[ec_nreg].lo = 0x01AF1900u; ec_reg[ec_nreg++].n = 0x100u; ec_reg[ec_nreg].lo = 0x025EFE00u; ec_reg[ec_nreg++].n = 0x300u;
    ec_reg[ec_nreg].lo = 0x01A55780u; ec_reg[ec_nreg++].n = 0xD0u; ec_reg[ec_nreg].lo = dev; ec_reg[ec_nreg++].n = 0x400u;
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = ec_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, &ec_old_segv); sigaction(SIGBUS, &sa, &ec_old_bus);
    struct sigaction st; memset(&st, 0, sizeof st); st.sa_sigaction = ec_trap; st.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGTRAP, &st, &ec_old_trap);
    atexit(ec_report);
    ec_armed = 1; ec_protect(1);
    fprintf(stderr, "RV2ECEN armed: rs %x dev %x image base %lx\n", rs, dev, (unsigned long)ec_base);
}
/* the hook's enter / leave around a 0x42D500 call (depth-counted: calls nest) */
/* host mutants for the harness's sensitivity tests (tools/rv2/prove.sh; SA2V_RV2_MUT=N, every SA2V_RV2_MUT_EVERY-th (default 50) hook call):
 *   1 one ulp in element 0 of the guest's current matrix (a pixel / draw difference: VS c0-3 differ, the matrix stack hash differs too)
 *   2 one bit in the first word of the first task's Data1 block (a game-state difference: only the task-state hash must see it; draws stay equal) */
int sa2v_rv2_mut, sa2v_rv2_mut_every = 50; static unsigned long long mut_n;
static void rv2_mutate(uint8_t *g) {
    if (++mut_n % (unsigned long long)sa2v_rv2_mut_every) return;
    if (sa2v_rv2_mut == 1) { uint32_t m; memcpy(&m, g + 0x01A557FCu, 4); if (m > 0x10000u && m < 0x0C000000u - 64u) { uint32_t w; memcpy(&w, g + m, 4); w ^= 1u; memcpy(g + m, &w, 4); } }
    else if (sa2v_rv2_mut == 2) {
        uint32_t t; memcpy(&t, g + 0x01A5A254u, 4);
        for (unsigned i = 1; i < 8 && t < 0x10000u; i++) memcpy(&t, g + 0x01A5A254u + 4u * i, 4);
        if (t > 0x10000u && t < 0x0C000000u - 0x100u) { uint32_t d1; memcpy(&d1, g + t + 0x34, 4); if (d1 > 0x10000u && d1 < 0x0C000000u - 0x40u) { uint32_t w; memcpy(&w, g + d1 + 0x10, 4); w ^= 1u; memcpy(g + d1 + 0x10, &w, 4); } }
    }
}
void sa2v_rv2_enter(uint8_t *g) { if (sa2v_rv2_mut) rv2_mutate(g); if (!sa2v_rv2_ecen) return; if (!ec_armed) ec_arm(g); if (ec_depth++ == 0) ec_protect(0); }
void sa2v_rv2_leave(void) { if (!sa2v_rv2_ecen) return; if (ec_depth > 0 && --ec_depth == 0) ec_protect(1); }
__attribute__((constructor)) static void rv2_env2(void) { const char *e = getenv("SA2V_RV2_ECEN"); if (e) sa2v_rv2_ecen = atoi(e); if ((e = getenv("SA2V_RV2_MUT"))) sa2v_rv2_mut = atoi(e); if ((e = getenv("SA2V_RV2_MUT_EVERY"))) sa2v_rv2_mut_every = atoi(e) > 0 ? atoi(e) : 50; }
#endif

#if !defined(__arm__) && !defined(__vita__)
/* ---- HOST ONLY: Stage 0/1 capture-cook census (SA2V_RV2_CEN=1; run with SA2V_D1=0). At every served NCE strip draw the front end's resolved material slots
 * (sa2v_d1_slots: render states, textures, samplers, programs, VS c4-11 / c16-163, PS c0-31 / c160-163) are read. Per (model, strip) the words that ever differ
 * from the first observation are kept; words of the 31 light rows (VS c40-58 / c70-81: a function of the light leaf's inputs, l7c-verified) are classed LIGHT.
 * A (model, strip) whose only varying words are LIGHT can be cooked as a stand-alone section (state = baked words + per-draw matrix + light-set rows).
 * RV2CEN lines: observations, keys, share of observations in stand-alone keys, the varying words outside the light rows by class. */
#include "sa2v_nce.h"
extern int sa2v_d1_cap; extern void (*sa2v_d1_cap_fn)(void);
#define CEN_W (sizeof(sa2v_d1_slots) / 4u)
typedef struct { uint32_t model, k, nobs; uint32_t first[CEN_W], last[CEN_W]; uint32_t var[(CEN_W + 31u) / 32u]; } cen_ent;
#define CEN_N 4096u
static cen_ent *cen_tab; static unsigned cen_n; static int cen_on, cen_key_tex; static uint64_t cen_obs, cen_lost;
static uint32_t cen_light[(CEN_W + 31u) / 32u];
static unsigned cen_word_class(unsigned w, char *name, size_t nn) {   /* returns 1 for a light-row word */
    const unsigned o = (unsigned)offsetof(sa2v_d1_slots, rs) / 4u;
    (void)o;
    if (w < D1_RS) { snprintf(name, nn, "rs%u", w); return 0; }
    unsigned b = (unsigned)offsetof(sa2v_d1_slots, tex) / 4u;
    if (w >= b && w < b + D1_ST) { snprintf(name, nn, "tex%u", w - b); return 0; }
    b = (unsigned)offsetof(sa2v_d1_slots, ss) / 4u;
    if (w >= b && w < b + D1_ST * 16u) { snprintf(name, nn, "ss%u.%u", (w - b) / 16u, (w - b) % 16u); return 0; }
    b = (unsigned)offsetof(sa2v_d1_slots, decl) / 4u; if (w == b) { snprintf(name, nn, "decl"); return 0; }
    if (w == b + 1) { snprintf(name, nn, "vs"); return 0; } if (w == b + 2) { snprintf(name, nn, "ps"); return 0; } if (w == b + 3) { snprintf(name, nn, "pad"); return 0; }
    b = (unsigned)offsetof(sa2v_d1_slots, va) / 4u;
    if (w >= b && w < b + D1_VAN * 4u) { snprintf(name, nn, "vc%u.%c", D1_VA + (w - b) / 4u, "xyzw"[(w - b) & 3u]); return 0; }
    b = (unsigned)offsetof(sa2v_d1_slots, vb) / 4u;
    if (w >= b && w < b + D1_VBN * 4u) { const unsigned r = D1_VB + (w - b) / 4u; snprintf(name, nn, "vc%u.%c", r, "xyzw"[(w - b) & 3u]); return (r - 40u) < 19u || (r - 70u) < 12u || r == 20u || r == 153u || (r == 155u && ((w - b) & 3u) != 0); }   /* light rows; VS c20 = camera position and c153.y = a per-frame integer (per-frame words); c155.yzw = dead lanes (0x56E4D0) */
    b = (unsigned)offsetof(sa2v_d1_slots, pf) / 4u;
    if (w >= b && w < b + D1_PN * 4u) { snprintf(name, nn, "pc%u.%c", (w - b) / 4u, "xyzw"[(w - b) & 3u]); return (w - b) / 4u == 0u && ((w - b) & 3u) != 0; }   /* PS c0.yzw: dead lanes */
    b = (unsigned)offsetof(sa2v_d1_slots, pg) / 4u;
    snprintf(name, nn, "pc%u.%c", D1_PG + (w - b) / 4u, "xyzw"[(w - b) & 3u]); return 0;
}
static void rv2_cen_cap(void) {
    extern sa2v_d1_slots *sa2v_rv2_cen_slots(void) __attribute__((weak));
    static sa2v_d1_slots now;
    sa2v_d3d9_d1_get(&now);
    const nce_ctx *c = sa2v_nce_top; if (!c) return;
    const uint32_t model = c->model, k = c->k + (cen_key_tex ? 4096u * now.tex[0] : 0u);   /* SA2V_RV2_CEN=2: the bound texture is part of the key */
    unsigned h = ((model * 2654435761u) ^ (k * 40503u)) % CEN_N; cen_ent *e = NULL;
    for (unsigned n = 0; n < CEN_N; n++, h = (h + 1) % CEN_N) {
        if (!cen_tab[h].nobs) { e = &cen_tab[h]; e->model = model; e->k = k; memcpy(e->first, &now, sizeof now); cen_n++; break; }
        if (cen_tab[h].model == model && cen_tab[h].k == k) { e = &cen_tab[h]; break; }
    }
    if (!e) { cen_lost++; return; }
    const uint32_t *nw = (const uint32_t *)(const void *)&now;
    for (unsigned w = 0; w < CEN_W; w++) if (nw[w] != e->first[w]) e->var[w >> 5] |= 1u << (w & 31u);
    memcpy(e->last, nw, sizeof e->last); e->nobs++; cen_obs++;
}
__attribute__((constructor)) static void rv2_cen_env(void) {
    const char *e = getenv("SA2V_RV2_CEN"); if (!e || !atoi(e)) return;
    cen_on = 1; cen_key_tex = atoi(e) >= 2; cen_tab = calloc(CEN_N, sizeof *cen_tab); sa2v_d1_cap = 7; sa2v_d1_cap_fn = rv2_cen_cap;
    for (unsigned w = 0; w < CEN_W; w++) { char nm[16]; if (cen_word_class(w, nm, sizeof nm)) cen_light[w >> 5] |= 1u << (w & 31u); }
}
void sa2v_rv2_cen_report(void) {
    if (!cen_on) return;
    uint64_t stand = 0, nstand = 0, nkeys = 0, with_var = 0; static uint32_t byword[CEN_W]; static uint64_t obs_by_word[CEN_W]; memset(byword, 0, sizeof byword); memset(obs_by_word, 0, sizeof obs_by_word);
    for (unsigned i = 0; i < CEN_N; i++) {
        const cen_ent *e = &cen_tab[i]; if (!e->nobs) continue;
        nkeys++; unsigned nonlight = 0, anyvar = 0;
        for (unsigned q = 0; q < (CEN_W + 31u) / 32u; q++) { if (e->var[q]) anyvar = 1; if (e->var[q] & ~cen_light[q]) nonlight = 1; }
        if (anyvar) with_var++;
        if (!nonlight) { stand += e->nobs; nstand++; }
        for (unsigned w = 0; w < CEN_W; w++) if ((e->var[w >> 5] >> (w & 31u) & 1u) && !(cen_light[w >> 5] >> (w & 31u) & 1u)) { byword[w]++; obs_by_word[w] += e->nobs; }
    }
    fprintf(stderr, "RV2CEN observations %llu (lost %llu) keys(model,strip) %llu | stand-alone keys (only light / per-frame / dead-lane words vary) %llu = %.1f %% of observations | keys with any varying word %llu\n",
            (unsigned long long)cen_obs, (unsigned long long)cen_lost, (unsigned long long)nkeys, (unsigned long long)nstand, cen_obs ? 100.0 * (double)stand / (double)cen_obs : 0.0, (unsigned long long)with_var);
    fprintf(stderr, "RV2CEN varying words outside the light rows (word: keys / observations):");
    unsigned shown = 0;
    for (unsigned w = 0; w < CEN_W; w++) if (byword[w]) { char nm[16]; cen_word_class(w, nm, sizeof nm); fprintf(stderr, " %s:%u/%llu", nm, byword[w], (unsigned long long)obs_by_word[w]); if (++shown >= 60) break; }
    fprintf(stderr, "\n");
    /* the first values of VS c20 and c153 (varying in every key) for the first keys: what are they? */
    { const unsigned vb = (unsigned)offsetof(sa2v_d1_slots, vb) / 4u; unsigned shown2 = 0;
      for (unsigned i = 0; i < CEN_N && shown2 < 4; i++) { const cen_ent *e = &cen_tab[i]; if (!e->nobs) continue; shown2++;
        float f[2][2][4]; const unsigned rr[2] = { 20u, 153u };
        for (unsigned q = 0; q < 2; q++) { memcpy(f[q][0], &e->first[vb + (rr[q] - D1_VB) * 4u], 16); memcpy(f[q][1], &e->last[vb + (rr[q] - D1_VB) * 4u], 16); }
        fprintf(stderr, "RV2CEN key %08x/%u nobs %u: c20 first (%g %g %g %g) last (%g %g %g %g) | c153 first (%g %g %g %g) last (%g %g %g %g)\n", e->model, e->k, e->nobs,
                f[0][0][0], f[0][0][1], f[0][0][2], f[0][0][3], f[0][1][0], f[0][1][1], f[0][1][2], f[0][1][3], f[1][0][0], f[1][0][1], f[1][0][2], f[1][0][3], f[1][1][0], f[1][1][1], f[1][1][2], f[1][1][3]); } }
}
#endif
