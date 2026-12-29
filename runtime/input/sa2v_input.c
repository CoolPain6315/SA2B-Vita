/* xinput1_3 + dinput8. See sa2v_input.h. */
#include "sa2v_input.h"
#include "sa2v_window.h"
#include <string.h>

#define H(n) static uint32_t n(sa2v_rt *rt, const uint32_t *a)
#define ERROR_DEVICE_NOT_CONNECTED 1167u
#define ERROR_BAD_ARGUMENTS 160u

enum { DI_OK = 0, DI_NOEFFECT = 1, DIERR_NOTACQUIRED = 0x8007000Cu, DIERR_INVALIDPARAM = 0x80070057u, DIERR_ACQUIRED = 0x800700AAu,
       E_HANDLE_ = 0x80070006u, E_NOINTERFACE_ = 0x80004002u, DIERR_DEVICENOTREG = 0x80040154u };

static sa2v_input *IN(sa2v_rt *rt) {
    if (!rt->input) sa2v_trap(rt, "xinput/dinput8: no input attached (sa2v_input_attach)");
    return (sa2v_input *)rt->input;
}

/* ------------------------------------------------------------------------------------------------ pad sources */
static int16_t axis(uint8_t v, int invert) {
    int32_t d = ((int32_t)v - 128) * 257;                 /* 0..255 -> -32896..32639 */
    if (d > 32767) d = 32767;
    if (d < -32767) d = -32767;
    return (int16_t)(invert ? -d : d);
}
void sa2v_pad_from_vita(uint32_t b, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry, sa2v_pad *o) {
    memset(o, 0, sizeof *o);
    o->connected = 1;
    if (b & VB_UP) o->buttons |= XB_DPAD_UP;
    if (b & VB_DOWN) o->buttons |= XB_DPAD_DOWN;
    if (b & VB_LEFT) o->buttons |= XB_DPAD_LEFT;
    if (b & VB_RIGHT) o->buttons |= XB_DPAD_RIGHT;
    if (b & VB_START) o->buttons |= XB_START;
    if (b & VB_SELECT) o->buttons |= XB_BACK;
    if (b & VB_L3) o->buttons |= XB_LTHUMB;
    if (b & VB_R3) o->buttons |= XB_RTHUMB;
    if (b & VB_CROSS) o->buttons |= XB_A;
    if (b & VB_CIRCLE) o->buttons |= XB_B;
    if (b & VB_SQUARE) o->buttons |= XB_X;
    if (b & VB_TRIANGLE) o->buttons |= XB_Y;
    if (b & (VB_LTRIGGER | VB_L1)) o->lt = 255;
    if (b & (VB_RTRIGGER | VB_R1)) o->rt = 255;
    o->lx = axis(lx, 0); o->ly = axis(ly, 1); o->rx = axis(rx, 0); o->ry = axis(ry, 1);
    /* The Vita PS button is HOME/system UI. Do not turn a system-button press into a
     * guest window close; that caused the game to exit when the player opened HOME. */
    o->quit = 0;
}
int sa2v_pad_script_read(void *ctx, unsigned index, sa2v_pad *out) {
    sa2v_pad_script *s = (sa2v_pad_script *)ctx;
    memset(out, 0, sizeof *out);
    if (index != 0) return 0;
    uint32_t p = s->polls++;
    for (unsigned i = 0; i < s->nframes; i++)
        if (p >= s->frames[i].first && p <= s->frames[i].last) { *out = s->frames[i].pad; out->connected = 1; return 1; }
    memset(out, 0, sizeof *out); out->connected = 1;        /* a pad at rest */
    return 1;
}
void sa2v_input_set_pad_source(sa2v_input *in, sa2v_pad_fn fn, void *ctx) { in->pad_fn = fn; in->pad_ctx = ctx; }

