/* sa2v import dispatcher, guest-memory access, handles, runtime arena, traps. See sa2v_rt.h. */
#include "sa2v_rt.h"
#include "sa2v_state.h"

#include <stdio.h>
#include <string.h>

sa2v_rt *sa2v_cur_rt;
#define g_cur sa2v_cur_rt
void sa2v_rt_set_current(sa2v_rt *rt) { g_cur = rt; }
sa2v_rt *sa2v_rt_current(void) { return g_cur; }

/* ------------------------------------------------------------------------------ names / lookup */
static int ieq(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
        if (!x) return 1;
    }
}

int sa2v_find_import(const char *dll, const char *name) {
    for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++)
        if (ieq(sa2v_imports[i].dll, dll) && !strcmp(sa2v_imports[i].name, name)) return (int)i;
    for (unsigned i = 0; i < sa2v_dyn_count; i++)
        if (ieq(sa2v_dyn_imports[i].dll, dll) && !strcmp(sa2v_dyn_imports[i].name, name))
            return (int)(SA2V_DYN_FIRST + i);
    return -1;
}

const sa2v_import *sa2v_slot_info(uint32_t slot) {
    if (slot < SA2V_IMPORT_COUNT) return &sa2v_imports[slot];
    if (slot >= SA2V_DYN_FIRST && slot - SA2V_DYN_FIRST < sa2v_dyn_count)
        return &sa2v_dyn_imports[slot - SA2V_DYN_FIRST];
    return NULL;
}

int sa2v_slot_of_thunk(uint32_t addr) {
    if (addr < SA2V_THUNK_BASE) return -1;
    uint32_t off = addr - SA2V_THUNK_BASE;
    if (off % SA2V_THUNK_STRIDE) return -1;
    off /= SA2V_THUNK_STRIDE;
    return off < SA2V_SLOT_MAX ? (int)off : -1;
}

static const sa2v_binding *const k_modules[] = {
    sa2v_bind_core, sa2v_bind_heap, sa2v_bind_sync, sa2v_bind_time, sa2v_bind_locale, sa2v_bind_misc, sa2v_bind_files,
    sa2v_bind_window, sa2v_bind_input, sa2v_bind_steam, sa2v_bind_audio, sa2v_bind_d3d9, NULL };

sa2v_coverage sa2v_imports_bind(void) {
    for (unsigned m = 0; k_modules[m]; m++) {
        for (const sa2v_binding *b = k_modules[m]; b->name; b++) {
            int hit = 0;
            for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++)
                if (ieq(sa2v_imports[i].dll, b->dll) && !strcmp(sa2v_imports[i].name, b->name)) {
                    sa2v_imports[i].fn = b->fn; sa2v_imports[i].kind = b->kind; hit = 1;
                }
            for (unsigned i = 0; i < sa2v_dyn_count; i++)
                if (ieq(sa2v_dyn_imports[i].dll, b->dll) && !strcmp(sa2v_dyn_imports[i].name, b->name)) {
                    sa2v_dyn_imports[i].fn = b->fn; sa2v_dyn_imports[i].kind = b->kind; hit = 1;
                }
            if (!hit) fprintf(stderr, "sa2v: binding %s!%s matches no import (bug)\n", b->dll, b->name);
        }
    }
    sa2v_coverage c = {SA2V_IMPORT_COUNT, 0, 0, 0, 0};
    for (unsigned i = 0; i < SA2V_IMPORT_COUNT; i++) {
        switch (sa2v_imports[i].fn ? sa2v_imports[i].kind : SA2V_B_TRAP) {
        case SA2V_B_REAL: c.real++; break;
        case SA2V_B_STUB: c.stub++; break;
        case SA2V_B_HOOK: c.hook++; break;
        default: c.trap++; break;
        }
    }
    return c;
}

/* ------------------------------------------------------------------------------ init */
void sa2v_rt_init(sa2v_rt *rt, uint8_t *mem, uint32_t lo, uint32_t hi,
                  uint32_t arena_base, uint32_t arena_end, uint32_t heap_base, uint32_t heap_end) {
    memset(rt, 0, sizeof *rt);
    rt->mem = mem; rt->lo = lo; rt->hi = hi;
    rt->nthreads = 1; rt->cur = 0; rt->threads[0].tid = 0x1000u;
    rt->arena_next = arena_base;
    rt->heap.base = heap_base; rt->heap.end = heap_end;
    (void)arena_end;
    rt->image_base = SA2V_IMAGE_BASE;
    strcpy(rt->exe_path, "C:\\SonicAdventure2\\sonic2app.exe");
    strcpy(rt->cwd, "C:\\SonicAdventure2");
    rt->acp = 1252; rt->oemcp = 437; rt->lcid = 0x0409;
    rt->qpc_hz = 10000000u;
    rt->ptr_cookie = 0x5ec0decau;
    rt->cpus = 1;
    rt->next_timer_id = 1;
    rt->nhandles = 0;
    rt->arena_end_ = arena_end;
    sa2v_imports_bind();
    sa2v_heap_setup(rt);
}

