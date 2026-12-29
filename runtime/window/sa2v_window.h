/* user32 window and message model: invented window handles, a virtual message queue, no real window (Vita: nothing to show).
 * Semantics follow OpenSA2's runtime/sa2_window.c / sa2_imports.c (GPL-3.0, (C) 2026 kittycache), whose startup the image
 * shares: RegisterClassW -> CreateWindowExW -> ShowWindow -> SetFocus -> ... PeekMessageW(NOREMOVE) / GetMessageW /
 * TranslateMessage / DispatchMessageW. Nothing is sent at window creation (the guest's procedure handles no WM_CREATE).
 *
 * Hook contract (the translator glue provides it, rt->hooks.guest_call):
 *     uint32_t guest_call(sa2v_rt *rt, uint32_t fn, unsigned nargs, const uint32_t *args)
 * runs the STDCALL guest function `fn` on the calling guest thread (push args right to left, a sentinel return address,
 * run, check that the callee popped its own arguments), and returns EAX. DispatchMessageW / SendMessageW / DestroyWindow /
 * timer procedures use it with the 4 WNDPROC / TIMERPROC arguments. Without the hook those imports trap by name.
 * It may re-enter the dispatcher (the window procedure calls DefWindowProcW etc.); this module keeps no pointer into its
 * tables across the call.
 */
#ifndef SA2V_WINDOW_H
#define SA2V_WINDOW_H
#include "sa2v_rt.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SA2V_WND_HWND_BASE    0x7e000000u      /* tokens above the guest window; 0x7e400000 is reserved for the d3d9 monitor */
#define SA2V_WND_HICON_BASE   0x7e100000u
#define SA2V_WND_HCURSOR_BASE 0x7e200000u
#define SA2V_WND_TOKEN_STRIDE 0x10u
#define SA2V_WND_MAX_TOKENS   32u
#define SA2V_WND_ATOM_FIRST   0xC000u
#define SA2V_WND_MAX_CLASSES  8u
#define SA2V_WND_MAX_WINDOWS  8u
#define SA2V_WND_QUEUE_MAX    64u
#define SA2V_WND_TIMERS_MAX   8u
#define SA2V_WND_INJECT_MAX   8u
#define SA2V_WND_BOXES_MAX    8u
#define SA2V_WND_EXTRA_MAX    8u

enum { SA2V_WM_CREATE = 0x0001, SA2V_WM_DESTROY = 0x0002, SA2V_WM_SIZE = 0x0005, SA2V_WM_CLOSE = 0x0010, SA2V_WM_QUIT = 0x0012,
       SA2V_WM_NCDESTROY = 0x0082, SA2V_WM_KEYDOWN = 0x0100, SA2V_WM_TIMER = 0x0113 };
enum { SA2V_PM_NOREMOVE = 0, SA2V_PM_REMOVE = 1 };

typedef struct {
    char name[64]; uint32_t style, wndproc, cls_extra, wnd_extra, hinstance, hicon, hcursor, hbrush, menu_name, atom;
} sa2v_wclass;

typedef struct {
    uint32_t hwnd; char class_name[64], title[64];
    uint32_t style, exstyle; int32_t x, y, w, h;
    uint32_t parent, menu, hinstance, param, wndproc, visible, enabled, userdata, extra_bytes, extra[SA2V_WND_EXTRA_MAX];
    uint8_t used, destroying;
} sa2v_wwin;

typedef struct { uint32_t hwnd, msg, wparam, lparam, time; int32_t pt_x, pt_y; } sa2v_wmsg;
typedef struct { uint8_t used; uint32_t hwnd, id, elapse_ms, proc; uint64_t next_due_us; } sa2v_wtimer;
typedef struct { uint32_t poll, msg, wparam, lparam; uint8_t fired; } sa2v_winject;
typedef struct { char caption[64], text[96]; uint32_t type, answer; } sa2v_wbox;

typedef struct {
    uint32_t polls, polls_message, polls_empty, gets, posted, delivered, dropped, dispatches, dispatch_default, translates,
             quit_posted, quit_code, quit_by_host, quit_by_guest, quit_delivered, timer_fires, timer_coalesced,
             sends, send_refused, waits, injected, close_requests, close_forced, windows_destroyed;
} sa2v_wstats;

typedef struct sa2v_win {
    sa2v_rt *rt;
    /* configuration */
    uint32_t screen_w, screen_h;       /* virtual display (default 960x544, the Vita screen) */
    uint32_t poll_limit;               /* 0 = unlimited; else the host posts WM_QUIT at this poll (headless runs) */
    uint32_t close_grace_polls;        /* a quit request: WM_CLOSE first, forced WM_QUIT after this many polls (default 120) */
    uint32_t send_limit;               /* SendMessage nesting bound (8) */
    uint32_t wait_yields;              /* WaitMessage/GetMessage idle bound (64) */
    uint8_t  keys[256];                /* host-held keyboard keys for GetAsyncKeyState/GetKeyState (tests; 0 = up) */
    int32_t  cursor_x, cursor_y; int cursor_set;
    /* model */
    sa2v_wclass classes[SA2V_WND_MAX_CLASSES]; unsigned nclasses;
    sa2v_wwin   windows[SA2V_WND_MAX_WINDOWS];  unsigned nwindows;
    sa2v_wmsg   queue[SA2V_WND_QUEUE_MAX];      unsigned qdepth;
    sa2v_wtimer timers[SA2V_WND_TIMERS_MAX]; uint32_t next_timer_id;
    sa2v_winject inject[SA2V_WND_INJECT_MAX];   unsigned ninject;
    sa2v_wbox    boxes[SA2V_WND_BOXES_MAX];     unsigned nboxes;
    uint32_t tokens_used[3], token_key[3][SA2V_WND_MAX_TOKENS][2];
    uint32_t focus, foreground; int32_t cursor_count;
    uint32_t sent_depth;
    int      close_pending; uint32_t close_poll;
    uint32_t msgbox_answer;            /* 0 = by button set; else this answer for every MessageBox */
    sa2v_wstats st;
} sa2v_win;

void sa2v_win_attach(sa2v_win *w, sa2v_rt *rt);                  /* zeroes *w, sets defaults, rt->win = w */
/* host API */
int  sa2v_win_post(sa2v_win *w, uint32_t hwnd, uint32_t msg, uint32_t wparam, uint32_t lparam);
void sa2v_win_post_quit(sa2v_win *w, uint32_t code, int by_host);
/* the PS button / system quit: WM_CLOSE to the main window (WM_QUIT directly when there is none), forced WM_QUIT after the grace */
void sa2v_win_request_close(sa2v_win *w);
void sa2v_win_inject(sa2v_win *w, uint32_t at_poll, uint32_t msg, uint32_t wparam, uint32_t lparam);   /* to the main window */
uint32_t sa2v_win_main(const sa2v_win *w);                       /* first live window or 0 */
const sa2v_wwin *sa2v_win_find(const sa2v_win *w, uint32_t hwnd);
void sa2v_win_client_size(const sa2v_win *w, const sa2v_wwin *win, int32_t *cw, int32_t *ch);
/* AdjustWindowRect(Ex) arithmetic over this model's frame sizes (r = left, top, right, bottom). Not an import of the image. */
void sa2v_win_adjust_rect(int32_t r[4], uint32_t style, int has_menu);
/* wvsprintfA over guest memory; returns the length (bytes written excluding NUL) */
uint32_t sa2v_wvsprintf(sa2v_rt *rt, uint32_t out, uint32_t fmt, uint32_t va_list_ptr);

#ifdef __cplusplus
}
#endif
#endif
