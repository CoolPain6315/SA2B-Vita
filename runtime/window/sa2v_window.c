/* user32 window + message model. Ported in design from OpenSA2's runtime/sa2_window.c and the user32 adapters of
 * sa2_imports.c (GPL-3.0, (C) 2026 kittycache); rewritten over the sa2v runtime (guest_call hook, rt clock, block hook).
 * See sa2v_window.h. */
#include "sa2v_window.h"
#include <stdio.h>
#include <string.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a __attribute__((unused)))
#define ERR_INVALID_WINDOW 1400u
#define ERR_CANNOT_FIND_CLASS 1407u
#define ERR_CLASS_EXISTS 1410u

static sa2v_win *W(sa2v_rt *rt) {
    sa2v_win *w = (sa2v_win *)rt->win;
    if (!w) sa2v_trap(rt, "user32.dll: no window model attached (sa2v_win_attach)");
    return w;
}
#define NEED(w) sa2v_win *w = W(rt); if (!w) return 0

void sa2v_win_attach(sa2v_win *w, sa2v_rt *rt) {
    memset(w, 0, sizeof *w);
    w->rt = rt; rt->win = w;
    w->screen_w = 960; w->screen_h = 544;
    w->close_grace_polls = 120; w->send_limit = 8; w->wait_yields = 64;
    w->next_timer_id = 1;
}

static uint32_t now_ms(sa2v_rt *rt) { return (uint32_t)(sa2v_now_us(rt) / 1000ull); }

/* ------------------------------------------------------------------------------------------------ tokens */
static uint32_t token(sa2v_win *w, int kind, uint32_t hinst, uint32_t res) {
    static const uint32_t base[3] = {SA2V_WND_HWND_BASE, SA2V_WND_HICON_BASE, SA2V_WND_HCURSOR_BASE};
    if (kind) {                                            /* icons and cursors: same (module, resource) = same handle */
        for (uint32_t i = 0; i < w->tokens_used[kind]; i++)
            if (w->token_key[kind][i][0] == hinst && w->token_key[kind][i][1] == res) return base[kind] + i * SA2V_WND_TOKEN_STRIDE;
    }
    if (w->tokens_used[kind] >= SA2V_WND_MAX_TOKENS) return 0;
    uint32_t i = w->tokens_used[kind]++;
    w->token_key[kind][i][0] = hinst; w->token_key[kind][i][1] = res;
    return base[kind] + i * SA2V_WND_TOKEN_STRIDE;
}

static void res_text(sa2v_rt *rt, uint32_t v, char *out, uint32_t cap) {
    if (v && (v >> 16) == 0) snprintf(out, cap, "#%u", v);
    else if (!v) snprintf(out, cap, "NULL");
    else sa2v_rdwstr(rt, v, out, cap);
}

/* ------------------------------------------------------------------------------------------------ model */
static sa2v_wwin *win_of(sa2v_win *w, uint32_t hwnd) {
    if (!hwnd) return NULL;
    for (unsigned i = 0; i < w->nwindows; i++) if (w->windows[i].used && w->windows[i].hwnd == hwnd) return &w->windows[i];
    return NULL;
}
const sa2v_wwin *sa2v_win_find(const sa2v_win *w, uint32_t hwnd) { return win_of((sa2v_win *)w, hwnd); }
uint32_t sa2v_win_main(const sa2v_win *w) {
    for (unsigned i = 0; i < w->nwindows; i++) if (w->windows[i].used) return w->windows[i].hwnd;
    return 0;
}

static void frame_of(uint32_t style, int32_t *border, int32_t *caption) {
    int32_t b = 0, c = 0;
    if (style & 0x00040000u) b = 4;                         /* WS_THICKFRAME: SM_CXFRAME */
    else if ((style & 0x00C00000u) == 0x00C00000u || (style & 0x00400000u)) b = 3;   /* WS_CAPTION / WS_DLGFRAME */
    else if (style & 0x00800000u) b = 1;                    /* WS_BORDER */
    if ((style & 0x00C00000u) == 0x00C00000u) c = 19;       /* SM_CYCAPTION as sa2v_win_metric answers it */
    *border = b; *caption = c;
}
void sa2v_win_adjust_rect(int32_t r[4], uint32_t style, int has_menu) {
    int32_t b, c; frame_of(style, &b, &c);
    r[0] -= b; r[2] += b; r[1] -= b + c + (has_menu ? 19 : 0); r[3] += b;
}
void sa2v_win_client_size(const sa2v_win *w, const sa2v_wwin *win, int32_t *cw, int32_t *ch) {
    (void)w; int32_t b, c; frame_of(win->style, &b, &c);
    int32_t x = win->w - 2 * b, y = win->h - 2 * b - c;
    *cw = x < 0 ? 0 : x; *ch = y < 0 ? 0 : y;
}

