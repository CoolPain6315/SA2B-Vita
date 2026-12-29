/* Window / COM thunk / Steam / input tests (included into test_runtime.c; shares its helpers). */
#include "sa2v_com.h"
#include "sa2v_window.h"
#include "sa2v_input.h"

#define COMBASE 0x1100000u
#define U32 "user32.dll"
#define WNDPROC 0x401810u
#define TIMERPROC 0x402000u

static sa2v_com g_com; static sa2v_win g_win; static sa2v_input g_in; static sa2v_steam g_steam;

/* ----------------------------------------------------------------- a host stub for hooks.guest_call */
typedef struct { uint32_t fn, a[4]; } gcall_rec;
static gcall_rec g_gc[64]; static unsigned g_ngc;
static int g_ignore_close;      /* the fake window procedure ignores WM_CLOSE (forces the grace path) */
static int g_gc_in_wndproc;
static uint32_t ui_guest_call(sa2v_rt *rt, uint32_t fn, unsigned n, const uint32_t *args) {
    (void)rt;
    if (g_ngc < 64) { g_gc[g_ngc].fn = fn; memcpy(g_gc[g_ngc].a, args, (n > 4 ? 4 : n) * 4); }
    g_ngc++;
    if (fn == WNDPROC) {                      /* the "guest window procedure" of the image: close -> DestroyWindow, destroy -> PostQuitMessage */
        uint32_t msg = args[1];
        if (msg == SA2V_WM_CLOSE) { if (g_ignore_close) return 0; return CALL(U32, "DefWindowProcW", args[0], msg, args[2], args[3]); }
        if (msg == SA2V_WM_DESTROY) { CALL(U32, "PostQuitMessage", 0); return 0; }
        if (msg == 0x4321) return 0x1234 + args[2];
        return CALL(U32, "DefWindowProcW", args[0], msg, args[2], args[3]);
    }
    return 0x77;                              /* other procedures (subclass, timer proc): recorded only */
}

static int g_blocks;
static int ui_block(sa2v_rt *r, int k, uint32_t key, uint32_t ms) { (void)r; (void)key; (void)ms; if (k == SA2V_WAIT_SLEEP) g_blocks++; return SA2V_WAKE_SIGNAL; }
static int g_cb;
static void ui_on_quit(sa2v_input *i, void *c) { (void)i; (void)c; g_cb++; }
static int g_destroyed;
static uint32_t dm_add(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; return a[0] + a[1]; }
static void dm_destroy(sa2v_com *c, sa2v_com_obj *o) { (void)c; (void)o; g_destroyed++; }
static uint32_t cc_mk(sa2v_rt *rt, const uint8_t *iid, uint32_t ppv, void *ctx) { (void)ctx; (void)iid; sa2v_wr32(rt, ppv, 0xC0DE); return 0; }
static void ui_setup(void) {
    setup();
    sa2v_win_attach(&g_win, &g_rt);
    sa2v_com_attach(&g_com, &g_rt, COMBASE);
    memset(g_gc, 0, sizeof g_gc); g_ngc = 0; g_ignore_close = 0;
    g_rt.hooks.guest_call = ui_guest_call;
    g_rt.on_trap = count_trap; g_trap_hits = 0;
}
static void clear_trap(void) { g_rt.trapped = 0; g_trap_hits = 0; }

/* WNDCLASSW at `at`, class name wide string at `name_at` */
static void put_wndclass(uint32_t at, uint32_t name_at, const char *name, uint32_t proc, uint32_t wnd_extra) {
    put_wstr(name_at, name);
    sa2v_fill(&g_rt, at, 0, 40);
    sa2v_wr32(&g_rt, at + 0, 3); sa2v_wr32(&g_rt, at + 4, proc); sa2v_wr32(&g_rt, at + 12, wnd_extra);
    sa2v_wr32(&g_rt, at + 16, 0x400000); sa2v_wr32(&g_rt, at + 36, name_at);
}
static uint32_t make_window(const char *cls, uint32_t style, int x, int y, int w, int h) {
    put_wstr(SCRATCH + 0x300, cls); put_wstr(SCRATCH + 0x340, "Sonic Adventure 2");
    return CALL(U32, "CreateWindowExW", 0, SCRATCH + 0x300, SCRATCH + 0x340, style, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, 0, 0, 0x400000, 0);
}
#define MSGP (SCRATCH + 0x400)
static uint32_t peek(uint32_t remove) { return CALL(U32, "PeekMessageW", MSGP, 0, 0, 0, remove); }

