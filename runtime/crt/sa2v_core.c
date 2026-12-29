/* Core KERNEL32 handlers: errors, process, startup, environment, version, system info, modules and
 * GetProcAddress, TLS/FLS, interlocked ops, standard handles, global/local memory, heap API.
 * Ported from OpenSA2's runtime/sa2_imports.c (GPL-3.0, (C) 2026 kittycache) with the guest-memory model
 * changed to rt->mem + uint32, per-thread state in the rt (no globals), and no 64-bit/Linux assumptions. */
#include "sa2v_rt.h"
#include "sa2v_state.h"
#include <string.h>
#include <stdio.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)
#define UNUSED (void)rt; (void)a

/* ---------------------------------------------------------------- last error, process, thread ids */
H(h_GetLastError) { UNUSED; return sa2v_cur_thread(rt)->last_error; }
H(h_SetLastError) { sa2v_set_error(rt, a[0]); return 0; }
H(h_GetCurrentProcess) { UNUSED; return 0xFFFFFFFFu; }
H(h_GetCurrentProcessId) { UNUSED; return 0x2A2Bu; }
H(h_GetCurrentThreadId) { UNUSED; return sa2v_cur_thread(rt)->tid; }
H(h_IsDebuggerPresent) { UNUSED; return 0; }
H(h_SetUnhandledExceptionFilter) { uint32_t old = rt->unhandled_filter; rt->unhandled_filter = a[0]; return old; }

H(h_ExitProcess) {
    rt->exited = 1; rt->exit_code = a[0];
    if (rt->on_exit) rt->on_exit(rt);
    return 0;
}
H(h_TerminateProcess) { rt->exited = 1; rt->exit_code = a[1]; if (rt->on_exit) rt->on_exit(rt); return 1; }
H(h_ExitThread) {
    if (!rt->hooks.exit_thread) { sa2v_trap(rt, "ExitThread(%u): no scheduler hook (exit_thread)", a[0]); return 0; }
    rt->hooks.exit_thread(rt, a[0]);
    return 0;
}

/* ---------------------------------------------------------------- startup, environment */
/* GetStartupInfoA: 68 bytes, all zero but cb (GUI image: CRT computes nCmdShow itself). */
H(h_GetStartupInfoA) { sa2v_fill(rt, a[0], 0, 68); sa2v_wr32(rt, a[0], 68); return 0; }

H(h_GetCommandLineA) {
    UNUSED;
    if (!rt->cmdline_va) {
        char buf[600];
        int n = rt->cmdline_tail[0] ? snprintf(buf, sizeof buf, "\"%s\" %s", rt->exe_path, rt->cmdline_tail)
                                    : snprintf(buf, sizeof buf, "\"%s\"", rt->exe_path);
        rt->cmdline_va = sa2v_arena_string(rt, buf, (uint32_t)n + 1u);
        if (!rt->cmdline_va) sa2v_trap(rt, "runtime arena full (GetCommandLineA)");
    }
    return rt->cmdline_va;
}
H(h_GetEnvironmentStringsW) {
    UNUSED;
    if (!rt->env_w_va) { static const char z[4] = {0, 0, 0, 0}; rt->env_w_va = sa2v_arena_string(rt, z, 4); }
    return rt->env_w_va;
}
H(h_GetEnvironmentStringsA) {
    UNUSED;
    if (!rt->env_a_va) { static const char z[2] = {0, 0}; rt->env_a_va = sa2v_arena_string(rt, z, 2); }
    return rt->env_a_va;
}
H(h_FreeEnvironmentStrings) { UNUSED; return 1; }
H(h_SetEnvironmentVariableA) { UNUSED; return 1; }   /* accepted and forgotten: the block is empty */

/* GetVersionExW: Windows 7 SP1 x86 (a named placeholder, as in OpenSA2). */
H(h_GetVersionExW) {
    uint32_t cb = sa2v_rd32(rt, a[0]);
    if (cb < 276u) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_fill(rt, a[0] + 4u, 0, cb - 4u);
    sa2v_wr32(rt, a[0] + 4u, 6); sa2v_wr32(rt, a[0] + 8u, 1); sa2v_wr32(rt, a[0] + 12u, 7601);
    sa2v_wr32(rt, a[0] + 16u, 2);
    if (cb >= 284u) {
        uint8_t sp[4] = {1, 0, 0, 0}, tail[4] = {0x00, 0x01, 1, 0};
        sa2v_wr(rt, a[0] + 276u, sp, 4); sa2v_wr(rt, a[0] + 280u, tail, 4);
    }
    return 1;
}

