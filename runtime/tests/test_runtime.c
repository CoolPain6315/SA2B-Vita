/* Host unit tests for the sa2v runtime (plain C, run on the Mac: `make test`).
 * Each test drives the real dispatcher: it builds a fake guest stack (args, return address), calls
 * sa2v_import_call() with a register-state buffer, and checks EAX, ESP and the guest memory. */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { g_checks++; uint64_t _a = (uint64_t)(a), _b = (uint64_t)(b); \
    if (_a != _b) { g_fail++; printf("  FAIL %s:%d  %s == %s  (%#llx vs %#llx)\n", __FILE__, __LINE__, #a, #b, \
    (unsigned long long)_a, (unsigned long long)_b); } } while (0)

#define WIN_LO 0x200000u
#define WIN_HI 0x1200000u
#define STACK_TOP 0x300000u
#define SCRATCH 0x1000000u       /* test scratch inside the window, above the heap */
static uint8_t *g_mem;
static sa2v_rt g_rt;
static uint8_t g_state[4096];

static uint8_t g_ts[SA2V_MAX_THREADS][4096];
static int g_sched_active;
static void setup(void) {
    free(g_mem);
    g_mem = calloc(WIN_HI, 1);
    sa2v_rt_init(&g_rt, g_mem, WIN_LO, WIN_HI, 0x400000, 0x500000, 0x600000, 0x1000000);
    sa2v_rt_set_current(&g_rt);
    memset(g_state, 0, sizeof g_state);
    memset(g_ts, 0, sizeof g_ts);
    g_sched_active = 0;
    sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP);
}

/* Per-thread register state: once a scheduler runs, each guest thread has its own state and stack (g_ts), thread 0 uses g_state. */
static uint32_t g_ts_top[SA2V_MAX_THREADS];
static uint8_t *cur_state(void) {
    if (!g_sched_active || g_rt.cur == 0) return g_state;
    if (!sa2v_state_get(g_ts[g_rt.cur], SA2V_OFF_ESP)) sa2v_state_set(g_ts[g_rt.cur], SA2V_OFF_ESP, g_ts_top[g_rt.cur]);
    return g_ts[g_rt.cur];
}
static uint32_t g_last_ret, g_last_esp_delta;
/* call an import by name like the guest would: push args right-to-left, push the return address, dispatch */
static uint32_t callv(const char *dll, const char *name, unsigned n, const uint32_t *args) {
    int slot = sa2v_find_import(dll, name);
    if (slot < 0) { printf("  no such import %s!%s\n", dll, name); g_fail++; return 0; }
    const sa2v_import *it = sa2v_slot_info((uint32_t)slot);
    if (n != it->argc) { printf("  test passes %u args to %s, table says %u\n", n, name, it->argc); g_fail++; }
    uint8_t *st = cur_state();
    uint32_t esp0 = sa2v_state_get(st, SA2V_OFF_ESP);
    uint32_t esp = esp0 - 4u * n - 4u;
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, esp + 4u + 4u * i, args[i]);
    sa2v_wr32(&g_rt, esp, 0xDEAD0001u);
    sa2v_state_set(st, SA2V_OFF_ESP, esp);
    sa2v_state_set(st, SA2V_OFF_EAX, 0x11223344u);
    uint32_t ret = sa2v_import_call(st, g_mem, (uint32_t)slot);
    g_last_ret = ret;
    uint32_t esp1 = sa2v_state_get(st, SA2V_OFF_ESP);
    g_last_esp_delta = esp1 - esp;
    /* the caller cleans up after a cdecl call; restore for the next call */
    sa2v_state_set(st, SA2V_OFF_ESP, esp0);
    return sa2v_state_get(st, SA2V_OFF_EAX);
}
#define CALL(dll, name, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; callv(dll, name, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
#define K32(name, ...) CALL("kernel32.dll", name, ##__VA_ARGS__)

static void put_str(uint32_t at, const char *s) { sa2v_wr(&g_rt, at, s, (uint32_t)strlen(s) + 1); }
static void put_wstr(uint32_t at, const char *s) { uint32_t i = 0; for (; s[i]; i++) sa2v_wr16(&g_rt, at + 2 * i, (uint8_t)s[i]); sa2v_wr16(&g_rt, at + 2 * i, 0); }

static int g_trap_hits;
static void count_trap(sa2v_rt *rt) { (void)rt; g_trap_hits++; }

/* ------------------------------------------------------------------------------------------------ tests */
static void test_table(void) {
    printf("table\n");
    unsigned cd = 0, st = 0;
    for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++) {
        const sa2v_import *it = &sa2v_imports[i];
        CHECK(it->dll && it->name && it->argc <= SA2V_MAX_ARGS);
        cd += it->conv == SA2V_CDECL; st += it->conv == SA2V_STDCALL;
        CHECK_EQ(sa2v_find_import(it->dll, it->name), i);          /* unique, findable */
        CHECK_EQ(sa2v_slot_of_thunk(sa2v_thunk_addr(i)), i);
    }
    CHECK_EQ(cd + st, 251);
    printf("  251 imports: %u stdcall, %u cdecl\n", st, cd);
    CHECK_EQ(sa2v_imports[sa2v_find_import("kernel32.dll", "HeapAlloc")].argc, 3);
    CHECK_EQ(sa2v_imports[sa2v_find_import("user32.dll", "CreateWindowExW")].argc, 12);
    CHECK_EQ(sa2v_imports[sa2v_find_import("steam_api.dll", "SteamAPI_RegisterCallback")].conv, SA2V_CDECL);
    CHECK_EQ(sa2v_imports[sa2v_find_import("d3dx9_42.dll", "D3DXCreateTextureFromFileInMemoryEx")].argc, 15);
    CHECK(sa2v_find_import("DSOUND.dll", "Ordinal#11") >= 0);       /* ordinals and case-insensitive dll names */
    CHECK_EQ(sa2v_find_import("kernel32.dll", "NoSuchThing"), -1);
    CHECK_EQ(sa2v_slot_of_thunk(0x200008), -1);                      /* not on a stride */
    CHECK_EQ(sa2v_slot_of_thunk(0x100000), -1);
}