void sa2v_rt_init_default(sa2v_rt *rt, uint8_t *mem) {
    sa2v_rt_init(rt, mem, SA2V_WINDOW_LO, SA2V_WINDOW_HI, SA2V_ARENA_BASE, SA2V_ARENA_END,
                 SA2V_HEAP_BASE, SA2V_HEAP_END);
}

/* ------------------------------------------------------------------------------ traps */
void sa2v_trap(sa2v_rt *rt, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rt->trap_msg, sizeof rt->trap_msg, fmt, ap);
    va_end(ap);
    rt->trapped = 1;
    rt->trap_slot = rt->cur_slot;
    if (rt->on_trap) rt->on_trap(rt);
}

/* ------------------------------------------------------------------------------ guest memory */
uint8_t *sa2v_gp(sa2v_rt *rt, uint32_t addr, uint32_t len) {
    if (addr < rt->lo || addr >= rt->hi || len > rt->hi - addr) {
        sa2v_trap(rt, "guest access %#x..%#x is outside the window %#x..%#x", addr, addr + len, rt->lo, rt->hi);
        return NULL;
    }
    return rt->mem + addr;
}
uint32_t sa2v_rd32(sa2v_rt *rt, uint32_t a) { uint8_t *p = sa2v_gp(rt, a, 4); uint32_t v = 0; if (p) memcpy(&v, p, 4); return v; }
uint16_t sa2v_rd16(sa2v_rt *rt, uint32_t a) { uint8_t *p = sa2v_gp(rt, a, 2); uint16_t v = 0; if (p) memcpy(&v, p, 2); return v; }
void sa2v_wr32(sa2v_rt *rt, uint32_t a, uint32_t v) { uint8_t *p = sa2v_gp(rt, a, 4); if (p) memcpy(p, &v, 4); }
void sa2v_wr16(sa2v_rt *rt, uint32_t a, uint16_t v) { uint8_t *p = sa2v_gp(rt, a, 2); if (p) memcpy(p, &v, 2); }
void sa2v_wr(sa2v_rt *rt, uint32_t a, const void *src, uint32_t n) { if (!n) return; uint8_t *p = sa2v_gp(rt, a, n); if (p) memcpy(p, src, n); }
void sa2v_fill(sa2v_rt *rt, uint32_t a, int byte, uint32_t n) { if (!n) return; uint8_t *p = sa2v_gp(rt, a, n); if (p) memset(p, byte, n); }

void sa2v_rdstr(sa2v_rt *rt, uint32_t addr, char *out, uint32_t cap) {
    uint32_t i = 0;
    if (!cap) return;
    for (; i + 1 < cap; i++) {
        uint8_t *p = sa2v_gp(rt, addr + i, 1);
        if (!p || !*p) break;
        out[i] = (char)*p;
    }
    out[i] = 0;
}
void sa2v_rdwstr(sa2v_rt *rt, uint32_t addr, char *out, uint32_t cap) {
    uint32_t i = 0;
    if (!cap) return;
    for (; i + 1 < cap; i++) {
        uint8_t *p = sa2v_gp(rt, addr + 2u * i, 2);
        if (!p) break;
        uint16_t w = (uint16_t)(p[0] | (p[1] << 8));
        if (!w) break;
        out[i] = w < 0x80 ? (char)w : '?';
    }
    out[i] = 0;
}

uint32_t sa2v_arena_alloc(sa2v_rt *rt, uint32_t bytes, uint32_t align) {
    uint32_t a = (rt->arena_next + align - 1u) & ~(align - 1u);
    if (a + bytes < a || a + bytes > rt->arena_end_) return 0;
    rt->arena_next = a + bytes;
    return a;
}
uint32_t sa2v_arena_string(sa2v_rt *rt, const void *data, uint32_t bytes) {
    uint32_t a = sa2v_arena_alloc(rt, bytes, 4);
    if (a) sa2v_wr(rt, a, data, bytes);
    return a;
}