/* ------------------------------------------------------------------------------------------------ queue */
int sa2v_win_post(sa2v_win *w, uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp) {
    if (w->qdepth >= SA2V_WND_QUEUE_MAX) { w->st.dropped++; return 0; }
    sa2v_wmsg *m = &w->queue[w->qdepth++];
    memset(m, 0, sizeof *m);
    m->hwnd = hwnd; m->msg = msg; m->wparam = wp; m->lparam = lp; m->time = now_ms(w->rt);
    w->st.posted++;
    if (msg == SA2V_WM_QUIT) { w->st.quit_posted = 1; w->st.quit_code = wp; }
    return 1;
}
void sa2v_win_post_quit(sa2v_win *w, uint32_t code, int by_host) {
    if (w->st.quit_posted) return;
    sa2v_win_post(w, 0, SA2V_WM_QUIT, code, 0);
    if (by_host) w->st.quit_by_host = 1; else w->st.quit_by_guest = 1;
}
void sa2v_win_request_close(sa2v_win *w) {
    w->st.close_requests++;
    uint32_t m = sa2v_win_main(w);
    if (!m) { sa2v_win_post_quit(w, 0, 1); return; }
    if (w->close_pending) return;
    w->close_pending = 1; w->close_poll = w->st.polls;
    sa2v_win_post(w, m, SA2V_WM_CLOSE, 0, 0);
}
void sa2v_win_inject(sa2v_win *w, uint32_t at_poll, uint32_t msg, uint32_t wp, uint32_t lp) {
    if (w->ninject >= SA2V_WND_INJECT_MAX) return;
    sa2v_winject *i = &w->inject[w->ninject++];
    i->poll = at_poll; i->msg = msg; i->wparam = wp; i->lparam = lp; i->fired = 0;
}
static void queue_remove(sa2v_win *w, unsigned i) {
    memmove(&w->queue[i], &w->queue[i + 1], (w->qdepth - i - 1) * sizeof w->queue[0]);
    w->qdepth--;
}
static int queue_find(const sa2v_win *w, uint32_t hwnd, uint32_t mn, uint32_t mx, unsigned *idx) {
    for (unsigned i = 0; i < w->qdepth; i++) {
        const sa2v_wmsg *m = &w->queue[i];
        if (hwnd && m->hwnd != hwnd && m->msg != SA2V_WM_QUIT) continue;
        if (mx && (m->msg < mn || m->msg > mx)) continue;
        *idx = i; return 1;
    }
    return 0;
}

/* WM_TIMER is synthesised only when the queue is empty, at most one outstanding per timer (missed ticks coalesce) */
static int timers_fire_due(sa2v_win *w) {
    const uint64_t now = sa2v_now_us(w->rt); int fired = 0;
    for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++) {
        sa2v_wtimer *t = &w->timers[i];
        if (!t->used || t->next_due_us > now) continue;
        const uint64_t period = (uint64_t)t->elapse_ms * 1000ull;
        const uint64_t missed = (now - t->next_due_us) / period;
        w->st.timer_coalesced += (uint32_t)missed;
        t->next_due_us += (missed + 1ull) * period;
        w->st.timer_fires++;
        if (sa2v_win_post(w, t->hwnd, SA2V_WM_TIMER, t->id, t->proc)) fired++;
    }
    return fired;
}
static uint64_t timer_next_due(const sa2v_win *w) {
    uint64_t best = 0;
    for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++) if (w->timers[i].used && (!best || w->timers[i].next_due_us < best)) best = w->timers[i].next_due_us;
    return best;
}

/* Wait for a message (GetMessage with an empty queue, WaitMessage). 1 = something is queued, 0 = it can never end (caller traps). */
static int win_wait(sa2v_win *w) {
    sa2v_rt *rt = w->rt;
    w->st.waits++;
    for (uint32_t spin = 0; spin < w->wait_yields; spin++) {
        if (w->qdepth) return 1;
        if (timers_fire_due(w)) return 1;
        const uint64_t due = timer_next_due(w), now = sa2v_now_us(rt);
        if (due) {
            uint64_t d = due > now ? due - now : 0;
            if (rt->hooks.block) { if (rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, (uint32_t)((d + 999u) / 1000u)) == SA2V_WAKE_NEVER) break; }
            else sa2v_clock_advance_us(rt, d + 1u);
            continue;
        }
        if (!rt->hooks.block) break;                       /* no other thread can post: this wait has no end */
        if (rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0) != SA2V_WAKE_SIGNAL) break;
    }
    return w->qdepth ? 1 : 0;
}

/* ------------------------------------------------------------------------------------------------ guest calls */
static int can_call(sa2v_rt *rt, const char *who) {
    if (rt->hooks.guest_call) return 1;
    sa2v_trap(rt, "%s: no guest_call hook to run the guest window procedure", who);
    return 0;
}
static uint32_t call_wndproc(sa2v_win *w, uint32_t proc, uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp) {
    const uint32_t args[4] = {hwnd, msg, wp, lp};
    (void)w;
    return w->rt->hooks.guest_call(w->rt, proc, 4, args);
}