static void test_conventions(void) {
    printf("calling conventions / argument popping\n");
    setup();
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP);
    uint32_t ph = K32("GetProcessHeap");
    CHECK_EQ(g_last_ret, 0xDEAD0001u);
    CHECK_EQ(g_last_esp_delta, 4);                                   /* stdcall, 0 args: pops the return address only */
    uint32_t p = K32("HeapAlloc", ph, 8, 100);                       /* 3 args */
    CHECK(p != 0);
    CHECK_EQ(g_last_esp_delta, 4 + 12);                              /* stdcall: return address + 3 args popped */
    CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_EAX), p);
    uint32_t r = CALL("steam_api.dll", "SteamAPI_RegisterCallback", 0x1234, 0x5678);
    CHECK_EQ(r, 0);
    CHECK_EQ(g_last_esp_delta, 4);                                   /* cdecl: only the return address; caller pops args */
    CHECK_EQ(CALL("steam_api.dll", "SteamAPI_Init"), 1);
    CHECK_EQ(g_last_esp_delta, 4);
    CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp0);
    /* the args the handler saw: SetLastError(0xBEEF) -> GetLastError */
    K32("SetLastError", 0xBEEF);
    CHECK_EQ(K32("GetLastError"), 0xBEEF);
    CHECK_EQ(g_rt.slot_calls[sa2v_find_import("kernel32.dll", "SetLastError")], 1);
    CHECK_EQ(g_rt.calls, 6);
}

static char g_tracebuf[4096];
static void trace_cap(void *ctx, const char *line) { (void)ctx; strncat(g_tracebuf, line, sizeof g_tracebuf - strlen(g_tracebuf) - 2); strcat(g_tracebuf, "\n"); }
static void test_trace_and_trap(void) {
    printf("trace + trap by name\n");
    setup();
    g_rt.trace = 1; g_rt.trace_fn = trace_cap; g_tracebuf[0] = 0;
    uint32_t ph = K32("GetProcessHeap");
    K32("HeapAlloc", ph, 8, 64);
    CHECK(strstr(g_tracebuf, "kernel32.dll!GetProcessHeap()"));
    CHECK(strstr(g_tracebuf, "kernel32.dll!HeapAlloc(0x1000,0x8,0x40) from 0xdead0001 -> 0x"));
    g_rt.trace = 0;
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP);
    uint32_t r = CALL("d3d9.dll", "Direct3DCreate9", 32);            /* unimplemented here: renderer step */
    CHECK_EQ(g_trap_hits, 1);
    CHECK(g_rt.trapped);
    CHECK(strstr(g_rt.trap_msg, "d3d9.dll!Direct3DCreate9"));
    CHECK_EQ(g_last_ret, 0);                                          /* trap: dispatcher returns 0 ... */
    CHECK_EQ(r, 0x11223344u);                                         /* ... EAX untouched */
    CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp0);            /* ... ESP restored by the test, untouched by dispatcher */
    printf("  trap message: %s\n", g_rt.trap_msg);
    g_rt.trapped = 0;
    /* guest memory fault (ESP outside the window) traps instead of crashing */
    sa2v_state_set(g_state, SA2V_OFF_ESP, 0x10);
    sa2v_import_call(g_state, g_mem, (uint32_t)sa2v_find_import("kernel32.dll", "GetLastError"));
    CHECK(g_rt.trapped && strstr(g_rt.trap_msg, "outside the window"));
    g_rt.trapped = 0;
}

static void test_heap(void) {
    printf("heap\n");
    setup();
    uint32_t ph = K32("GetProcessHeap");
    uint32_t h2 = K32("HeapCreate", 0, 0, 0);
    CHECK(h2 && h2 != ph);
    uint32_t a = K32("HeapAlloc", ph, 0, 100), b = K32("HeapAlloc", ph, 8, 200);
    CHECK(a >= 0x600000 && a < 0x1000000 && (a & 15) == 0);
    CHECK(b != a && (b & 15) == 0);
    CHECK_EQ(K32("HeapSize", ph, 0, a), 100);
    memset(g_mem + a, 0xAB, 100);
    for (int i = 0; i < 200; i++) if (g_mem[b + i]) { CHECK(!"zero flag"); break; }
    uint32_t a2 = K32("HeapReAlloc", ph, 0, a, 5000);
    CHECK(a2 != 0 && g_mem[a2] == 0xAB && g_mem[a2 + 99] == 0xAB);   /* contents preserved */
    CHECK_EQ(K32("HeapSize", ph, 0, a2), 5000);
    CHECK_EQ(K32("HeapFree", ph, 0, a2), 1);
    CHECK_EQ(K32("HeapFree", ph, 0, a2), 0);                          /* double free refused */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_PARAMETER);
    CHECK_EQ(K32("HeapFree", h2, 0, b), 0);                           /* wrong heap refused */
    CHECK_EQ(K32("HeapFree", ph, 0, 0), 1);                           /* freeing NULL succeeds */
    CHECK_EQ(K32("HeapFree", ph, 0, b), 1);
    CHECK_EQ(sa2v_heap_check(&g_rt), 0);
    /* everything freed: one free block spans the whole arena again (coalescing) */
    unsigned freeblocks = 0; for (unsigned k = 0; k < SA2V_HEAP_BINS; k++) if (g_rt.heap.bin[k]) freeblocks++;
    CHECK_EQ(freeblocks, 1);
    CHECK_EQ(g_rt.heap.live_blocks, 0);
    /* out of memory */
    CHECK_EQ(K32("HeapAlloc", ph, 0, 0x2000000), 0);
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_NOT_ENOUGH_MEMORY);
    /* stress: random alloc/free/realloc with content checks; invariants checked as it goes */
    enum { N = 400 };
    uint32_t ptr[N] = {0}, len[N] = {0}; uint8_t pat[N];
    unsigned seed = 12345; unsigned live = 0;
    for (int iter = 0; iter < 30000; iter++) {
        seed = seed * 1664525u + 1013904223u;
        unsigned i = (seed >> 8) % N, op = (seed >> 20) % 4;
        if (ptr[i] && op == 0) {                                      /* verify + free */
            for (uint32_t k = 0; k < len[i]; k += 7) if (g_mem[ptr[i] + k] != pat[i]) { CHECK(!"heap corruption"); goto done; }
            CHECK_EQ(sa2v_heap_free(&g_rt, ph, ptr[i]), 1); ptr[i] = 0; live--;
        } else if (ptr[i] && op == 1) {                               /* realloc */
            uint32_t nl = (seed >> 3) % 6000;
            uint32_t np = sa2v_heap_realloc(&g_rt, ph, ptr[i], nl, 0);
            if (np) {
                uint32_t keep = len[i] < nl ? len[i] : nl;
                for (uint32_t k = 0; k < keep; k += 5) if (g_mem[np + k] != pat[i]) { CHECK(!"realloc lost data"); goto done; }
                ptr[i] = np; len[i] = nl; memset(g_mem + np, pat[i], nl);
            }
        } else if (!ptr[i]) {                                         /* alloc */
            len[i] = (seed >> 4) % ((seed & 0x100) ? 300 : 40000);
            ptr[i] = sa2v_heap_alloc(&g_rt, ph, len[i], 0);
            if (ptr[i]) { pat[i] = (uint8_t)(seed >> 24); memset(g_mem + ptr[i], pat[i], len[i]); live++; }
        }
        if (iter % 1500 == 0 && sa2v_heap_check(&g_rt)) { CHECK(!"heap_check"); goto done; }
    }