/* ------------------------------------------------------------------------------ handles */
uint32_t sa2v_handle_new(sa2v_rt *rt, int kind, const char *name) {
    unsigned i;
    for (i = 0; i < rt->nhandles; i++) if (rt->handles[i].kind == SA2V_H_NONE) break;
    if (i == rt->nhandles) {
        if (rt->nhandles >= SA2V_MAX_HANDLES) return 0;
        rt->nhandles++;
    }
    memset(&rt->handles[i], 0, sizeof rt->handles[i]);
    rt->handles[i].kind = (uint8_t)kind;
    if (name) { strncpy(rt->handles[i].name, name, sizeof rt->handles[i].name - 1); }
    return SA2V_HANDLE_BASE + 4u * i;
}
sa2v_handle *sa2v_handle_get(sa2v_rt *rt, uint32_t h) {
    if (h < SA2V_HANDLE_BASE || ((h - SA2V_HANDLE_BASE) & 3u)) return NULL;
    uint32_t i = (h - SA2V_HANDLE_BASE) >> 2;
    if (i >= rt->nhandles || rt->handles[i].kind == SA2V_H_NONE) return NULL;
    return &rt->handles[i];
}
void sa2v_handle_close(sa2v_rt *rt, uint32_t h) {
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p) return;
    if ((p->kind == SA2V_H_FILE || p->kind == SA2V_H_FIND) && rt->hooks.close_handle) rt->hooks.close_handle(rt, p);
    p->kind = SA2V_H_NONE;
}

/* ------------------------------------------------------------------------------ trace */
static void trace_file(void *ctx, const char *line) { fputs(line, (FILE *)ctx); fputc('\n', (FILE *)ctx); }
void sa2v_trace_to_file(sa2v_rt *rt, void *f) { rt->trace = 1; rt->trace_fn = trace_file; rt->trace_ctx = f; }

/* ------------------------------------------------------------------------------ the dispatcher */
uint32_t sa2v_import_call(void *state, uint8_t *memory, uint32_t slot) {
    return sa2v_import_call_rt(g_cur, state, memory, slot);
}

/* the import-call time slice (below); file scope so that a native replacing import calls can credit them */
static unsigned g_import_slice;
/* A native that replaces n import calls of the calling thread (runtime/native/sa2v_randnat.c) credits them here, so the
 * time-slice yields happen at the same import call as with the translated code. Returns 0 and credits nothing when one of
 * the n calls would have yielded (the caller then runs the translated code, whose imports yield as before). The native
 * runs outside the runtime lock in own-core mode: a concurrent ++ from a locked import can then lose an update (the
 * yield comes a few calls early or late; no other effect). */
int sa2v_import_slice_credit(sa2v_rt *rt, unsigned n) {
    if (rt->hooks.block && g_import_slice + n >= 4096u) return 0;
    g_import_slice += n;
    return 1;
}
uint32_t sa2v_import_call_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t slot) {
    const sa2v_import *it = sa2v_slot_info(slot);
    if (!it) {
        rt->cur_slot = slot;
        sa2v_trap(rt, "import thunk slot %u is not a bound import", slot);
        return 0;
    }
    rt->mem = memory ? memory : rt->mem;
    rt->state = state;
    rt->cur_slot = slot;

    const uint32_t esp = sa2v_state_get(state, SA2V_OFF_ESP);
    const uint32_t ret = sa2v_rd32(rt, esp);
    if (rt->trapped) return 0;
    uint32_t args[SA2V_MAX_ARGS];
    unsigned argc = it->argc > SA2V_MAX_ARGS ? SA2V_MAX_ARGS : it->argc;
    for (unsigned i = 0; i < argc; i++) args[i] = sa2v_rd32(rt, esp + 4u + 4u * i);
    if (rt->trapped) return 0;
    rt->cur_caller = ret;
    rt->calls++;
    if (slot < SA2V_SLOT_MAX) rt->slot_calls[slot]++;

    uint32_t r = 0;
    if (!it->fn) {
        sa2v_trap(rt, "unimplemented import %s!%s (slot %u, needed=%c) called from %#x",
                  it->dll, it->name, slot, it->needed, ret);
    } else {
        r = it->fn(rt, args);
    }
    if (rt->trace && rt->trace_fn) {
        char line[256]; int n = snprintf(line, sizeof line, "%u %s!%s(", rt->calls, it->dll, it->name);
        for (unsigned i = 0; i < argc && n < (int)sizeof line - 24; i++)
            n += snprintf(line + n, sizeof line - (size_t)n, i ? ",%#x" : "%#x", args[i]);
        n += snprintf(line + n, sizeof line - (size_t)n, ") from %#x -> %s%#x", ret,
                      rt->trapped ? "TRAP " : "", r);
        /* file and module names in plain text (the first argument of these imports is a string) */
        if (argc && n < (int)sizeof line - 40 && (!strcmp(it->name, "CreateFileA") || !strcmp(it->name, "LoadLibraryA") ||
            !strcmp(it->name, "GetFileAttributesA") || !strcmp(it->name, "FindFirstFileA"))) {
            char nm[120]; sa2v_rdstr(rt, args[0], nm, sizeof nm);
            snprintf(line + n, sizeof line - (size_t)n, "  \"%s\"", nm);
        }
        rt->trace_fn(rt->trace_ctx, line);
    }
    if (rt->trapped) return 0;            /* state untouched */

    sa2v_state_set(state, SA2V_OFF_EAX, r);
    /* the handler may have moved ESP itself (guest_call); re-read it */
    uint32_t esp2 = sa2v_state_get(state, SA2V_OFF_ESP);
    (void)esp;
    sa2v_state_set(state, SA2V_OFF_ESP, esp2 + 4u + (it->conv == SA2V_STDCALL ? 4u * it->argc : 0u));
    /* time slice: Windows preempts threads, our single-lock scheduler switches only when a thread blocks. A thread
     * that polls with non-blocking calls (the game spins on Enter/LeaveCriticalSection waiting for its sound/stream
     * server threads) would never let them run, so every 4096 import calls the calling thread yields. */
    if (++g_import_slice >= 4096u && rt->hooks.block) {
        g_import_slice = 0;
        rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0);
        rt->state = state;
    }
    return ret;
}

