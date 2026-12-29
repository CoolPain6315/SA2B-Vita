/* sa2v_randnat.c: exact native of the MSVC runtime's rand() 0x7A89D8 (helper sonic-board, 2026-10-30).
 *
 * Why: on City Escape's board, Sonic_Main's spray spawner 0x754A20 (via 0x727540) creates ~2.6 particle tasks per call,
 * ~1.6 calls per tick, and each particle calls rand() six times (VERIFIED Vita evidence/ab-sonicprof: 0x754A20 excl
 * 0.158 ms/tick while boarding, 0.003 standing; 96 us per call, 27x its host cost). rand() itself is 9 instructions, but
 * the CRT's per-thread data lookup _getptd 0x7AC4D3 -> _getptd_noexit 0x7AC45A makes four import calls per rand
 * (GetLastError, TlsGetValue, FlsGetValue through the pointer cached in TLS, SetLastError), and on the Vita every import
 * takes the runtime lock and the import dispatcher.
 *
 * Path reproduced (the steady state: the thread's per-thread data block exists):
 *   7A89D8 call 7AC4D3 (_getptd): push esi; call 7AC45A (_getptd_noexit): push esi; push edi; call [GetLastError];
 *          mov edi,eax; push [917308h] (FLS index); call 7AC2E5: push esi; push [91730Ch] (TLS index); call [TlsGetValue]
 *          -> the FlsGetValue pointer (non-zero); pop esi; ret; call eax (FlsGetValue(FLS index) -> ptd, non-zero);
 *          push edi; call [SetLastError]; pop edi; mov eax,esi; pop esi; ret; (_getptd: esi non-zero) pop esi; ret
 *   7A89DD ecx = [ptd+14h] * 343FDh + 269EC3h; [ptd+14h] = ecx; eax = (ecx >> 16) & 7FFFh; ret
 * Effects: EAX, ECX, ESP + 4; EDX/EBX/EBP/ESI/EDI unchanged (the import dispatcher writes only EAX and ESP); x87 untouched;
 * the thread's last error unchanged (TlsGetValue / FlsGetValue set 0, SetLastError restores the value GetLastError read);
 * guest stack below ESP: the ten words the translated path leaves there (dead after the return, written anyway so the
 * verify mode compares the whole frame). The integer flags are not produced (dead: rand's callers test none after the
 * call; trig_nat / the x86c natives make the same assumption). Import statistics (rt->calls, slot_calls) are not counted;
 * the import time slice IS credited (sa2v_import_slice_credit), so the scheduler's yields stay at the same import.
 * Anything else (another thread than the main one, a TLS / FLS index not allocated, a null pointer or block, a cached
 * pointer that is not the FlsGetValue / TlsGetValue thunk, a slice that would yield inside the call) runs the translated
 * code (tsx_7a89d8) unchanged.
 *
 * Key: run.cfg rand_nat= (host env SA2V_RAND_NAT), default 0 = translated, unchanged; 1 = native; 2 = verify (each call:
 * the native on a copy of the state, the guest frame and the seed word, then the translated code on the real state;
 * compared: the 8 registers, the whole state block except the integer flags, guest bytes [ESP-40h, ESP+4), the seed word
 * and the thread's last error; the translated result is kept). RANDNAT line at stop. 0/1 can switch at any time (the
 * two paths leave identical state): live A/B "rand_nat".
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_rt.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_EAX VITA_EAX
#  define N_ECX VITA_ECX
#  define N_EDX VITA_EDX
#  define N_EBX VITA_EBX
#  define N_EBP VITA_EBP
#  define N_ESI VITA_ESI
#  define N_EDI VITA_EDI
#  define N_ESP VITA_ESP
#else
#  include "offsets_host.h"
#  define N_EAX HOST_EAX
#  define N_ECX HOST_ECX
#  define N_EDX HOST_EDX
#  define N_EBX HOST_EBX
#  define N_EBP HOST_EBP
#  define N_ESI HOST_ESI
#  define N_EDI HOST_EDI
#  define N_ESP HOST_ESP
#endif

typedef uint8_t u8;
typedef void *gfn(void *, uint32_t, void *);
gfn tsx_7a89d8;                        /* the translated 0x7A89D8 (lifted object, symbol renamed) */
extern volatile uint32_t sa2v_cur_fn;
void *sa2v_glue_rt(void);              /* tools/x87sem/glue/sa2v_glue.c */
void *sa2v_glue_thread_state(unsigned t);
int sa2v_import_slice_credit(sa2v_rt *rt, unsigned n);   /* runtime/imports/sa2v_import.c */

