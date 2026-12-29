/* sa2v runtime: import table, dispatcher and the state the "pure logic" Win32 handlers share.
 *
 * Model (matches the lifted code): a lifted function receives `state` (the CPU register file as bytes,
 * EAX/ESP at the offsets of build/x87sem/offsets_{host,vita}.h) and `memory` (the guest base: guest
 * address A is the host byte at memory + A, A a uint32). A `call [IAT slot]` in the guest reaches a
 * thunk; the translator turns that into sa2v_import_call(state, memory, slot).
 *
 * Plain C99, 32-bit safe (no __int128, no 64-bit-only types in the interface, no pthreads, no POSIX in
 * the core). Parts of OpenSA2 (GPL-3.0, (C) 2026 kittycache) were ported; see runtime/README.md.
 */
#ifndef SA2V_RT_H
#define SA2V_RT_H

#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ----------------------------------------------------------- the compact guest map (memlayout-01) */
#define SA2V_THUNK_BASE      0x00200000u   /* import thunks: slot i at THUNK_BASE + 16*i. These are jump targets only, never read or
                                              * written as memory (measured: 0 bytes written in 0x200000..0x400000), so they lie
                                              * BELOW the guest window (memory patch 01) */
#define SA2V_THUNK_STRIDE    16u
#define SA2V_IMAGE_BASE      0x00400000u
#define SA2V_IMAGE_END       0x02775000u
#define SA2V_TSTACK_BASE     0x02780000u   /* 16 worker stacks x 128 KiB */
#define SA2V_TSTACK_END      0x02980000u
#define SA2V_MAIN_STACK_BASE 0x02980000u   /* 1 MiB */
#define SA2V_MAIN_STACK_TOP  0x02A80000u
#define SA2V_TEB_BASE        0x02A80000u   /* 16 x 4 KiB */
#define SA2V_SCRATCH_BASE    0x02B00000u   /* 256 KiB: COM vtables + objects use SA2V_COM_BYTES = 80 KiB (memory patch 01; was 3 MiB) */
#define SA2V_ARENA_BASE      0x02B40000u   /* 1 MiB runtime arena (strings, env block): measured use 4 KiB (memory patch 01; was 8 MiB) */
#define SA2V_ARENA_END       0x02C40000u
/* Guest heap size in MiB: a build variable (-DSA2V_HEAP_MB=N; default 84 = the layout before memory work 2026-10-23).
 * Measured (host, City Escape, texture stores freed after upload since 859e0d6): live peak 54.7 MB, address high water
 * 56.4 MB (tools/mem/run_city_mem.sh, build/mem/city1.log); before 859e0d6: 75.4 / 83 MB. Every MiB less is a MiB more
 * free user memory on the Vita (the window is one committed block). The DLL area and the window end follow the heap. */
#ifndef SA2V_HEAP_MB
#define SA2V_HEAP_MB         84u
#endif
#define SA2V_HEAP_BASE       0x02C40000u
#define SA2V_HEAP_END        (SA2V_HEAP_BASE + ((uint32_t)(SA2V_HEAP_MB) << 20))
#define SA2V_DLL_BASE        ((SA2V_HEAP_END + 0xFFFFFu) & ~0xFFFFFu)   /* 31 MiB: the game's data DLL (Data_DLL.dll, 0x1E35000 = 30.2 MiB mapped), files/sa2v_dll.c; 0x08100000 at 84 */
#define SA2V_DLL_END         (SA2V_DLL_BASE + 0x01F00000u)
#define SA2V_WINDOW_LO       0x00400000u   /* the whole window, 'memory' valid for [LO, HI) */
#define SA2V_WINDOW_HI       SA2V_DLL_END  /* 156 MiB window at SA2V_HEAP_MB 84 (0x0A000000; was 170, memory patch 01); 136 MiB at 64 */

/* ------------------------------------------------------------------------------- import table */
#define SA2V_IMPORT_COUNT    251u
#define SA2V_DYN_FIRST       256u          /* slots for names found by GetProcAddress */
#define SA2V_SLOT_MAX        320u
#define SA2V_MAX_ARGS        16u