static void test_window_startup(void) {
    printf("window: startup sequence, pump, dispatch through guest_call\n");
    ui_setup();
    /* WinMain-like startup, as OpenSA2 documents the image's FUN_004019D0 + main loop */
    put_wndclass(SCRATCH, SCRATCH + 0x100, "SonicAdventure2Class", WNDPROC, 0);
    uint32_t icon = CALL(U32, "LoadIconW", 0x400000, 101), cur = CALL(U32, "LoadCursorW", 0, 32512);
    CHECK(icon >= SA2V_WND_HICON_BASE && icon < SA2V_WND_HCURSOR_BASE); CHECK(cur >= SA2V_WND_HCURSOR_BASE);
    CHECK_EQ(CALL(U32, "LoadIconW", 0x400000, 101), icon);                      /* same resource, same handle */
    CHECK(CALL(U32, "LoadCursorW", 0, 32513) != cur);
    sa2v_wr32(&g_rt, SCRATCH + 24, cur); sa2v_wr32(&g_rt, SCRATCH + 20, icon);
    uint32_t atom = CALL(U32, "RegisterClassW", SCRATCH);
    CHECK_EQ(atom, SA2V_WND_ATOM_FIRST);
    CHECK_EQ(CALL(U32, "RegisterClassW", SCRATCH), 0); CHECK_EQ(K32("GetLastError"), 1410);   /* duplicate */
    CHECK_EQ(CALL(U32, "GetSystemMetrics", 0), 960); CHECK_EQ(CALL(U32, "GetSystemMetrics", 1), 544);
    CHECK_EQ(CALL(U32, "GetSystemMetrics", 4), 19); CHECK_EQ(CALL(U32, "GetSystemMetrics", 32), 4); CHECK_EQ(CALL(U32, "GetSystemMetrics", 33), 4);
    uint32_t h = make_window("SonicAdventure2Class", 0x00CF0000, 10, 20, 640, 480);     /* WS_OVERLAPPEDWINDOW-ish */
    CHECK(h >= SA2V_WND_HWND_BASE && h < SA2V_WND_HICON_BASE);
    CHECK(h < SA2V_WINDOW_LO || h >= SA2V_WINDOW_HI);                              /* never a guest address */
    CHECK_EQ(make_window("NoSuchClass", 0, 0, 0, 1, 1), 0); CHECK_EQ(K32("GetLastError"), 1407);
    CHECK_EQ(CALL(U32, "IsWindow", h), 1); CHECK_EQ(CALL(U32, "IsWindow", 0x1234), 0);
    CHECK_EQ(CALL(U32, "ShowWindow", h, 5), 0); CHECK_EQ(CALL(U32, "ShowWindow", h, 5), 1);   /* previously visible? */
    CHECK_EQ(CALL(U32, "SetForegroundWindow", h), 1);
    CHECK_EQ(CALL(U32, "SetFocus", h), 0); CHECK_EQ(CALL(U32, "SetFocus", h), h);
    CHECK_EQ(CALL(U32, "ShowCursor", 0), 0xFFFFFFFFu); CHECK_EQ(CALL(U32, "ShowCursor", 1), 0);
    CHECK_EQ(CALL(U32, "SystemParametersInfoW", 0x10, 0, SCRATCH + 0x500, 0), 1); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x500), 0);
    CHECK_EQ(CALL(U32, "GetCursorPos", SCRATCH + 0x510), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x510), 10 + 320); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x514), 20 + 240);
    CHECK_EQ(g_ngc, 0);                                                            /* nothing is sent at creation (OpenSA2) */
    CHECK_EQ(g_win.qdepth, 0);

    /* the pump: empty -> a game tick; a posted message comes through Peek(NOREMOVE) -> GetMessage -> Translate -> Dispatch */
    CHECK_EQ(peek(0), 0); CHECK_EQ(g_win.st.polls, 1);
    CHECK_EQ(CALL(U32, "PostMessageW", h, 0x4321, 5, 6), 1);
    CHECK_EQ(peek(0), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP), h); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), 0x4321);
    CHECK_EQ(g_win.qdepth, 1);                                                     /* NOREMOVE leaves it */
    CHECK_EQ(CALL(U32, "GetMessageW", MSGP, 0, 0, 0), 1); CHECK_EQ(g_win.qdepth, 0);
    CHECK_EQ(CALL(U32, "TranslateMessage", MSGP), 0);
    CHECK_EQ(CALL(U32, "DispatchMessageW", MSGP), 0x1234 + 5);                     /* the guest procedure's return value comes back */
    CHECK_EQ(g_ngc, 1); CHECK_EQ(g_gc[0].fn, WNDPROC); CHECK_EQ(g_gc[0].a[0], h); CHECK_EQ(g_gc[0].a[1], 0x4321); CHECK_EQ(g_gc[0].a[2], 5); CHECK_EQ(g_gc[0].a[3], 6);
    /* a message for no window is dropped */
    sa2v_wr32(&g_rt, MSGP, 0xdead); CHECK_EQ(CALL(U32, "DispatchMessageW", MSGP), 0); CHECK_EQ(g_ngc, 1);
    /* PM_REMOVE */
    CALL(U32, "PostMessageW", h, 0x4322, 0, 0); CHECK_EQ(peek(1), 1); CHECK_EQ(g_win.qdepth, 0);
    /* filters: hwnd and message range */
    CALL(U32, "PostMessageW", h, 0x10, 0, 0); CALL(U32, "PostMessageW", h, 0x20, 0, 0);
    CHECK_EQ(CALL(U32, "PeekMessageW", MSGP, h, 0x20, 0x30, 1), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), 0x20); CHECK_EQ(g_win.qdepth, 1);
    CHECK_EQ(CALL(U32, "PeekMessageW", MSGP, 0x7e000f00, 0, 0, 1), 0);
    CHECK_EQ(peek(1), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), 0x10);
    /* WM_QUIT from the guest: GetMessageW returns 0 */
    CHECK_EQ(CALL(U32, "PostQuitMessage", 7), 0); CALL(U32, "PostQuitMessage", 9);   /* second is ignored */
    CHECK_EQ(g_win.qdepth, 1); CHECK_EQ(g_win.st.quit_code, 7); CHECK_EQ(g_win.st.quit_by_guest, 1);
    CHECK_EQ(CALL(U32, "GetMessageW", MSGP, 0, 0, 0), 0); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), SA2V_WM_QUIT); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 8), 7);
    CHECK_EQ(g_trap_hits, 0);
}