static void win_remove(sa2v_win *w, sa2v_wwin *win) {
    uint32_t h = win->hwnd;
    win->used = 0; w->st.windows_destroyed++;
    for (unsigned i = 0; i < w->qdepth;) { if (w->queue[i].hwnd == h && w->queue[i].msg != SA2V_WM_QUIT) queue_remove(w, i); else i++; }
    for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++) if (w->timers[i].used && w->timers[i].hwnd == h) w->timers[i].used = 0;
    if (w->focus == h) w->focus = 0;
}
static uint32_t do_destroy(sa2v_win *w, uint32_t hwnd) {
    sa2v_wwin *win = win_of(w, hwnd);
    if (!win || win->destroying) { if (!win) sa2v_set_error(w->rt, ERR_INVALID_WINDOW); return 0; }
    win->destroying = 1; win->visible = 0;
    if (win->wndproc && w->rt->hooks.guest_call) {
        const uint32_t proc = win->wndproc;
        call_wndproc(w, proc, hwnd, SA2V_WM_DESTROY, 0, 0);
        call_wndproc(w, proc, hwnd, SA2V_WM_NCDESTROY, 0, 0);
        win = win_of(w, hwnd);
    }
    if (win) win_remove(w, win);
    return 1;
}

/* ------------------------------------------------------------------------------------------------ class / window */
H(h_RegisterClassW) {
    NEED(w);
    sa2v_wclass c; memset(&c, 0, sizeof c);
    const uint32_t p = a[0];
    c.style = sa2v_rd32(rt, p); c.wndproc = sa2v_rd32(rt, p + 4); c.cls_extra = sa2v_rd32(rt, p + 8); c.wnd_extra = sa2v_rd32(rt, p + 12);
    c.hinstance = sa2v_rd32(rt, p + 16); c.hicon = sa2v_rd32(rt, p + 20); c.hcursor = sa2v_rd32(rt, p + 24); c.hbrush = sa2v_rd32(rt, p + 28);
    c.menu_name = sa2v_rd32(rt, p + 32);
    res_text(rt, sa2v_rd32(rt, p + 36), c.name, sizeof c.name);
    if (rt->trapped) return 0;
    if (!c.wndproc) { sa2v_trap(rt, "RegisterClassW(\"%s\"): lpfnWndProc is null", c.name); return 0; }
    if (w->nclasses >= SA2V_WND_MAX_CLASSES) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    for (unsigned i = 0; i < w->nclasses; i++) if (!strcmp(w->classes[i].name, c.name)) { sa2v_set_error(rt, ERR_CLASS_EXISTS); return 0; }
    c.atom = SA2V_WND_ATOM_FIRST + w->nclasses;
    w->classes[w->nclasses++] = c;
    return c.atom;
}

H(h_CreateWindowExW) {
    NEED(w);
    sa2v_wwin n; memset(&n, 0, sizeof n);
    char cname[64]; res_text(rt, a[1], cname, sizeof cname);
    const sa2v_wclass *c = NULL;
    for (unsigned i = 0; i < w->nclasses; i++) if (!strcmp(w->classes[i].name, cname)) c = &w->classes[i];
    if (a[1] && (a[1] >> 16) == 0) for (unsigned i = 0; i < w->nclasses; i++) if (w->classes[i].atom == a[1]) c = &w->classes[i];
    if (!c) { sa2v_set_error(rt, ERR_CANNOT_FIND_CLASS); return 0; }
    if (c->wnd_extra > SA2V_WND_EXTRA_MAX * 4u) { sa2v_trap(rt, "RegisterClassW(\"%s\") cbWndExtra %u: this model holds %u bytes", c->name, c->wnd_extra, SA2V_WND_EXTRA_MAX * 4u); return 0; }
    unsigned slot;
    for (slot = 0; slot < w->nwindows; slot++) if (!w->windows[slot].used) break;
    if (slot == w->nwindows) { if (w->nwindows >= SA2V_WND_MAX_WINDOWS) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; } w->nwindows++; }
    snprintf(n.class_name, sizeof n.class_name, "%s", c->name);
    if (a[2]) sa2v_rdwstr(rt, a[2], n.title, sizeof n.title);
    n.exstyle = a[0]; n.style = a[3];
    n.x = a[4] == 0x80000000u ? 0 : (int32_t)a[4]; n.y = a[5] == 0x80000000u ? 0 : (int32_t)a[5];
    n.w = a[6] == 0x80000000u ? (int32_t)w->screen_w : (int32_t)a[6]; n.h = a[7] == 0x80000000u ? (int32_t)w->screen_h : (int32_t)a[7];
    n.parent = a[8]; n.menu = a[9]; n.hinstance = a[10]; n.param = a[11];
    n.wndproc = c->wndproc; n.enabled = 1; n.extra_bytes = c->wnd_extra; n.used = 1;
    n.hwnd = token(w, 0, a[10], 0);
    if (!n.hwnd) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    w->windows[slot] = n;
    return n.hwnd;
}