/* ------------------------------------------------------------------------------ rl_fast (see sa2v_rt.h)
 * Imports an own thread may run without the runtime lock, and why each is safe there:
 *   GetLastError / SetLastError       thread-local: rt->threads[me].last_error (only thread `me` reads or writes its slot)
 *   TlsGetValue / TlsSetValue         thread-local value rt->threads[me].tls[i]; rt->tls_taken[i] is only read (written by
 *                                     TlsAlloc/TlsFree under the lock; a guest that frees a slot another thread uses is broken
 *                                     on Windows too). Same results and last_error as the locked handler.
 *   GetCurrentThreadId                read-only after the thread was created
 *   timeGetTime / GetTickCount /
 *   QueryPerformanceCounter           read the real clock only (refused when the virtual clock is on: tick() writes it);
 *                                     rt->qpc_hz is set once at init
 *   InterlockedIncrement/Decrement/
 *   InterlockedExchange               their own lock: the x86 atomic spinlock, as in the locked handlers
 *   Enter/LeaveCriticalSection        their own lock: g_cs_spin + waiter counts (runtime/crt/sa2v_sync.c); a busy CS falls
 *                                     back to the locked path, which blocks as before
 * Not here (stay under the runtime lock): heap (HeapAlloc/Free, malloc), handles, events/waits/Sleep (scheduler), files,
 * COM / audio objects. Statistics differ: fast calls are not in rt->calls / slot_calls (counted in sa2v_import_fast_calls)
 * and not in the import-call time slice (own threads never yield the baton anyway). */
/* sa2v_gp without the trap (the locked path traps) and without rt->mem (the locked dispatcher rewrites it on every call):
 * `m` = the guest memory base the glue passes; rt->lo / rt->hi are set once at init */