static void test_window_close_and_timers(void) {
    printf("window: PS button / close request, timers, subclassing, rects\n");
    ui_setup();
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 8);
    CALL(U32, "RegisterClassW", SCRATCH);
    uint32_t h = make_window("C", 0x90000000 /* WS_POPUP|WS_VISIBLE */, 0, 0, 960, 544);
    /* quit request: WM_CLOSE -> (guest) DefWindowProc -> DestroyWindow -> WM_DESTROY -> PostQuitMessage -> WM_QUIT */
    sa2v_win_request_close(&g_win);
    CHECK_EQ(g_win.qdepth, 1);
    sa2v_win_request_close(&g_win); CHECK_EQ(g_win.qdepth, 1);                      /* idempotent while pending */
    CHECK_EQ(CALL(U32, "GetMessageW", MSGP, 0, 0, 0), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), SA2V_WM_CLOSE);
    CALL(U32, "DispatchMessageW", MSGP);
    CHECK_EQ(g_ngc, 3);                                                             /* WM_CLOSE, then WM_DESTROY, WM_NCDESTROY from DestroyWindow */
    CHECK_EQ(g_gc[1].a[1], SA2V_WM_DESTROY); CHECK_EQ(g_gc[2].a[1], SA2V_WM_NCDESTROY);
    CHECK_EQ(CALL(U32, "IsWindow", h), 0); CHECK_EQ(CALL(U32, "DestroyWindow", h), 0);
    CHECK_EQ(CALL(U32, "GetMessageW", MSGP, 0, 0, 0), 0);                           /* WM_QUIT from the guest's WM_DESTROY handler */
    CHECK_EQ(g_win.st.quit_by_guest, 1); CHECK_EQ(g_win.st.quit_by_host, 0);

    /* a guest that ignores WM_CLOSE: the host forces WM_QUIT after the grace polls */
    ui_setup(); g_ignore_close = 1; g_win.close_grace_polls = 5;
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 0); CALL(U32, "RegisterClassW", SCRATCH); make_window("C", 0x90000000, 0, 0, 960, 544);
    sa2v_win_request_close(&g_win);
    CHECK_EQ(peek(1), 1); CALL(U32, "DispatchMessageW", MSGP);                      /* WM_CLOSE ignored */
    unsigned n = 0; while (!g_win.st.quit_posted && n < 50) { peek(0); n++; }
    CHECK(n <= 6); CHECK_EQ(g_win.st.close_forced, 1); CHECK_EQ(g_win.st.quit_by_host, 1);
    CHECK_EQ(CALL(U32, "GetMessageW", MSGP, 0, 0, 0), 0);
    /* no window at all: a close request is WM_QUIT right away */
    ui_setup(); sa2v_win_request_close(&g_win); CHECK_EQ(g_win.st.quit_posted, 1);

    /* poll budget and injected messages (headless runs) */
    ui_setup(); g_win.poll_limit = 3; sa2v_win_inject(&g_win, 1, 0x4000, 11, 12);
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 0); CALL(U32, "RegisterClassW", SCRATCH); uint32_t h2 = make_window("C", 0x90000000, 0, 0, 960, 544);
    CHECK_EQ(peek(1), 0); CHECK_EQ(peek(1), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP), h2); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), 0x4000);
    CHECK_EQ(peek(1), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), SA2V_WM_QUIT); CHECK_EQ(g_win.st.injected, 1);
    /* the scheduler hand-off hook runs once per PeekMessage */
    g_blocks = 0; g_rt.hooks.block = ui_block;
    peek(0); peek(0); CHECK(g_blocks >= 2 && g_blocks <= 3); g_rt.hooks.block = NULL;   /* one hand-off per PeekMessage; the import dispatcher's 4096-call time slice (sa2v_import.c g_import_slice, a global that runs across the whole suite) can add one when the counter wraps inside these two calls */

    /* timers: WM_TIMER only into an empty queue, one outstanding per timer, SetTimer(NULL,...) mints an id, TIMERPROC form */
    ui_setup();
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 0); CALL(U32, "RegisterClassW", SCRATCH); uint32_t h3 = make_window("C", 0x90000000, 0, 0, 960, 544);
    g_rt.clock_tick_us = 0;
    CHECK_EQ(CALL(U32, "SetTimer", h3, 7, 100, 0), 7);
    uint32_t tid = CALL(U32, "SetTimer", 0, 0, 50, TIMERPROC); CHECK(tid != 0);
    CHECK_EQ(CALL(U32, "SetTimer", h3, 7, 100, 0), 7); CHECK_EQ(g_win.timers[0].used + g_win.timers[1].used, 2);   /* replaced, not duplicated */
    CHECK_EQ(peek(0), 0);                                                           /* nothing due */
    sa2v_clock_advance_us(&g_rt, 60000);
    CHECK_EQ(peek(1), 1); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 4), SA2V_WM_TIMER); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 8), tid); CHECK_EQ(sa2v_rd32(&g_rt, MSGP + 12), TIMERPROC);
    uint32_t before = g_ngc; CALL(U32, "DispatchMessageW", MSGP);
    CHECK_EQ(g_ngc, before + 1); CHECK_EQ(g_gc[before].fn, TIMERPROC); CHECK_EQ(g_gc[before].a[1], SA2V_WM_TIMER); CHECK_EQ(g_gc[before].a[2], tid);
    sa2v_clock_advance_us(&g_rt, 1000000);                                          /* a second: many missed ticks, one message each */
    CHECK_EQ(peek(1), 1); CHECK_EQ(peek(1), 1); CHECK_EQ(peek(1), 0);
    CHECK(g_win.st.timer_coalesced > 10);
    CHECK_EQ(CALL(U32, "KillTimer", h3, 7), 1); CHECK_EQ(CALL(U32, "KillTimer", h3, 7), 0); CHECK_EQ(CALL(U32, "KillTimer", 0, tid), 1);
    sa2v_clock_advance_us(&g_rt, 1000000); CHECK_EQ(peek(1), 0);
    /* WaitMessage with a live timer advances the (virtual) clock to it; with nothing it traps by name */
    CALL(U32, "SetTimer", h3, 1, 200, 0);
    CHECK_EQ(CALL(U32, "WaitMessage"), 1); CHECK_EQ(peek(1), 1);
    CALL(U32, "KillTimer", h3, 1);
    g_rt.on_trap = count_trap; CALL(U32, "WaitMessage"); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "WaitMessage")); clear_trap();
    CALL(U32, "GetMessageW", MSGP, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "GetMessageW")); clear_trap();

    /* window long, subclassing through GWL_WNDPROC, extra bytes, rects, SetWindowPos */
    ui_setup();
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 8); CALL(U32, "RegisterClassW", SCRATCH);
    uint32_t h4 = make_window("C", 0x00C00000 | 0x00040000 | 0x10000000, 100, 50, 800, 600);   /* caption + thickframe */
    CHECK_EQ(CALL(U32, "GetWindowLongW", h4, (uint32_t)-4), WNDPROC);
    CHECK_EQ(CALL(U32, "GetWindowLongW", h4, (uint32_t)-16), 0x00C40000 | 0x10000000);
    CHECK_EQ(CALL(U32, "SetWindowLongW", h4, 4, 99), 0); CHECK_EQ(CALL(U32, "GetWindowLongW", h4, 4), 99);
    CALL(U32, "GetWindowLongW", h4, 8); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "not modelled")); clear_trap();
    CHECK_EQ(CALL(U32, "SetWindowLongW", h4, (uint32_t)-4, 0x403000), WNDPROC);
    CALL(U32, "PostMessageW", h4, 0x4321, 1, 2); peek(1); CALL(U32, "DispatchMessageW", MSGP);
    CHECK_EQ(g_gc[g_ngc - 1].fn, 0x403000u);                                        /* the subclass takes effect on the next message */
    CHECK_EQ(CALL(U32, "GetWindowRect", h4, SCRATCH + 0x600), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x600), 100); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x608), 900); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x60c), 650);
    CHECK_EQ(CALL(U32, "GetClientRect", h4, SCRATCH + 0x610), 1);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x618), 800 - 2 * 4); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x61c), 600 - 2 * 4 - 19);
    int32_t r[4] = {0, 0, 792, 573}; sa2v_win_adjust_rect(r, 0x00C40000, 0);        /* inverse of the client computation */
    CHECK_EQ(r[2] - r[0], 800); CHECK_EQ(r[3] - r[1], 600);
    CHECK_EQ(CALL(U32, "SetWindowPos", h4, 0, 5, 6, 320, 200, 0x40), 1);
    CHECK_EQ(sa2v_win_find(&g_win, h4)->x, 5); CHECK_EQ(sa2v_win_find(&g_win, h4)->w, 320); CHECK_EQ(sa2v_win_find(&g_win, h4)->visible, 1);
    CHECK_EQ(CALL(U32, "SetWindowPos", h4, 0, 9, 9, 1, 1, 3), 1);                    /* NOMOVE|NOSIZE: z-order only */
    CHECK_EQ(sa2v_win_find(&g_win, h4)->x, 5); CHECK_EQ(sa2v_win_find(&g_win, h4)->w, 320);
    CHECK_EQ(CALL(U32, "MoveWindow", h4, 1, 2, 3, 4, 1), 1); CHECK_EQ(sa2v_win_find(&g_win, h4)->h, 4);
    CHECK_EQ(CALL(U32, "SetWindowPos", 0x99, 0, 0, 0, 0, 0, 0), 0); CHECK_EQ(K32("GetLastError"), 1400);
    CALL(U32, "GetSystemMetrics", 9999); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "GetSystemMetrics(9999)")); clear_trap();
    /* SendMessageW goes straight to the procedure; DispatchMessage without the hook traps by name */
    CHECK_EQ(CALL(U32, "SendMessageW", h4, 0x4321, 3, 0), 0x77);                    /* subclassed procedure answers 0x77 */
    g_rt.hooks.guest_call = NULL;
    CALL(U32, "PostMessageW", h4, 0x4321, 1, 2); peek(1); CALL(U32, "DispatchMessageW", MSGP);
    CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "DispatchMessageW")); clear_trap();
}