H(h_GetSystemInfo) {
    if (!a[0]) return 0;
    sa2v_fill(rt, a[0], 0, 36);
    sa2v_wr16(rt, a[0], 0);                    /* PROCESSOR_ARCHITECTURE_INTEL */
    sa2v_wr32(rt, a[0] + 4, 4096);
    sa2v_wr32(rt, a[0] + 8, 0x1000);
    sa2v_wr32(rt, a[0] + 12, rt->hi - 1u);
    sa2v_wr32(rt, a[0] + 16, (rt->cpus >= 32 ? 0xFFFFFFFFu : ((1u << rt->cpus) - 1u)));
    sa2v_wr32(rt, a[0] + 20, rt->cpus);
    sa2v_wr32(rt, a[0] + 24, 586);
    sa2v_wr32(rt, a[0] + 28, 0x10000);
    sa2v_wr16(rt, a[0] + 32, 6); sa2v_wr16(rt, a[0] + 34, 0x0f01);
    return 0;
}
H(h_GetProcessAffinityMask) {
    uint32_t m = (rt->cpus >= 32 ? 0xFFFFFFFFu : ((1u << rt->cpus) - 1u));
    if (a[1]) sa2v_wr32(rt, a[1], m);
    if (a[2]) sa2v_wr32(rt, a[2], m);
    return 1;
}
H(h_SetThreadAffinityMask) { UNUSED; return 1; }
H(h_SetThreadIdealProcessor) { UNUSED; return 0; }
H(h_SetThreadPriority) { UNUSED; return 1; }
H(h_GetThreadPriority) { UNUSED; return 0; }
H(h_SetThreadExecutionState) { UNUSED; return 0x80000000u; }

/* ---------------------------------------------------------------- modules, GetProcAddress */
static const char *const k_os_modules[] = {
    "kernel32", "user32", "gdi32", "advapi32", "ole32", "oleaut32", "shell32", "shlwapi", "winmm", "ntdll", NULL };
#define MODULE_HANDLE_BASE 0x7E000000u   /* above the guest window: never dereferenced */

static int mod_index(const char *name) {
    char b[64]; unsigned n = 0;
    const char *base = name, *p;
    for (p = name; *p; p++) if (*p == '\\' || *p == '/') base = p + 1;
    for (; *base && *base != '.' && n < sizeof b - 1; base++) b[n++] = (char)((*base >= 'A' && *base <= 'Z') ? *base + 32 : *base);
    b[n] = 0;
    for (int i = 0; k_os_modules[i]; i++) if (!strcmp(b, k_os_modules[i])) return i;
    return -1;
}
static uint32_t module_handle_for(sa2v_rt *rt, const char *name) {
    if (!name) return rt->image_base;
    int i = mod_index(name);
    if (i >= 0) return MODULE_HANDLE_BASE + 0x100000u * (uint32_t)i;
    sa2v_set_error(rt, SA2V_ERR_MOD_NOT_FOUND);       /* e.g. mscoree: absent, honestly */
    return 0;
}
H(h_GetModuleHandleA) { char b[260]; if (!a[0]) return rt->image_base; sa2v_rdstr(rt, a[0], b, sizeof b); return module_handle_for(rt, b); }
H(h_GetModuleHandleW) { char b[260]; if (!a[0]) return rt->image_base; sa2v_rdwstr(rt, a[0], b, sizeof b); return module_handle_for(rt, b); }

/* GetProcAddress cache for the game's own DLLs: the 2P select asks for "_charaObject" once per call of sub_67f520,
 * hundreds of times a frame (~4.5 % of the main thread: name copy, export binary search, thunks). Keyed by handle +
 * name pointer and checked against the name bytes, so a reused pointer with a new name misses. FreeLibrary is a
 * stub (handles are never reused); LoadLibrary still clears it. objLandTable* is never cached (the custom stage
 * loader's export hook answers it per pending stage). Per-entry sequence counter: other threads may call it too. */