static uint8_t *fgp(const sa2v_rt *rt, uint8_t *m, uint32_t a, uint32_t n) {
    return (a < rt->lo || a >= rt->hi || n > rt->hi - a) ? NULL : m + a;
}
enum { F_NONE, F_GLE, F_SLE, F_TLSG, F_TLSS, F_TID, F_TICK, F_QPC, F_IINC, F_IDEC, F_IXCH, F_CSE, F_CSL };
static uint8_t g_fast_kind[SA2V_SLOT_MAX];
uint32_t sa2v_import_fast_calls, sa2v_import_fast_fallbacks;
void sa2v_import_fast_init(void) {
    static const struct { const char *dll, *name; uint8_t k; } t[] = {
        {"kernel32.dll", "GetLastError", F_GLE}, {"kernel32.dll", "SetLastError", F_SLE},
        {"kernel32.dll", "TlsGetValue", F_TLSG}, {"kernel32.dll", "TlsSetValue", F_TLSS},
        {"kernel32.dll", "GetCurrentThreadId", F_TID}, {"winmm.dll", "timeGetTime", F_TICK},
        {"kernel32.dll", "GetTickCount", F_TICK}, {"kernel32.dll", "QueryPerformanceCounter", F_QPC},
        {"kernel32.dll", "InterlockedIncrement", F_IINC}, {"kernel32.dll", "InterlockedDecrement", F_IDEC},
        {"kernel32.dll", "InterlockedExchange", F_IXCH},
        {"kernel32.dll", "EnterCriticalSection", F_CSE}, {"kernel32.dll", "LeaveCriticalSection", F_CSL} };
    memset(g_fast_kind, 0, sizeof g_fast_kind);
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        const int s = sa2v_find_import(t[i].dll, t[i].name);
        if (s >= 0 && s < (int)SA2V_SLOT_MAX) g_fast_kind[s] = t[i].k;
    }
}
int sa2v_import_fast(sa2v_rt *rt, unsigned me, void *state, uint8_t *memory, uint32_t slot) {
    if (!sa2v_rl_fast || slot >= SA2V_SLOT_MAX || me >= SA2V_MAX_THREADS) return 0;
    const unsigned k = g_fast_kind[slot];
    if (k == F_NONE) return 0;
    const sa2v_import *it = sa2v_slot_info(slot);
    if (!it || it->conv != SA2V_STDCALL || it->argc > 2u) return 0;
    const uint32_t esp = sa2v_state_get(state, SA2V_OFF_ESP);
    uint8_t *ap = fgp(rt, memory, esp, 4u + 4u * it->argc);     /* bounds-checked; NULL (bad ESP): the locked path traps */
    if (!ap) return 0;
    uint32_t a0 = 0, a1 = 0;
    if (it->argc > 0) memcpy(&a0, ap + 4, 4);
    if (it->argc > 1) memcpy(&a1, ap + 8, 4);
    sa2v_thread *th = &rt->threads[me];
    uint32_t r = 0;
    switch (k) {
    case F_GLE: r = th->last_error; break;
    case F_SLE: th->last_error = a0; break;
    case F_TLSG: if (a0 >= SA2V_TLS_SLOTS || !rt->tls_taken[a0]) return 0;   /* error case: the locked handler */
                 th->last_error = 0; r = th->tls[a0]; break;
    case F_TLSS: if (a0 >= SA2V_TLS_SLOTS || !rt->tls_taken[a0]) return 0;
                 th->tls[a0] = a1; r = 1; break;
    case F_TID:  r = th->tid; break;
    case F_TICK: if (!rt->clock.now_us) return 0;
                 r = (uint32_t)(sa2v_now_us(rt) / 1000u) + 600000u; break;          /* = h_GetTickCount (UPTIME_BASE_MS) */
    case F_QPC: { if (!rt->clock.now_us) return 0;
                  uint8_t *p = fgp(rt, memory, a0, 8); if (!p) return 0;
                  const uint64_t us = sa2v_now_us(rt) + 600000ull * 1000u, c = us * rt->qpc_hz / 1000000u;
                  const uint32_t lo = (uint32_t)c, hi = (uint32_t)(c >> 32); memcpy(p, &lo, 4); memcpy(p + 4, &hi, 4); r = 1; break; }
    case F_IINC: case F_IDEC: case F_IXCH: {
        uint8_t *p = fgp(rt, memory, a0, 4); if (!p) return 0;
        sa2v_atomic_lock(); uint32_t v; memcpy(&v, p, 4);
        if (k == F_IXCH) { r = v; memcpy(p, &a1, 4); } else { v = k == F_IINC ? v + 1u : v - 1u; r = v; memcpy(p, &v, 4); }
        sa2v_atomic_unlock(); break; }
    case F_CSE: if (!fgp(rt, memory, a0, 24)) return 0;
                if (!sa2v_cs_enter_fast(rt, memory, me, a0)) { __atomic_fetch_add(&sa2v_import_fast_fallbacks, 1u, __ATOMIC_RELAXED); return 0; }
                r = 0; break;
    case F_CSL: if (!fgp(rt, memory, a0, 24)) return 0;
                if (!sa2v_cs_leave_fast(rt, memory, me, a0)) return 0;
                r = 0; break;
    default: return 0;
    }
    sa2v_state_set(state, SA2V_OFF_EAX, r);
    sa2v_state_set(state, SA2V_OFF_ESP, esp + 4u + 4u * it->argc);
    __atomic_fetch_add(&sa2v_import_fast_calls, 1u, __ATOMIC_RELAXED);
    return 1;
}