enum { SA2V_STDCALL = 0, SA2V_CDECL = 1 };

/* How an import is bound. TRAP = no handler, traps by name when called. */
enum { SA2V_B_TRAP = 0,  /* unimplemented: trap by name */
       SA2V_B_REAL = 1,  /* real logic */
       SA2V_B_STUB = 2,  /* constant / no-op answer, by design */
       SA2V_B_HOOK = 3   /* real logic that needs a platform hook (scheduler, VFS, guest calls); traps if the hook is absent */ };

typedef struct sa2v_rt sa2v_rt;
typedef uint32_t (*sa2v_handler)(sa2v_rt *rt, const uint32_t *a);

typedef struct {
    const char *dll, *name;
    uint8_t argc, conv;
    char needed;          /* Y / S(stub ok) / L / N, from imports.tsv */
    const char *argc_src; /* "opensa2" or "win32" */
    sa2v_handler fn;      /* filled by sa2v_imports_bind() */
    uint8_t kind;         /* SA2V_B_* */
} sa2v_import;

extern sa2v_import sa2v_imports[SA2V_IMPORT_COUNT];      /* generated: sa2v_import_table.c */

typedef struct { const char *dll, *name; sa2v_handler fn; uint8_t kind; } sa2v_binding;
/* each handler module exports a NULL-terminated binding list */
extern const sa2v_binding sa2v_bind_core[], sa2v_bind_heap[], sa2v_bind_sync[], sa2v_bind_time[],
                          sa2v_bind_locale[], sa2v_bind_misc[], sa2v_bind_files[],
                          sa2v_bind_window[], sa2v_bind_input[], sa2v_bind_steam[], sa2v_bind_audio[], sa2v_bind_d3d9[];
/* names found at run time (GetProcAddress), not in the IAT; slots SA2V_DYN_FIRST+ */
extern sa2v_import sa2v_dyn_imports[];
extern unsigned    sa2v_dyn_count;

typedef struct { unsigned total, real, stub, hook, trap; } sa2v_coverage;
/* bind handlers to the table (idempotent). Returns the coverage. */
sa2v_coverage sa2v_imports_bind(void);

/* ------------------------------------------------------------------------------- hooks */
enum { SA2V_WAIT_EVENT = 1, SA2V_WAIT_CS = 2, SA2V_WAIT_THREAD = 3, SA2V_WAIT_SLEEP = 4,
       SA2V_WAIT_TIMER = 5,   /* the scheduler's timer thread, woken when a timer is armed */
       SA2V_WAIT_MULTI = 6    /* WaitForMultipleObjects: woken by any EVENT/THREAD wake (key ignored) */ };
enum { SA2V_WAKE_SIGNAL = 0, SA2V_WAKE_TIMEOUT = 1, SA2V_WAKE_NEVER = 2 /* nothing could ever wake it */ };