done:
    CHECK_EQ(sa2v_heap_check(&g_rt), 0);
    CHECK_EQ(g_rt.heap.live_blocks, live);
    for (int i = 0; i < N; i++) if (ptr[i]) sa2v_heap_free(&g_rt, ph, ptr[i]);
    CHECK_EQ(sa2v_heap_check(&g_rt), 0);
    CHECK_EQ(g_rt.heap.live_blocks, 0);
    freeblocks = 0; for (unsigned k = 0; k < SA2V_HEAP_BINS; k++) if (g_rt.heap.bin[k]) freeblocks++;
    CHECK_EQ(freeblocks, 1);
    CHECK_EQ(g_rt.heap.live_bytes, 0);
    printf("  stress done: allocs %u frees %u peak %u bytes failed %u\n", g_rt.heap.allocs, g_rt.heap.frees, g_rt.heap.peak_bytes, g_rt.heap.failed);
    /* a block freed to a heap that was never created traps */
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    K32("HeapAlloc", 0xABCD, 0, 8);
    CHECK_EQ(g_trap_hits, 1);
    g_rt.trapped = 0;
}

static void test_tls_threads(void) {
    printf("TLS / FLS / last error / threads\n");
    setup();
    uint32_t t0 = K32("TlsAlloc"), t1 = K32("TlsAlloc");
    CHECK(t0 != t1 && t0 < 64);
    CHECK_EQ(K32("TlsSetValue", t0, 0x1111), 1);
    CHECK_EQ(K32("TlsGetValue", t0), 0x1111);
    g_rt.cur = 1; g_rt.nthreads = 2; g_rt.threads[1].tid = 0x2000;        /* switch to a second guest thread */
    CHECK_EQ(K32("TlsGetValue", t0), 0);                                  /* values are per thread */
    CHECK_EQ(K32("GetCurrentThreadId"), 0x2000);
    K32("SetLastError", 5);
    g_rt.cur = 0;
    CHECK_EQ(K32("GetLastError"), 0);                                     /* last error is per thread */
    CHECK_EQ(K32("TlsFree", t0), 1);
    CHECK_EQ(K32("TlsGetValue", t0), 0);
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_INVALID_PARAMETER);
    /* FLS and EncodePointer are reached through GetProcAddress, like the CRT does */
    put_str(SCRATCH, "FlsAlloc"); put_str(SCRATCH + 32, "FlsSetValue"); put_str(SCRATCH + 64, "FlsGetValue"); put_str(SCRATCH + 96, "EncodePointer");
    put_wstr(SCRATCH + 128, "KERNEL32.DLL");
    uint32_t k32 = K32("GetModuleHandleW", SCRATCH + 128);
    CHECK(k32 != 0);
    uint32_t pFlsAlloc = K32("GetProcAddress", k32, SCRATCH), pFlsSet = K32("GetProcAddress", k32, SCRATCH + 32);
    uint32_t pFlsGet = K32("GetProcAddress", k32, SCRATCH + 64), pEnc = K32("GetProcAddress", k32, SCRATCH + 96);
    CHECK(pFlsAlloc && pFlsSet && pFlsGet && pEnc);
    CHECK_EQ(sa2v_slot_of_thunk(pFlsAlloc), SA2V_DYN_FIRST + 2);
    /* dispatch through the thunk address, as lifted code would (call eax) */
    int s = sa2v_slot_of_thunk(pFlsAlloc);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 8;
    sa2v_wr32(&g_rt, esp, 0xCAFE); sa2v_wr32(&g_rt, esp + 4, 0);       /* callback = NULL */
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_import_call(g_state, g_mem, (uint32_t)s);
    uint32_t idx = sa2v_state_get(g_state, SA2V_OFF_EAX);
    CHECK(idx < 128);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    CHECK_EQ(g_rt.fls_taken[idx], 1);
    uint32_t enc = ({ uint32_t a[1] = {0x12345678}; int sl = sa2v_slot_of_thunk(pEnc); uint32_t e = esp0 - 8;
        sa2v_wr32(&g_rt, e, 1); sa2v_wr32(&g_rt, e + 4, a[0]); sa2v_state_set(g_state, SA2V_OFF_ESP, e);
        sa2v_import_call(g_state, g_mem, (uint32_t)sl); sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
        sa2v_state_get(g_state, SA2V_OFF_EAX); });
    CHECK(enc != 0x12345678u);
    CHECK_EQ(enc ^ g_rt.ptr_cookie, 0x12345678u);
    /* GetModuleHandle(NULL) is the image; an absent module is absent */
    CHECK_EQ(K32("GetModuleHandleA", 0), 0x400000);
    put_wstr(SCRATCH + 200, "mscoree.dll");
    CHECK_EQ(K32("GetModuleHandleW", SCRATCH + 200), 0);
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_MOD_NOT_FOUND);
    put_str(SCRATCH + 300, "NoSuchExport");
    CHECK_EQ(K32("GetProcAddress", k32, SCRATCH + 300), 0);
    /* CreateThread without a scheduler hook traps by name */
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    K32("CreateThread", 0, 0, 0x401000, 0, 0, 0);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "CreateThread"));
    g_rt.trapped = 0;
    /* UnhandledExceptionFilter (the CRT's _invoke_watson) stops with the code and the return addresses found on the
     * context's stack: a CALL at 0x401100 makes 0x401105 a return address; 0x401200 (no CALL before it) is skipped */
    sa2v_wr(&g_rt, 0x401100, "\xE8\0\0\0\0", 5);
    sa2v_wr32(&g_rt, 0x2F0000, 0x401200); sa2v_wr32(&g_rt, 0x2F0004, 0x12345); sa2v_wr32(&g_rt, 0x2F0008, 0x401105);
    sa2v_wr32(&g_rt, SCRATCH + 400, SCRATCH + 500); sa2v_wr32(&g_rt, SCRATCH + 404, SCRATCH + 600);
    sa2v_wr32(&g_rt, SCRATCH + 500, 0xC0000417u); sa2v_wr32(&g_rt, SCRATCH + 512, 0x7a7e10);
    sa2v_wr32(&g_rt, SCRATCH + 600 + 0xC4, 0x2F0000);
    g_trap_hits = 0;
    K32("UnhandledExceptionFilter", SCRATCH + 400);
    CHECK_EQ(g_trap_hits, 1);
    CHECK(strstr(g_rt.trap_msg, "0xc0000417 (invalid CRT parameter) at 0x7a7e10"));
    CHECK(strstr(g_rt.trap_msg, "stack: 0x401105") && !strstr(g_rt.trap_msg, "0x401200"));
    g_rt.trapped = 0;
    /* ExitProcess records and calls the exit hook */
    K32("ExitProcess", 7);
    CHECK(g_rt.exited && g_rt.exit_code == 7);
}