static void quit_request(sa2v_input *in) {
    in->quit_requests++;
    if (in->on_quit) { in->on_quit(in, in->quit_ctx); return; }
    if (in->rt->win) sa2v_win_request_close((sa2v_win *)in->rt->win);
}
void (*sa2v_input_filter)(unsigned index, sa2v_pad *p);
/* one read of pad `i` with packet numbering and PS-button edge detection; 1 when connected */
static int pad_poll(sa2v_input *in, unsigned i, sa2v_pad *p) {
    memset(p, 0, sizeof *p);
    if (i >= in->max_pads || i >= SA2V_INPUT_MAX_PADS || !in->pad_fn) return 0;
    if (!in->pad_fn(in->pad_ctx, i, p) || !p->connected) return 0;
    if (sa2v_input_filter) {                          /* mods: skin-swap combo, boot_menu test aid (native/) */
        const sa2v_pad before = *p;
        sa2v_input_filter(i, p);
        if (memcmp(&before, p, sizeof before)) in->filter_changes++;   /* an injected (or masked) sample: INPUT diag lines */
    }
    if (!in->have_last[i] || memcmp(&in->last[i], p, sizeof *p)) { in->packet[i]++; in->last[i] = *p; in->have_last[i] = 1; }
    if (i == 0) { if (p->quit && !in->quit_level) quit_request(in); in->quit_level = p->quit; }
    return 1;
}

/* ------------------------------------------------------------------------------------------------ XInput (ordinals) */
H(h_XInputGetState) {                          /* Ordinal#2 (user, XINPUT_STATE*) */
    sa2v_input *in = IN(rt); if (!in) return 0;
    in->xi_getstate++;
    if (a[0] >= 4) return ERROR_BAD_ARGUMENTS;
    sa2v_pad p;
    if (!pad_poll(in, a[0], &p)) { in->xi_absent++; return ERROR_DEVICE_NOT_CONNECTED; }
    uint8_t b[16];
    memcpy(b, &in->packet[a[0]], 4);
    b[4] = (uint8_t)p.buttons; b[5] = (uint8_t)(p.buttons >> 8); b[6] = p.lt; b[7] = p.rt;
    b[8] = (uint8_t)p.lx; b[9] = (uint8_t)((uint16_t)p.lx >> 8); b[10] = (uint8_t)p.ly; b[11] = (uint8_t)((uint16_t)p.ly >> 8);
    b[12] = (uint8_t)p.rx; b[13] = (uint8_t)((uint16_t)p.rx >> 8); b[14] = (uint8_t)p.ry; b[15] = (uint8_t)((uint16_t)p.ry >> 8);
    sa2v_wr(rt, a[1], b, 16);
    return 0;
}
H(h_XInputSetState) {                          /* Ordinal#3 (user, XINPUT_VIBRATION*) */
    sa2v_input *in = IN(rt); if (!in) return 0;
    in->xi_setstate++;
    if (a[0] >= 4) return ERROR_BAD_ARGUMENTS;
    sa2v_pad p;
    if (!pad_poll(in, a[0], &p)) { in->xi_absent++; return ERROR_DEVICE_NOT_CONNECTED; }
    if (a[1]) { in->rumble_left = sa2v_rd16(rt, a[1]); in->rumble_right = sa2v_rd16(rt, a[1] + 2); }
    return 0;
}
H(h_XInputGetCapabilities) {                   /* Ordinal#4 (user, flags, XINPUT_CAPABILITIES*) */
    sa2v_input *in = IN(rt); if (!in) return 0;
    in->xi_getcaps++;
    if (a[0] >= 4 || (a[1] & ~1u)) return ERROR_BAD_ARGUMENTS;
    sa2v_pad p;
    if (!pad_poll(in, a[0], &p)) { in->xi_absent++; return ERROR_DEVICE_NOT_CONNECTED; }
    static const uint8_t caps[20] = {
        1, 1,                                   /* XINPUT_DEVTYPE_GAMEPAD, XINPUT_DEVSUBTYPE_GAMEPAD */
        0x04, 0x00,                             /* flags: voice supported (as a wired 360 pad reports) */
        0xFF, 0xF3, 0xFF, 0xFF,                 /* wButtons mask, bLeftTrigger, bRightTrigger */
        0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF, 0xC0, 0xFF,   /* four thumb axes */
        0xFF, 0x00, 0xFF, 0x00 };               /* both motors */
    sa2v_wr(rt, a[2], caps, 20);
    return 0;
}

/* ------------------------------------------------------------------------------------------------ DirectInput8 */
static const uint8_t IID_DI8A[16] = {0x30, 0x80, 0x79, 0xBF, 0x3A, 0x48, 0xA2, 0x4D, 0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00};
static const uint8_t GUID_KEYBOARD[16] = {0x61, 0x2B, 0x1D, 0x6F, 0xA0, 0xD5, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00};
static const uint8_t GUID_MOUSE[16] = {0x60, 0x2B, 0x1D, 0x6F, 0xA0, 0xD5, 0xCF, 0x11, 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00};
enum { DEV_KEYBOARD = 1, DEV_MOUSE = 2 };   /* obj->u[0] = kind, u[1] = acquired, u[2] = data format size, u[3] = polls */