struct sa2v_handle;
typedef struct sa2v_hooks {
    void *ctx;
    /* call a guest stdcall function (EnumSystemLocalesA callback, TLS/timer callbacks); NULL = unavailable */
    uint32_t (*guest_call)(sa2v_rt *rt, uint32_t fn, unsigned nargs, const uint32_t *args);
    /* single-lock scheduler: block the calling guest thread; NULL = no other thread exists */
    int      (*block)(sa2v_rt *rt, int kind, uint32_t key, uint32_t timeout_ms /* 0xFFFFFFFF = infinite */);
    void     (*wake)(sa2v_rt *rt, int kind, uint32_t key);
    uint32_t (*create_thread)(sa2v_rt *rt, uint32_t start, uint32_t param, uint32_t create_flags, uint32_t *tid);
    uint32_t (*thread_ctl)(sa2v_rt *rt, uint32_t handle, int op /* 0 suspend, 1 resume */);
    void     (*exit_thread)(sa2v_rt *rt, uint32_t code);   /* must not return to the exiting thread */
    void     (*timer_arm)(sa2v_rt *rt);
    /* Native section: a handler about to do slow host work that touches no shared runtime state (raw file I/O)
     * calls leave(); another ready guest thread runs meanwhile; enter(slot) waits for the baton again (slot = the
     * caller's rt->cur read before leave). Optional (NULL: the work just runs under the baton). */
    void     (*leave)(sa2v_rt *rt);
    void     (*enter)(sa2v_rt *rt, unsigned slot);                    /* a winmm timer was created: the scheduler's timer thread must look */
    void     (*close_handle)(sa2v_rt *rt, struct sa2v_handle *h);   /* a handle of kind FILE/FIND is being closed (VFS) */
    /* load the data DLL / other modules; returns a module handle or 0 */
    uint32_t (*load_library)(sa2v_rt *rt, const char *name);
    uint32_t (*get_proc)(sa2v_rt *rt, uint32_t module, const char *name);
    /* Own-core mode (scheduler cfg own_threads = 1; all NULL otherwise). Selected guest threads ("own" threads, the
     * sound threads) run on their own CPU core, truly concurrently with the baton holder. The runtime itself is then
     * guarded by one runtime lock: every entry into runtime code from a guest thread (an import or COM thunk, a
     * preemption yield) is bracketed by rt_enter/rt_exit (recursive per thread; rt->cur = the caller while held).
     * go_own(slot): the calling thread (the baton holder, at its start) becomes an own thread; 1 = done. */
    void     (*rt_enter)(sa2v_rt *rt, unsigned slot);
    void     (*rt_exit)(sa2v_rt *rt, unsigned slot);
    int      (*go_own)(sa2v_rt *rt, unsigned slot);
    /* as rt_enter, returning 1 when the runtime lock was busy (diagnostics: per-import contention counts); optional */
    int      (*rt_enter_c)(sa2v_rt *rt, unsigned slot);
} sa2v_hooks;

typedef struct { void *ctx; uint64_t (*now_us)(void *ctx); } sa2v_clock;

/* ------------------------------------------------------------------------------- runtime state */
#define SA2V_MAX_THREADS 16u
#define SA2V_TLS_SLOTS   64u
#define SA2V_FLS_SLOTS   128u
#define SA2V_MAX_HANDLES 512u
#define SA2V_MAX_TIMERS  8u
#define SA2V_HEAP_BINS   160u

enum { SA2V_H_NONE = 0, SA2V_H_HEAP, SA2V_H_EVENT, SA2V_H_MUTEX, SA2V_H_THREAD, SA2V_H_FILE, SA2V_H_OTHER,
       SA2V_H_SEMAPHORE, SA2V_H_FIND };
#define SA2V_HANDLE_BASE   0x1000u   /* handle = BASE + 4 * row (never a guest pointer) */

/* aux: event/mutex owner tid / semaphore count / thread exit code / file or find slot.
 * obj: thread tid / semaphore maximum.  sets: mutex recursion count.
 * pulses/token/nwait: PulseEvent bookkeeping (see sa2v_sync.c). */
typedef struct sa2v_handle {
    uint8_t  kind, manual_reset, signalled;
    uint32_t aux, obj, sets, resets, waits, pulses, token, nwait;
    char     name[32];
} sa2v_handle;

typedef struct { uint32_t id, delay, cb, user, flags, due_ms, live; } sa2v_timer;

typedef struct {
    uint32_t last_error;
    uint32_t tls[SA2V_TLS_SLOTS], fls[SA2V_FLS_SLOTS];
    uint32_t tid;
} sa2v_thread;

typedef struct {
    uint32_t base, end;              /* arena window in the guest */
    uint32_t init;                   /* first block written */
    uint32_t bin[SA2V_HEAP_BINS];    /* free-list heads (guest addresses) */
    uint32_t live_bytes, peak_bytes, live_blocks, allocs, frees, failed;
    uint32_t fail_bytes, fail_largest;   /* the last failed request and the largest free block at that moment */
} sa2v_heapstate;