static int g_blocker_calls;
static int blocker(sa2v_rt *rt, int kind, uint32_t key, uint32_t ms) {
    (void)kind; (void)ms; g_blocker_calls++; sa2v_handle_get(rt, key)->signalled = 1; return SA2V_WAKE_SIGNAL; }
/* GetProcAddress cache (crt/sa2v_core.c): repeat asks skip the hook; a new name at the same pointer misses;
 * objLandTable* is never cached; LoadLibrary clears it */
static int g_gp_calls;
static uint32_t fake_get_proc(sa2v_rt *rt, uint32_t h, const char *name) {
    (void)rt; g_gp_calls++;
    if (h != 0x10000000u) return 0;
    return !strcmp(name, "_charaObject") ? 0x10001234u : !strcmp(name, "_other") ? 0x10005678u :
           !strncmp(name, "objLandTable", 12) ? 0x10009999u : 0;
}
static void test_getproc_cache(void) {
    uint32_t (*old)(sa2v_rt *, uint32_t, const char *) = g_rt.hooks.get_proc;
    g_rt.hooks.get_proc = fake_get_proc; g_gp_calls = 0;
    put_str(SCRATCH + 700, "_charaObject");
    for (int i = 0; i < 5; i++) CHECK_EQ(K32("GetProcAddress", 0x10000000u, SCRATCH + 700), 0x10001234u);
    CHECK_EQ(g_gp_calls, 1);
    put_str(SCRATCH + 700, "_other");
    CHECK_EQ(K32("GetProcAddress", 0x10000000u, SCRATCH + 700), 0x10005678u); CHECK_EQ(g_gp_calls, 2);
    CHECK_EQ(K32("GetProcAddress", 0x20000000u, SCRATCH + 700), 0); CHECK_EQ(g_gp_calls, 3);   /* other handle */
    put_str(SCRATCH + 740, "objLandTable0013");
    K32("GetProcAddress", 0x10000000u, SCRATCH + 740); K32("GetProcAddress", 0x10000000u, SCRATCH + 740);
    CHECK_EQ(g_gp_calls, 5);
    g_rt.hooks.get_proc = old;
}

