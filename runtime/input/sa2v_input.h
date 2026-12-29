/* Input: xinput1_3 (ordinals 2/3/4 = GetState/SetState/GetCapabilities) and dinput8 (DirectInput8Create + COM devices),
 * fed from a platform pad source. Design after OpenSA2's runtime/sa2_iface.c (xinput) and sa2_dinput.c (GPL-3.0,
 * (C) 2026 kittycache): the image scans XInput slots 0-3 and builds its pad object from slot answers; DirectInput supplies a
 * keyboard (256-byte state) and a mouse (DIMOUSESTATE). No DirectInput GAME CONTROLLER is enumerated here: the pad reaches the
 * game through XInput only, which also avoids the image's WMI IsXInputDevice path (CoCreateInstance(WbemLocator)).
 *
 * Pad sources (sa2v_pad_fn): Vita = platform/sa2v_pad_vita.c (sceCtrlPeekBufferPositive); host tests = sa2v_pad_script.
 * Vita mapping (sa2v_pad_from_vita): cross/circle/square/triangle -> A/B/X/Y, d-pad, START/SELECT -> START/BACK, L3/R3,
 * L / R (and L1 / R1 on PS TV) -> left / right TRIGGER (255 while held); the two sticks, y inverted, centred (0..255 -> +-32767).
 * The XInput shoulder buttons (LB/RB) are free for the rear touch pad later (UNIMPLEMENTED). The PS button is left to
 * Vita system HOME handling and is not mapped to a guest close request.
 */
#ifndef SA2V_INPUT_H
#define SA2V_INPUT_H
#include "sa2v_com.h"

#ifdef __cplusplus
extern "C" {
#endif

/* XINPUT_GAMEPAD button bits */
enum { XB_DPAD_UP = 0x0001, XB_DPAD_DOWN = 0x0002, XB_DPAD_LEFT = 0x0004, XB_DPAD_RIGHT = 0x0008, XB_START = 0x0010, XB_BACK = 0x0020,
       XB_LTHUMB = 0x0040, XB_RTHUMB = 0x0080, XB_LB = 0x0100, XB_RB = 0x0200, XB_A = 0x1000, XB_B = 0x2000, XB_X = 0x4000, XB_Y = 0x8000 };
/* SceCtrlButtons (vitasdk psp2/ctrl.h values, repeated so the mapping builds and tests on the host) */
enum { VB_SELECT = 0x1, VB_L3 = 0x2, VB_R3 = 0x4, VB_START = 0x8, VB_UP = 0x10, VB_RIGHT = 0x20, VB_DOWN = 0x40, VB_LEFT = 0x80,
       VB_LTRIGGER = 0x100, VB_RTRIGGER = 0x200, VB_L1 = 0x400, VB_R1 = 0x800, VB_TRIANGLE = 0x1000, VB_CIRCLE = 0x2000,
       VB_CROSS = 0x4000, VB_SQUARE = 0x8000, VB_PSBUTTON = 0x10000 };

typedef struct { uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; uint8_t connected, quit; } sa2v_pad;
/* fill *out for pad `index`; return 1 when a pad is connected there (out->connected too) */
typedef int (*sa2v_pad_fn)(void *ctx, unsigned index, sa2v_pad *out);

/* Pure mapping of a Vita sample (buttons, 4 axes 0..255, 128 = centre) to an XInput state */
void sa2v_pad_from_vita(uint32_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry, sa2v_pad *out);
/* Platform source (platform/sa2v_pad_vita.c on the Vita; the host build returns "not connected"): ctx unused */
int  sa2v_pad_platform_read(void *ctx, unsigned index, sa2v_pad *out);
void sa2v_pad_platform_init(void);

/* Scripted source for host tests: frame i answers poll numbers first..last (polls counted per read of pad 0) */
typedef struct { uint32_t first, last; sa2v_pad pad; } sa2v_pad_frame;
typedef struct { const sa2v_pad_frame *frames; unsigned nframes; uint32_t polls; } sa2v_pad_script;
int sa2v_pad_script_read(void *ctx, unsigned index, sa2v_pad *out);

#define SA2V_INPUT_MAX_PADS 4u

typedef struct sa2v_input {
    sa2v_rt *rt; sa2v_com *com;
    sa2v_pad_fn pad_fn; void *pad_ctx;
    unsigned max_pads;                      /* pads answered as connected at slots 0..max_pads-1 (default 1) */
    int t_di8, t_dev;                       /* COM type ids */
    uint8_t keys[256];                      /* host-held DIK keys, reported as 0x80 by the keyboard device */
    int32_t mouse_dx, mouse_dy; uint8_t mouse_buttons[4];
    sa2v_pad last[SA2V_INPUT_MAX_PADS]; uint32_t packet[SA2V_INPUT_MAX_PADS]; uint8_t have_last[SA2V_INPUT_MAX_PADS];
    uint8_t quit_level;                     /* last seen platform close-request state (edge detect) */
    void (*on_quit)(struct sa2v_input *in, void *ctx); void *quit_ctx;   /* default (NULL): sa2v_win_request_close on rt->win */
    uint16_t rumble_left, rumble_right;     /* last XInputSetState (no motor on the Vita pad yet) */
    /* counters */
    uint32_t xi_getstate, xi_setstate, xi_getcaps, xi_absent, di_created, di_devices, di_polls, quit_requests;
    uint32_t filter_changes;                /* pad samples sa2v_input_filter changed (boot_menu presses, charsel test keys) */
} sa2v_input;

/* Registers the COM types and installs the input state in rt->input. The pad source may be set before or after. */
int  sa2v_input_attach(sa2v_input *in, sa2v_rt *rt, sa2v_com *com);
void sa2v_input_set_pad_source(sa2v_input *in, sa2v_pad_fn fn, void *ctx);
/* Optional: sees (and may change) every connected pad sample before the game gets it (native/sa2v_mods.c: the
 * skin-swap combo, the boot_menu test aid). NULL = none. Runs on the polling (game) thread. */
extern void (*sa2v_input_filter)(unsigned index, sa2v_pad *p);

#ifdef __cplusplus
}
#endif
#endif