#define GPA_N 64
static struct { uint32_t seq; uint32_t h, np, len, proc; char name[40]; } gpa_c[GPA_N];
static void gpa_clear(void) {
    for (unsigned i = 0; i < GPA_N; i++) {
        uint32_t s;
        do s = __atomic_load_n(&gpa_c[i].seq, __ATOMIC_RELAXED) & ~1u;
        while (!__atomic_compare_exchange_n(&gpa_c[i].seq, &s, s + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
        gpa_c[i].h = 0;
        __atomic_store_n(&gpa_c[i].seq, s + 2, __ATOMIC_RELEASE);
    }
}
static unsigned gpa_slot(uint32_t h, uint32_t np) { return ((np ^ h) * 2654435761u) >> 26; }
static uint32_t gpa_get(sa2v_rt *rt, uint32_t h, uint32_t np) {
    const unsigned i = gpa_slot(h, np);
    const uint32_t s0 = __atomic_load_n(&gpa_c[i].seq, __ATOMIC_ACQUIRE);
    if (s0 & 1u) return 0;
    const uint32_t eh = gpa_c[i].h, enp = gpa_c[i].np, len = gpa_c[i].len, proc = gpa_c[i].proc;
    if (eh != h || enp != np || !h || len >= sizeof gpa_c[i].name) return 0;
    const uint8_t *g = sa2v_gp(rt, np, len + 1);
    if (!g || memcmp(g, gpa_c[i].name, len + 1)) return 0;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return __atomic_load_n(&gpa_c[i].seq, __ATOMIC_RELAXED) == s0 ? proc : 0;
}
static void gpa_put(uint32_t h, uint32_t np, const char *name, uint32_t proc) {
    const size_t len = strlen(name);
    if (!proc || len >= sizeof gpa_c[0].name || !strncmp(name, "objLandTable", 12)) return;
    const unsigned i = gpa_slot(h, np);
    uint32_t s = __atomic_load_n(&gpa_c[i].seq, __ATOMIC_RELAXED);
    if ((s & 1u) || !__atomic_compare_exchange_n(&gpa_c[i].seq, &s, s + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    gpa_c[i].h = h; gpa_c[i].np = np; gpa_c[i].len = (uint32_t)len; gpa_c[i].proc = proc; memcpy(gpa_c[i].name, name, len + 1);
    __atomic_store_n(&gpa_c[i].seq, s + 2, __ATOMIC_RELEASE);
}

static uint32_t load_library(sa2v_rt *rt, const char *name) {
    int i = mod_index(name);
    if (i >= 0) return MODULE_HANDLE_BASE + 0x100000u * (uint32_t)i;
    if (rt->hooks.load_library) { gpa_clear(); uint32_t h = rt->hooks.load_library(rt, name); if (h) return h; }
    sa2v_set_error(rt, SA2V_ERR_MOD_NOT_FOUND);
    return 0;
}
H(h_LoadLibraryA) { char b[260]; sa2v_rdstr(rt, a[0], b, sizeof b); return load_library(rt, b); }
H(h_FreeLibrary) { UNUSED; return 1; }

H(h_GetProcAddress) {
    char name[128];
    if (a[1] < 0x10000u) { sa2v_set_error(rt, SA2V_ERR_PROC_NOT_FOUND); return 0; }   /* by ordinal: none */
    { const uint32_t c = gpa_get(rt, a[0], a[1]); if (c) return c; }
    sa2v_rdstr(rt, a[1], name, sizeof name);
    if (a[0] >= MODULE_HANDLE_BASE && (a[0] - MODULE_HANDLE_BASE) % 0x100000u == 0) {
        unsigned i = (a[0] - MODULE_HANDLE_BASE) / 0x100000u;
        if (i < 10 && k_os_modules[i]) {
            char dll[32]; snprintf(dll, sizeof dll, "%s.dll", k_os_modules[i]);
            int s = sa2v_find_import(dll, name);
            if (s >= 0) return sa2v_thunk_addr((uint32_t)s);
            sa2v_set_error(rt, SA2V_ERR_PROC_NOT_FOUND);
            return 0;
        }
    }
    if (rt->hooks.get_proc) { uint32_t p = rt->hooks.get_proc(rt, a[0], name); if (p) { gpa_put(a[0], a[1], name, p); return p; } }
    sa2v_set_error(rt, SA2V_ERR_PROC_NOT_FOUND);
    return 0;
}

static uint32_t copy_out_a(sa2v_rt *rt, const char *s, uint32_t dst, uint32_t cap) {
    uint32_t n = (uint32_t)strlen(s);
    if (n + 1 > cap) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); if (cap) { sa2v_wr(rt, dst, s, cap - 1); sa2v_wr(rt, dst + cap - 1, "", 1); } return cap; }
    sa2v_wr(rt, dst, s, n + 1);
    return n;
}
H(h_GetModuleFileNameA) { return copy_out_a(rt, rt->exe_path, a[1], a[2]); }
H(h_GetModuleFileNameW) {
    uint32_t n = (uint32_t)strlen(rt->exe_path), cap = a[2], w = n < cap ? n : (cap ? cap - 1 : 0);
    for (uint32_t i = 0; i < w; i++) sa2v_wr16(rt, a[1] + 2 * i, (uint8_t)rt->exe_path[i]);
    if (cap) sa2v_wr16(rt, a[1] + 2 * w, 0);
    if (n >= cap) { sa2v_set_error(rt, SA2V_ERR_INSUFFICIENT_BUFFER); return cap; }
    return n;
}
H(h_GetCurrentDirectoryA) {
    uint32_t n = (uint32_t)strlen(rt->cwd);
    if (n + 1 > a[0]) return n + 1;              /* too small: the size needed, with the NUL */
    sa2v_wr(rt, a[1], rt->cwd, n + 1);
    return n;
}
/* GetFullPathNameA(name, cap, buf, &filepart): drive-qualified or rooted names are kept, others joined to the
 * current directory. No ".." normalisation yet (the VFS layer owns real path logic, step 4). */
H(h_GetFullPathNameA) {
    char in[260], out[600];
    sa2v_rdstr(rt, a[0], in, sizeof in);
    if (in[0] && (in[1] == ':' || in[0] == '\\' || in[0] == '/')) snprintf(out, sizeof out, "%s", in);
    else snprintf(out, sizeof out, "%s\\%s", rt->cwd, in);
    uint32_t n = (uint32_t)strlen(out);
    if (n + 1 > a[1]) return n + 1;               /* required size incl. NUL */
    sa2v_wr(rt, a[2], out, n + 1);
    if (a[3]) {
        const char *fp = out; for (const char *p = out; *p; p++) if (*p == '\\' || *p == '/') fp = p + 1;
        sa2v_wr32(rt, a[3], a[2] + (uint32_t)(fp - out));
    }
    return n;
}

/* ---------------------------------------------------------------- TLS / FLS (per-thread values) */
H(h_TlsAlloc) {
    UNUSED;
    for (unsigned i = 0; i < SA2V_TLS_SLOTS; i++) if (!rt->tls_taken[i]) {
        rt->tls_taken[i] = 1;
        for (unsigned t = 0; t < SA2V_MAX_THREADS; t++) rt->threads[t].tls[i] = 0;
        return i;
    }
    sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return 0xFFFFFFFFu;
}
H(h_TlsFree) {
    if (a[0] >= SA2V_TLS_SLOTS || !rt->tls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    rt->tls_taken[a[0]] = 0;
    for (unsigned t = 0; t < SA2V_MAX_THREADS; t++) rt->threads[t].tls[a[0]] = 0;
    return 1;
}
H(h_TlsGetValue) {
    if (a[0] >= SA2V_TLS_SLOTS || !rt->tls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_set_error(rt, 0);
    return sa2v_cur_thread(rt)->tls[a[0]];
}
H(h_TlsSetValue) {
    if (a[0] >= SA2V_TLS_SLOTS || !rt->tls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_cur_thread(rt)->tls[a[0]] = a[1];
    return 1;
}
H(h_FlsAlloc) {
    for (unsigned i = 0; i < SA2V_FLS_SLOTS; i++) if (!rt->fls_taken[i]) {
        rt->fls_taken[i] = 1; rt->fls_callback[i] = a[0];
        for (unsigned t = 0; t < SA2V_MAX_THREADS; t++) rt->threads[t].fls[i] = 0;
        return i;
    }
    sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER);
    return 0xFFFFFFFFu;     /* FLS_OUT_OF_INDEXES */
}
H(h_FlsGetValue) {
    if (a[0] >= SA2V_FLS_SLOTS || !rt->fls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_set_error(rt, 0);
    return sa2v_cur_thread(rt)->fls[a[0]];
}
H(h_FlsSetValue) {
    if (a[0] >= SA2V_FLS_SLOTS || !rt->fls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_cur_thread(rt)->fls[a[0]] = a[1];
    return 1;
}
/* FlsFree: the index's callbacks are NOT run (OpenSA2 refuses that case by name; the image reaches FlsFree
 * only on _mtinit's failure path). The stored callback is kept in rt->fls_callback for a later scheduler. */
H(h_FlsFree) {
    if (a[0] >= SA2V_FLS_SLOTS || !rt->fls_taken[a[0]]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    rt->fls_taken[a[0]] = 0;
    for (unsigned t = 0; t < SA2V_MAX_THREADS; t++) rt->threads[t].fls[a[0]] = 0;
    return 1;
}
H(h_EncodePointer) { return a[0] ^ rt->ptr_cookie; }
H(h_IsProcessorFeaturePresent) {
    if (a[0] == 0) return 0;     /* PF_FLOATING_POINT_PRECISION_ERRATA: the only one the image asks (OpenSA2) */
    sa2v_trap(rt, "IsProcessorFeaturePresent(%u): only feature 0 has an evidenced answer", a[0]);
    return 0;
}

/* ---------------------------------------------------------------- interlocked (one lock: plain ops) */
/* atomic against x86 LOCK-prefixed instructions on another core too (own-core mode: sa2v_atomic_lock); the runtime
 * lock already orders them against every other import */
H(h_InterlockedIncrement) { sa2v_atomic_lock(); uint32_t v = sa2v_rd32(rt, a[0]) + 1u; sa2v_wr32(rt, a[0], v); sa2v_atomic_unlock(); return v; }
H(h_InterlockedDecrement) { sa2v_atomic_lock(); uint32_t v = sa2v_rd32(rt, a[0]) - 1u; sa2v_wr32(rt, a[0], v); sa2v_atomic_unlock(); return v; }
H(h_InterlockedExchange)  { sa2v_atomic_lock(); uint32_t o = sa2v_rd32(rt, a[0]); sa2v_wr32(rt, a[0], a[1]); sa2v_atomic_unlock(); return o; }

/* ---------------------------------------------------------------- standard handles, debug output */
/* A GUI-subsystem image: no console, so GetStdHandle gives NULL (as OpenSA2 does) and the CRT leaves
 * descriptors 0..2 closed. */
H(h_GetStdHandle) {
    UNUSED;
    if (a[0] == 0xFFFFFFF6u || a[0] == 0xFFFFFFF5u || a[0] == 0xFFFFFFF4u) return 0;
    sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE);
    return 0xFFFFFFFFu;
}
H(h_SetStdHandle) { UNUSED; return 1; }
H(h_SetHandleCount) { UNUSED; return a[0]; }
H(h_GetFileType) {
    sa2v_handle *h = sa2v_handle_get(rt, a[0]);
    return h && h->kind == SA2V_H_FILE ? 1u : 0u;      /* FILE_TYPE_DISK for files, UNKNOWN otherwise */
}
H(h_OutputDebugStringA) {
    char b[200];
    sa2v_rdstr(rt, a[0], b, sizeof b);
    if (rt->trace_fn) { char l[240]; snprintf(l, sizeof l, "OutputDebugStringA: %s", b); rt->trace_fn(rt->trace_ctx, l); }
    return 0;
}
/* RaiseException: 0x406D1388 is MSVC's SetThreadName, raised for a debugger and swallowed by the caller's own
 * __except when none is attached: continuing after the call is what happens without a debugger. Anything else
 * (a C++ throw is 0xE06D7363) would need structured exception dispatch: trap with the code. */
/* Probable guest return addresses on a stack, for a trap report: dwords from 'sp' upward that point into the image's
 * code just after a CALL (E8 rel32, or FF /2 in its 2/3/6/7-byte forms). Works without frame pointers (the game is
 * built without them); a stale return address left on the stack can show up too, so read it as a hint, not proof. */
static int guest_stack_scan(sa2v_rt *rt, uint32_t sp, char *out, int cap) {
    int n = 0, found = 0;
    const uint32_t code_lo = SA2V_IMAGE_BASE + 0x1000u, code_hi = 0x00871000u;   /* .text of sonic2app.exe */
    if (cap > 0) out[0] = 0;
    for (unsigned i = 0; i < 1024 && found < 12 && sp >= rt->lo && sp + 4 <= rt->hi; i++, sp += 4) {
        uint32_t r; memcpy(&r, rt->mem + sp, 4);
        if (r < code_lo + 8 || r >= code_hi) continue;
        const uint8_t *c = rt->mem + r;
        int call = c[-5] == 0xE8;
        static const int back[4] = {2, 3, 6, 7};
        for (int k = 0; k < 4 && !call; k++) call = c[-back[k]] == 0xFF && ((c[-back[k] + 1] >> 3) & 7) == 2;
        if (!call) continue;
        if (n < cap) n += snprintf(out + n, (size_t)(cap - n), " %#x", r);
        found++;
    }
    return found;
}

/* UnhandledExceptionFilter(EXCEPTION_POINTERS*): reached when nothing handles an exception; in this game it comes
 * from the MSVC CRT's _invoke_watson (code 0xC0000417 STATUS_INVALID_CRT_PARAMETER: a CRT function was called with
 * an invalid argument). Windows would end the process here. Stop with the exception code, address and the guest's
 * probable return addresses (from the context record's ESP) so the report names the failing call chain. */
H(h_UnhandledExceptionFilter) {
    uint32_t rec = a[0] ? sa2v_rd32(rt, a[0]) : 0, ctx = a[0] ? sa2v_rd32(rt, a[0] + 4) : 0;
    uint32_t code = rec ? sa2v_rd32(rt, rec) : 0, addr = rec ? sa2v_rd32(rt, rec + 12) : 0;
    uint32_t esp = ctx ? sa2v_rd32(rt, ctx + 0xC4) : 0, ebp = ctx ? sa2v_rd32(rt, ctx + 0xB4) : 0;
    if (rt->trapped) return 1;
    char st[200]; guest_stack_scan(rt, esp, st, sizeof st);
    sa2v_trap(rt, "unhandled exception 0x%08x%s at %#x (esp %#x ebp %#x); stack:%s", code,
              code == 0xC0000417u ? " (invalid CRT parameter)" : "", addr, esp, ebp, st);
    return 1;   /* EXCEPTION_EXECUTE_HANDLER: the CRT then terminates the process */
}

/* RaiseException: 0x406D1388 is MSVC's SetThreadName, raised for a debugger and swallowed by the caller's own
 * __except when none is attached: continuing after the call is what happens without a debugger. Anything else
 * (a C++ throw is 0xE06D7363) would need structured exception dispatch: trap with the code, for a C++ throw the
 * thrown type's decorated name (ThrowInfo -> CatchableTypeArray -> first CatchableType -> TypeDescriptor), and the
 * probable guest return addresses. */
H(h_RaiseException) {
    if (a[0] == 0x406D1388u) return 0;
    char type[64] = "";
    if (a[0] == 0xE06D7363u && a[2] >= 3 && a[3]) {
        uint32_t ti = sa2v_rd32(rt, a[3] + 8), cta = ti ? sa2v_rd32(rt, ti + 12) : 0;
        uint32_t ct = cta && sa2v_rd32(rt, cta) ? sa2v_rd32(rt, cta + 4) : 0, td = ct ? sa2v_rd32(rt, ct + 4) : 0;
        if (td && !rt->trapped) sa2v_rdstr(rt, td + 8, type, sizeof type);
    }
    if (rt->trapped) return 0;
    char st[200]; guest_stack_scan(rt, rt->state ? sa2v_state_get(rt->state, SA2V_OFF_ESP) : 0, st, sizeof st);
    sa2v_trap(rt, "RaiseException code 0x%08x flags %u nargs %u%s%s; stack:%s", a[0], a[1], a[2],
              type[0] ? " C++ type " : "", type, st);
    return 0;
}
/* console: none (GUI image); the CRT only asks when a console exists */
H(h_console_fail) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); (void)a; return 0; }
H(h_GetConsoleCP) { UNUSED; return 0; }

H(h_CloseHandle) {
    sa2v_handle *h = sa2v_handle_get(rt, a[0]);
    if (!h) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    sa2v_handle_close(rt, a[0]);
    return 1;
}

/* ---------------------------------------------------------------- threads (scheduler hooks) */
H(h_CreateThread) {
    if (!rt->hooks.create_thread) { sa2v_trap(rt, "CreateThread(start=%#x): no scheduler hook (create_thread)", a[2]); return 0; }
    uint32_t tid = 0;
    uint32_t h = rt->hooks.create_thread(rt, a[2], a[3], a[4], &tid);
    if (a[5]) sa2v_wr32(rt, a[5], tid);
    if (!h) sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return h;
}
H(h_SuspendThread) {
    if (!rt->hooks.thread_ctl) { sa2v_trap(rt, "SuspendThread: no scheduler hook (thread_ctl)"); return 0; }
    return rt->hooks.thread_ctl(rt, a[0], 0);
}
H(h_ResumeThread) {
    if (!rt->hooks.thread_ctl) { sa2v_trap(rt, "ResumeThread: no scheduler hook (thread_ctl)"); return 0; }
    return rt->hooks.thread_ctl(rt, a[0], 1);
}
/* the scheduler marks a thread handle signalled and stores its exit code in aux */
H(h_GetExitCodeThread) {
    sa2v_handle *h = sa2v_handle_get(rt, a[0]);
    if (!h || h->kind != SA2V_H_THREAD) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return 0; }
    sa2v_wr32(rt, a[1], h->signalled ? h->aux : 259u /* STILL_ACTIVE */);
    return 1;
}

/* ---------------------------------------------------------------- GlobalAlloc / LocalAlloc (fixed memory) */
static uint32_t pheap(sa2v_rt *rt) {
    if (!rt->process_heap) rt->process_heap = sa2v_handle_new(rt, SA2V_H_HEAP, "process-heap");
    return rt->process_heap;
}
H(h_GlobalAlloc) {   /* flags: GMEM_ZEROINIT 0x40; moveable memory is treated as fixed (handle = pointer) */
    uint32_t p = sa2v_heap_alloc(rt, pheap(rt), a[1], (a[0] & 0x40u) != 0);
    if (!p) sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return p;
}
H(h_LocalAlloc) {    /* LMEM_ZEROINIT 0x40 */
    return h_GlobalAlloc(rt, a);
}
H(h_GlobalLock) { UNUSED; return a[0]; }
H(h_GlobalUnlock) { UNUSED; return 0; }
H(h_GlobalFree) {
    if (a[0] && !sa2v_heap_free(rt, pheap(rt), a[0])) { sa2v_set_error(rt, SA2V_ERR_INVALID_HANDLE); return a[0]; }
    return 0;
}
H(h_MulDiv) {
    (void)rt;
    int32_t n = (int32_t)a[0], m = (int32_t)a[1], d = (int32_t)a[2];
    if (!d) return 0xFFFFFFFFu;
    int64_t v = (int64_t)n * m; int64_t ad = d < 0 ? -(int64_t)d : d;
    int neg = (v < 0) != (d < 0); if (v < 0) v = -v;
    int64_t q = (v + ad / 2) / ad;
    if (neg) q = -q;
    if (q > 0x7FFFFFFF || q < -(int64_t)0x80000000LL) return 0xFFFFFFFFu;
    return (uint32_t)(int32_t)q;
}

/* ---------------------------------------------------------------- the heap API */
static uint32_t heap_tag(sa2v_rt *rt, uint32_t h, const char *what) {
    sa2v_handle *p = sa2v_handle_get(rt, h);
    if (!p || p->kind != SA2V_H_HEAP) { sa2v_trap(rt, "%s: %#x is not a heap handle this runtime created", what, h); return 0; }
    return h;
}
H(h_GetProcessHeap) {
    UNUSED;
    if (!rt->process_heap) rt->process_heap = sa2v_handle_new(rt, SA2V_H_HEAP, "process-heap");
    return rt->process_heap;
}
H(h_HeapCreate) {
    UNUSED;
    uint32_t h = sa2v_handle_new(rt, SA2V_H_HEAP, "heap");
    if (!h) sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return h;
}
H(h_HeapAlloc) {
    uint32_t t = heap_tag(rt, a[0], "HeapAlloc");
    if (!t) return 0;
    uint32_t p = sa2v_heap_alloc(rt, t, a[2], (a[1] & 8u) != 0);
    if (!p && !rt->trapped) sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return p;
}
H(h_HeapFree) {
    uint32_t t = heap_tag(rt, a[0], "HeapFree");
    if (!t) return 0;
    if (!a[2]) return 1;
    if (!sa2v_heap_free(rt, t, a[2])) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    return 1;
}
H(h_HeapSize) {
    uint32_t t = heap_tag(rt, a[0], "HeapSize");
    return t ? sa2v_heap_size(rt, t, a[2]) : 0xFFFFFFFFu;
}
H(h_HeapReAlloc) {
    uint32_t t = heap_tag(rt, a[0], "HeapReAlloc");
    if (!t) return 0;
    uint32_t p = sa2v_heap_realloc(rt, t, a[2], a[3], (a[1] & 8u) != 0);
    if (!p && !rt->trapped) sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY);
    return p;
}

/* ---------------------------------------------------------------- binding tables */
#define K "kernel32.dll"
const sa2v_binding sa2v_bind_core[] = {
    {K, "GetLastError", h_GetLastError, SA2V_B_REAL}, {K, "SetLastError", h_SetLastError, SA2V_B_REAL},
    {K, "GetCurrentProcess", h_GetCurrentProcess, SA2V_B_REAL}, {K, "GetCurrentProcessId", h_GetCurrentProcessId, SA2V_B_REAL},
    {K, "GetCurrentThreadId", h_GetCurrentThreadId, SA2V_B_REAL}, {K, "IsDebuggerPresent", h_IsDebuggerPresent, SA2V_B_STUB},
    {K, "SetUnhandledExceptionFilter", h_SetUnhandledExceptionFilter, SA2V_B_REAL},
    {K, "UnhandledExceptionFilter", h_UnhandledExceptionFilter, SA2V_B_REAL},
    {K, "ExitProcess", h_ExitProcess, SA2V_B_REAL}, {K, "TerminateProcess", h_TerminateProcess, SA2V_B_REAL},
    {K, "ExitThread", h_ExitThread, SA2V_B_HOOK},
    {K, "GetStartupInfoA", h_GetStartupInfoA, SA2V_B_REAL}, {K, "GetCommandLineA", h_GetCommandLineA, SA2V_B_REAL},
    {K, "GetEnvironmentStringsW", h_GetEnvironmentStringsW, SA2V_B_REAL}, {K, "GetEnvironmentStrings", h_GetEnvironmentStringsA, SA2V_B_REAL},
    {K, "FreeEnvironmentStringsW", h_FreeEnvironmentStrings, SA2V_B_STUB}, {K, "FreeEnvironmentStringsA", h_FreeEnvironmentStrings, SA2V_B_STUB},
    {K, "SetEnvironmentVariableA", h_SetEnvironmentVariableA, SA2V_B_STUB},
    {K, "GetVersionExW", h_GetVersionExW, SA2V_B_REAL}, {K, "GetSystemInfo", h_GetSystemInfo, SA2V_B_REAL},
    {K, "GetProcessAffinityMask", h_GetProcessAffinityMask, SA2V_B_REAL}, {K, "SetThreadAffinityMask", h_SetThreadAffinityMask, SA2V_B_STUB},
    {K, "SetThreadIdealProcessor", h_SetThreadIdealProcessor, SA2V_B_STUB}, {K, "SetThreadPriority", h_SetThreadPriority, SA2V_B_STUB},
    {K, "GetThreadPriority", h_GetThreadPriority, SA2V_B_STUB}, {K, "SetThreadExecutionState", h_SetThreadExecutionState, SA2V_B_STUB},
    {K, "GetModuleHandleA", h_GetModuleHandleA, SA2V_B_REAL}, {K, "GetModuleHandleW", h_GetModuleHandleW, SA2V_B_REAL},
    {K, "LoadLibraryA", h_LoadLibraryA, SA2V_B_HOOK},
    {K, "FreeLibrary", h_FreeLibrary, SA2V_B_STUB}, {K, "GetProcAddress", h_GetProcAddress, SA2V_B_REAL},
    {K, "GetModuleFileNameA", h_GetModuleFileNameA, SA2V_B_REAL}, {K, "GetModuleFileNameW", h_GetModuleFileNameW, SA2V_B_REAL},
    {K, "GetCurrentDirectoryA", h_GetCurrentDirectoryA, SA2V_B_REAL}, {K, "GetFullPathNameA", h_GetFullPathNameA, SA2V_B_REAL},
    {K, "TlsAlloc", h_TlsAlloc, SA2V_B_REAL}, {K, "TlsFree", h_TlsFree, SA2V_B_REAL},
    {K, "TlsGetValue", h_TlsGetValue, SA2V_B_REAL}, {K, "TlsSetValue", h_TlsSetValue, SA2V_B_REAL},
    /* the names the CRT finds with GetProcAddress (dynamic slots) */
    {K, "FlsAlloc", h_FlsAlloc, SA2V_B_REAL}, {K, "FlsGetValue", h_FlsGetValue, SA2V_B_REAL},
    {K, "FlsSetValue", h_FlsSetValue, SA2V_B_REAL}, {K, "FlsFree", h_FlsFree, SA2V_B_REAL},
    {K, "EncodePointer", h_EncodePointer, SA2V_B_REAL}, {K, "DecodePointer", h_EncodePointer, SA2V_B_REAL},
    {K, "IsProcessorFeaturePresent", h_IsProcessorFeaturePresent, SA2V_B_REAL},
    {K, "InterlockedIncrement", h_InterlockedIncrement, SA2V_B_REAL}, {K, "InterlockedDecrement", h_InterlockedDecrement, SA2V_B_REAL},
    {K, "InterlockedExchange", h_InterlockedExchange, SA2V_B_REAL},
    {K, "GetStdHandle", h_GetStdHandle, SA2V_B_REAL}, {K, "SetStdHandle", h_SetStdHandle, SA2V_B_STUB},
    {K, "SetHandleCount", h_SetHandleCount, SA2V_B_REAL}, {K, "GetFileType", h_GetFileType, SA2V_B_REAL},
    {K, "OutputDebugStringA", h_OutputDebugStringA, SA2V_B_REAL},
    {K, "RaiseException", h_RaiseException, SA2V_B_REAL},
    {K, "GetConsoleMode", h_console_fail, SA2V_B_STUB}, {K, "GetConsoleCP", h_GetConsoleCP, SA2V_B_STUB},
    {K, "GetConsoleOutputCP", h_GetConsoleCP, SA2V_B_STUB}, {K, "WriteConsoleA", h_console_fail, SA2V_B_STUB},
    {K, "WriteConsoleW", h_console_fail, SA2V_B_STUB},
    {K, "CloseHandle", h_CloseHandle, SA2V_B_REAL},
    {K, "CreateThread", h_CreateThread, SA2V_B_HOOK}, {K, "SuspendThread", h_SuspendThread, SA2V_B_HOOK},
    {K, "ResumeThread", h_ResumeThread, SA2V_B_HOOK}, {K, "GetExitCodeThread", h_GetExitCodeThread, SA2V_B_REAL},
    {K, "GlobalAlloc", h_GlobalAlloc, SA2V_B_REAL}, {K, "LocalAlloc", h_LocalAlloc, SA2V_B_REAL},
    {K, "GlobalLock", h_GlobalLock, SA2V_B_REAL}, {K, "LocalLock", h_GlobalLock, SA2V_B_REAL},
    {K, "GlobalUnlock", h_GlobalUnlock, SA2V_B_REAL}, {K, "LocalUnlock", h_GlobalUnlock, SA2V_B_REAL},
    {K, "LocalFree", h_GlobalFree, SA2V_B_REAL}, {K, "MulDiv", h_MulDiv, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};
const sa2v_binding sa2v_bind_heap[] = {
    {K, "GetProcessHeap", h_GetProcessHeap, SA2V_B_REAL}, {K, "HeapCreate", h_HeapCreate, SA2V_B_REAL},
    {K, "HeapAlloc", h_HeapAlloc, SA2V_B_REAL}, {K, "HeapFree", h_HeapFree, SA2V_B_REAL},
    {K, "HeapSize", h_HeapSize, SA2V_B_REAL}, {K, "HeapReAlloc", h_HeapReAlloc, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};

/* GetProcAddress targets that are not in the IAT. Slots SA2V_DYN_FIRST + index. */
sa2v_import sa2v_dyn_imports[] = {
    {"kernel32.dll", "EncodePointer", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "DecodePointer", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "FlsAlloc", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "FlsGetValue", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "FlsSetValue", 2, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "FlsFree", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"kernel32.dll", "IsProcessorFeaturePresent", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    /* not imported by sonic2app.exe (a DLL or a later build may GetProcAddress them): documented prototypes */
    {"kernel32.dll", "WaitForMultipleObjects", 4, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "ReleaseMutex", 1, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "CreateSemaphoreA", 4, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "CreateSemaphoreW", 4, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "ReleaseSemaphore", 3, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "PulseEvent", 1, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"kernel32.dll", "SwitchToThread", 0, SA2V_STDCALL, 'D', "win32", NULL, 0},
    {"user32.dll", "MessageBoxA", 4, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"user32.dll", "GetActiveWindow", 0, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"user32.dll", "GetLastActivePopup", 1, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"user32.dll", "GetProcessWindowStation", 0, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
    {"user32.dll", "GetUserObjectInformationA", 5, SA2V_STDCALL, 'D', "opensa2", NULL, 0},
};
unsigned sa2v_dyn_count = sizeof sa2v_dyn_imports / sizeof sa2v_dyn_imports[0];