struct sa2v_rt {
    /* guest memory */
    uint8_t *mem;                    /* guest address A is mem + A (valid for lo <= A < hi) */
    uint32_t lo, hi;
    void    *state;                  /* register state of the call in flight */
    sa2v_hooks hooks;
    sa2v_clock clock;
    void    *vfs;                    /* sa2v_vfs attached by sa2v_vfs_attach (files/), NULL = no file system */
    void    *win;                    /* sa2v_win (window/): user32 window + message model, NULL = not attached */
    void    *input;                  /* sa2v_input (input/): xinput + dinput8, NULL = not attached */
    void    *com;                    /* sa2v_com (com/): COM method thunks + Steam interfaces, NULL = not attached */
    void    *audio;                  /* sa2v_audio (audio/): DirectSound + XAudio2 front end, NULL = not attached */

    /* tracing and traps */
    int  trace;
    void (*trace_fn)(void *ctx, const char *line); void *trace_ctx;
    int  trapped;  char trap_msg[320];  uint32_t trap_slot;
    void (*on_trap)(sa2v_rt *rt);    /* must not return in production; tests let it return */
    int  exited;   uint32_t exit_code;
    void (*on_exit)(sa2v_rt *rt);

    /* statistics */
    uint32_t calls, slot_calls[SA2V_SLOT_MAX];
    uint32_t cur_slot, cur_caller;

    /* threads (single lock: one runs at a time; cur is the running one) */
    sa2v_thread threads[SA2V_MAX_THREADS];
    unsigned nthreads, cur;
    uint8_t  tls_taken[SA2V_TLS_SLOTS], fls_taken[SA2V_FLS_SLOTS];
    uint32_t fls_callback[SA2V_FLS_SLOTS];

    /* handles, timers, heap */
    sa2v_handle handles[SA2V_MAX_HANDLES]; unsigned nhandles;
    sa2v_timer  timers[SA2V_MAX_TIMERS]; uint32_t next_timer_id;
    sa2v_heapstate heap; uint32_t process_heap;
    uint32_t arena_next, arena_end_; /* bump pointer + limit of the runtime arena */

    /* process identity / environment (configurable) */
    uint32_t image_base; char exe_path[260]; char cwd[260]; char cmdline_tail[260];
    uint32_t cmdline_va, env_w_va, env_a_va;
    uint32_t acp, oemcp, lcid;
    uint32_t qpc_hz, ptr_cookie, unhandled_filter, hwnd_dummy;
    uint32_t cpus;
    uint64_t clock_us_virtual;       /* used by the default virtual clock */
    uint32_t clock_tick_us;          /* virtual clock only: auto-advance per time query (0 = explicit advance only) */
    uint32_t dyn_module_handles[8];
};

/* ------------------------------------------------------------------------------- API */
/* Set up with the guest window: 'mem' such that guest address A is mem + A for A in [lo, hi).
 * Arena (strings) and heap ranges default to the compact map; tests can shrink them via the args. */
void sa2v_rt_init(sa2v_rt *rt, uint8_t *mem, uint32_t lo, uint32_t hi,
                  uint32_t arena_base, uint32_t arena_end, uint32_t heap_base, uint32_t heap_end);
void sa2v_rt_init_default(sa2v_rt *rt, uint8_t *mem);        /* compact map */

/* The dispatcher. `state` = register file, `memory` = guest base, `slot` = import slot (IAT index or
 * SA2V_DYN_FIRST+i). Reads ESP, pops per conv/argc, runs the handler, stores EAX, pops the return
 * address (+ args for stdcall) and returns it (the guest PC to continue at). On a trap
 * (unimplemented import, guest fault) the on_trap hook runs; if it returns, nothing is changed in
 * state and 0 is returned (rt->trapped is set). Uses the runtime installed with sa2v_rt_set_current. */
uint32_t sa2v_import_call(void *state, uint8_t *memory, uint32_t slot);
uint32_t sa2v_import_call_rt(sa2v_rt *rt, void *state, uint8_t *memory, uint32_t slot);
void     sa2v_rt_set_current(sa2v_rt *rt);
sa2v_rt *sa2v_rt_current(void);