H(h_DirectInput8Create) {                      /* hinst, version, riid, ppv, punkOuter */
    sa2v_input *in = IN(rt); if (!in) return 0;
    uint8_t iid[16];
    if (!a[3]) return DIERR_INVALIDPARAM;
    sa2v_wr32(rt, a[3], 0);
    if (a[4]) return 0x80040110u;               /* CLASS_E_NOAGGREGATION */
    if (a[1] != 0x0800u) return 0x8007047Eu;    /* DIERR_OLDDIRECTINPUTVERSION */
    { uint8_t *p = sa2v_gp(rt, a[2], 16); if (!p) return DIERR_INVALIDPARAM; memcpy(iid, p, 16); }
    if (memcmp(iid, IID_DI8A, 16)) return E_NOINTERFACE_;       /* only the ANSI interface is provided */
    sa2v_com_obj *o = sa2v_com_new(in->com, in->t_di8, in);
    if (!o) return 0x8007000Eu;                 /* E_OUTOFMEMORY */
    sa2v_wr32(rt, a[3], o->addr);
    in->di_created++;
    return DI_OK;
}

static uint32_t di_CreateDevice(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {     /* rguid, ppDevice, punkOuter */
    sa2v_input *in = (sa2v_input *)o->host; uint8_t g[16];
    if (!a[1]) return DIERR_INVALIDPARAM;
    sa2v_wr32(rt, a[1], 0);
    if (a[2]) return 0x80040110u;
    { uint8_t *p = sa2v_gp(rt, a[0], 16); if (!p) return DIERR_INVALIDPARAM; memcpy(g, p, 16); }
    uint32_t kind = !memcmp(g, GUID_KEYBOARD, 16) ? DEV_KEYBOARD : !memcmp(g, GUID_MOUSE, 16) ? DEV_MOUSE : 0;
    if (!kind) return DIERR_DEVICENOTREG;        /* no other device exists here (game controllers come through XInput) */
    sa2v_com_obj *d = sa2v_com_new(in->com, in->t_dev, in);
    if (!d) return 0x8007000Eu;
    d->u[0] = kind;
    sa2v_wr32(rt, a[1], d->addr);
    in->di_devices++;
    return DI_OK;
}
/* EnumDevices(type, callback, ref, flags): the image asks for attached game controllers; none are offered (see header) */
static uint32_t di_EnumDevices(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DI_OK; }

static uint32_t dev_SetDataFormat(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    if (!a[0]) return DIERR_INVALIDPARAM;
    if (o->u[1]) return DIERR_ACQUIRED;
    uint32_t size = sa2v_rd32(rt, a[0] + 12);   /* DIDATAFORMAT.dwDataSize */
    if (rt->trapped) return 0;
    int ok = o->u[0] == DEV_KEYBOARD ? size == 256 : (size == 16 || size == 20);
    if (!ok) return DIERR_INVALIDPARAM;
    o->u[2] = size; return DI_OK;
}
static uint32_t dev_SetCooperativeLevel(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* hwnd, flags */
    (void)o;
    if (!a[0]) return E_HANDLE_;
    if (rt->win && !sa2v_win_find((const sa2v_win *)rt->win, a[0])) return E_HANDLE_;
    return DI_OK;
}
static uint32_t dev_Acquire(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)rt; (void)a;
    if (!o->u[2]) return DIERR_INVALIDPARAM;
    if (o->u[1]) return DI_NOEFFECT;
    o->u[1] = 1; return DI_OK;
}
static uint32_t dev_Unacquire(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {
    (void)rt; (void)a;
    if (!o->u[1]) return DI_NOEFFECT;
    o->u[1] = 0; return DI_OK;
}
static uint32_t dev_GetDeviceState(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) {   /* cb, ptr */
    sa2v_input *in = (sa2v_input *)o->host;
    if (!o->u[1]) return DIERR_NOTACQUIRED;
    if (!a[1] || a[0] != o->u[2]) return DIERR_INVALIDPARAM;
    uint8_t b[256]; memset(b, 0, sizeof b);
    o->u[3]++; in->di_polls++;
    if (o->u[0] == DEV_KEYBOARD) { for (unsigned i = 0; i < 256; i++) b[i] = in->keys[i] ? 0x80 : 0; }
    else {                                                   /* DIMOUSESTATE: lX lY lZ, rgbButtons[4] (+ 4 more for DIMOUSESTATE2) */
        memcpy(b, &in->mouse_dx, 4); memcpy(b + 4, &in->mouse_dy, 4);
        for (unsigned i = 0; i < 4; i++) b[12 + i] = in->mouse_buttons[i] ? 0x80 : 0;
    }
    sa2v_wr(rt, a[1], b, a[0]);
    return DI_OK;
}
static uint32_t dev_ok(sa2v_rt *rt, sa2v_com_obj *o, const uint32_t *a) { (void)rt; (void)o; (void)a; return DI_OK; }   /* SetProperty, Poll */

#define M(slot, argc, nm, fn) {slot, argc, 0, nm, fn}
static const sa2v_com_method ROWS_DI8[] = {
    M(3, 3, "CreateDevice", di_CreateDevice), M(4, 4, "EnumDevices", di_EnumDevices),
    M(5, 1, "GetDeviceStatus", NULL), M(6, 2, "RunControlPanel", NULL), M(7, 2, "Initialize", NULL), M(8, 3, "FindDevice", NULL),
    M(9, 5, "EnumDevicesBySemantics", NULL), M(10, 4, "ConfigureDevices", NULL), {0, 0, 0, NULL, NULL}
};
static const sa2v_com_method ROWS_DEV[] = {
    M(3, 1, "GetCapabilities", NULL), M(4, 3, "EnumObjects", NULL), M(5, 2, "GetProperty", NULL), M(6, 2, "SetProperty", dev_ok),
    M(7, 0, "Acquire", dev_Acquire), M(8, 0, "Unacquire", dev_Unacquire), M(9, 2, "GetDeviceState", dev_GetDeviceState),
    M(10, 4, "GetDeviceData", NULL), M(11, 1, "SetDataFormat", dev_SetDataFormat), M(12, 1, "SetEventNotification", NULL),
    M(13, 2, "SetCooperativeLevel", dev_SetCooperativeLevel), M(14, 3, "GetObjectInfo", NULL), M(15, 1, "GetDeviceInfo", NULL),
    M(16, 2, "RunControlPanel", NULL), M(17, 3, "Initialize", NULL), M(18, 4, "CreateEffect", NULL), M(19, 3, "EnumEffects", NULL),
    M(20, 2, "GetEffectInfo", NULL), M(21, 1, "GetForceFeedbackState", NULL), M(22, 1, "SendForceFeedbackCommand", NULL),
    M(23, 3, "EnumCreatedEffectObjects", NULL), M(24, 1, "Escape", NULL), M(25, 0, "Poll", dev_ok), M(26, 4, "SendDeviceData", NULL),
    M(27, 4, "EnumEffectsInFile", NULL), M(28, 4, "WriteEffectToFile", NULL), M(29, 3, "BuildActionMap", NULL),
    M(30, 3, "SetActionMap", NULL), M(31, 1, "GetImageInfo", NULL), {0, 0, 0, NULL, NULL}
};

int sa2v_input_attach(sa2v_input *in, sa2v_rt *rt, sa2v_com *com) {
    memset(in, 0, sizeof *in);
    in->rt = rt; in->com = com; in->max_pads = 1;
    const sa2v_com_type t1 = {"IDirectInput8A", ROWS_DI8, SA2V_COM_STDCALL, 1, IID_DI8A, NULL};
    const sa2v_com_type t2 = {"IDirectInputDevice8A", ROWS_DEV, SA2V_COM_STDCALL, 1, NULL, NULL};
    in->t_di8 = sa2v_com_register(com, &t1);
    in->t_dev = sa2v_com_register(com, &t2);
    if (in->t_di8 < 0 || in->t_dev < 0) return -1;
    rt->input = in; com->input = in;
    return 0;
}

const sa2v_binding sa2v_bind_input[] = {
    {"xinput1_3.dll", "Ordinal#2", h_XInputGetState, SA2V_B_HOOK}, {"xinput1_3.dll", "Ordinal#3", h_XInputSetState, SA2V_B_HOOK},
    {"xinput1_3.dll", "Ordinal#4", h_XInputGetCapabilities, SA2V_B_HOOK},
    {"dinput8.dll", "DirectInput8Create", h_DirectInput8Create, SA2V_B_HOOK},
    {NULL, NULL, NULL, 0}
};