static void test_window_misc(void) {
    printf("window: MessageBox, keys, text, SPI, wvsprintfA, unattached\n");
    ui_setup();
    put_str(SCRATCH + 0x100, "Window Creation Error."); put_str(SCRATCH + 0x140, "ERROR");
    CHECK_EQ(CALL(U32, "MessageBoxA", 0, SCRATCH + 0x100, SCRATCH + 0x140, 0x10), 1);          /* MB_OK|ICONERROR -> IDOK */
    CHECK_EQ(CALL(U32, "MessageBoxA", 0, SCRATCH + 0x100, SCRATCH + 0x140, 0x04), 6);          /* YESNO -> IDYES */
    CHECK_EQ(CALL(U32, "MessageBoxA", 0, SCRATCH + 0x100, SCRATCH + 0x140, 0x05), 2);          /* RETRYCANCEL -> IDCANCEL */
    g_win.msgbox_answer = 7; CHECK_EQ(CALL(U32, "MessageBoxA", 0, SCRATCH + 0x100, SCRATCH + 0x140, 0), 7);
    CHECK_EQ(g_win.nboxes, 4); CHECK(!strcmp(g_win.boxes[0].text, "Window Creation Error.")); CHECK(!strcmp(g_win.boxes[0].caption, "ERROR"));
    CHECK_EQ(CALL(U32, "GetAsyncKeyState", 0x41), 0); g_win.keys[0x41] = 1;
    CHECK_EQ(CALL(U32, "GetAsyncKeyState", 0x41), 0x8000); CHECK_EQ(CALL(U32, "GetKeyState", 0x41), 0x8000);
    /* NONCLIENTMETRICS */
    CHECK_EQ(CALL(U32, "SystemParametersInfoW", 0x29, 500, SCRATCH + 0x700, 0), 1); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x700), 500);
    CALL(U32, "SystemParametersInfoW", 0x29, 123, SCRATCH + 0x700, 0); CHECK_EQ(g_trap_hits, 1); clear_trap();
    /* wvsprintfA over a guest va_list */
    put_str(SCRATCH + 0x800, "%s=%d [%5d] [%-4d] [%04x] %c %u 100%%"); put_str(SCRATCH + 0x900, "pad");
    uint32_t args[] = {SCRATCH + 0x900, (uint32_t)-42, 7, 8, 0xAB, 'Z', 4000000000u};
    for (unsigned i = 0; i < 7; i++) sa2v_wr32(&g_rt, SCRATCH + 0xA00 + 4 * i, args[i]);
    uint32_t n = CALL(U32, "wvsprintfA", SCRATCH + 0xB00, SCRATCH + 0x800, SCRATCH + 0xA00);
    CHECK(!strcmp((char *)g_mem + SCRATCH + 0xB00, "pad=-42 [    7] [8   ] [00ab] Z 4000000000 100%")); CHECK_EQ(n, strlen("pad=-42 [    7] [8   ] [00ab] Z 4000000000 100%"));
    put_wstr(SCRATCH + 0xC00, "wide"); put_str(SCRATCH + 0x800, "%ls|%S|%hs|%.2s|%x|%X|%#x|%p|%s");
    sa2v_wr32(&g_rt, SCRATCH + 0xA00, SCRATCH + 0xC00); sa2v_wr32(&g_rt, SCRATCH + 0xA04, SCRATCH + 0xC00); sa2v_wr32(&g_rt, SCRATCH + 0xA08, SCRATCH + 0x900);
    sa2v_wr32(&g_rt, SCRATCH + 0xA0C, SCRATCH + 0x900); sa2v_wr32(&g_rt, SCRATCH + 0xA10, 255); sa2v_wr32(&g_rt, SCRATCH + 0xA14, 255);
    sa2v_wr32(&g_rt, SCRATCH + 0xA18, 255); sa2v_wr32(&g_rt, SCRATCH + 0xA1C, 0x1234); sa2v_wr32(&g_rt, SCRATCH + 0xA20, 0);
    CALL(U32, "wvsprintfA", SCRATCH + 0xB00, SCRATCH + 0x800, SCRATCH + 0xA00);
    CHECK(!strcmp((char *)g_mem + SCRATCH + 0xB00, "wide|wide|pad|pa|ff|FF|0xff|00001234|(null)"));
    /* window model not attached: the window imports trap by name, wvsprintfA / SetRect still work */
    setup(); g_rt.on_trap = count_trap; g_trap_hits = 0;
    CALL(U32, "PeekMessageW", MSGP, 0, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "no window model attached"));
    CHECK_EQ(g_rt.trapped, 1);
}

/* ================================================================== COM thunks and Steam */
/* call method `slot` of the object at `obj` the way the guest does: vtable pointer from the object, thunk address from the vtable */
static uint32_t g_com_ret, g_com_esp_delta, g_com_edx;
static uint32_t com_callv(uint32_t obj, unsigned slot, int stdcall_conv, unsigned n, const uint32_t *args) {
    uint32_t vt = sa2v_rd32(&g_rt, obj), target = sa2v_rd32(&g_rt, vt + 4 * slot);
    uint32_t esp0 = sa2v_state_get(g_state, SA2V_OFF_ESP), esp = esp0 - 4u * n - 4u - (stdcall_conv ? 4u : 0u);
    uint32_t p = esp;
    sa2v_wr32(&g_rt, p, 0xBEEF0002u); p += 4;
    if (stdcall_conv) { sa2v_wr32(&g_rt, p, obj); p += 4; }
    for (unsigned i = 0; i < n; i++) sa2v_wr32(&g_rt, p + 4 * i, args[i]);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
    sa2v_state_set(g_state, SA2V_OFF_ECX, stdcall_conv ? 0x5555u : obj);
    sa2v_state_set(g_state, SA2V_OFF_EAX, 0x11223344u); sa2v_state_set(g_state, SA2V_OFF_EDX, 0xFFFFu);
    g_com_ret = sa2v_thunk_dispatch(g_state, g_mem, target);
    g_com_esp_delta = sa2v_state_get(g_state, SA2V_OFF_ESP) - esp;
    g_com_edx = sa2v_state_get(g_state, SA2V_OFF_EDX);
    uint32_t eax = sa2v_state_get(g_state, SA2V_OFF_EAX);
    sa2v_state_set(g_state, SA2V_OFF_ESP, esp0);
    return eax;
}
#define TCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; com_callv(obj, slot, 0, (unsigned)(sizeof _a / 4 - 1), _a + 1); })
#define SCALL(obj, slot, ...) ({ uint32_t _a[] = {0, ##__VA_ARGS__}; com_callv(obj, slot, 1, (unsigned)(sizeof _a / 4 - 1), _a + 1); })