/* slot <-> guest thunk address */
static inline uint32_t sa2v_thunk_addr(uint32_t slot) { return SA2V_THUNK_BASE + SA2V_THUNK_STRIDE * slot; }
int sa2v_slot_of_thunk(uint32_t addr);                          /* -1 if not a thunk address */
const sa2v_import *sa2v_slot_info(uint32_t slot);               /* NULL if none */
int sa2v_find_import(const char *dll, const char *name);        /* slot or -1; dll case-insensitive */

/* trace line: "<seq> KERNEL32.dll!HeapAlloc(0x1000,0x8,0x40) from 0x401234 -> 0x3700010" */
void sa2v_trace_to_file(sa2v_rt *rt, void *FILE_ptr);

/* trap: records message + slot, calls on_trap. Safe to call from any handler. */
void sa2v_trap(sa2v_rt *rt, const char *fmt, ...);

/* guest memory access with range check (a fault traps and returns 0 / NULL) */
uint8_t *sa2v_gp(sa2v_rt *rt, uint32_t addr, uint32_t len);
uint32_t sa2v_rd32(sa2v_rt *rt, uint32_t addr);
uint16_t sa2v_rd16(sa2v_rt *rt, uint32_t addr);
void     sa2v_wr32(sa2v_rt *rt, uint32_t addr, uint32_t v);
void     sa2v_wr16(sa2v_rt *rt, uint32_t addr, uint16_t v);
void     sa2v_wr(sa2v_rt *rt, uint32_t addr, const void *src, uint32_t n);
void     sa2v_fill(sa2v_rt *rt, uint32_t addr, int byte, uint32_t n);
/* NUL-terminated ANSI / UTF-16 string out of the guest into a host buffer (always terminated) */
void     sa2v_rdstr(sa2v_rt *rt, uint32_t addr, char *out, uint32_t cap);
void     sa2v_rdwstr(sa2v_rt *rt, uint32_t addr, char *out, uint32_t cap);   /* narrowed to ASCII */
/* a string/object published once in the runtime arena (never freed); 0 when the arena is full */
uint32_t sa2v_arena_alloc(sa2v_rt *rt, uint32_t bytes, uint32_t align);
uint32_t sa2v_arena_string(sa2v_rt *rt, const void *data, uint32_t bytes);

/* per-thread */
static inline sa2v_thread *sa2v_cur_thread(sa2v_rt *rt) { return &rt->threads[rt->cur]; }
static inline void sa2v_set_error(sa2v_rt *rt, uint32_t e) { rt->threads[rt->cur].last_error = e; }

/* handles */
uint32_t sa2v_handle_new(sa2v_rt *rt, int kind, const char *name);     /* 0 when full */
sa2v_handle *sa2v_handle_get(sa2v_rt *rt, uint32_t h);                 /* NULL if not a live handle */
void     sa2v_handle_close(sa2v_rt *rt, uint32_t h);
/* x86 LOCK-prefixed instructions (translator glue) and the Interlocked* imports share this spinlock, so both are
 * atomic against each other once guest threads run on several cores (sa2v_sync.c) */
/* rl_fast (run.cfg rl_fast=1, default 0; own-core mode only): own threads run a few imports WITHOUT the runtime lock
 * (sa2v_import_fast). Each is safe for its own reason (runtime/crt/sa2v_sync.c "rl_fast"): thread-local state
 * (Get/SetLastError, TlsGet/SetValue, GetCurrentThreadId), read-only (timeGetTime/GetTickCount/QueryPerformanceCounter on the
 * real clock), the x86 atomic spinlock (Interlocked*), or the CS lock (Enter/LeaveCriticalSection fields + waiter counts).
 * Set before any guest thread starts; sa2v_import_fast_init resolves the slots. Off with cs_handoff=1 (CS part). */