static void test_sync(void) {
    printf("critical sections / events / mutex / waits\n");
    setup();
    uint32_t cs = SCRATCH;
    K32("InitializeCriticalSection", cs);
    CHECK_EQ(sa2v_rd32(&g_rt, cs + 4), 0xFFFFFFFFu);
    K32("EnterCriticalSection", cs);
    CHECK_EQ(sa2v_rd32(&g_rt, cs + 4), 0); CHECK_EQ(sa2v_rd32(&g_rt, cs + 8), 1); CHECK_EQ(sa2v_rd32(&g_rt, cs + 12), 0x1000);
    K32("EnterCriticalSection", cs);                                      /* recursion by the owner */
    CHECK_EQ(sa2v_rd32(&g_rt, cs + 8), 2);
    K32("LeaveCriticalSection", cs); K32("LeaveCriticalSection", cs);
    CHECK_EQ(sa2v_rd32(&g_rt, cs + 8), 0); CHECK_EQ(sa2v_rd32(&g_rt, cs + 4), 0xFFFFFFFFu); CHECK_EQ(sa2v_rd32(&g_rt, cs + 12), 0);
    /* another thread holds it and there is no scheduler: the wait cannot end -> trap by name */
    K32("EnterCriticalSection", cs);
    g_rt.cur = 1; g_rt.nthreads = 2; g_rt.threads[1].tid = 0x2000;
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    K32("EnterCriticalSection", cs);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "EnterCriticalSection")); g_rt.trapped = 0;
    g_rt.cur = 0; K32("LeaveCriticalSection", cs);
    /* events */
    uint32_t ev = K32("CreateEventA", 0, 0 /*auto*/, 1 /*signalled*/, 0);
    CHECK(ev != 0);
    CHECK_EQ(K32("WaitForSingleObject", ev, 0), 0);                       /* signalled: acquired, auto-reset */
    CHECK_EQ(K32("WaitForSingleObject", ev, 0), 0x102);                   /* now timeout (poll) */
    uint64_t t0 = sa2v_now_us(&g_rt);
    CHECK_EQ(K32("WaitForSingleObject", ev, 50), 0x102);                  /* finite wait, nothing can signal: time passes */
    CHECK_EQ(sa2v_now_us(&g_rt) - t0, 50000);
    K32("SetEvent", ev);
    CHECK_EQ(K32("WaitForSingleObject", ev, 0xFFFFFFFF), 0);
    g_rt.trapped = 0; g_trap_hits = 0;
    K32("WaitForSingleObject", ev, 0xFFFFFFFF);                           /* INFINITE on nothing: would hang -> trap */
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "no end")); g_rt.trapped = 0;
    uint32_t mev = K32("CreateEventW", 0, 1 /*manual*/, 0, 0);
    K32("SetEvent", mev);
    CHECK_EQ(K32("WaitForSingleObject", mev, 0), 0); CHECK_EQ(K32("WaitForSingleObject", mev, 0), 0);   /* stays signalled */
    K32("ResetEvent", mev);
    CHECK_EQ(K32("WaitForSingleObject", mev, 0), 0x102);
    uint32_t mx = K32("CreateMutexW", 0, 0, SCRATCH + 512);               /* single-instance guard */
    CHECK(mx != 0); CHECK_EQ(K32("GetLastError"), 0);
    CHECK_EQ(K32("WaitForSingleObject", mx, 0), 0);
    CHECK_EQ(K32("WaitForSingleObject", 0xDEAD0, 0), 0xFFFFFFFFu);        /* bad handle */
    CHECK_EQ(K32("CloseHandle", ev), 1); CHECK_EQ(K32("CloseHandle", ev), 0);
    /* a scheduler hook that wakes a waiter */
    ev = K32("CreateEventA", 0, 1, 0, 0);
    g_blocker_calls = 0;
    g_rt.hooks.block = blocker;
    CHECK_EQ(K32("WaitForSingleObject", ev, 1000), 0);
    CHECK_EQ(g_blocker_calls, 1);
    g_rt.hooks.block = NULL;
    /* Interlocked */
    sa2v_wr32(&g_rt, SCRATCH + 600, 41);
    CHECK_EQ(K32("InterlockedIncrement", SCRATCH + 600), 42);
    CHECK_EQ(K32("InterlockedDecrement", SCRATCH + 600), 41);
    CHECK_EQ(K32("InterlockedExchange", SCRATCH + 600, 9), 41); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 600), 9);
}

static void test_time(void) {
    printf("time\n");
    setup();
    g_rt.clock_tick_us = 1000;                                            /* virtual clock: 1 ms per query */
    uint32_t t1 = K32("GetTickCount"), t2 = K32("GetTickCount");
    CHECK_EQ(t2 - t1, 1);
    K32("QueryPerformanceFrequency", SCRATCH);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 10000000u); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 4), 0);
    K32("QueryPerformanceCounter", SCRATCH + 16); uint32_t c1 = sa2v_rd32(&g_rt, SCRATCH + 16);
    K32("QueryPerformanceCounter", SCRATCH + 16); uint32_t c2 = sa2v_rd32(&g_rt, SCRATCH + 16);
    CHECK_EQ(c2 - c1, 10000);                                             /* 1 ms at 10 MHz */
    uint32_t tg = CALL("winmm.dll", "timeGetTime");
    CHECK(tg > t2 - 1);
    K32("Sleep", 20);
    uint32_t t3 = K32("GetTickCount"); CHECK_EQ(t3 - tg, 21);             /* 20 ms sleep + 1 ms tick */
    g_rt.clock_tick_us = 0;
    K32("GetSystemTimeAsFileTime", SCRATCH + 32);
    uint64_t ft = ((uint64_t)sa2v_rd32(&g_rt, SCRATCH + 36) << 32) | sa2v_rd32(&g_rt, SCRATCH + 32);
    CHECK(ft >= 134116992000000000ull);
    /* FileTimeToSystemTime of a known instant: 2026-01-01 00:00:00 = Thursday */
    sa2v_wr32(&g_rt, SCRATCH + 64, (uint32_t)134116992000000000ull); sa2v_wr32(&g_rt, SCRATCH + 68, (uint32_t)(134116992000000000ull >> 32));
    CHECK_EQ(K32("FileTimeToSystemTime", SCRATCH + 64, SCRATCH + 80), 1);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 80), 2026); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 82), 1);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 84), 4); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 86), 1);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 88), 0);
    /* 2024-02-29 13:45:10.250 = leap day: FILETIME = 133536099100000000 + 250ms ... compute from unix 1709214310 */
    uint64_t f2 = (1709214310ull + 11644473600ull) * 10000000ull + 2500000ull;
    sa2v_wr32(&g_rt, SCRATCH + 64, (uint32_t)f2); sa2v_wr32(&g_rt, SCRATCH + 68, (uint32_t)(f2 >> 32));
    K32("FileTimeToSystemTime", SCRATCH + 64, SCRATCH + 80);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 80), 2024); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 82), 2); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 86), 29);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 84), 4);                           /* Thursday */
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 88), 13); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 90), 45);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 92), 10); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 94), 250);
    /* a pluggable clock: the host clock moves on its own */
    g_rt.clock = sa2v_clock_posix;
    uint32_t h1 = K32("GetTickCount"); (void)h1;
    uint64_t u1 = sa2v_now_us(&g_rt); uint64_t u2 = sa2v_now_us(&g_rt); CHECK(u2 >= u1);
    g_rt.clock.now_us = NULL;
    /* timeSetEvent keeps the timer for the scheduler */
    uint32_t id = CALL("winmm.dll", "timeSetEvent", 10, 1, 0x401234, 77, 1 /*periodic*/);
    CHECK(id != 0);
    extern int sa2v_timer_poll(sa2v_rt *, uint32_t, uint32_t *, uint32_t *, uint32_t *);
    uint32_t cb, us, tid;
    CHECK_EQ(sa2v_timer_poll(&g_rt, (uint32_t)(sa2v_now_us(&g_rt) / 1000) + 5, &cb, &us, &tid), 0);
    CHECK_EQ(sa2v_timer_poll(&g_rt, (uint32_t)(sa2v_now_us(&g_rt) / 1000) + 10, &cb, &us, &tid), 1);
    CHECK(cb == 0x401234 && us == 77 && tid == id);
    CHECK_EQ(CALL("winmm.dll", "timeKillEvent", id), 0);
    CHECK_EQ(sa2v_timer_poll(&g_rt, 0x7fffffff, &cb, &us, &tid), 0);
}