int sa2v_rand_nat;                     /* run.cfg rand_nat= / host env SA2V_RAND_NAT */
static uint32_t rn_fast, rn_slow, rn_ver, rn_mism, rn_mfield, rn_why[5];   /* why: thread, TLS, pointer, FLS/block, slice */
static int rn_first_field = -1; static unsigned rn_first_off;
#if !defined(__arm__)
static int rn_mut;                     /* host mutation check (SA2V_RAND_MUT=1..3): each must be caught */
#endif

static inline uint32_t rd32(const u8 *p) { uint32_t v; memcpy(&v, p, 4); return v; }
#if !defined(__arm__)
/* host census (SA2V_RAND_CALLERS=1): calls by return address, printed with the RANDNAT line */
static int rn_callers; static struct { uint32_t ra, n; } rn_ca[64]; static uint32_t rn_mm;
static void rn_caller_add(uint32_t ra, const u8 *g) {
    if (!rn_mm) { const uint32_t mm = rd32(g + 0x01D19CACu); if (mm) rn_mm = rd32(g + mm); }
    for (unsigned i = 0; i < 64; i++) { if (rn_ca[i].ra == ra) { rn_ca[i].n++; return; } if (!rn_ca[i].n) { rn_ca[i].ra = ra; rn_ca[i].n = 1; return; } }
}
#endif
static inline void wr32(u8 *p, uint32_t v) { memcpy(p, &v, 4); }

/* the main thread's state block and the runtime (fixed once set) */
static u8 *rn_main; static sa2v_rt *rn_rt;
/* the thunk the TLS slot points at: 1 = FlsGetValue, 2 = TlsGetValue, 0 = other (classified once per pointer) */
static uint32_t rn_fnp; static int rn_kind = -1;
static int rn_classify(uint32_t fnp) {
    const int sl = sa2v_slot_of_thunk(fnp);
    const sa2v_import *it = sl >= 0 ? sa2v_slot_info((uint32_t)sl) : NULL;
    if (!it || it->conv != SA2V_STDCALL || it->argc != 1u || strcmp(it->dll, "kernel32.dll")) return 0;
    if (!strcmp(it->name, "FlsGetValue")) return 1;
    if (!strcmp(it->name, "TlsGetValue")) return 2;
    return 0;
}
/* the lookup, all reads; 0 = the translated code must run. *ptd = the per-thread block. */
static inline __attribute__((always_inline)) int rn_lookup(u8 *s, u8 *g, uint32_t *ptd) {
    if (__builtin_expect(s != rn_main, 0)) {
        if (!rn_main) { rn_main = (u8 *)sa2v_glue_thread_state(0); rn_rt = (sa2v_rt *)sa2v_glue_rt(); }
        if (s != rn_main || !rn_rt) { rn_why[0]++; return 0; }
    }
    sa2v_rt *const rt = rn_rt;
    if (!rt->hooks.rt_enter && rt->cur != 0) { rn_why[0]++; return 0; }   /* single-lock scheduler: the handlers use rt->cur */
    const sa2v_thread *th = &rt->threads[0];
    const uint32_t ti = rd32(g + 0x91730Cu), fi = rd32(g + 0x917308u);
    if (ti >= SA2V_TLS_SLOTS || !rt->tls_taken[ti]) { rn_why[1]++; return 0; }
    const uint32_t fnp = th->tls[ti];
    if (fnp != rn_fnp || rn_kind < 0) { rn_fnp = fnp; rn_kind = fnp ? rn_classify(fnp) : 0; }
    uint32_t p;
    if (rn_kind == 1) { if (fi >= SA2V_FLS_SLOTS || !rt->fls_taken[fi]) { rn_why[3]++; return 0; } p = th->fls[fi]; }
    else if (rn_kind == 2) { if (fi >= SA2V_TLS_SLOTS || !rt->tls_taken[fi]) { rn_why[3]++; return 0; } p = th->tls[fi]; }
    else { rn_why[2]++; return 0; }
    if (!p) { rn_why[3]++; return 0; }
    *ptd = p;
    return 1;
}
/* ov26-tick1 (sa2v_ticknat.c verify): the main thread's per-thread block (its +14h = the rand seed); 0 = unknown here */
int sa2v_randnat_ptd(void *s, void *g, uint32_t *ptd) { return rn_lookup((u8 *)s, (u8 *)g, ptd); }
/* the commit (after rn_lookup said yes) */
static inline __attribute__((always_inline)) void rn_commit(u8 *s, u8 *g, uint32_t ptd) {
    const uint32_t e = rd32(s + N_ESP), esi = rd32(s + N_ESI), edi = rd32(s + N_EDI);
    const uint32_t le = rn_rt->threads[0].last_error;
    wr32(g + (uint32_t)(e - 0x04u), 0x7A89DDu);              /* call 7AC4D3 */
    wr32(g + (uint32_t)(e - 0x08u), esi);                    /* push esi */
    wr32(g + (uint32_t)(e - 0x0Cu), 0x7AC4DBu);              /* call 7AC45A */
    wr32(g + (uint32_t)(e - 0x10u), esi);                    /* push esi */
    wr32(g + (uint32_t)(e - 0x14u), edi);                    /* push edi */
    wr32(g + (uint32_t)(e - 0x18u), le);                     /* (GetLastError's return 7AC464, FLS index, then) push edi */
    wr32(g + (uint32_t)(e - 0x1Cu), 0x7AC4CEu);              /* (7AC471, 7AC473, then) call [SetLastError] */
    wr32(g + (uint32_t)(e - 0x20u), esi);                    /* 7AC2E5: push esi */
    wr32(g + (uint32_t)(e - 0x24u), rd32(g + 0x91730Cu));    /* push [91730Ch] */
    wr32(g + (uint32_t)(e - 0x28u), 0x7AC2F4u);              /* call [TlsGetValue] */
    u8 *hp = g + (uint32_t)(ptd + 0x14u);
    uint32_t h = rd32(hp) * 0x343FDu + 0x269EC3u;
#if !defined(__arm__)
    if (rn_mut == 1) h ^= 1u;
#endif
    wr32(hp, h);
    wr32(s + N_EAX, (h >> 16) & 0x7FFFu);
    wr32(s + N_ECX, h);
    wr32(s + N_ESP, e + 4u);
#if !defined(__arm__)
    if (rn_mut == 2) g[(uint32_t)(e - 0x1Cu)] ^= 1u;
    else if (rn_mut == 3) s[N_EDX] ^= 1u;
#endif
}