H(h_ShowWindow) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]);
    if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    uint32_t was = win->visible; win->visible = a[1] != 0; return was ? 1u : 0u;
}
H(h_DestroyWindow) { NEED(w); return do_destroy(w, a[0]); }
H(h_IsWindow) { NEED(w); return win_of(w, a[0]) ? 1u : 0u; }
H(h_SetForegroundWindow) { NEED(w); if (!win_of(w, a[0])) return 0; w->foreground = a[0]; return 1; }
H(h_SetFocus) {
    NEED(w); uint32_t prev = w->focus;
    if (a[0] && !win_of(w, a[0])) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    w->focus = a[0]; return prev;
}
H(h_GetActiveWindow) { NEED(w); return w->foreground ? w->foreground : sa2v_win_main(w); }
H(h_GetParent) { NEED(w); sa2v_wwin *win = win_of(w, a[0]); return win ? win->parent : 0; }
H(h_EnableWindow) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) return 0;
    uint32_t was_disabled = win->enabled ? 0u : 1u; win->enabled = a[1] ? 1u : 0u; return was_disabled;
}
H(h_MoveWindow) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    win->x = (int32_t)a[1]; win->y = (int32_t)a[2]; win->w = (int32_t)a[3]; win->h = (int32_t)a[4]; return 1;
}
H(h_SetWindowPos) {            /* hwnd, after, x, y, cx, cy, flags */
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    if (!(a[6] & 0x2u)) { win->x = (int32_t)a[2]; win->y = (int32_t)a[3]; }          /* SWP_NOMOVE */
    if (!(a[6] & 0x1u)) { win->w = (int32_t)a[4]; win->h = (int32_t)a[5]; }          /* SWP_NOSIZE */
    if (a[6] & 0x40u) win->visible = 1;
    if (a[6] & 0x80u) win->visible = 0;           /* SWP_SHOWWINDOW / HIDEWINDOW */
    return 1;
}
H(h_GetWindowRect) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    sa2v_wr32(rt, a[1], (uint32_t)win->x); sa2v_wr32(rt, a[1] + 4, (uint32_t)win->y);
    sa2v_wr32(rt, a[1] + 8, (uint32_t)(win->x + win->w)); sa2v_wr32(rt, a[1] + 12, (uint32_t)(win->y + win->h)); return 1;
}
H(h_GetClientRect) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    int32_t cw, ch; sa2v_win_client_size(w, win, &cw, &ch);
    sa2v_wr32(rt, a[1], 0); sa2v_wr32(rt, a[1] + 4, 0); sa2v_wr32(rt, a[1] + 8, (uint32_t)cw); sa2v_wr32(rt, a[1] + 12, (uint32_t)ch); return 1;
}
H(h_SetWindowTextW) { NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!win) return 0; sa2v_rdwstr(rt, a[1], win->title, sizeof win->title); return 1; }
H(h_GetWindowTextW) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); if (!a[2]) return 0;
    uint32_t n = 0;
    if (win) for (; win->title[n] && n + 1 < a[2]; n++) sa2v_wr16(rt, a[1] + 2 * n, (uint8_t)win->title[n]);
    sa2v_wr16(rt, a[1] + 2 * n, 0); return n;
}
H(h_GetWindow) {                              /* creation-order table; GW_HWNDFIRST..GW_CHILD */
    NEED(w); if (!win_of(w, a[0])) return 0;
    int self = -1, last = -1, first = -1;
    for (unsigned i = 0; i < w->nwindows; i++) if (w->windows[i].used) { if (first < 0) first = (int)i; last = (int)i; if (w->windows[i].hwnd == a[0]) self = (int)i; }
    int r = -1;
    switch (a[1]) {
    case 0: r = first; break; case 1: r = last; break;
    case 2: for (unsigned i = (unsigned)self + 1; i < w->nwindows; i++) if (w->windows[i].used) { r = (int)i; break; } break;
    case 3: for (int i = self - 1; i >= 0; i--) if (w->windows[i].used) { r = i; break; } break;
    case 4: return w->windows[self].parent;
    case 5: for (unsigned i = 0; i < w->nwindows; i++) if (w->windows[i].used && w->windows[i].parent == a[0]) { r = (int)i; break; } break;
    default: break;
    }
    return r >= 0 ? w->windows[r].hwnd : 0;
}