static void test_com_and_steam(void) {
    printf("COM thunks: addresses, vtables, dispatch, Steam interfaces\n");
    ui_setup();
    CHECK_EQ(SA2V_COM_END, 0x220000u); CHECK(SA2V_COM_BASE >= SA2V_THUNK_BASE + SA2V_SLOT_MAX * SA2V_THUNK_STRIDE);
    CHECK_EQ(sa2v_com_thunk_addr(2, 5), SA2V_COM_BASE + 16 * (2 * 128 + 5));
    unsigned t, s; CHECK(sa2v_com_decode(sa2v_com_thunk_addr(3, 9), &t, &s) && t == 3 && s == 9);
    CHECK(!sa2v_com_decode(SA2V_COM_BASE + 8, NULL, NULL)); CHECK(!sa2v_com_decode(SA2V_COM_END, NULL, NULL)); CHECK(!sa2v_com_decode(0x201000, NULL, NULL));
    /* the getters trap by name until Steam is attached */
    CALL("steam_api.dll", "SteamUser"); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "SteamUser")); clear_trap();
    CHECK_EQ(sa2v_steam_attach(&g_steam, &g_com), 0);
    uint32_t user = CALL("steam_api.dll", "SteamUser"), apps = CALL("steam_api.dll", "SteamApps"), utils = CALL("steam_api.dll", "SteamUtils");
    uint32_t fr = CALL("steam_api.dll", "SteamFriends"), stats = CALL("steam_api.dll", "SteamUserStats");
    CHECK(user >= COMBASE && apps != user && utils != apps && fr != utils && stats != fr);
    CHECK_EQ(CALL("steam_api.dll", "SteamUser"), user);                             /* singletons */
    CHECK_EQ(sa2v_rd32(&g_rt, user), g_com.vt_base + (unsigned)g_steam.t_user * 512u);
    /* vtable entries are thunk addresses */
    CHECK_EQ(sa2v_rd32(&g_rt, sa2v_rd32(&g_rt, user) + 4 * 2), sa2v_com_thunk_addr((unsigned)g_steam.t_user, 2));
    /* ISteamApps */
    CHECK_EQ(TCALL(apps, 0), 1); CHECK_EQ(g_com_esp_delta, 4); CHECK_EQ(g_com_ret, 0xBEEF0002u);      /* thiscall, 0 args */
    CHECK_EQ(TCALL(apps, 6, 213610), 1); CHECK_EQ(g_com_esp_delta, 8); CHECK_EQ(g_steam.last_asked_app, 213610u);
    CHECK_EQ(TCALL(apps, 7, 213650), 1); CHECK_EQ(g_steam.last_asked_dlc, 213650u); CHECK_EQ(g_steam.dlc_asks, 1);   /* owned DLC */
    /* ISteamUser */
    CHECK_EQ(TCALL(user, 1), 0);   /* BLoggedOn: false, so leaderboards show the offline popup instead of waiting forever */
    uint32_t idbuf = SCRATCH + 0x100;
    CHECK_EQ(TCALL(user, 2, idbuf), idbuf); CHECK_EQ(g_com_esp_delta, 8);           /* hidden return buffer: pointer back in EAX */
    CHECK_EQ(sa2v_rd32(&g_rt, idbuf), 0x00000001u); CHECK_EQ(sa2v_rd32(&g_rt, idbuf + 4), 0x01100001u);
    TCALL(user, 2, 0); CHECK_EQ(g_trap_hits, 1); clear_trap();          /* null buffer: trap by name */
    /* ISteamUtils: GetAppID returns the id the guest named, SetOverlayNotificationPosition no-op */
    CHECK_EQ(TCALL(utils, 9), 213610u); CHECK_EQ(TCALL(utils, 10, 2), 0); CHECK_EQ(g_com_esp_delta, 8);
    /* ISteamUserStats: declined / recorded / invalid call handle (EDX:EAX = 0) */
    CHECK_EQ(TCALL(stats, 0), 1);
    sa2v_wr32(&g_rt, SCRATCH + 0x200, 0xABCDu);
    CHECK_EQ(TCALL(stats, 1, SCRATCH + 0x300, SCRATCH + 0x200), 0); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x200), 0xABCDu);   /* out-param untouched */
    CHECK_EQ(g_com_esp_delta, 4 + 8);
    CHECK_EQ(TCALL(stats, 7, SCRATCH + 0x300), 1); CHECK_EQ(g_steam.stat_recorded, 1);
    CHECK_EQ(TCALL(stats, 10), 1);
    CHECK_EQ(TCALL(stats, 20, SCRATCH + 0x300, 0, 0), 0); CHECK_EQ(g_com_edx, 0); CHECK_EQ(g_com_esp_delta, 4 + 12);   /* RET64 clears EDX */
    CHECK_EQ(TCALL(stats, 18, 1, 2, 3, 4, 5), 0); CHECK_EQ(g_com_esp_delta, 4 + 20);
    /* unimplemented methods trap by name, state untouched */
    g_rt.trapped = 0; g_trap_hits = 0;
    TCALL(stats, 22, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "ISteamUserStats slot 22 GetLeaderboardName")); clear_trap();
    TCALL(fr, 3); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "ISteamFriends slot 3 (not even named)")); CHECK_EQ(g_com_ret, 0); clear_trap();
    TCALL(apps, 40); CHECK_EQ(g_trap_hits, 1); clear_trap();
    /* a method called on an object of another type / a bogus `this` */
    { uint32_t vt = sa2v_rd32(&g_rt, user), target = sa2v_rd32(&g_rt, vt + 4); uint32_t esp = STACK_TOP - 8;
      sa2v_wr32(&g_rt, esp, 0x1234); sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_ECX, apps);
      sa2v_thunk_dispatch(g_state, g_mem, target); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "bad object")); clear_trap();
      sa2v_state_set(g_state, SA2V_OFF_ECX, 0x1234); sa2v_thunk_dispatch(g_state, g_mem, target); CHECK_EQ(g_trap_hits, 1); clear_trap();
      sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP); }
    /* the single entry point also dispatches import thunks, and refuses foreign addresses */
    { int slot = sa2v_find_import("kernel32.dll", "GetLastError"); uint32_t esp = STACK_TOP - 4;
      sa2v_wr32(&g_rt, esp, 0x9999); sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_set_error(&g_rt, 55);
      CHECK_EQ(sa2v_thunk_dispatch(g_state, g_mem, sa2v_thunk_addr((uint32_t)slot)), 0x9999u); CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_EAX), 55);
      sa2v_state_set(g_state, SA2V_OFF_ESP, esp);
      CHECK_EQ(sa2v_thunk_dispatch(g_state, g_mem, 0x300000u), 0); CHECK_EQ(g_trap_hits, 1); clear_trap();
      sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP); }
    /* trace line */
    g_tracebuf[0] = 0; g_rt.trace = 1; g_rt.trace_fn = trace_cap; TCALL(apps, 6, 77); g_rt.trace = 0;
    CHECK(strstr(g_tracebuf, "COM ISteamApps::BIsSubscribedApp(")); CHECK(strstr(g_tracebuf, ",0x4d)"));

    /* a stdcall type with IUnknown: refcounts, QueryInterface, destroy, pool reuse (DirectInput's shape) */
    static const uint8_t IID_X[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    g_destroyed = 0;
    static const sa2v_com_method rows[] = { {3, 2, 0, "Add", dm_add}, {0, 0, 0, NULL, NULL} };
    sa2v_com_type ty = {"IFoo", rows, SA2V_COM_STDCALL, 1, IID_X, dm_destroy};
    int tid = sa2v_com_register(&g_com, &ty); CHECK(tid >= 5);
    sa2v_com_obj *o = sa2v_com_new(&g_com, tid, NULL); CHECK(o != NULL);
    CHECK_EQ(SCALL(o->addr, 3, 20, 22), 42); CHECK_EQ(g_com_esp_delta, 4 + 12);       /* stdcall pops `this` too */
    CHECK_EQ(SCALL(o->addr, 1), 2); CHECK_EQ(o->refs, 2);                              /* AddRef */
    put_wstr(SCRATCH + 0x400, ""); memcpy(g_mem + SCRATCH + 0x400, IID_X, 16);
    CHECK_EQ(SCALL(o->addr, 0, SCRATCH + 0x400, SCRATCH + 0x440), 0); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x440), o->addr); CHECK_EQ(o->refs, 3);
    memset(g_mem + SCRATCH + 0x400, 0x77, 16);
    CHECK_EQ(SCALL(o->addr, 0, SCRATCH + 0x400, SCRATCH + 0x440), 0x80004002u); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x440), 0);
    CHECK_EQ(SCALL(o->addr, 2), 2); CHECK_EQ(SCALL(o->addr, 2), 1); CHECK_EQ(g_destroyed, 0);
    uint32_t addr = o->addr; CHECK_EQ(SCALL(o->addr, 2), 0); CHECK_EQ(g_destroyed, 1); CHECK(sa2v_com_lookup(&g_com, addr) == NULL);
    CHECK_EQ(sa2v_rd32(&g_rt, addr), 0);                                              /* freed object is wiped: a use-after-free traps */
    SCALL(addr, 3, 1, 2); CHECK(g_trap_hits >= 1); clear_trap();
    CHECK(sa2v_com_new(&g_com, tid, NULL)->addr == addr);                               /* slot reused */
    /* own-core mode: a method marked for the unlocked path runs exactly like the locked one, touching no shared rt field */
    { sa2v_com_obj *u = sa2v_com_lookup(&g_com, addr); CHECK(u != NULL);
      static const char *const names[] = {"Add", "NoSuchMethod", NULL};
      CHECK_EQ(sa2v_com_allow_unlocked(&g_com, tid, names), 1); CHECK(sa2v_com_type_unlocked(&g_com, sa2v_com_thunk_addr((unsigned)tid, 3)));
      CHECK(!sa2v_com_type_unlocked(&g_com, sa2v_com_thunk_addr((unsigned)g_steam.t_user, 1)));
      const uint32_t target = sa2v_com_thunk_addr((unsigned)tid, 3), esp = STACK_TOP - 16;
      sa2v_wr32(&g_rt, esp, 0x4321u); sa2v_wr32(&g_rt, esp + 4, addr); sa2v_wr32(&g_rt, esp + 8, 30); sa2v_wr32(&g_rt, esp + 12, 12);
      sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_EAX, 0);
      g_com.fast[tid][3].fn = NULL;                                                     /* not resolved yet: refused, nothing changed */
      CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target), 0); CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp);
      CHECK_EQ(sa2v_thunk_dispatch(g_state, g_mem, target), 0x4321u); CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_EAX), 42);   /* resolves the slot */
      CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp + 16); CHECK(g_com.fast[tid][3].unlocked);
      sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_EAX, 0);
      g_rt.state = NULL; g_rt.cur_slot = 0x77; g_rt.cur_caller = 0x88; g_com.ret_hi = 0x99; uint32_t calls0 = g_com.calls;
      CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target), 0x4321u);
      CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_EAX), 42); CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp + 16);
      CHECK(g_rt.state == NULL); CHECK_EQ(g_rt.cur_slot, 0x77); CHECK_EQ(g_rt.cur_caller, 0x88); CHECK_EQ(g_com.ret_hi, 0x99);
      CHECK_EQ(g_com.calls, calls0);
      /* refused (0, state untouched, no trap): switched off, tracing, a bad object, an unmarked slot */
      sa2v_state_set(g_state, SA2V_OFF_ESP, esp); sa2v_state_set(g_state, SA2V_OFF_EAX, 5);
      sa2v_com_unlocked_off = 1; CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target), 0);
      CHECK(!sa2v_com_type_unlocked(&g_com, target)); sa2v_com_unlocked_off = 0;
      g_rt.trace = 1; CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target), 0); g_rt.trace = 0;
      sa2v_wr32(&g_rt, esp + 4, addr + 16); CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, target), 0); sa2v_wr32(&g_rt, esp + 4, addr);
      CHECK_EQ(sa2v_com_call_unlocked(&g_rt, g_state, g_mem, sa2v_com_thunk_addr((unsigned)tid, 1)), 0);   /* AddRef: not marked */
      CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_EAX), 5); CHECK_EQ(sa2v_state_get(g_state, SA2V_OFF_ESP), esp); CHECK_EQ(g_trap_hits, 0);
      g_rt.cur_slot = 0; sa2v_state_set(g_state, SA2V_OFF_ESP, STACK_TOP); }
    /* CoCreateInstance: unknown class -> REGDB_E_CLASSNOTREG, recorded; registered class creates */
    uint8_t clsid[16] = {0xAA, 1}, iid2[16] = {0xBB, 2};
    memcpy(g_mem + SCRATCH + 0x500, clsid, 16); memcpy(g_mem + SCRATCH + 0x520, iid2, 16); sa2v_wr32(&g_rt, SCRATCH + 0x540, 0xFFFF);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", SCRATCH + 0x500, 0, 1, SCRATCH + 0x520, SCRATCH + 0x540), 0x80040154u);
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x540), 0); CHECK_EQ(g_com.ncocreate, 1); CHECK(!memcmp(g_com.cocreate[0].clsid, clsid, 16));
    sa2v_com_register_class(&g_com, clsid, cc_mk, NULL);
    CHECK_EQ(CALL("ole32.dll", "CoCreateInstance", SCRATCH + 0x500, 0, 1, SCRATCH + 0x520, SCRATCH + 0x540), 0); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 0x540), 0xC0DE);
}