/* verify mode */
#define RN_SBYTES 4096   /* the glue's state block (SA2V_GLUE_STATE_BYTES) */
#define RN_GLO 0x40u
#define RN_GBYTES (RN_GLO + 4u)   /* guest bytes [ESP-40h, ESP+4) */
static int rn_compare(const u8 *s, const u8 *sn, const u8 *g, const u8 *gn, uint32_t lo, uint32_t h_t, uint32_t h_n, uint32_t le_t, uint32_t le_n) {
    static const unsigned F[] = {N_EAX, N_ECX, N_EDX, N_EBX, N_EBP, N_ESI, N_EDI, N_ESP};
    int bad = 0;
    for (unsigned i = 0; i < 8; i++)
        if (memcmp(s + F[i], sn + F[i], 4)) { bad = 1; rn_mfield |= 1u << i; if (rn_first_field < 0) rn_first_field = (int)i; }
    /* field 8: the whole state block except the integer flags (ArithFlags + rflags, [2064, 2088): dead after the call) */
    if (memcmp(s, sn, 2064) || memcmp(s + 2088, sn + 2088, RN_SBYTES - 2088)) {
        bad = 1; rn_mfield |= 1u << 8;
        if (rn_first_field < 0) { unsigned k = 0; while (k < RN_SBYTES && (s[k] == sn[k] || (k >= 2064 && k < 2088))) k++; rn_first_field = 8; rn_first_off = k; }
    }
    if (memcmp(g + lo, gn, RN_GBYTES)) {   /* field 9: the guest frame */
        bad = 1; rn_mfield |= 1u << 9;
        if (rn_first_field < 0) { unsigned k = 0; while (g[lo + k] == gn[k]) k++; rn_first_field = 9; rn_first_off = k; }
    }
    if (h_t != h_n) { bad = 1; rn_mfield |= 1u << 10; if (rn_first_field < 0) rn_first_field = 10; }    /* the seed word */
    if (le_t != le_n) { bad = 1; rn_mfield |= 1u << 11; if (rn_first_field < 0) rn_first_field = 11; }  /* last error */
    return bad;
}
static void rn_verify(u8 *s, uint32_t pc, u8 *g) {
    static u8 sv[RN_SBYTES], sn[RN_SBYTES], gsv[RN_GBYTES], gn[RN_GBYTES];   /* main thread only (rn_lookup) */
    uint32_t ptd;
    if (!rn_lookup(s, g, &ptd)) { rn_slow++; tsx_7a89d8(s, pc, g); return; }
    const uint32_t e = rd32(s + N_ESP), lo = e - RN_GLO;
    u8 *hp = g + (uint32_t)(ptd + 0x14u);
    const uint32_t h0 = rd32(hp), le0 = rn_rt->threads[0].last_error;
    memcpy(sv, s, RN_SBYTES); memcpy(gsv, g + lo, RN_GBYTES);
    rn_commit(s, g, ptd);
    const uint32_t hn = rd32(hp), len = rn_rt->threads[0].last_error;
    memcpy(sn, s, RN_SBYTES); memcpy(gn, g + lo, RN_GBYTES);
    memcpy(s, sv, RN_SBYTES); memcpy(g + lo, gsv, RN_GBYTES); wr32(hp, h0);
    tsx_7a89d8(s, pc, g);
    rn_ver++;
    rn_mism += (uint32_t)rn_compare(s, sn, g, gn, lo, rd32(hp), hn, rn_rt->threads[0].last_error, len);
    (void)le0;
}

