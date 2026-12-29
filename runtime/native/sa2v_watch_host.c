/* sa2v_watch_host.c: HOST-ONLY write watch for the Phase 3 index work (never built for the Vita; tools/profile/build_mods.sh
 * links it into the host harness). SA2V_WATCH=1: guest pages are write-protected (PROT_READ); each write to a watched
 * range faults, is logged as (range, offset class, host PC of the writer) and single-stepped (TF) with the page open,
 * then the page is protected again. Ranges: the SET list 0x1DDE280 + 16 * 0x600 (offset class = field: 0 count byte,
 * 2 flags, 4 object, 8 record, C data) and the camera area table 0x15224E8..0x1522510 from the start; the SET records
 * (sa2v_setnat.c at the index build, through sa2v_watch_hook_set) and the camera area entries (sa2v_camnat.c, each
 * 0x4F04B0 call's list, through sa2v_watch_hook_cam) when known. Caveat: a file read (host read()) into a watched page
 * fails (EFAULT) instead of faulting; arm only for runs that do not reload those pages from files. The log (WATCH lines: count, range, class, writer PC - slide) is printed every SA2V_WATCH_EVERY
 * faults, every 2 s (after a WATCHSNAP line) and at exit; map PCs to functions with `nm -n prof_glue`. */
#if !defined(__arm__)
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <mach-o/dyld.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>
extern uint8_t *g_guest;
typedef struct { uint32_t lo, hi, cls_mod; char name[12]; } wrange;
static wrange wr[16]; static volatile int nwr;
typedef struct { uint32_t r, cls; uint64_t pc; uint64_t n; } wrec;
static wrec wl[4096]; static int nwl;
static struct sigaction old_segv, old_bus;
static volatile int armed; static uintptr_t open_page; static long pgsz;
static uint64_t nfault, every;
static void wprint(void) {
    const intptr_t slide = _dyld_get_image_vmaddr_slide(0);
    for (int i = 0; i < nwl; i++)
        printf("WATCH %llu writes range %s class %x writer pc 0x%llx\n", (unsigned long long)wl[i].n, wr[wl[i].r].name, wl[i].cls, (unsigned long long)(wl[i].pc - (uint64_t)slide));
    fflush(stdout);
}
static int protect_range(uint32_t lo, uint32_t hi) {
    const uintptr_t a = ((uintptr_t)(g_guest + lo)) & ~(uintptr_t)(pgsz - 1), b = (uintptr_t)(g_guest + hi);
    return mprotect((void *)a, b - a, PROT_READ);
}
void sa2v_watch_add(const char *name, uint32_t lo, uint32_t hi, uint32_t cls_mod) {
    if (!armed || nwr >= 16 || hi <= lo) return;
    for (int i = 0; i < nwr; i++) if (wr[i].lo == lo && wr[i].hi == hi) return;
    wrange *w = &wr[nwr]; w->lo = lo; w->hi = hi; w->cls_mod = cls_mod; snprintf(w->name, sizeof w->name, "%s", name);
    __sync_synchronize(); nwr++;
    if (protect_range(lo, hi)) { printf("WATCH mprotect failed for %s\n", name); fflush(stdout); }
    uint32_t v0; memcpy(&v0, g_guest + lo, 4);
    printf("WATCH armed %s %08x..%08x (first dword %08x)\n", name, lo, hi, v0); fflush(stdout);
}
static int page_watched(uintptr_t page) {
    for (int i = 0; i < nwr; i++) {
        const uintptr_t a = ((uintptr_t)(g_guest + wr[i].lo)) & ~(uintptr_t)(pgsz - 1), b = (uintptr_t)(g_guest + wr[i].hi);
        if (page >= a && page < b) return 1;
    }
    return 0;
}
static void on_segv(int sig, siginfo_t *si, void *ucv) {
    ucontext_t *uc = ucv; const uintptr_t a = (uintptr_t)si->si_addr, page = a & ~(uintptr_t)(pgsz - 1);
    if (!armed || !g_guest || a < (uintptr_t)g_guest || !page_watched(page)) {
        struct sigaction *o = sig == SIGBUS ? &old_bus : &old_segv;
        if (o->sa_flags & SA_SIGINFO) o->sa_sigaction(sig, si, ucv); else if (o->sa_handler != SIG_DFL && o->sa_handler != SIG_IGN) o->sa_handler(sig);
        else { signal(sig, SIG_DFL); raise(sig); }
        return;
    }
    const uint32_t ga = (uint32_t)(a - (uintptr_t)g_guest);
    for (int i = 0; i < nwr; i++) if (ga >= wr[i].lo && ga < wr[i].hi) {
        const uint32_t cls = wr[i].cls_mod ? (ga - wr[i].lo) % wr[i].cls_mod : 0; const uint64_t pc = uc->uc_mcontext->__ss.__rip;
        int k = 0; for (; k < nwl; k++) if (wl[k].r == (uint32_t)i && wl[k].cls == cls && wl[k].pc == pc) break;
        if (k == nwl && nwl < 4096) { wl[k].r = (uint32_t)i; wl[k].cls = cls; wl[k].pc = pc; wl[k].n = 0; nwl++; }
        if (k < nwl) wl[k].n++;
        break;
    }
    mprotect((void *)page, (size_t)pgsz, PROT_READ | PROT_WRITE);
    open_page = page;
    uc->uc_mcontext->__ss.__rflags |= 0x100u;   /* single step the writing instruction */
    ++nfault; if (every && nfault % every == 0) wprint();
}
static void on_trap(int sig, siginfo_t *si, void *ucv) {
    (void)sig; (void)si; ucontext_t *uc = ucv;
    if (open_page) { mprotect((void *)open_page, (size_t)pgsz, PROT_READ); open_page = 0; }
    uc->uc_mcontext->__ss.__rflags &= ~(uint64_t)0x100u;
}
static void *arm_thread(void *p) {
    (void)p;
    for (;;) {   /* wait for the harness: guest memory mapped and its own fault handler installed */
        struct sigaction cur; sigaction(SIGSEGV, NULL, &cur);
        if (g_guest && ((cur.sa_flags & SA_SIGINFO) ? (void *)cur.sa_sigaction != (void *)on_segv : cur.sa_handler != SIG_DFL)) break;
        usleep(200);
    }
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, &old_segv); sigaction(SIGBUS, &sa, &old_bus);
    struct sigaction st; memset(&st, 0, sizeof st); st.sa_sigaction = on_trap; st.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &st, NULL);
    armed = 1;
    { extern void (*sa2v_watch_hook_set)(const char *, uint32_t, uint32_t, uint32_t), (*sa2v_watch_hook_cam)(const char *, uint32_t, uint32_t, uint32_t);
      sa2v_watch_hook_set = sa2v_watch_add; sa2v_watch_hook_cam = sa2v_watch_add; }   /* the index build / first camera call add their ranges */
    sa2v_watch_add("setlist", 0x01DDE280u, 0x01DDE280u + 16u * 0x600u, 16);
    sa2v_watch_add("camtable", 0x015224E8u, 0x01522510u, 4);
    for (unsigned snap = 1;; snap++) { sleep(2); printf("WATCHSNAP %u faults %llu\n", snap, (unsigned long long)nfault); wprint(); }
    return NULL;
}
__attribute__((constructor)) static void watch_init(void) {
    if (!getenv("SA2V_WATCH")) return;
    pgsz = sysconf(_SC_PAGESIZE); every = getenv("SA2V_WATCH_EVERY") ? strtoull(getenv("SA2V_WATCH_EVERY"), NULL, 10) : 0;
    atexit(wprint);
    pthread_t t; pthread_create(&t, NULL, arm_thread, NULL); pthread_detach(t);
}
#endif