/* GetWindowLongW / SetWindowLongW: GWL_WNDPROC etc. and cbWndExtra indices */
static int long_get(sa2v_win *w, sa2v_wwin *win, int32_t idx, uint32_t **p) {
    (void)w;
    switch (idx) {
    case -4: *p = &win->wndproc; return 1; case -6: *p = &win->hinstance; return 1; case -8: *p = &win->parent; return 1;
    case -12: *p = &win->menu; return 1; case -16: *p = &win->style; return 1; case -20: *p = &win->exstyle; return 1;
    case -21: *p = &win->userdata; return 1; default: break;
    }
    if (idx >= 0 && (idx & 3) == 0 && (uint32_t)idx + 4u <= win->extra_bytes) { *p = &win->extra[idx / 4]; return 1; }
    return 0;
}
H(h_GetWindowLongW) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); uint32_t *p;
    if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    if (!long_get(w, win, (int32_t)a[1], &p)) { sa2v_trap(rt, "GetWindowLongW(%#x, %d): index is not modelled (cbWndExtra %u)", a[0], (int32_t)a[1], win->extra_bytes); return 0; }
    return *p;
}
H(h_SetWindowLongW) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]); uint32_t *p;
    if (!win) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    if (!long_get(w, win, (int32_t)a[1], &p)) { sa2v_trap(rt, "SetWindowLongW(%#x, %d): index is not modelled (cbWndExtra %u)", a[0], (int32_t)a[1], win->extra_bytes); return 0; }
    uint32_t prev = *p; *p = a[2]; return prev;
}