/* ================================================================== input */
static const sa2v_pad_frame k_frames[] = {
    {1, 2, {XB_A | XB_DPAD_UP, 255, 0, 1000, -2000, 0, 32767, 1, 0}},
    {3, 3, {0, 0, 0, 0, 0, 0, 0, 1, 1 /* generic close-request signal */}},
    {4, 5, {0, 0, 0, 0, 0, 0, 0, 1, 1}},
};
static sa2v_pad_script g_script;
static void in_setup(void) {
    ui_setup();
    CHECK_EQ(sa2v_input_attach(&g_in, &g_rt, &g_com), 0);
    g_script.frames = k_frames; g_script.nframes = 3; g_script.polls = 0;
}
#define XI(ord, ...) CALL("xinput1_3.dll", "Ordinal#" #ord, ##__VA_ARGS__)

static void test_input_xinput(void) {
    printf("input: Vita pad mapping, XInput (GetState/SetState/GetCapabilities)\n");
    sa2v_pad p;
    sa2v_pad_from_vita(VB_CROSS | VB_CIRCLE | VB_SQUARE | VB_TRIANGLE | VB_UP | VB_DOWN | VB_LEFT | VB_RIGHT | VB_START | VB_SELECT | VB_L3 | VB_R3, 128, 128, 128, 128, &p);
    CHECK_EQ(p.buttons, XB_A | XB_B | XB_X | XB_Y | XB_DPAD_UP | XB_DPAD_DOWN | XB_DPAD_LEFT | XB_DPAD_RIGHT | XB_START | XB_BACK | XB_LTHUMB | XB_RTHUMB);
    CHECK_EQ(p.lt, 0); CHECK_EQ(p.rt, 0); CHECK_EQ(p.lx, 0); CHECK_EQ(p.ly, 0); CHECK(p.connected); CHECK(!p.quit);
    sa2v_pad_from_vita(VB_LTRIGGER | VB_R1 | VB_PSBUTTON, 0, 0, 255, 255, &p);
    CHECK_EQ(p.lt, 255); CHECK_EQ(p.rt, 255); CHECK_EQ(p.buttons, 0); CHECK(!p.quit); /* HOME stays with Vita system UI */
    CHECK_EQ(p.lx, -32767); CHECK_EQ(p.ly, 32767); CHECK_EQ(p.rx, 32639); CHECK_EQ(p.ry, -32639);     /* y inverted: up is positive */
    sa2v_pad_from_vita(VB_RTRIGGER, 128, 128, 128, 128, &p); CHECK_EQ(p.rt, 255); CHECK_EQ(p.lt, 0);

    in_setup();
    CHECK_EQ(XI(2, 0, SCRATCH), 1167); CHECK_EQ(XI(3, 0, SCRATCH), 1167); CHECK_EQ(XI(4, 0, 0, SCRATCH), 1167);   /* no source: not connected */
    sa2v_input_set_pad_source(&g_in, sa2v_pad_script_read, &g_script);
    CHECK_EQ(XI(2, 0, SCRATCH), 0);                                                   /* poll 0: at rest */
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 1); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH + 4), 0);   /* packet 1, nothing pressed */
    CHECK_EQ(XI(2, 0, SCRATCH), 0);                                                   /* poll 1: A + up, lt 255, sticks */
    CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 2);
    CHECK_EQ(sa2v_rd16(&g_rt, SCRATCH + 4), XB_A | XB_DPAD_UP); CHECK_EQ(g_mem[SCRATCH + 6], 255); CHECK_EQ(g_mem[SCRATCH + 7], 0);
    CHECK_EQ((int16_t)sa2v_rd16(&g_rt, SCRATCH + 8), 1000); CHECK_EQ((int16_t)sa2v_rd16(&g_rt, SCRATCH + 10), -2000);
    CHECK_EQ((int16_t)sa2v_rd16(&g_rt, SCRATCH + 12), 0); CHECK_EQ((int16_t)sa2v_rd16(&g_rt, SCRATCH + 14), 32767);
    CHECK_EQ(XI(2, 0, SCRATCH), 0); CHECK_EQ(sa2v_rd32(&g_rt, SCRATCH), 2);          /* poll 2: same state, same packet number */
    CHECK_EQ(XI(2, 1, SCRATCH), 1167); CHECK_EQ(XI(2, 3, SCRATCH), 1167); CHECK_EQ(XI(2, 4, SCRATCH), 160);   /* one pad; index >= 4 is bad arguments */
    g_script.polls = 1000;
    CHECK_EQ(XI(3, 0, SCRATCH + 0x40), 0);                                           /* vibration accepted */
    sa2v_wr16(&g_rt, SCRATCH + 0x40, 0x1234); sa2v_wr16(&g_rt, SCRATCH + 0x42, 0x5678);
    CHECK_EQ(XI(3, 0, SCRATCH + 0x40), 0); CHECK_EQ(g_in.rumble_left, 0x1234); CHECK_EQ(g_in.rumble_right, 0x5678);
    CHECK_EQ(XI(4, 0, 0, SCRATCH + 0x80), 0); CHECK_EQ(g_mem[SCRATCH + 0x80], 1); CHECK_EQ(g_mem[SCRATCH + 0x81], 1);
    CHECK_EQ(XI(4, 0, 1, SCRATCH + 0x80), 0); CHECK_EQ(XI(4, 0, 2, SCRATCH + 0x80), 160); CHECK_EQ(XI(4, 2, 0, SCRATCH + 0x80), 1167);
    g_in.max_pads = 2; g_in.pad_fn = NULL; CHECK_EQ(XI(2, 0, SCRATCH), 1167);
    CHECK(g_in.xi_getstate >= 8);
    /* unattached: trap by name */
    setup(); g_rt.on_trap = count_trap; g_trap_hits = 0; XI(2, 0, SCRATCH); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "no input attached"));
}

