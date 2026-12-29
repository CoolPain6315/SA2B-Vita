/* census_post.c: HOST-ONLY census for core-0 step 4.6 (docs/CRI_SYNTH_POST_20261212.md): can the whole CriAuSynth per-voice job 0x846BF0
 * be posted to the audio thread? Wraps sub_846bf0 (the translated body is linked renamed tsx_846bf0) and sub_77ee90 (the sound manager,
 * tsx_77ee90) and records every MAIN-thread read / write of the objects that job touches:
 *   SYNTH  this .. this+0x7C0 (the CriAuSynth object, ECX of 0x846BF0)
 *   GROUP  [this+0x774] the AISAC group object (+8 slot array pointer, +0xC count)
 *   SLOTS  the slot array [group+8], count*4 bytes
 *   AISAC  every non-null slot object
 *   PLAYER [arg+0x394] (the CriAuPlayerLoc whose status method / apply targets the chain calls), 0x7C0 bytes
 * Method: those pages are PROT_NONE; a fault is logged (phase, read/write from the x86 page-fault error code, region, 4-byte field offset,
 * host PC of the accessing instruction) and the instruction is single-stepped (TF) with the page open, then re-protected
 * (tools/watch pattern of runtime/native/sa2v_watch_host.c). Phases: J = inside 0x846BF0, M = inside the sound manager 0x77EE90 but
 * outside a job, O = outside the manager (the rest of the game tick). Host PC -> function: map with `nm -n` (post-processed by
 * tools/crinat/census_post.py). Also: calls of 0x846BF0 per manager call, EAX it returns, [this+0xD4] before / after, and the
 * distinct `this` count.
 * Never built for the Vita. Env SA2V_CPOST=1 enables it (else the wrappers only forward). */
#if !defined(__arm__)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include <mach-o/dyld.h>
typedef uint8_t u8;
typedef struct { uint32_t v; } __attribute__((packed)) u32u;
static inline uint32_t rd32(const u8 *p) { return ((const u32u *)p)->v; }
extern uint8_t *g_guest;
void *tsx_846bf0(void *state, uint32_t pc, void *memory);
void *tsx_77ee90(void *state, uint32_t pc, void *memory);

enum { R_SYNTH, R_GROUP, R_SLOTS, R_AISAC, R_PLAYER, R_N };
static const char *rname[R_N] = { "SYNTH", "GROUP", "SLOTS", "AISAC", "PLAYER" };
#define MAXR 8192
typedef struct { uint32_t lo, hi; int kind; uint64_t last_tick; uint8_t pend; } rng;
static rng rs[MAXR]; static int nrs;
#define MAXP 8192
static uintptr_t pages[MAXP]; static int npages;
static long pgsz;
static int on, armed_handler;
static pthread_t main_th; static int have_main;
static int phase_mgr, phase_job;     /* depth counters */
static struct sigaction old_segv, old_bus;

typedef struct { uint8_t phase, rw, kind, vt; uint16_t off; uint64_t pc; uint64_t n; } ev_t;
#define MAXE 16384
static ev_t ev[MAXE]; static int nev; static uint64_t nfault_all, nfault_watched, nfault_other_thread;
static __thread uintptr_t open_pg[4]; static __thread int n_open;

static uint32_t seen_this[256]; static int n_this;
static uint64_t mgr_calls;
static uint64_t calls, eax_hist[4], d4_pairs[4][4], calls_in_mgr_hist[128];
typedef struct { uint8_t rw, vt, kind; uint16_t off; uint64_t pc; uint64_t n; } cf_t;
static cf_t cf[2048]; static int ncf; static uint64_t pend_any, pend_any_high;   /* sanity: all main accesses to a pending object (any offset) / those outside [0x28,0x75C) */
static uint32_t calls_this_mgr; static uint64_t vt_hist[3], nobj_hist[9];
static uint64_t ranges_added, players_seen, pred_ok, pred_bad, pred_first;