/* ------------------------------------------------------------------------------------------------ metrics, SPI */
static int metric(const sa2v_win *w, uint32_t i, uint32_t *out) {
    switch (i) {
    case 0: *out = w->screen_w; return 1;  case 1: *out = w->screen_h; return 1;       /* SM_CXSCREEN / CYSCREEN */
    case 2: case 3: *out = 17; return 1;                                               /* scroll bar */
    case 4: *out = 19; return 1;                                                       /* SM_CYCAPTION (classic, 96 dpi) */
    case 5: case 6: *out = 1; return 1;                                                /* SM_CXBORDER / CYBORDER */
    case 7: case 8: *out = 3; return 1;                                                /* SM_CXDLGFRAME */
    case 11: case 12: case 13: case 14: *out = 32; return 1;                           /* icon, cursor */
    case 15: *out = 19; return 1;                                                      /* SM_CYMENU */
    case 16: *out = w->screen_w; return 1;  case 17: *out = w->screen_h; return 1;    /* SM_CXFULLSCREEN */
    case 32: case 33: *out = 4; return 1;                                              /* SM_CXFRAME / SM_CYFRAME */
    case 76: case 77: *out = 0; return 1;                                              /* virtual screen origin */
    case 78: *out = w->screen_w; return 1;  case 79: *out = w->screen_h; return 1;
    case 80: *out = 1; return 1;                                                       /* SM_CMONITORS */
    default: return 0;
    }
}
H(h_GetSystemMetrics) {
    NEED(w); uint32_t v = 0;
    if (!metric(w, a[0], &v)) { sa2v_trap(rt, "GetSystemMetrics(%u): no defensible value for this index (modelled: 0-8, 11-17, 32, 33, 76-80)", a[0]); return 0; }
    return v;
}
static void ncm_i32(uint8_t *b, uint32_t off, int32_t v) { for (uint32_t i = 0; i < 4; i++) b[off + i] = (uint8_t)((uint32_t)v >> (i * 8)); }
H(h_SystemParametersInfoW) {                   /* action, param, pv, winini */
    switch (a[0]) {
    case 0x10: if (!a[2]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; } sa2v_wr32(rt, a[2], 0); return 1;   /* SPI_GETSCREENSAVEACTIVE: none */
    case 0x11: return 1;                                                                                                  /* SPI_SETSCREENSAVEACTIVE */
    case 0x29: {                                                                                                          /* SPI_GETNONCLIENTMETRICS */
        uint8_t b[504]; uint32_t cb = a[1];
        if (!a[2]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
        if (cb != 500u && cb != 504u) { sa2v_trap(rt, "SystemParametersInfoW(SPI_GETNONCLIENTMETRICS): cbSize %u is neither 500 nor 504", cb); return 0; }
        memset(b, 0, sizeof b);
        ncm_i32(b, 0, (int32_t)cb); ncm_i32(b, 4, 1); ncm_i32(b, 8, 17); ncm_i32(b, 12, 17); ncm_i32(b, 16, 22); ncm_i32(b, 20, 22);
        ncm_i32(b, 24, -12); b[24 + 23] = 1; ncm_i32(b, 116, 17); ncm_i32(b, 120, 17); ncm_i32(b, 124, -12); b[124 + 23] = 1;
        ncm_i32(b, 216, 19); ncm_i32(b, 220, 19); ncm_i32(b, 224, -12); b[224 + 23] = 1; ncm_i32(b, 316, -12); b[316 + 23] = 1;
        ncm_i32(b, 408, -12); b[408 + 23] = 1;
        sa2v_wr(rt, a[2], b, cb); return 1; }
    default: sa2v_trap(rt, "SystemParametersInfoW(action %#x): modelled: SPI_GET/SETSCREENSAVEACTIVE, SPI_GETNONCLIENTMETRICS", a[0]); return 0;
    }
}

/* ------------------------------------------------------------------------------------------------ pump */
static void msg_put(sa2v_rt *rt, uint32_t p, const sa2v_wmsg *m) {
    sa2v_wr32(rt, p, m->hwnd); sa2v_wr32(rt, p + 4, m->msg); sa2v_wr32(rt, p + 8, m->wparam); sa2v_wr32(rt, p + 12, m->lparam);
    sa2v_wr32(rt, p + 16, m->time); sa2v_wr32(rt, p + 20, (uint32_t)m->pt_x); sa2v_wr32(rt, p + 24, (uint32_t)m->pt_y);
}
static void msg_get(sa2v_rt *rt, uint32_t p, sa2v_wmsg *m) {
    m->hwnd = sa2v_rd32(rt, p); m->msg = sa2v_rd32(rt, p + 4); m->wparam = sa2v_rd32(rt, p + 8); m->lparam = sa2v_rd32(rt, p + 12);
    m->time = sa2v_rd32(rt, p + 16); m->pt_x = (int32_t)sa2v_rd32(rt, p + 20); m->pt_y = (int32_t)sa2v_rd32(rt, p + 24);
}

H(h_PeekMessageW) {                           /* lpMsg, hWnd, min, max, remove */
    NEED(w);
    /* a hand-off point: a main loop that polls and never sleeps would otherwise starve the other guest threads */
    if (rt->hooks.block) rt->hooks.block(rt, SA2V_WAIT_SLEEP, 0, 0);
    const uint32_t poll = w->st.polls++;
    for (unsigned i = 0; i < w->ninject; i++) {
        sa2v_winject *j = &w->inject[i];
        if (j->fired || j->poll != poll) continue;
        j->fired = 1; w->st.injected++;
        if (j->msg == SA2V_WM_QUIT) { sa2v_win_post(w, 0, SA2V_WM_QUIT, j->wparam, j->lparam); w->st.quit_by_host = 1; }
        else sa2v_win_post(w, sa2v_win_main(w), j->msg, j->wparam, j->lparam);
    }
    if (w->poll_limit && poll + 1u >= w->poll_limit && !w->st.quit_posted) sa2v_win_post_quit(w, 0, 1);
    if (w->close_pending && !w->st.quit_posted && poll - w->close_poll >= w->close_grace_polls) {
        w->st.close_forced++; sa2v_win_post_quit(w, 0, 1);
    }
    if (!w->qdepth) timers_fire_due(w);
    unsigned idx;
    if (queue_find(w, a[1], a[2], a[3], &idx)) {
        w->st.polls_message++;
        msg_put(rt, a[0], &w->queue[idx]);
        if (a[4] & SA2V_PM_REMOVE) { if (w->queue[idx].msg == SA2V_WM_QUIT) w->st.quit_delivered++; queue_remove(w, idx); w->st.delivered++; }
        return 1;
    }
    w->st.polls_empty++;
    return 0;
}
H(h_GetMessageW) {                            /* lpMsg, hWnd, min, max: 0 on WM_QUIT, never -1 */
    NEED(w); unsigned idx;
    w->st.gets++;
    if (!queue_find(w, a[1], a[2], a[3], &idx)) {
        if (!win_wait(w) || !queue_find(w, a[1], a[2], a[3], &idx)) {
            sa2v_trap(rt, "GetMessageW with an empty queue would block forever: nothing can post a message (no timer, no other runnable thread)");
            return 0;
        }
    }
    sa2v_wmsg m = w->queue[idx]; queue_remove(w, idx); w->st.delivered++;
    msg_put(rt, a[0], &m);
    if (m.msg == SA2V_WM_QUIT) { w->st.quit_delivered++; return 0; }
    return 1;
}
H(h_WaitMessage) {
    NEED(w);
    if (!win_wait(w)) { sa2v_trap(rt, "WaitMessage would block forever: no message, no timer, no other runnable thread"); return 0; }
    return 1;
}
H(h_TranslateMessage) { NEED(w); w->st.translates++; return 0; }      /* no keyboard layout: nothing to translate */
H(h_DispatchMessageW) {
    NEED(w); sa2v_wmsg m; memset(&m, 0, sizeof m); msg_get(rt, a[0], &m);
    if (rt->trapped) return 0;
    w->st.dispatches++;
    if (m.msg == SA2V_WM_TIMER && m.lparam) {                          /* SetTimer callback form: TIMERPROC(hwnd, WM_TIMER, id, tick) */
        if (!can_call(rt, "DispatchMessageW")) return 0;
        call_wndproc(w, m.lparam, m.hwnd, SA2V_WM_TIMER, m.wparam, now_ms(rt));
        return 0;
    }
    sa2v_wwin *win = win_of(w, m.hwnd);
    if (!win || !win->wndproc) { w->st.dispatch_default++; return 0; }   /* Windows drops it */
    if (!can_call(rt, "DispatchMessageW")) return 0;
    return call_wndproc(w, win->wndproc, m.hwnd, m.msg, m.wparam, m.lparam);
}
H(h_DefWindowProcW) {
    NEED(w);
    if (a[1] == SA2V_WM_CLOSE) do_destroy(w, a[0]);                    /* the documented default: DestroyWindow */
    return 0;
}
H(h_PostMessageW) {
    NEED(w);
    if (a[1] == SA2V_WM_QUIT) { sa2v_win_post_quit(w, a[2], 0); return 1; }
    if (a[0] && !win_of(w, a[0])) { sa2v_set_error(rt, ERR_INVALID_WINDOW); return 0; }
    return (uint32_t)sa2v_win_post(w, a[0], a[1], a[2], a[3]);
}
H(h_PostQuitMessage) { NEED(w); sa2v_win_post_quit(w, a[0], 0); return 0; }
H(h_SendMessageW) {
    NEED(w); sa2v_wwin *win = win_of(w, a[0]);
    if (!win || !win->wndproc) return 0;
    if (w->sent_depth >= w->send_limit) { w->st.send_refused++; sa2v_trap(rt, "SendMessageW: nesting deeper than %u", w->send_limit); return 0; }
    if (!can_call(rt, "SendMessageW")) return 0;
    w->st.sends++; w->sent_depth++;
    uint32_t r = call_wndproc(w, win->wndproc, a[0], a[1], a[2], a[3]);
    w->sent_depth--;
    return r;
}

/* ------------------------------------------------------------------------------------------------ timers */
H(h_SetTimer) {                               /* hwnd, id, elapse, proc */
    NEED(w);
    uint32_t el = a[2] < 10u ? 10u : a[2];                              /* USER_TIMER_MINIMUM */
    sa2v_wtimer *t = NULL; uint32_t id = a[1];
    if (a[0]) for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++) if (w->timers[i].used && w->timers[i].hwnd == a[0] && w->timers[i].id == id) t = &w->timers[i];
    if (!t) for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++) if (!w->timers[i].used) { t = &w->timers[i]; break; }
    if (!t) { sa2v_set_error(rt, SA2V_ERR_NOT_ENOUGH_MEMORY); return 0; }
    if (!a[0]) id = w->next_timer_id++;
    t->used = 1; t->hwnd = a[0]; t->id = id; t->elapse_ms = el; t->proc = a[3];
    t->next_due_us = sa2v_now_us(rt) + (uint64_t)el * 1000ull;
    return id;
}
H(h_KillTimer) {
    NEED(w);
    for (unsigned i = 0; i < SA2V_WND_TIMERS_MAX; i++)
        if (w->timers[i].used && w->timers[i].hwnd == a[0] && w->timers[i].id == a[1]) { w->timers[i].used = 0; return 1; }
    return 0;
}