static void test_input_quit(void) {
    printf("input: platform close request becomes WM_CLOSE on the window model\n");
    in_setup();
    put_wndclass(SCRATCH, SCRATCH + 0x100, "C", WNDPROC, 0); CALL(U32, "RegisterClassW", SCRATCH); uint32_t h = make_window("C", 0x90000000, 0, 0, 960, 544);
    sa2v_input_set_pad_source(&g_in, sa2v_pad_script_read, &g_script);
    XI(2, 0, SCRATCH); XI(2, 0, SCRATCH); XI(2, 0, SCRATCH);                         /* polls 0-2: no PS button */
    CHECK_EQ(g_win.qdepth, 0);
    XI(2, 0, SCRATCH);                                                                /* poll 3: PS button pressed */
    CHECK_EQ(g_win.qdepth, 1); CHECK_EQ(g_win.queue[0].msg, SA2V_WM_CLOSE); CHECK_EQ(g_win.queue[0].hwnd, h); CHECK_EQ(g_in.quit_requests, 1);
    XI(2, 0, SCRATCH); XI(2, 0, SCRATCH);                                             /* polls 4-5: still held: no second request */
    CHECK_EQ(g_in.quit_requests, 1); CHECK_EQ(g_win.qdepth, 1);
    /* custom callback */
    g_cb = 0; g_in.on_quit = ui_on_quit; g_script.polls = 3; g_in.quit_level = 0;
    XI(2, 0, SCRATCH); CHECK_EQ(g_cb, 1); CHECK_EQ(g_win.qdepth, 1);
}

static void put_dataformat(uint32_t at, uint32_t datasize) { sa2v_fill(&g_rt, at, 0, 32); sa2v_wr32(&g_rt, at, 32); sa2v_wr32(&g_rt, at + 4, 16); sa2v_wr32(&g_rt, at + 12, datasize); }