static int page_known(uintptr_t pg) { for (int i = 0; i < npages; i++) if (pages[i] == pg) return 1; return 0; }
static void add_range(uint32_t lo, uint32_t hi, int kind) {
    if (!lo || hi <= lo || nrs >= MAXR) return;
    for (int i = 0; i < nrs; i++) if (rs[i].lo == lo && rs[i].hi == hi && rs[i].kind == kind) { rs[i].last_tick = mgr_calls; return; }
    rs[nrs].lo = lo; rs[nrs].hi = hi; rs[nrs].kind = kind; rs[nrs].last_tick = mgr_calls; nrs++; ranges_added++;
    const uintptr_t a = ((uintptr_t)(g_guest + lo)) & ~(uintptr_t)(pgsz - 1), b = (uintptr_t)(g_guest + hi);
    for (uintptr_t p = a; p < b; p += (uintptr_t)pgsz) {
        if (page_known(p) || npages >= MAXP) continue;
        pages[npages++] = p;
        mprotect((void *)p, (size_t)pgsz, PROT_NONE);
    }
}
static int find_range(uint32_t ga, uint32_t *off, uint32_t *lo, int *pend) {
    /* a range counts only while its object is live: re-registered by a job within the last 2 manager calls (freed memory is reused) */
    for (int i = 0; i < nrs; i++) if (ga >= rs[i].lo && ga < rs[i].hi && mgr_calls - rs[i].last_tick <= 2) { *off = ga - rs[i].lo; *lo = rs[i].lo; *pend = rs[i].pend; return rs[i].kind; }
    return -1;
}
static void on_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = ucv; const uintptr_t a = (uintptr_t)si->si_addr, pg = a & ~(uintptr_t)(pgsz - 1);
    if (!on || !g_guest || !page_known(pg)) {
        struct sigaction *o = sig == SIGBUS ? &old_bus : &old_segv;
        if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, ucv); else if (o->sa_handler != SIG_DFL && o->sa_handler != SIG_IGN) o->sa_handler(sig);
        else { signal(sig, SIG_DFL); raise(sig); }
        return;
    }
    nfault_all++;
    mprotect((void *)pg, (size_t)pgsz, PROT_READ | PROT_WRITE);
    if (have_main && pthread_equal(main_th, pthread_self())) {
        uint32_t off = 0, lo = 0; int pend = 0; const int kind = find_range((uint32_t)(a - (uintptr_t)g_guest), &off, &lo, &pend);
        if (kind >= 0) {
            nfault_watched++;
            const int rw = (uc->uc_mcontext->__es.__err & 2) ? 1 : 0, ph = phase_job ? 0 : phase_mgr ? 1 : 2;
            const uint64_t pc = uc->uc_mcontext->__ss.__rip; const uint16_t o4 = (uint16_t)(off & ~3u);
            uint8_t vt = 3;   /* vtable word of the object, readable only when its first page is the open one: 0 = 0x8996FC (846BF0's class) 1 = 0x899754 2 = other 3 = unknown */
            if (kind == R_SYNTH && (((uintptr_t)(g_guest + lo)) & ~(uintptr_t)(pgsz - 1)) == pg) { const uint32_t v = rd32(g_guest + lo); vt = v == 0x8996FC ? 0 : v == 0x899754 ? 1 : 2; }
            if (kind == R_SYNTH && pend && !phase_job) { pend_any++; if (off < 0x28 || off >= 0x75C) pend_any_high++; }
            if (pend && !phase_job && ((kind == R_SYNTH && off >= 0x28 && off < 0x75C) || ((kind == R_GROUP || kind == R_SLOTS) && rw == 1))) {   /* a main access to the job's fields after the job, before the next manager call = would need a fence */
                int c = 0; for (; c < ncf; c++) if (cf[c].rw == rw && cf[c].vt == vt && cf[c].kind == kind && cf[c].off == o4 && cf[c].pc == pc) break;
                if (c == ncf && ncf < 2048) { cf[c].rw = (uint8_t)rw; cf[c].vt = vt; cf[c].kind = (uint8_t)kind; cf[c].off = o4; cf[c].pc = pc; cf[c].n = 0; ncf++; }
                if (c < ncf) cf[c].n++;
            }
            int k = 0; for (; k < nev; k++) if (ev[k].phase == ph && ev[k].rw == rw && ev[k].kind == kind && ev[k].vt == vt && ev[k].off == o4 && ev[k].pc == pc) break;
            if (k == nev && nev < MAXE) { ev[k].phase = (uint8_t)ph; ev[k].rw = (uint8_t)rw; ev[k].kind = (uint8_t)kind; ev[k].vt = vt; ev[k].off = o4; ev[k].pc = pc; ev[k].n = 0; nev++; }
            if (k < nev) ev[k].n++;
        }
    } else nfault_other_thread++;
    if (n_open < 4) open_pg[n_open++] = pg;
    uc->uc_mcontext->__ss.__rflags |= 0x100u;
}
static void on_trap(int sig, siginfo_t *si, void *ucv) {
    (void)sig; (void)si; ucontext_t *uc = ucv;
    for (int i = 0; i < n_open; i++) mprotect((void *)open_pg[i], (size_t)pgsz, PROT_NONE);
    n_open = 0;
    uc->uc_mcontext->__ss.__rflags &= ~(uint64_t)0x100u;
}
static void report(void) {
    if (!on) return;
    const intptr_t slide = _dyld_get_image_vmaddr_slide(0);
    fprintf(stderr, "CPOST summary: jobs %llu mgr-calls %llu distinct-this %d ranges %llu pages %d faults all %llu watched-main %llu other-thread %llu events %d\n",
        (unsigned long long)calls, (unsigned long long)mgr_calls, n_this, (unsigned long long)ranges_added, npages,
        (unsigned long long)nfault_all, (unsigned long long)nfault_watched, (unsigned long long)nfault_other_thread, nev);
    fprintf(stderr, "CPOST eax-of-846bf0 0/1/2/other %llu/%llu/%llu/%llu\n", (unsigned long long)eax_hist[0], (unsigned long long)eax_hist[1], (unsigned long long)eax_hist[2], (unsigned long long)eax_hist[3]);
    fprintf(stderr, "CPOST job-this-vtable 8996FC/899754/other %llu/%llu/%llu | live AISAC objects per job 0..8+ %llu %llu %llu %llu %llu %llu %llu %llu %llu\n", (unsigned long long)vt_hist[0], (unsigned long long)vt_hist[1], (unsigned long long)vt_hist[2], (unsigned long long)nobj_hist[0], (unsigned long long)nobj_hist[1], (unsigned long long)nobj_hist[2], (unsigned long long)nobj_hist[3], (unsigned long long)nobj_hist[4], (unsigned long long)nobj_hist[5], (unsigned long long)nobj_hist[6], (unsigned long long)nobj_hist[7], (unsigned long long)nobj_hist[8]);
    fprintf(stderr, "CPOST d4-prediction ([this+0x3C0]&4 ? [arg+0xAC] : [this+0x484]) ok %llu bad %llu (first-sync cases %llu)\n", (unsigned long long)pred_ok, (unsigned long long)pred_bad, (unsigned long long)pred_first);
    for (int b = 0; b < 4; b++) for (int c = 0; c < 4; c++) if (d4_pairs[b][c])
        fprintf(stderr, "CPOST d4 before %d after %d : %llu\n", b, c, (unsigned long long)d4_pairs[b][c]);
    for (int i = 0; i < 128; i++) if (calls_in_mgr_hist[i]) fprintf(stderr, "CPOST jobs-per-mgr-call %d : %llu\n", i, (unsigned long long)calls_in_mgr_hist[i]);
    fprintf(stderr, "CPOST pending-object accesses (sanity): any offset %llu, outside [0x28,0x75C) %llu, inside (conflicts) %d distinct\n", (unsigned long long)pend_any, (unsigned long long)pend_any_high, ncf);
    for (int i = 0; i < ncf; i++) fprintf(stderr, "CPOSTCF %c %c %s +%04x pc %llx n %llu\n", "ABOU"[cf[i].vt], "RW"[cf[i].rw], rname[cf[i].kind], cf[i].off, (unsigned long long)(cf[i].pc - (uint64_t)slide), (unsigned long long)cf[i].n);
    for (int i = 0; i < nev; i++)
        fprintf(stderr, "CPOSTEV %c %c %s%c +%04x pc %llx n %llu\n", "JMO"[ev[i].phase], "RW"[ev[i].rw], rname[ev[i].kind], "ABOU"[ev[i].vt], ev[i].off,
            (unsigned long long)(ev[i].pc - (uint64_t)slide), (unsigned long long)ev[i].n);
    fflush(stderr);
}
static void arm_handlers(void) {
    pgsz = sysconf(_SC_PAGESIZE);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, &old_segv); sigaction(SIGBUS, &sa, &old_bus);
    struct sigaction st; memset(&st, 0, sizeof st); st.sa_sigaction = on_trap; st.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &st, NULL);
    atexit(report);
    armed_handler = 1;
}
__attribute__((constructor)) static void cpost_init(void) { on = getenv("SA2V_CPOST") != NULL; }