void sa2v_randnat_dump(void (*out)(const char *));
#if !defined(__arm__)
static void rn_host_line(const char *l) { printf("%s\n", l); fflush(stdout); }
#define RN_HOST_TICK() do { if (((rn_fast + rn_slow + rn_ver) & 4095u) == 0) sa2v_randnat_dump(rn_host_line); } while (0)   /* the host harness ends with _exit */
#else
#define RN_HOST_TICK() do { } while (0)
#endif
static __attribute__((noinline)) void *rn_run(void *state, uint32_t pc, void *memory, const int m) {   /* apart: the
    key-off path below saves no registers */
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (m & 2) { rn_verify(s, pc, g); RN_HOST_TICK(); return memory; }
    sa2v_cur_fn = 0x7A89D8u;
#if !defined(__arm__)
    if (rn_callers) rn_caller_add(rd32(g + rd32(s + N_ESP)), g);
#endif
    uint32_t ptd;
    if (rn_lookup(s, g, &ptd)) {
        if (sa2v_import_slice_credit(rn_rt, 4u)) { rn_commit(s, g, ptd); rn_fast++; RN_HOST_TICK(); return memory; }
        rn_why[4]++;
    }
    rn_slow++; RN_HOST_TICK();
    return tsx_7a89d8(state, pc, memory);
}
void *sub_7a89d8(void *state, uint32_t pc, void *memory) {
    const int m = sa2v_rand_nat;
    if (!(m & 3)) return tsx_7a89d8(state, pc, memory);
    return rn_run(state, pc, memory, m);
}

void sa2v_randnat_dump(void (*out)(const char *)) {
    if (!sa2v_rand_nat && !rn_fast && !rn_ver) return;
    char b[256];
    snprintf(b, sizeof b, "RANDNAT mode %d fast %u slow %u (thread %u tls %u ptr %u fls %u slice %u) verify %u mism %u fields 0x%x first %d+%u",
             sa2v_rand_nat, (unsigned)rn_fast, (unsigned)rn_slow, (unsigned)rn_why[0], (unsigned)rn_why[1], (unsigned)rn_why[2],
             (unsigned)rn_why[3], (unsigned)rn_why[4], (unsigned)rn_ver, (unsigned)rn_mism, (unsigned)rn_mfield, rn_first_field, rn_first_off);
    out(b);
#if !defined(__arm__)
    if (rn_callers) {
        int n = snprintf(b, sizeof b, "RANDNAT callers (memman alloc %#x):", rn_mm);
        for (int r = 0; r < 12; r++) { int k = -1; for (int i = 0; i < 64; i++) if (rn_ca[i].n && !(rn_ca[i].n & 0x80000000u) && (k < 0 || rn_ca[i].n > rn_ca[k].n)) k = i;
            if (k < 0) break; n += snprintf(b + n, sizeof b - (size_t)n, " %x:%u", rn_ca[k].ra, rn_ca[k].n); rn_ca[k].n |= 0x80000000u; if (n > 220) break; }
        for (int i = 0; i < 64; i++) rn_ca[i].n &= 0x7FFFFFFFu;
        out(b);
    }
#endif
}

#if !defined(__arm__)
static void rn_host_dump(void) { sa2v_randnat_dump(rn_host_line); }
__attribute__((constructor)) static void randnat_env(void) {
    const char *e = getenv("SA2V_RAND_NAT"); if (e) sa2v_rand_nat = atoi(e);
    e = getenv("SA2V_RAND_MUT"); if (e) rn_mut = atoi(e);
    rn_callers = getenv("SA2V_RAND_CALLERS") != NULL;
    atexit(rn_host_dump);
}
#endif