/* ------------------------------------------------------------------------------------------------ cursor, icons, keys, misc */
H(h_LoadIconW) {
    NEED(w); uint32_t t = token(w, 1, a[0], a[1]);
    if (!t) sa2v_trap(rt, "LoadIconW(%#x, %#x): the token table is full", a[0], a[1]);
    return t;
}
H(h_LoadCursorW) {
    NEED(w); uint32_t t = token(w, 2, a[0], a[1]);
    if (!t) sa2v_trap(rt, "LoadCursorW(%#x, %#x): the token table is full", a[0], a[1]);
    return t;
}
H(h_ShowCursor) { NEED(w); w->cursor_count += a[0] ? 1 : -1; return (uint32_t)w->cursor_count; }
H(h_GetCursorPos) {
    NEED(w);
    int32_t x, y;
    if (w->cursor_set) { x = w->cursor_x; y = w->cursor_y; }
    else {
        const sa2v_wwin *m = win_of(w, sa2v_win_main(w));
        if (m) { x = m->x + m->w / 2; y = m->y + m->h / 2; } else { x = (int32_t)(w->screen_w / 2); y = (int32_t)(w->screen_h / 2); }
    }
    if (!a[0]) { sa2v_set_error(rt, SA2V_ERR_INVALID_PARAMETER); return 0; }
    sa2v_wr32(rt, a[0], (uint32_t)x); sa2v_wr32(rt, a[0] + 4, (uint32_t)y); return 1;
}
H(h_GetAsyncKeyState) { NEED(w); return w->keys[a[0] & 0xFF] ? 0x8000u : 0u; }
H(h_GetKeyState) { NEED(w); return w->keys[a[0] & 0xFF] ? 0x8000u : 0u; }
H(h_MessageBoxA) {                            /* hwnd, text, caption, type: recorded, answered with the default button */
    NEED(w);
    sa2v_wbox b; memset(&b, 0, sizeof b);
    sa2v_rdstr(rt, a[1], b.text, sizeof b.text); sa2v_rdstr(rt, a[2], b.caption, sizeof b.caption);
    b.type = a[3];
    static const uint32_t def[6] = {1 /*OK*/, 1 /*OK of OKCANCEL*/, 5 /*IGNORE*/, 6 /*YES*/, 6 /*YES*/, 2 /*CANCEL*/};
    uint32_t kind = a[3] & 0xF;
    b.answer = w->msgbox_answer ? w->msgbox_answer : (kind < 6 ? def[kind] : 1);
    if (w->nboxes < SA2V_WND_BOXES_MAX) w->boxes[w->nboxes++] = b;
    if (rt->trace_fn) { char l[300]; snprintf(l, sizeof l, "MessageBoxA: %s | %s -> %u", b.caption, b.text, b.answer); rt->trace_fn(rt->trace_ctx, l); }
    return b.answer;
}
H(h_wvsprintfA) { return sa2v_wvsprintf(rt, a[0], a[1], a[2]); }