static int cbs; static char first[16];
static uint32_t guest_call(sa2v_rt *rt, uint32_t fn, unsigned n, const uint32_t *args) {
    (void)n; CHECK_EQ(fn, 0x401000); if (!cbs++) sa2v_rdstr(rt, args[0], first, sizeof first); return cbs < 5 ? 1 : 0; }
static void test_locale(void) {
    printf("locale / code pages / string conversion\n");
    setup();
    CHECK_EQ(K32("GetACP"), 1252); CHECK_EQ(K32("GetOEMCP"), 437); CHECK_EQ(K32("GetUserDefaultLCID"), 0x409);
    CHECK_EQ(K32("IsValidCodePage", 1252), 1); CHECK_EQ(K32("IsValidCodePage", 936), 1); CHECK_EQ(K32("IsValidCodePage", 0), 0);
    CHECK_EQ(K32("IsValidLocale", 0x409, 1), 1); CHECK_EQ(K32("IsValidLocale", 0x0, 1), 0);
    CHECK_EQ(K32("GetCPInfo", 1252, SCRATCH), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 1); CHECK_EQ(g_mem[SCRATCH + 4], '?');
    CHECK_EQ(K32("GetCPInfo", 936, SCRATCH), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 2); CHECK_EQ(g_mem[SCRATCH + 6], 0x81); CHECK_EQ(g_mem[SCRATCH + 7], 0xFE);
    /* 1252 round trips, including the 0x80..0x9F block */
    uint8_t in[6] = {'A', 0xE9, 0x80, 0x99, 'z', 0};
    sa2v_wr(&g_rt, SCRATCH + 100, in, 6);
    CHECK_EQ(K32("MultiByteToWideChar", 1252, 0, SCRATCH + 100, 0xFFFFFFFF, 0, 0), 6);         /* count incl. NUL */
    CHECK_EQ(K32("MultiByteToWideChar", 1252, 0, SCRATCH + 100, 0xFFFFFFFF, SCRATCH + 200, 16), 6);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 200), 'A'); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 202), 0xE9);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 204), 0x20AC); CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 206), 0x2122);
    CHECK_EQ(K32("WideCharToMultiByte", 1252, 0, SCRATCH + 200, 0xFFFFFFFF, SCRATCH + 300, 16, 0, 0), 6);
    CHECK(memcmp(g_mem + SCRATCH + 300, in, 6) == 0);
    CHECK_EQ(K32("MultiByteToWideChar", 1252, 0, SCRATCH + 100, 0xFFFFFFFF, SCRATCH + 200, 3), 0);   /* buffer too small */
    CHECK_EQ(K32("GetLastError"), SA2V_ERR_INSUFFICIENT_BUFFER);
    sa2v_wr16(&g_rt, SCRATCH + 400, 0x4E2D); sa2v_wr16(&g_rt, SCRATCH + 402, 0x0100);                /* CJK char has no 1252 byte; U+0100 best-fit 'A' */
    K32("WideCharToMultiByte", 1252, 0, SCRATCH + 400, 2, SCRATCH + 420, 8, 0, SCRATCH + 440);
    CHECK_EQ(g_mem[SCRATCH + 420], '?'); CHECK_EQ(g_mem[SCRATCH + 421], 'A'); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 440), 1);
    /* code page 936 ("Chinese-simplified"): GBK bytes C4 E3 = U+4F60 */
    uint8_t gb[3] = {0xC4, 0xE3, 0}; sa2v_wr(&g_rt, SCRATCH + 500, gb, 3);
    CHECK_EQ(K32("MultiByteToWideChar", 936, 0, SCRATCH + 500, 2, SCRATCH + 520, 4), 1);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 520), 0x4F60);
    CHECK_EQ(K32("WideCharToMultiByte", 936, 0, SCRATCH + 520, 1, SCRATCH + 540, 4, 0, 0), 2);
    CHECK(g_mem[SCRATCH + 540] == 0xC4 && g_mem[SCRATCH + 541] == 0xE3);
    /* an unsupported code page traps by name */
    g_rt.on_trap = count_trap; g_trap_hits = 0;
    K32("MultiByteToWideChar", 932, 0, SCRATCH + 100, 2, SCRATCH + 200, 4);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "932")); g_rt.trapped = 0;
    /* character types and case */
    put_wstr(SCRATCH + 600, "Aa1 !");
    CHECK_EQ(K32("GetStringTypeW", 1, SCRATCH + 600, 5, SCRATCH + 700), 1);
    uint16_t tA = sa2v_rd16(&g_rt, SCRATCH + 700), ta = sa2v_rd16(&g_rt, SCRATCH + 702), t1 = sa2v_rd16(&g_rt, SCRATCH + 704), tsp = sa2v_rd16(&g_rt, SCRATCH + 706);
    CHECK(tA & 1); CHECK(ta & 2); CHECK(t1 & 4); CHECK(tsp & 8); CHECK(tA & 0x100); CHECK(!(t1 & 0x100));   /* UPPER LOWER DIGIT SPACE ALPHA */
    CHECK_EQ(K32("LCMapStringW", 0x409, 0x100, SCRATCH + 600, 5, SCRATCH + 800, 5), 5);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 800), 'a');
    CHECK_EQ(K32("LCMapStringW", 0x409, 0x200, SCRATCH + 600, 5, SCRATCH + 800, 5), 5);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 802), 'A');
    put_str(SCRATCH + 900, "Hello"); put_str(SCRATCH + 920, "hello"); put_str(SCRATCH + 940, "help");
    CHECK_EQ(K32("CompareStringA", 0x409, 1, SCRATCH + 900, 0xFFFFFFFF, SCRATCH + 920, 0xFFFFFFFF), 2);   /* NORM_IGNORECASE equal */
    CHECK_EQ(K32("CompareStringA", 0x409, 0, SCRATCH + 900, 0xFFFFFFFF, SCRATCH + 920, 0xFFFFFFFF), 1);   /* 'H' < 'h' */
    CHECK_EQ(K32("CompareStringA", 0x409, 1, SCRATCH + 920, 0xFFFFFFFF, SCRATCH + 940, 0xFFFFFFFF), 1);
    CHECK_EQ(K32("lstrcmpA", SCRATCH + 900, SCRATCH + 900), 0);
    /* GetLocaleInfo: English name, LANGID as number, ANSI variant */
    CHECK_EQ(K32("GetLocaleInfoW", 0x409, 0x1001, SCRATCH + 1000, 32), 8);      /* LOCALE_SENGLANGUAGE "English" + NUL */
    char nm[16]; sa2v_rdwstr(&g_rt, SCRATCH + 1000, nm, sizeof nm); CHECK(!strcmp(nm, "English"));
    CHECK_EQ(K32("GetLocaleInfoA", 0x409, 0x1001, SCRATCH + 1100, 32), 8);
    CHECK(!strcmp((char *)g_mem + SCRATCH + 1100, "English"));
    CHECK_EQ(K32("GetLocaleInfoW", 0x409, 0x1001, 0, 0), 8);                   /* size query */
    CHECK_EQ(K32("GetLocaleInfoW", 0x409, 0x1001, SCRATCH + 1000, 3), 0);
    CHECK_EQ(K32("GetLocaleInfoW", 0x409, 0x20000001u, SCRATCH + 1200, 2), 2);  /* LOCALE_ILANGUAGE | RETURN_NUMBER */
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 1200), 0x409);
    CHECK_EQ(K32("GetLocaleInfoW", 0x804, 0x1001, SCRATCH + 1000, 32) > 0, 1);  /* Chinese-simplified (CRT's setlocale) */
    /* EnumSystemLocalesA needs a guest call: absent -> trap; present -> one callback per locale */
    cbs = 0;
    g_rt.trapped = 0; g_trap_hits = 0;
    K32("EnumSystemLocalesA", 0x401000, 1);
    CHECK_EQ(g_trap_hits, 1); g_rt.trapped = 0;
    g_rt.hooks.guest_call = guest_call;
    CHECK_EQ(K32("EnumSystemLocalesA", 0x401000, 1), 1);
    CHECK_EQ(cbs, 5); CHECK_EQ(strlen(first), 8);
    printf("  first enumerated locale: %s (%d callbacks before the callback stopped it)\n", first, cbs);
}