void *sub_846bf0(void *state, uint32_t pc, void *memory) {
    if (!on) return tsx_846bf0(state, pc, memory);
    u8 *g = (u8 *)memory; const u8 *s = (const u8 *)state;
    if (!have_main) { main_th = pthread_self(); have_main = 1; }
    if (!pthread_equal(main_th, pthread_self())) return tsx_846bf0(state, pc, memory);
    if (!armed_handler) arm_handlers();
    const uint32_t th = rd32(s + HOST_ECX), arg = rd32(g + rd32(s + HOST_ESP) + 4);
    calls++; calls_this_mgr++;
    {   int f = 0; for (int i = 0; i < n_this; i++) if (seen_this[i] == th) { f = 1; break; }
        if (!f && n_this < 256) seen_this[n_this++] = th; }
    /* register the objects (only when not yet known; arming is idempotent) */
    /* these census reads fault-log as phase J at the wrapper PC; census_post.py drops sub_846bf0 / sub_77ee90 itself */
    const uint32_t grp = rd32(g + th + 0x774), player = rd32(g + arg + 0x394);
    uint32_t slots = 0, cnt = 0; if (grp) { slots = rd32(g + grp + 8); cnt = rd32(g + grp + 0xC); }
    if (cnt > 256) cnt = 256;
    uint32_t objs[256]; uint32_t nobj = 0;
    for (uint32_t i = 0; i < cnt; i++) { const uint32_t o = rd32(g + slots + i * 4); if (o) objs[nobj++] = o; }
    { const uint32_t v = rd32(g + th); vt_hist[v == 0x8996FC ? 0 : v == 0x899754 ? 1 : 2]++; nobj_hist[nobj < 8 ? nobj : 8]++; }
    const uint32_t d4b = rd32(g + th + 0xD4);
    const uint32_t d4pred = (rd32(g + th + 0x3C0) & 4u) ? rd32(g + arg + 0xAC) : rd32(g + th + 0x484), first = !(rd32(g + th + 0x3C0) & 4u);
    add_range(th, th + 0x7C0, R_SYNTH);
    if (grp) add_range(grp, grp + 0x20, R_GROUP);
    if (slots && cnt) add_range(slots, slots + cnt * 4, R_SLOTS);
    for (uint32_t i = 0; i < nobj; i++) add_range(objs[i], objs[i] + 0x40, R_AISAC);
    if (player) { add_range(player, player + 0x7C0, R_PLAYER); players_seen++; }
    phase_job++;
    void *r = tsx_846bf0(state, pc, memory);
    phase_job--;
    for (int i = 0; i < nrs; i++) if ((rs[i].kind == R_SYNTH && rs[i].lo == th) || (rs[i].kind == R_GROUP && rs[i].lo == grp) || (rs[i].kind == R_SLOTS && rs[i].lo == slots)) rs[i].pend = 1;
    const uint32_t eax = rd32((const u8 *)state + HOST_EAX); eax_hist[eax < 3 ? eax : 3]++;
    { const uint32_t d4a = rd32(g + th + 0xD4); if (first) pred_first++; if (d4a == d4pred) pred_ok++; else pred_bad++; d4_pairs[d4b < 3 ? d4b : 3][d4a < 3 ? d4a : 3]++; }
    return r;
}
void *sub_77ee90(void *state, uint32_t pc, void *memory) {
    if (!on) return tsx_77ee90(state, pc, memory);
    if (!have_main) { main_th = pthread_self(); have_main = 1; }
    if (!pthread_equal(main_th, pthread_self())) return tsx_77ee90(state, pc, memory);
    phase_mgr++; mgr_calls++; calls_this_mgr = 0;
    for (int i = 0; i < nrs; i++) rs[i].pend = 0;   /* the fence: all previous jobs are done */
    void *r = tsx_77ee90(state, pc, memory);
    phase_mgr--;
    calls_in_mgr_hist[calls_this_mgr < 127 ? calls_this_mgr : 127]++;
    if (mgr_calls % 100 == 0) report();   /* the harness leaves through _exit: cumulative tables, the last one counts */
    return r;
}
#endif