#define U "user32.dll"
const sa2v_binding sa2v_bind_window[] = {
    {U, "RegisterClassW", h_RegisterClassW, SA2V_B_HOOK}, {U, "CreateWindowExW", h_CreateWindowExW, SA2V_B_HOOK},
    {U, "ShowWindow", h_ShowWindow, SA2V_B_HOOK}, {U, "DestroyWindow", h_DestroyWindow, SA2V_B_HOOK},
    {U, "IsWindow", h_IsWindow, SA2V_B_HOOK}, {U, "SetForegroundWindow", h_SetForegroundWindow, SA2V_B_HOOK},
    {U, "SetFocus", h_SetFocus, SA2V_B_HOOK}, {U, "GetActiveWindow", h_GetActiveWindow, SA2V_B_HOOK},
    {U, "GetParent", h_GetParent, SA2V_B_HOOK}, {U, "EnableWindow", h_EnableWindow, SA2V_B_HOOK},
    {U, "MoveWindow", h_MoveWindow, SA2V_B_HOOK}, {U, "SetWindowPos", h_SetWindowPos, SA2V_B_HOOK},
    {U, "GetWindowRect", h_GetWindowRect, SA2V_B_HOOK}, {U, "GetClientRect", h_GetClientRect, SA2V_B_HOOK},
    {U, "SetWindowTextW", h_SetWindowTextW, SA2V_B_HOOK}, {U, "GetWindowTextW", h_GetWindowTextW, SA2V_B_HOOK},
    {U, "GetWindow", h_GetWindow, SA2V_B_HOOK}, {U, "GetWindowLongW", h_GetWindowLongW, SA2V_B_HOOK},
    {U, "SetWindowLongW", h_SetWindowLongW, SA2V_B_HOOK}, {U, "GetSystemMetrics", h_GetSystemMetrics, SA2V_B_HOOK},
    {U, "SystemParametersInfoW", h_SystemParametersInfoW, SA2V_B_HOOK},
    {U, "PeekMessageW", h_PeekMessageW, SA2V_B_HOOK}, {U, "GetMessageW", h_GetMessageW, SA2V_B_HOOK},
    {U, "WaitMessage", h_WaitMessage, SA2V_B_HOOK}, {U, "TranslateMessage", h_TranslateMessage, SA2V_B_HOOK},
    {U, "DispatchMessageW", h_DispatchMessageW, SA2V_B_HOOK}, {U, "DefWindowProcW", h_DefWindowProcW, SA2V_B_HOOK},
    {U, "PostMessageW", h_PostMessageW, SA2V_B_HOOK}, {U, "PostQuitMessage", h_PostQuitMessage, SA2V_B_HOOK},
    {U, "SendMessageW", h_SendMessageW, SA2V_B_HOOK}, {U, "SetTimer", h_SetTimer, SA2V_B_HOOK}, {U, "KillTimer", h_KillTimer, SA2V_B_HOOK},
    {U, "LoadIconW", h_LoadIconW, SA2V_B_HOOK}, {U, "LoadCursorW", h_LoadCursorW, SA2V_B_HOOK},
    {U, "ShowCursor", h_ShowCursor, SA2V_B_HOOK}, {U, "GetCursorPos", h_GetCursorPos, SA2V_B_HOOK},
    {U, "GetAsyncKeyState", h_GetAsyncKeyState, SA2V_B_HOOK}, {U, "GetKeyState", h_GetKeyState, SA2V_B_HOOK},
    {U, "MessageBoxA", h_MessageBoxA, SA2V_B_HOOK}, {U, "wvsprintfA", h_wvsprintfA, SA2V_B_REAL},
    {NULL, NULL, NULL, 0}
};