extern int sa2v_rl_fast;
void     sa2v_import_fast_init(void);
/* 1 = handled (EAX set, stdcall args popped); 0 = take the normal locked path. `me` = the caller's thread slot. */
int      sa2v_import_fast(sa2v_rt *rt, unsigned me, void *state, uint8_t *memory, uint32_t slot);
extern uint32_t sa2v_import_fast_calls, sa2v_import_fast_fallbacks, sa2v_cs_fast_wakes;
int      sa2v_cs_enter_fast(sa2v_rt *rt, uint8_t *mem, unsigned me, uint32_t cs);  /* 1 = taken, 0 = busy (slow path) */
int      sa2v_cs_leave_fast(sa2v_rt *rt, uint8_t *mem, unsigned me, uint32_t cs);  /* 1 = handled */
uint32_t sa2v_cs_owner_peek(sa2v_rt *rt, uint32_t cs);   /* OwningThread, read under the CS lock when rl_fast is on */
void     sa2v_atomic_lock(void);
void     sa2v_atomic_unlock(void);
/* sync helpers shared with the scheduler's timer thread (sa2v_sync.c) */
int      sa2v_event_set(sa2v_rt *rt, uint32_t h, int pulse);   /* SetEvent / PulseEvent; 1 ok */
/* timers (sa2v_time.c): next due timer (callback, user, id, flags) or 0; next_due gives the earliest due_ms */
int      sa2v_timer_poll2(sa2v_rt *rt, uint32_t now_ms, uint32_t *cb, uint32_t *user, uint32_t *id, uint32_t *flags);
int      sa2v_timer_next_due(sa2v_rt *rt, uint32_t *due_ms);

/* heap (guest window) */
void     sa2v_heap_setup(sa2v_rt *rt);
uint32_t sa2v_heap_alloc(sa2v_rt *rt, uint32_t tag, uint32_t bytes, int zero);   /* guest address or 0 */
void     sa2v_heap_frag(sa2v_rt *rt, uint32_t *free_bytes, uint32_t *nfree, uint32_t *largest);   /* free-bin walk (guest context only) */
int      sa2v_heap_free(sa2v_rt *rt, uint32_t tag, uint32_t addr);               /* 1 ok, 0 bad block */
uint32_t sa2v_heap_size(sa2v_rt *rt, uint32_t tag, uint32_t addr);               /* 0xFFFFFFFF bad */
uint32_t sa2v_heap_realloc(sa2v_rt *rt, uint32_t tag, uint32_t addr, uint32_t bytes, int zero);
uint32_t sa2v_heap_check(sa2v_rt *rt);   /* walks every block, returns 0 when consistent else a nonzero code */

/* clock (microseconds since an arbitrary start). Default = virtual clock advanced by Sleep/explicit. */
uint64_t sa2v_now_us(sa2v_rt *rt);
void     sa2v_clock_advance_us(sa2v_rt *rt, uint64_t us);   /* only affects the virtual clock */
extern const sa2v_clock sa2v_clock_posix;                    /* runtime/platform/sa2v_clock_posix.c */
extern const sa2v_clock sa2v_clock_vita;                     /* runtime/platform/sa2v_clock_vita.c  */

/* Win32 error codes used */
enum { SA2V_ERR_OK = 0, SA2V_ERR_FILE_NOT_FOUND = 2, SA2V_ERR_ACCESS_DENIED = 5, SA2V_ERR_INVALID_HANDLE = 6,
       SA2V_ERR_NOT_ENOUGH_MEMORY = 8, SA2V_ERR_INVALID_PARAMETER = 87,
       SA2V_ERR_INSUFFICIENT_BUFFER = 122, SA2V_ERR_PATH_NOT_FOUND = 3, SA2V_ERR_NO_MORE_FILES = 18,
       SA2V_ERR_FILE_EXISTS = 80, SA2V_ERR_INVALID_NAME = 123, SA2V_ERR_ALREADY_EXISTS = 183, SA2V_ERR_NOT_OWNER = 288,
       SA2V_ERR_TOO_MANY_POSTS = 298, SA2V_ERR_MOD_NOT_FOUND = 126, SA2V_ERR_PROC_NOT_FOUND = 127,
       SA2V_ERR_INVALID_FLAGS = 1004, SA2V_ERR_CALL_NOT_IMPLEMENTED = 120 };

#ifdef __cplusplus
}
#endif
#endif