static void test_startup(void) {
    printf("startup state (CRT boot calls)\n");
    setup();
    sa2v_wr32(&g_rt, SCRATCH, 0xFFFFFFFF); 
    K32("GetStartupInfoA", SCRATCH);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 68); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 4), 0);
    uint32_t cl = K32("GetCommandLineA");
    CHECK(cl >= 0x400000 && cl < 0x500000);                                   /* inside the runtime arena */
    char b[300]; sa2v_rdstr(&g_rt, cl, b, sizeof b); CHECK(strstr(b, "sonic2app.exe")); CHECK_EQ(K32("GetCommandLineA"), cl);
    uint32_t env = K32("GetEnvironmentStringsW"); CHECK_EQ(sa2v_rd32(&g_rt, env), 0); CHECK_EQ(K32("FreeEnvironmentStringsW", env), 1);
    sa2v_wr32(&g_rt, SCRATCH, 284);
    CHECK_EQ(K32("GetVersionExW", SCRATCH), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 4), 6); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 8), 1); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 16), 2);
    K32("GetSystemInfo", SCRATCH + 400);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 404), 4096); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 420), 1);
    CHECK_EQ(K32("GetStdHandle", 0xFFFFFFF5), 0); CHECK_EQ(K32("GetFileType", 0), 0);
    CHECK_EQ(K32("GetStdHandle", 5), 0xFFFFFFFFu);
    put_str(SCRATCH + 700, "C:\\SonicAdventure2\\sonic2app.exe");
    CHECK_EQ(K32("GetModuleFileNameA", 0, SCRATCH + 800, 260), strlen("C:\\SonicAdventure2\\sonic2app.exe"));
    CHECK_EQ(K32("GetModuleFileNameA", 0, SCRATCH + 800, 4), 4); CHECK_EQ(K32("GetLastError"), SA2V_ERR_INSUFFICIENT_BUFFER);
    CHECK_EQ(K32("GetCurrentDirectoryA", 260, SCRATCH + 900), strlen("C:\\SonicAdventure2"));
    put_str(SCRATCH + 1000, "gd_pc\\a.bin");
    uint32_t n = K32("GetFullPathNameA", SCRATCH + 1000, 260, SCRATCH + 1100, SCRATCH + 1400);
    CHECK_EQ(n, strlen("C:\\SonicAdventure2\\gd_pc\\a.bin")); CHECK(!strcmp((char *)g_mem + SCRATCH + 1100, "C:\\SonicAdventure2\\gd_pc\\a.bin"));
    CHECK_EQ(g_mem[sa2v_rd32(&g_rt, SCRATCH + 1400)], 'a');
    /* Global/Local memory and MulDiv */
    uint32_t g = K32("GlobalAlloc", 0x40, 64); CHECK(g != 0 && g_mem[g] == 0);
    CHECK_EQ(K32("GlobalLock", g), g); CHECK_EQ(K32("LocalFree", g), 0);
    CHECK_EQ(K32("MulDiv", 100, 3, 7), 43); CHECK_EQ((int32_t)K32("MulDiv", (uint32_t)-100, 3, 7), -43);
    CHECK_EQ(K32("MulDiv", 1, 1, 0), 0xFFFFFFFFu);
    /* Steam + SteamMetrics + user32 / ole32 constant stubs */
    CHECK_EQ(CALL("steam_api.dll", "SteamAPI_Init"), 1);
    CHECK_EQ(CALL("steam_api.dll", "SteamAPI_RunCallbacks"), 0);
    CHECK_EQ(CALL("SteamMetricsSDK.dll", "?GetInstance@MetricsAgent@SteamMetricsSDK@@SAPAV12@XZ"), 0x7C000000u);
    CHECK_EQ(CALL("SteamMetricsSDK.dll", "?LogEvent@MetricsAgent@SteamMetricsSDK@@QAEXPBD00@Z", 1, 2, 3), 0);
    CHECK_EQ(g_last_esp_delta, 4 + 12);                                         /* thiscall method: stdcall pop of its 3 args */
    CHECK_EQ(CALL("ole32.dll", "CoInitializeEx", 0, 2), 0);
    CHECK_EQ(CALL("user32.dll", "SetRect", SCRATCH + 1500, 1, 2, 3, 4), 1); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 1512), 4);
    /* BSTR */
    put_wstr(SCRATCH + 1600, "abc");
    uint32_t bs = CALL("oleaut32.dll", "SysAllocString", SCRATCH + 1600);
    CHECK(bs != 0); CHECK_EQ(sa2v_rd32(&g_rt, bs - 4), 6); CHECK_EQ(sa2v_rd16(&g_rt, bs + 2), 'b');
    CALL("oleaut32.dll", "SysFreeString", bs);
    CHECK_EQ(g_rt.heap.live_blocks, 0 + 0 * 1);
    CHECK_EQ(sa2v_heap_check(&g_rt), 0);
}