static void test_input_dinput(void) {
    printf("input: DirectInput8Create, keyboard and mouse devices through COM thunks\n");
    in_setup();
    static const uint8_t IID_A[16] = {0x30, 0x80, 0x79, 0xBF, 0x3A, 0x48, 0xA2, 0x4D, 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00};
    static const uint8_t IID_W[16] = {0x31, 0x80, 0x79, 0xBF, 0x3A, 0x48, 0xA2, 0x4D, 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00};
    static const uint8_t KB[16] = {0x61, 0x2B, 0x1D, 0x6F, 0xA0, 0xD5, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0, 0};
    static const uint8_t MS[16] = {0x60, 0x2B, 0x1D, 0x6F, 0xA0, 0xD5, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0, 0};
    uint32_t pguid = SCRATCH + 0x100, ppv = SCRATCH + 0x140, pdev = SCRATCH + 0x150, fmt = SCRATCH + 0x200, st = SCRATCH + 0x300;
    memcpy(g_mem + pguid, IID_W, 16);
    CHECK_EQ(CALL("dinput8.dll", "DirectInput8Create", 0x400000, 0x800, pguid, ppv, 0), 0x80004002u); CHECK_EQ(sa2v_rd32(&g_rt, ppv), 0);   /* unicode interface: not provided */
    memcpy(g_mem + pguid, IID_A, 16);
    CHECK_EQ(CALL("dinput8.dll", "DirectInput8Create", 0x400000, 0x700, pguid, ppv, 0), 0x8007047Eu);
    CHECK_EQ(CALL("dinput8.dll", "DirectInput8Create", 0x400000, 0x800, pguid, 0, 0), 0x80070057u);
    CHECK_EQ(CALL("dinput8.dll", "DirectInput8Create", 0x400000, 0x800, pguid, ppv, 0), 0);
    uint32_t di = sa2v_rd32(&g_rt, ppv); CHECK(di >= COMBASE);
    CHECK_EQ(g_in.di_created, 1);
    /* CreateDevice(rguid, ppDevice, pUnkOuter) on the stdcall object: this is pushed first */
    memcpy(g_mem + pguid, KB, 16);
    CHECK_EQ(SCALL(di, 3, pguid, pdev, 0), 0); CHECK_EQ(g_com_esp_delta, 4 + 16);
    uint32_t kb = sa2v_rd32(&g_rt, pdev); CHECK(kb != 0 && kb != di);
    memcpy(g_mem + pguid, MS, 16); CHECK_EQ(SCALL(di, 3, pguid, pdev, 0), 0); uint32_t ms = sa2v_rd32(&g_rt, pdev); CHECK(ms != kb);
    memcpy(g_mem + pguid, IID_A, 16); CHECK_EQ(SCALL(di, 3, pguid, pdev, 0), 0x80040154u); CHECK_EQ(sa2v_rd32(&g_rt, pdev), 0);   /* no other device */
    CHECK_EQ(SCALL(di, 4, 4 /*GAMECTRL*/, 0x864C90, 0, 1 /*ATTACHEDONLY*/), 0); CHECK_EQ(g_com_esp_delta, 4 + 20);   /* enumerates nothing, calls nothing */
    CHECK_EQ(g_ngc, 0);
    /* keyboard: format 256 */
    CHECK_EQ(SCALL(kb, 9, 256, st), 0x8007000Cu);                                     /* not acquired */
    CHECK_EQ(SCALL(kb, 7), 0x80070057u);                                              /* Acquire before SetDataFormat */
    put_dataformat(fmt, 16); CHECK_EQ(SCALL(kb, 11, fmt), 0x80070057u);              /* wrong size for a keyboard */
    put_dataformat(fmt, 256); CHECK_EQ(SCALL(kb, 11, fmt), 0); CHECK_EQ(g_com_esp_delta, 4 + 8);
    CHECK_EQ(SCALL(kb, 13, 0, 6), 0x80070006u); CHECK_EQ(SCALL(kb, 13, 0x1234, 6), 0x80070006u);            /* E_HANDLE: no such window */
    put_wndclass(SCRATCH + 0x400, SCRATCH + 0x440, "C", WNDPROC, 0); CALL(U32, "RegisterClassW", SCRATCH + 0x400);
    uint32_t h = make_window("C", 0x90000000, 0, 0, 960, 544);
    CHECK_EQ(SCALL(kb, 13, h, 6), 0);
    CHECK_EQ(SCALL(kb, 7), 0); CHECK_EQ(SCALL(kb, 7), 1);                              /* DI_OK then DI_NOEFFECT */
    CHECK_EQ(SCALL(kb, 11, fmt), 0x800700AAu);                                         /* DIERR_ACQUIRED */
    g_in.keys[0x1E] = 1; g_in.keys[0xCD] = 1;                                         /* DIK_A, DIK_RIGHT */
    sa2v_fill(&g_rt, st, 0x55, 300);
    CHECK_EQ(SCALL(kb, 9, 256, st), 0); CHECK_EQ(g_mem[st + 0x1E], 0x80); CHECK_EQ(g_mem[st + 0xCD], 0x80); CHECK_EQ(g_mem[st + 0x1F], 0); CHECK_EQ(g_mem[st + 256], 0x55);
    CHECK_EQ(SCALL(kb, 9, 255, st), 0x80070057u); CHECK_EQ(SCALL(kb, 9, 256, 0), 0x80070057u);
    CHECK_EQ(SCALL(kb, 8), 0); CHECK_EQ(SCALL(kb, 8), 1); CHECK_EQ(SCALL(kb, 9, 256, st), 0x8007000Cu);
    CHECK_EQ(SCALL(kb, 6, 0, 0), 0); CHECK_EQ(SCALL(kb, 25), 0);                       /* SetProperty, Poll accepted */
    /* mouse: DIMOUSESTATE */
    put_dataformat(fmt, 16); CHECK_EQ(SCALL(ms, 11, fmt), 0); SCALL(ms, 7);
    g_in.mouse_dx = 5; g_in.mouse_dy = -3; g_in.mouse_buttons[1] = 1;
    CHECK_EQ(SCALL(ms, 9, 16, st), 0); CHECK_EQ(sa2v_rd32(&g_rt, st), 5); CHECK_EQ((int32_t)sa2v_rd32(&g_rt, st + 4), -3); CHECK_EQ(g_mem[st + 13], 0x80); CHECK_EQ(g_mem[st + 12], 0);
    /* methods the image never calls trap by name */
    SCALL(kb, 3, st); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "IDirectInputDevice8A slot 3 GetCapabilities")); clear_trap();
    SCALL(di, 9, 0, 0, 0, 0, 0); CHECK_EQ(g_trap_hits, 1); CHECK(strstr(g_rt.trap_msg, "EnumDevicesBySemantics")); clear_trap();
    /* Release / QueryInterface through the IUnknown defaults */
    memcpy(g_mem + pguid, IID_A, 16); CHECK_EQ(SCALL(di, 0, pguid, ppv), 0); CHECK_EQ(sa2v_rd32(&g_rt, ppv), di);
    CHECK_EQ(SCALL(di, 2), 1); CHECK_EQ(SCALL(di, 2), 0);
    CHECK_EQ(SCALL(kb, 2), 0); CHECK_EQ(SCALL(ms, 2), 0); CHECK(sa2v_com_lookup(&g_com, kb) == NULL);
}
static void test_ui_all(void) {
    test_window_startup(); test_window_close_and_timers(); test_window_misc();
    test_com_and_steam(); test_input_xinput(); test_input_quit(); test_input_dinput();
}