static void test_coverage(void) {
    printf("coverage\n");
    sa2v_coverage c = sa2v_imports_bind();
    printf("  %u imports: %u real, %u stub (constant/no-op by design), %u need a platform hook, %u trap by name\n",
           c.total, c.real, c.stub, c.hook, c.trap);
    CHECK_EQ(c.total, 251); CHECK_EQ(c.real + c.stub + c.hook + c.trap, 251);
    CHECK(c.real + c.stub + c.hook > 150);
    /* breakdown of what still traps, by needed class */
    unsigned byneed[256] = {0};
    for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++) if (!sa2v_imports[i].fn) byneed[(unsigned char)sa2v_imports[i].needed]++;
    printf("  trapping imports by 'needed' class: Y(needed for boot) %u, S(stub ok) %u, L(later) %u, N(unreached) %u\n",
           byneed['Y'], byneed['S'], byneed['L'], byneed['N']);
    FILE *f = fopen("build/coverage.tsv", "w");
    if (f) {
        fprintf(f, "slot\tdll\tname\targc\tconv\tneeded\tkind\n");
        const char *kn[] = {"TRAP", "REAL", "STUB", "HOOK"};
        for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++)
            fprintf(f, "%u\t%s\t%s\t%u\t%s\t%c\t%s\n", i, sa2v_imports[i].dll, sa2v_imports[i].name, sa2v_imports[i].argc,
                    sa2v_imports[i].conv ? "cdecl" : "stdcall", sa2v_imports[i].needed, kn[sa2v_imports[i].fn ? sa2v_imports[i].kind : 0]);
        fclose(f);
    }
}

#include "test_sched.inc"
#include "test_files.inc"
#include "test_ui.inc"
#include "test_audio.inc"
#include "test_d3d9.inc"

int main(int argc, char **argv) {
    if (getenv("SA2V_BENCH")) { bench_d3d9(); return 0; }   /* host timings only (evidence/gxm-perdraw-01) */
    if (argc > 1 && !strcmp(argv[1], "sched")) { test_sched_all(); printf("\nsched: %d checks, %d failed\n", g_checks, g_fail); return g_fail ? 1 : 0; }
    if (argc > 1 && !strcmp(argv[1], "files")) {
        test_files_all();
        printf("\nVFS: %d checks, %d failed\n", g_checks, g_fail);
        return g_fail ? 1 : 0;
    }
    test_table(); test_conventions(); test_trace_and_trap(); test_heap(); test_tls_threads(); test_getproc_cache(); test_sync();
    test_time(); test_locale(); test_startup();
    test_sched_all(); test_files_all(); test_ui_all(); test_audio_all(); test_d3d9_all();
    test_coverage();
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
