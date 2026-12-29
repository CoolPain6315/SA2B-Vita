/* sa2v_frameskip.c: real frameskip for SA2 (Steam sonic2app.exe) = run N game-logic ticks per drawn frame.
 *
 * How the game's frame works (VERIFIED by disassembly, see the helper report / ARCHITECTURE.md):
 *   WinMain message loop 0x401DA4: PeekMessage; no message -> 0x425DA0 (movie playing? then only sound 0x438750)
 *   else 0x433EE0 = one presented frame: input/system updates, sound 0x438750, BeginScene-like calls, the game-mode
 *   state machine 0x434160 (GameState [0x174B040]), FrameCountIngame [0x174B038] += [0x1DEB50C], end of scene +
 *   Present through the render wrapper [0x1A557C0] vtable +0x2C.
 *   In a stage the mode function calls 0x43CE20 (or 0x43CC20 when [0x174B009] != 0), which is the Dreamcast-era
 *   "logic ticks per frame" loop:
 *       [0x1DEB50C] = 1 (ticks this frame; 6 per 5 frames in the 50 Hz mode [0x174AFCF] == 2), [0x1DEB510] = 0 (tick)
 *       while ([0x1DEB510] < [0x1DEB50C]) {           // re-read from memory every iteration
 *           0x441BA0 (pads -> per-tick input), object lists 0x46F8C0(0..5) (all tasks: player, enemies, events,
 *           timers), 0x486190, 0x48BE80, 0x44DC80 (FrameCount [0x174B03C]++, stage clock), pause checks;
 *           [0x1DEB510]++ }
 *       then ONE display pass: 0x4704B0 / 0x470840 (every task's display sub), 0x44E9C0, ...
 *   So the game already knows how to run N updates per drawn frame; it only ever asks for 1 (60 Hz) or 6/5 (50 Hz).
 *
 *   Events (cutscenes, GameState 8) use their own frame 0x5FB270: 0x441BA0 once (return address 0x5FB2B5), then
 *   (event state [0x1A283FC] == 3) a loop of [0x1DEB514] passes over the object lists + 0x602200; the event clock
 *   [0x1DB0EC0] advances [0x1DB0EAC] (0.5) per pass. [0x1DEB514] is only ever set to 1 (init functions).
 *
 * The patch: wrap 0x441BA0. When it is called from the stage tick loop (return address 0x43CF74 or 0x43CC85) on the
 * first tick of a frame ([0x1DEB510] == 0), write the wanted tick count into [0x1DEB50C]; from the event frame
 * (0x5FB2B5), into [0x1DEB514]. The loops re-read it, run that many full logic ticks (each stage tick with its own
 * input sample) and draw once. Menus, movies and loading screens do not use these loops (they stay 1:1); music and
 * voices stream in real time, so auto mode puts cutscenes back in sync with their audio.
 *
 * Mac results (VERIFIED, helper report 2026-10-23, build/frameskip): frameskip=2 -> City Escape player position
 * bit-identical per game tick to the 1:1 run for the first 2349 ticks, then a small drift (state the game only
 * refreshes in its display pass; the run stays valid and ends at the same wall); intro cutscene frame at the same
 * event time pixel-identical; auto with a simulated 80 ms renderer: 60.0 game ticks/s (event), 59.5 (stage).
 * Side effects (minor): FrameCountIngame (0x433EE0 adds [0x1DEB50C] every frame) keeps adding the last stage value
 * in menus; play time [0x1DEC628] and HUD/pause countdowns count drawn frames; a pause request finishes the frame's
 * remaining ticks first (as the game's own 50 Hz mode does).
 *
 * Input edges (VERIFIED by disassembly 2026-10-23, host test build/frameskip/e8old.fsk vs e8fix.fsk): the pads are
 * polled once per presented frame: 0x433EE0 calls 0x77E780, which writes the raw pad structs ControllersRaw
 * 0x1A52918 (4 x 0x34 bytes: +0x8 held, +0xC not held, +0x10 PRESSED edges = (now ^ before) & now, +0x14 RELEASED
 * edges, +0x18.. triggers and sticks). 0x441BA0 (every logic tick) copies ControllersRaw[i] into Controllers[i]
 * (0x1DEFC00; [0x1DEFB60+i*4] points at the raw struct), 0x441AB0 ORs the raw +0x10 into 0x1DEFAB0 and 0x442390
 * derives the per-player button flags from the copy (0x1DEFB80 A pressed = copy +0x10 & 4, no edge check;
 * 0x1DEFB00 B/X pressed). So with N ticks per drawn frame one press was a NEW press in all N ticks: tick 1 jumps, the
 * later ticks see "A pressed" again in the air = homing attack / air dash (the user's box bug; host, flat ground: the
 * 8th tick of an N=8 frame, 7 ticks after the jump, did it; N=4 did not there). Fix: on ticks
 * 2..N of a frame whose N this file set, the raw +0x10/+0x14 edges are zeroed around the call to the original (held
 * buttons and sticks untouched) and put back right after it, so the per-tick copies get each edge exactly once and
 * code reading the raw structs after the loop sees what it saw at one tick per frame. Mode off (0/1), the game's own
 * 50 Hz double ticks and event frames are untouched.
 *
 * Link: the translated 0x441BA0 must be renamed to fsk_441ba0 (same length, so the host build can patch the
 * Mach-O string table; the Vita build uses arm-vita-eabi-objcopy --redefine-sym sub_441ba0=fsk_441ba0).
 *
 * Modes (sa2v_frameskip_mode): 0 or 1 = off (1 tick per frame, the original game), N >= 2 = always N ticks per
 * drawn frame (max 8), -1 = auto (ticks from the real time since the previous stage/event frame,
 * 1..sa2v_frameskip_max, so the game runs at 60 ticks per second of real time while the renderer is the bottleneck;
 * if one tick costs more than 16.7 ms it stays at the cap). Host: SA2V_FRAMESKIP=N|auto, SA2V_FRAMESKIP_MAX=n,
 * SA2V_FRAMESKIP_LOG=file (one line per drawn stage/event frame), SA2V_FRAMESKIP_LOG_TICKS=1 (camera per tick),
 * SA2V_FRAMESKIP_SIM_DRAW_US=n (sleep n us per drawn frame: a slow renderer), SA2V_FRAMESKIP_HOLD_EDGES=0 (old edge
 * behaviour, for A/B tests), SA2V_FRAMESKIP_SCRIPT_STAGE=T (input-script clock = T s at the first stage frame).
 * Pad per tick (run.cfg pad_per_tick=1, default 0; docs/FIDELITY_TICK.md section 4; Vita build only, needs the
 * renamed copy fsk_77e780.o from tools/vita_fsk_obj.sh, compiled in with SA2V_HAVE_FSK_77E780): the game's pad update
 * 0x77E780 is wrapped. Every call (the once-per-frame one in 0x433EE0) first queues the Vita's buffered samples and
 * hands the game ONE sample (input/sa2v_padtick.c), and the 0x441BA0 wrapper calls 0x77E780 again before each tick
 * 2..N of a frame whose N this file set, so every tick gets its own sample and the game computes its own edges
 * (now ^ before) per tick: no repeated presses (replaces the edge hold-back below), taps shorter than a drawn frame
 * reach exactly one tick, presses land on the tick they happened. Surplus samples are folded (buttons OR-ed). The
 * frame poll does not know N yet: it predicts it (same rule as fsk_decide, no state change; 1 outside stage frames,
 * so menus/events fold everything into one sample); a wrong guess only shifts samples (counted: mispredicts).
 * Edge test (host): build/frameskip/run.sh e8fix 100 "<menu STARTs>,1050-1050.15:A" SA2V_UNPACED=1 SA2V_FRAMESKIP=8
 * SA2V_FRAMESKIP_LOG_TICKS=1 SA2V_FRAMESKIP_SCRIPT_STAGE=1000, then the P lines' act column (13 = homing attack). */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "../gxm/sa2v_pace.h"

#if defined(__arm__)
#  include "offsets_vita.h"
#  define N_ESP VITA_ESP
#  define N_EAX VITA_EAX
#  include <psp2/kernel/processmgr.h>
static uint64_t fsk_now_us(void) { return sceKernelGetProcessTimeWide(); }
#else
#  include "offsets_host.h"
#  define N_ESP HOST_ESP
#  define N_EAX HOST_EAX
#  include <time.h>
static uint64_t fsk_now_us(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
#endif

typedef uint8_t u8;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32u;
static inline uint32_t rd32(const u8 *p) { return *(const u32u *)p; }
static inline void wr32(u8 *p, uint32_t v) { *(u32u *)p = v; }

#define FSK_TICKS    0x01DEB50Cu   /* logic ticks to run this frame */
#define FSK_TICK     0x01DEB510u   /* current tick index in the loop */
#define FSK_RET_A    0x0043CF74u   /* return address of the call in 0x43CE20 (normal stage frame) */
#define FSK_RET_B    0x0043CC85u   /* return address of the call in 0x43CC20 */
#define FSK_EV_TICKS 0x01DEB514u   /* event (cutscene) frame 0x5FB270: object-list passes per drawn frame */
#define FSK_RET_EV   0x005FB2B5u   /* return address of its once-per-frame call (before its tick loop) */
#define FSK_PADS_RAW 0x01A52918u   /* ControllersRaw[4], 0x34 bytes each, written once per presented frame (0x77E780) */
#define FSK_PAD_SIZE 0x34u
#define FSK_PAD_EDGE 0x10u         /* +0x10 pressed edges, +0x14 released edges */

int sa2v_frameskip_mode = 0;       /* set by the app from run.cfg frameskip=N|auto before the game starts */
int sa2v_frameskip_max = 4;        /* auto: most ticks per drawn frame (bounds input lag and the catch-up burst) */
/* statistics (read by the app for its TICK/profile lines; reset whenever the app likes) */
uint32_t sa2v_frameskip_frames;    /* stage frames seen (drawn frames that ran the tick loop) */
uint32_t sa2v_frameskip_ticks;     /* logic ticks those frames ran */
uint32_t sa2v_frameskip_extra;     /* sum of (ticks - 1): game time gained over 1:1 (host input scripts use it) */
uint64_t sa2v_frameskip_logic_us;  /* sum of tick k-1 start -> tick k start inside frames of 2+ ticks: whole logic */
uint32_t sa2v_frameskip_logic_n;   /* ticks so measured; logic_us / logic_n = cost of one game tick (needs N >= 2) */
uint32_t sa2v_frameskip_hist[9];   /* how many frames ran 1..8 ticks ([0] unused, [8] = 8 or more) */

/* Event movies on the movie's clock (sa2v_fmvsync.h; run.cfg fmvsync=0 off / 1 on / 2 measure only; host SA2V_FMVSYNC=n,
 * SA2V_FMVSYNC_LOG=1 prints the FMVSYNC line to stderr once per second). The snapshot is written by the guest main
 * thread at every event frame and only read (printed) by the app's TICK thread: no guest pointers are followed there. */
#include "sa2v_fmvsync.h"
int sa2v_fmvsync = 1;   /* Jast 12-06: default on so intro movie audio/effects stay synced even without run.cfg fmvsync=1 */
static sa2v_fmvsync_st fmv_st;
extern int sa2v_fmv_audio __attribute__((weak));   /* sa2v_musiclat.c */
extern int sa2v_musiclat_audio(const char *src, uint64_t *t_req, uint64_t *t_out) __attribute__((weak));
static sa2v_fmvsong_st fmv_song;
static int32_t fmv_song_ms;   /* statistics: event time minus song time (ms, + = the effects lead) */
static uint64_t fsk_now_us(void);
typedef struct {
    uint32_t frames, movie, cri, cri0, ev_passes, ev_passes0, got, drop, changed;
    float evclock, evclock0;
} sa2v_fmvsync_snap_t;
static sa2v_fmvsync_snap_t fmv_snap;
uint32_t sa2v_fmvsync_movie_frames;   /* event frames with a movie alive whose pass count fmvsync=1 set */
uint32_t sa2v_fmvsync_changed;        /* ... of those, frames where it differed from the wall-clock choice */
static uint32_t fmv_event(const u8 *g, uint32_t n_wall) {
    const uint32_t movie = rd32(g + FMV_MOVIE_TASK) != 0, cri = rd32(g + FMV_CRI_VSYNC);
    const int was = fmv_st.active;
    const uint32_t cap = sa2v_frameskip_max < 4 ? 4u : (uint32_t)sa2v_frameskip_max;
    const uint32_t n_sync = sa2v_fmvsync_ticks(&fmv_st, (int)movie, cri, n_wall, cap);
    uint32_t n = FMV_PASSES_ON(sa2v_fmvsync) ? n_sync : n_wall;
    if (FMV_PASSES_ON(sa2v_fmvsync) && &sa2v_fmv_audio && sa2v_fmv_audio && sa2v_musiclat_audio) {
        uint64_t rq = 0, out = 0; const uint64_t now = fsk_now_us();
        if (!sa2v_musiclat_audio(FMV_SONG, &rq, &out)) rq = 0;
        const uint32_t k = sa2v_fmvsong_ticks(&fmv_song, (int)movie, now, rq, out);
        if (k) n = k;
        fmv_song_ms = k && out ? (int32_t)((int64_t)fmv_song.passes * 1000 / 60 - (int64_t)(now - out) / 1000) : 0;
    }
    sa2v_fmvsync_snap_t *f = &fmv_snap;
    float evc; memcpy(&evc, g + 0x01DB0EC0u, 4);
    f->frames++; f->movie = movie; f->cri = cri; f->evclock = evc;
    if (movie) {
        if (!was) { f->cri0 = cri; f->ev_passes0 = f->ev_passes; f->evclock0 = evc; }
        f->ev_passes += n;
        const uint32_t mgr = rd32(g + FMV_MGR), ply = mgr ? rd32(g + mgr + 8) : 0, h = ply ? rd32(g + ply + 0x6C) : 0;
        f->got = h ? rd32(g + h + 0xA0) : 0; f->drop = h ? rd32(g + h + 0xA8) : 0;
        if (FMV_PASSES_ON(sa2v_fmvsync) && was) { sa2v_fmvsync_movie_frames++; sa2v_fmvsync_changed += n != n_wall; }
    }
    return n;
}
/* CRI 60 Hz thread catch-up (fmvsync 1 or 3; sa2v_fmvsync.h): guest 0x7C5820 ("sleep to just past the next 1/60 s
 * boundary") wrapped. Only its call from the CRI tick loop 0x7C58B0 (return address 0x7C58C5) is changed: when the thread
 * is more than one tick behind the real 60 Hz schedule (it woke late), the call returns at once (EAX = 0 as Sleep's
 * result, plain ret) so the loop runs the missed tick now; otherwise the original sleeps. At most FMV_CRI_CATCHUP ticks
 * are caught up after one late wake-up (a longer stall drops the rest, counted). The translated original is linked as
 * fmv_7c5820 (host: build script rename; Vita: objcopy --redefine-sym sub_7c5820=fmv_7c5820). Only the CRI thread
 * calls it from that address, so the state needs no lock. */
#define FMV_CRI_RET      0x007C58C5u
#define FMV_CRI_CATCHUP  15
uint32_t sa2v_fmvsync_cri_caught, sa2v_fmvsync_cri_dropped;   /* ticks run without a sleep / dropped beyond the cap */
static uint64_t fmv_cri_t0, fmv_cri_done;
static void fsk_init(void);
static int fsk_inited;              /* (tentative; defined below) */
void *fmv_7c5820(void *state, uint32_t pc, void *memory);   /* the translated original (renamed) */
void *sub_7c5820(void *state, uint32_t pc, void *memory) {
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (!fsk_inited) fsk_init();
    if (FMV_CRI_ON(sa2v_fmvsync) && rd32(g + rd32(s + N_ESP)) == FMV_CRI_RET) {
        const uint64_t now = fsk_now_us();
        if (!fmv_cri_t0) { fmv_cri_t0 = now; fmv_cri_done = 0; }
        const uint64_t due = (now - fmv_cri_t0) * 60u / 1000000u;   /* 60 Hz ticks since the first call */
        if (fmv_cri_done + 1 < due) {
            if (due - fmv_cri_done > FMV_CRI_CATCHUP + 1) {
                sa2v_fmvsync_cri_dropped += (uint32_t)(due - fmv_cri_done - FMV_CRI_CATCHUP - 1);
                fmv_cri_done = due - FMV_CRI_CATCHUP - 1;
            }
            fmv_cri_done++; sa2v_fmvsync_cri_caught++;
            wr32(s + N_EAX, 0);
            wr32(s + N_ESP, rd32(s + N_ESP) + 4);                  /* plain ret, no arguments */
            return memory;
        }
        void *r = fmv_7c5820(state, pc, memory);
        fmv_cri_done++;
        return r;
    }
    return fmv_7c5820(state, pc, memory);
}

/* One line: CRI ticks and event passes since the movie started (same 60 Hz unit: equal = in step, as on the PC),
 * the movie's frames (delivered + dropped as late) and the event clock since the start. */
int sa2v_fmvsync_line(char *b, int size) {
    const sa2v_fmvsync_snap_t f = fmv_snap;
    return snprintf(b, (size_t)size, "FMVSYNC mode %d movie %u | cri ticks %u, event passes %u (drift %d) | video frames %u (got %u, dropped %u)"
                    " | event clock %.1f (since movie %.1f) | event frames %u, fmv frames %u changed %u | cri caught up %u dropped %u | song lead %d ms",
                    sa2v_fmvsync, f.movie, f.cri - f.cri0, f.ev_passes - f.ev_passes0,
                    (int)((f.ev_passes - f.ev_passes0) - (f.cri - f.cri0)), f.got + f.drop, f.got, f.drop,
                    (double)f.evclock, (double)(f.evclock - f.evclock0), f.frames, sa2v_fmvsync_movie_frames, sa2v_fmvsync_changed,
                    sa2v_fmvsync_cri_caught, sa2v_fmvsync_cri_dropped, (int)fmv_song_ms);
}

static uint64_t fsk_last_us;       /* time of the previous frame's first tick */
static uint64_t fsk_tick_us;       /* time of the previous tick start (inside a frame) */
static double fsk_acc;             /* auto: ticks owed */
static int fsk_inited;
static int fsk_hold = 1;           /* host research: SA2V_FRAMESKIP_HOLD_EDGES=0 restores the old (buggy) behaviour */
static int fsk_multi;              /* this stage frame runs N >= 2 ticks set by this file: ticks 2..N get no new edges */
uint32_t sa2v_frameskip_edges_held; /* statistics: ticks 2..N whose pad edges were held back (any pad had one) */
#if !defined(__arm__)
static FILE *fsk_log;
extern unsigned g_frames_presented(void);   /* host harness (tools/x87sem/glue/test_glue.c) */
#endif

void *fsk_441ba0(void *state, uint32_t pc, void *memory);   /* the translated original (renamed) */

/* Mech node positions under frameskip (2026-11-12, Jast: the mech lock-on laser "lags when moving fast, clips through the
 * player, out of position"). The walkers' draw callbacks (MechEggmanDrawCallBack 0x744020, MechTails 0x747940, Chao
 * Walker 0x745CC0, Dark Chao Walker 0x746B00; VERIFIED by disassembly) store world-space node positions (njCalcPoint
 * 0x426CC0 -> CharObj2 +0x1E8..+0x260, +0x3F4, +0x400) and directions (njCalcVector 0x4273B0 -> +0x26C..+0x2FC, +0x40C,
 * +0x418, +0x438) while the mech model is drawn: the gun the laser and the muzzle effects start from (e.g. +0x230 read by
 * 0x759260 / 0x7593B0). The game refreshes them only in its display pass. At one tick per frame they are one tick old
 * (the PC); with N ticks per drawn frame they stay N ticks old, so the beam starts where the gun was up to N ticks ago:
 * behind / inside the mech when it moves and off to the side when it turns. Fix: before ticks 2..N of a stage frame, move
 * the stored points and directions rigidly with the mech's body since the previous tick (position delta + yaw delta;
 * model matrix 0x7444F0 = T(pos) Rz Rx Ry(0x8000 - rot.y), njRotateY 0x4275B0 post-multiplies [[c,0,s],[0,1,0],[-s,0,c]],
 * tilt deltas ignored). They are then one tick old again, as on the PC; the next display pass overwrites them with the
 * exact values. run.cfg mech_pose_fix=0 turns it off. */
int sa2v_mech_pose_fix = 1;
uint32_t sa2v_mech_pose_moves;        /* statistics: ticks on which a mech's stored nodes were moved */
#define MP_CO2   0x01DE9600u          /* MainCharObj2[8] (CharObj2Base *): +1 CharID */
#define MP_D1    0x01DEA6C0u          /* MainCharObj1[8] (EntityData1 *): +0xC rot.y (BAMS), +0x14 position */
static const uint16_t mp_pts[] = {0x1E8, 0x200, 0x20C, 0x218, 0x230, 0x23C, 0x248, 0x254, 0x260, 0x3F4, 0x400};
static const uint16_t mp_vecs[] = {0x26C, 0x29C, 0x2A8, 0x2B4, 0x2CC, 0x2D8, 0x2E4, 0x2F0, 0x2FC, 0x40C, 0x418, 0x438};
static struct { uint32_t co2, d1; int32_t yaw; float pos[3]; } mp_last[2];
static int mp_armed;   /* a stage tick ran since the last pre-display move */
static int mp_is_mech(unsigned id) { return id == 6u || id == 7u || id == 13u || id == 14u; }
/* Every other player character (audit 2026-11-17, Jast: "a lag with some effects" with frameskip): the node callbacks of the Sonic family
 * (0x71E..0x71F: Sonic, Shadow, Amy, Metal Sonic, the Super forms), the Knuckles family (0x72E..0x731: Knuckles, Rouge, Tikal, Chaos) and
 * on-foot Tails / Eggman (0x73E) all store the same seven world points (njCalcPoint 0x426CC0 -> CharObj2 +0x1E8 .. +0x230, step 12) and nine
 * directions (njCalcVector 0x4273B0 -> +0x26C .. +0x2CC), VERIFIED by a scan of every call site in 0x716000..0x74E000. Effects start from them
 * (Chaos' water, the kick sparkles 0x75C620, Sonic's / Shadow's hand and foot effects ...). They move with the body like the walkers'. */
static const uint16_t mp_pts_char[] = {0x1E8, 0x1F4, 0x200, 0x20C, 0x218, 0x224, 0x230};
static const uint16_t mp_vecs_char[] = {0x26C, 0x278, 0x284, 0x290, 0x29C, 0x2A8, 0x2B4, 0x2C0, 0x2CC};
static int mp_kind(const u8 *g, uint32_t co2) {
    if (mp_is_mech(g[co2 + 1u])) return 1;
    const unsigned c2 = g[co2 + 3u];
    return c2 <= 16u && c2 != 6u && c2 != 7u && c2 != 13u && c2 != 14u ? 2 : 0;   /* the walkers' CharID2 values have their own layout */
}
static void mech_pose_tick(u8 *g, uint32_t tick) {
    for (unsigned i = 0; i < 2; i++) {
        const uint32_t co2 = rd32(g + MP_CO2 + 4u * i), d1 = rd32(g + MP_D1 + 4u * i);
        const int kind = co2 && d1 ? mp_kind(g, co2) : 0;
        if (!kind) { mp_last[i].co2 = 0; continue; }
        const uint16_t *pts = kind == 1 ? mp_pts : mp_pts_char, *vecs = kind == 1 ? mp_vecs : mp_vecs_char;
        const unsigned npts = kind == 1 ? sizeof mp_pts / sizeof mp_pts[0] : sizeof mp_pts_char / sizeof mp_pts_char[0];
        const unsigned nvecs = kind == 1 ? sizeof mp_vecs / sizeof mp_vecs[0] : sizeof mp_vecs_char / sizeof mp_vecs_char[0];
        float pos[3]; memcpy(pos, g + d1 + 0x14u, 12);
        const int32_t yaw = (int32_t)rd32(g + d1 + 0x0Cu);
        if (tick != 0 && mp_last[i].co2 == co2 && mp_last[i].d1 == d1) {
            const float dx = pos[0] - mp_last[i].pos[0], dy = pos[1] - mp_last[i].pos[1], dz = pos[2] - mp_last[i].pos[2];
            /* model yaw is 0x8000 - rot.y: its change is last - now (BAMS, wrapped) */
            const int16_t dyaw = (int16_t)(uint16_t)((uint32_t)mp_last[i].yaw - (uint32_t)yaw);
            if (dx*dx + dy*dy + dz*dz < 400.0f * 400.0f && (dx != 0.0f || dy != 0.0f || dz != 0.0f || dyaw != 0)) {
                const float a = (float)dyaw * (6.28318530718f / 65536.0f), c = cosf(a), s = sinf(a);
                for (unsigned k = 0; k < npts; k++) {
                    u8 *q = g + co2 + pts[k]; float v[3]; memcpy(v, q, 12);
                    const float rx = v[0] - mp_last[i].pos[0], rz = v[2] - mp_last[i].pos[2];
                    v[0] = pos[0] + c * rx + s * rz;
                    v[1] = v[1] + dy;
                    v[2] = pos[2] - s * rx + c * rz;
                    memcpy(q, v, 12);
                }
                if (dyaw != 0) for (unsigned k = 0; k < nvecs; k++) {
                    u8 *q = g + co2 + vecs[k]; float v[3]; memcpy(v, q, 12);
                    const float x = v[0], z = v[2];
                    v[0] = c * x + s * z; v[2] = -s * x + c * z;
                    memcpy(q, v, 12);
                }
                sa2v_mech_pose_moves++;
            }
        }
        mp_last[i].co2 = co2; mp_last[i].d1 = d1; mp_last[i].yaw = yaw; memcpy(mp_last[i].pos, pos, 12);
    }
}

/* Before the display pass (sa2v_cpu_sections.c display wrappers): the stored points take the last tick's movement too. The hook above
 * moves them at the START of ticks 2..N, so at the display they still lacked tick N's movement: an effect drawn before its character's own
 * display (which rewrites them exactly) started one tick behind the body (the mech lock-on beam, Chaos' water, Jast 2026-11-17). Idempotent
 * (a second display pass of the frame moves by zero); mech_pose_fix=0 turns both off. */
void sa2v_pose_pre_display(void *memory) {
    if (!sa2v_mech_pose_fix || sa2v_frameskip_mode == 0 || sa2v_frameskip_mode == 1 || !mp_armed) return;   /* only after stage ticks (not events) */
    mp_armed = 0;
    mech_pose_tick((u8 *)memory, 1u);
}

extern int sa2v_pad_per_tick;       /* run.cfg pad_per_tick=1: one pad sample per logic tick (input/sa2v_padtick.c) */
uint32_t sa2v_pad_frame_down0;      /* pad_per_tick: ControllersRaw[0] pressed edges OR-ed over this frame's polls
                                     * (native menus that read the raw edges once per drawn frame: sa2v_skinmenu.c) */
#if defined(SA2V_HAVE_FSK_77E780)
#  include "sa2v_padtick.h"
#  include "sa2v_guestcall.h"
const int sa2v_padtick_available = 1;
uint32_t sa2v_padtick_frame_polls;  /* game pad polls from the game itself (0x433EE0: one per presented frame) */
uint32_t sa2v_padtick_tick_polls;   /* extra polls before ticks 2..N */
uint32_t sa2v_padtick_carried;      /* samples still queued at a frame poll (a prediction was too high) */
uint32_t sa2v_padtick_mispredict;   /* stage frames whose tick count differed from the frame poll's guess */
static int pt_rerun, pt_frame, pt_stage_last;   /* in a rerun; this frame reruns; the previous frame was a stage frame */
static unsigned pt_left, pt_n, pt_pred;
static uint32_t fsk_predict(uint64_t now);
void *fsk_77e780(void *state, uint32_t pc, void *memory);   /* the translated original (renamed) */
/* guest 0x0077E780 (pad update: prev = cur, poll the devices, edges): hand the game one sample per call */
void *sub_77e780(void *state, uint32_t pc, void *memory) {
    if (!sa2v_pad_per_tick) return fsk_77e780(state, pc, memory);
    u8 *g = (u8 *)memory;
    unsigned left;
    if (pt_rerun) { left = pt_left; sa2v_padtick_tick_polls++; }
    else {
        sa2v_padtick_frame_polls++;
        sa2v_padtick_carried += sa2v_padtick_g.n;
        pt_pred = pt_stage_last ? fsk_predict(fsk_now_us()) : 1u;
        pt_stage_last = 0;
        left = pt_pred - 1u;
        sa2v_pad_frame_down0 = 0;
    }
    sa2v_pad_platform_drain(&sa2v_padtick_g);
    sa2v_pad o; sa2v_padtick_deliver(&sa2v_padtick_g, left, &o);   /* platform read answers it (sa2v_pad_vita.c) */
    void *r = fsk_77e780(state, pc, memory);
    sa2v_pad_frame_down0 |= rd32(g + FSK_PADS_RAW + FSK_PAD_EDGE);
    return r;
}
#else
const int sa2v_padtick_available = 0;
#endif
#if !defined(__arm__)
/* research (SA2V_FRAMESKIP_LOG_TICKS=1): after each stage tick's Control: what that tick's objects will read. P lines:
 * FrameCount, tick index, held back (1 = edges withheld this tick), raw pressed, copy pressed/held (0x1DEFC10/08), A
 * pressed flag 0x1DEFB80, player 1 action byte (EntityData1 +0; 6 jump, 13 homing attack / air dash) and position. */
static void fsk_log_tick(u8 *g, int held_back) {
    const uint32_t mc = rd32(g + 0x01DEA6E0u), d1 = mc ? rd32(g + mc + 0x34) : 0;
    float p[3] = {0, 0, 0}; if (d1) memcpy(p, g + d1 + 0x14, 12);
    fprintf(fsk_log, "P %u %u %d raw %x copy %x held %x apress %u act %d pos %.3f %.3f %.3f\n", rd32(g + 0x0174B03Cu),
            rd32(g + FSK_TICK), held_back, rd32(g + FSK_PADS_RAW + FSK_PAD_EDGE), rd32(g + 0x01DEFC10u),
            rd32(g + 0x01DEFC08u), g[0x01DEFB80u], d1 ? (int)g[d1] : -1, p[0], p[1], p[2]);
}
#endif

static void fsk_init(void) {
    fsk_inited = 1;
#if !defined(__arm__)
    const char *m = getenv("SA2V_FRAMESKIP");
    if (m) sa2v_frameskip_mode = (!strcmp(m, "auto") || !strcmp(m, "-1")) ? -1 : atoi(m);
    if (getenv("SA2V_FRAMESKIP_HOLD_EDGES")) fsk_hold = atoi(getenv("SA2V_FRAMESKIP_HOLD_EDGES"));
    if (getenv("SA2V_FRAMESKIP_MAX")) sa2v_frameskip_max = atoi(getenv("SA2V_FRAMESKIP_MAX"));
    if (getenv("SA2V_FMVSYNC")) sa2v_fmvsync = atoi(getenv("SA2V_FMVSYNC"));
    if (getenv("SA2V_FRAMESKIP_LOG")) {
        fsk_log = fopen(getenv("SA2V_FRAMESKIP_LOG"), "w");
        if (fsk_log) fprintf(fsk_log, "# kind(S stage, E event) frame ticks dt_us acc state FrameCount FrameCountIngame evtime px py pz evstate presents"
                             " | now_us cri_vsync movie_frames movie_info[0..7]\n");
    }
#endif
    if (sa2v_frameskip_max < 1) sa2v_frameskip_max = 1;
    if (sa2v_frameskip_max > 8) sa2v_frameskip_max = 8;
}

static uint32_t fsk_decide(uint64_t now, int ev) {
    const int mode = sa2v_frameskip_mode;
    uint32_t n = 1;
    if (mode >= 2) n = (uint32_t)(mode > 8 ? 8 : mode);
    else if (mode < 0) {
        const uint64_t dt = fsk_last_us ? now - fsk_last_us : 16667u;
        if (sa2v_pace_on && !ev) {                     /* stage frames only (cutscenes keep the real-time rule: audio sync); vblank-locked pacing (sa2v_pace.h): n ticks AND n vblanks, n changes slowly */
            if (dt > 250000u) sa2v_pace_st.jsum = 0;   /* loading / pause: no catch-up */
            int k = pace_frame_ticks(&sa2v_pace_st);
            if (k > sa2v_frameskip_max) k = sa2v_frameskip_max;
            sa2v_pace_mail_n = (uint32_t)pace_frame_n(&sa2v_pace_st); sa2v_pace_mail_ticks = (uint32_t)k;
            sa2v_pace_mail_start = (uint32_t)now;
            fsk_acc = 0.0;
            return (uint32_t)k;
        }
        if (dt > 250000u) fsk_acc = 1.0;               /* a pause outside the loop (loading, menu): no catch-up */
        else fsk_acc += (double)dt * (60.0 / 1e6);
        int k = (int)fsk_acc;
        if (k < 1) k = 1;
        if (k > sa2v_frameskip_max) k = sa2v_frameskip_max;
        fsk_acc -= k;
        if (fsk_acc > sa2v_frameskip_max) fsk_acc = sa2v_frameskip_max;   /* never build up a debt */
        if (fsk_acc < -1.0) fsk_acc = -1.0;            /* running faster than 60 Hz: wait at most one frame */
        n = (uint32_t)k;
        if (!ev) { sa2v_pace_mail_n = 0; sa2v_pace_mail_ticks = n; sa2v_pace_mail_start = (uint32_t)now; }   /* statistics only: no hold */
    }
    if (mode >= 2 && !ev) { sa2v_pace_mail_n = 0; sa2v_pace_mail_ticks = n; sa2v_pace_mail_start = (uint32_t)now; }   /* statistics only */
    return n;
}

#if defined(SA2V_HAVE_FSK_77E780)
/* fsk_decide's answer if the frame started now, without changing its state (the pad poll runs before tick 1) */
static uint32_t fsk_predict(uint64_t now) {
    const int mode = sa2v_frameskip_mode;
    if (mode >= 2) return (uint32_t)(mode > 8 ? 8 : mode);
    if (mode >= 0) return 1;
    const uint64_t dt = fsk_last_us ? now - fsk_last_us : 16667u;
    if (dt > 250000u) return 1;
    if (sa2v_pace_on) { int q = pace_frame_ticks(&sa2v_pace_st); return (uint32_t)(q > sa2v_frameskip_max ? sa2v_frameskip_max : q); }
    int k = (int)(fsk_acc + (double)dt * (60.0 / 1e6));
    if (k < 1) k = 1;
    if (k > sa2v_frameskip_max) k = sa2v_frameskip_max;
    return (uint32_t)k;
}
#endif

/* ---- Sound update once per logic tick (run.cfg snd_tick, default 1). Jast 2026-12-19: "At high speeds it seems like some sound effects play
 * then are becoming silent part way through or just silent from the start".
 * VERIFIED objdump of the Steam exe: the sound update 0x438750 runs once per presented frame (0x433EE0), i.e. once per logic tick in the original
 * game. It is what (a) starts a requested clip, (b) counts a slot's timer down (PlaySound 0x437260 gives every one-shot 0x78 = 120 updates, then
 * the slot is stopped and freed at 0x438A5D), (c) computes the Doppler pitch from the distance change since the previous update (0x438530, x20,
 * +-6144). The allocator 0x436AD0 has 32 general slots: none free = the new sound takes a slot of lower / equal priority (that sound is cut) or is
 * refused (never heard). With N logic ticks per drawn frame (frameskip, whenever the frame rate dips, which is where the player is fastest and
 * the most sounds are requested) the update ran N times less often than the requests came: slots stayed held N times longer in game time, so the
 * pool ran out N times sooner, and the Doppler step was N times too large. Fix: before each of the ticks 2..N the update is called as well, so
 * it runs once per tick again, in the game's own order (update, tick, update, tick). Nothing changes at one tick per frame. ---- */
int sa2v_snd_tick = 1;
int sa2v_snd_tick_log;          /* run.cfg snd_tick_log=1: one SNDPOOL line per 600 drawn stage frames */
unsigned sa2v_snd_tick_runs;
extern unsigned sa2v_snd_alloc_n __attribute__((weak));
extern unsigned sa2v_snd_alloc_refused __attribute__((weak));
extern void sa2v_gfxdiag_log_line(const char *line) __attribute__((weak));
static __attribute__((unused)) void snd_pool_probe(const u8 *g, int first_tick) {
    static struct { uint32_t id, key; uint16_t timer; } prev[32];
    static unsigned frames, ticks, busy_sum, busy_max, full, replaced, a0, r0, x0;
    const uint32_t base = rd32(g + 0x01A55874u);
    ticks++;
    if (!first_tick || !base) return;
    unsigned busy = 0;
    for (unsigned i = 0; i < 32u; i++) {
        const u8 *sl = g + base + 0x10u + i * 0x30u;
        const uint32_t id = rd32(sl + 0x14), key = rd32(sl + 0x10); uint16_t tm; memcpy(&tm, sl + 0xC, 2);
        if ((int32_t)id >= 0) busy++;
        /* a slot that still had more than 8 updates to run now holds another sound: cut short (taken by the allocator, or stopped and reused) */
        if ((int32_t)prev[i].id >= 0 && prev[i].timer > 8u && prev[i].timer != 0xFFFFu && (int32_t)id >= 0 && (id != prev[i].id || key != prev[i].key)) replaced++;
        prev[i].id = id; prev[i].key = key; prev[i].timer = tm;
    }
    frames++; busy_sum += busy; if (busy > busy_max) busy_max = busy; if (busy >= 32u) full++;
    if (frames >= 600u) {
        char line[240];
        snprintf(line, sizeof line, "SNDPOOL snd_tick %d: %u frames %u ticks | busy slots avg %.1f max %u, pool full in %u frames | requests %u refused %u, cut short %u | extra updates %u",
                 sa2v_snd_tick, frames, ticks, (double)busy_sum / frames, busy_max, full, (&sa2v_snd_alloc_n ? sa2v_snd_alloc_n : 0u) - a0, (&sa2v_snd_alloc_refused ? sa2v_snd_alloc_refused : 0u) - r0, replaced, sa2v_snd_tick_runs - x0);
        if (sa2v_gfxdiag_log_line) sa2v_gfxdiag_log_line(line);
        frames = ticks = busy_sum = busy_max = full = replaced = 0; a0 = &sa2v_snd_alloc_n ? sa2v_snd_alloc_n : 0u; r0 = &sa2v_snd_alloc_refused ? sa2v_snd_alloc_refused : 0u; x0 = sa2v_snd_tick_runs;
    }
}

/* guest 0x00441BA0 (pad update, called at the start of every logic tick and from menus/events): unchanged
 * behaviour; only the tick count of the current stage frame is set before it runs. */
#ifdef SA2V_TICKPROF   /* diagnostic build (sa2v_tickprof.c): the pad update's own time, and the tick-begin stamp below */
#include "sa2v_tickprof.h"
static void *sub_441ba0_impl(void *state, uint32_t pc, void *memory);
void *sub_441ba0(void *state, uint32_t pc, void *memory) {
    void *r = sub_441ba0_impl(state, pc, memory);
    if (sa2v_tickprof) sa2v_tp_pad_done();
    return r;
}
static void *sub_441ba0_impl(void *state, uint32_t pc, void *memory) {
#else
void *sub_441ba0(void *state, uint32_t pc, void *memory) {
#endif
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    const uint32_t ret = rd32(g + rd32(s + N_ESP));
    const int ev = ret == FSK_RET_EV;
    if (ret == FSK_RET_A || ret == FSK_RET_B || ev) {
        if (!fsk_inited) fsk_init();
        const uint64_t now = fsk_now_us();
        if (ev || rd32(g + FSK_TICK) == 0) {           /* first tick of a drawn frame */
            const uint64_t dt = fsk_last_us ? now - fsk_last_us : 0; (void)dt;
            uint32_t n = fsk_decide(now, ev);
            if (ev && sa2v_fmvsync) n = fmv_event(g, n);
            const uint32_t var = ev ? FSK_EV_TICKS : FSK_TICKS;
            if (sa2v_frameskip_mode != 0 || (ev && sa2v_fmvsync)) wr32(g + var, n);
            const uint32_t ran = rd32(g + var);
            if (!ev) fsk_multi = fsk_hold && sa2v_frameskip_mode != 0 && sa2v_frameskip_mode != 1 && n >= 2;
#if defined(SA2V_HAVE_FSK_77E780)
            if (!ev && sa2v_pad_per_tick && sa2v_frameskip_mode != 0 && sa2v_frameskip_mode != 1) {
                pt_stage_last = 1;               /* the next frame poll predicts this kind of frame */
                pt_frame = n >= 2; pt_n = n;
                if (n != pt_pred) sa2v_padtick_mispredict++;
                fsk_multi = 0;                   /* every tick polls the pad itself: no edges to hold back */
            } else if (!ev) pt_frame = 0;
#endif
            sa2v_frameskip_frames++; sa2v_frameskip_ticks += ran; sa2v_frameskip_extra += ran - 1;
            sa2v_frameskip_hist[ran >= 8 ? 8 : ran]++;
#if !defined(__arm__)
            if (fsk_log) {
                const uint32_t mc = rd32(g + 0x01DEA6E0u), d1 = mc ? rd32(g + mc + 0x34) : 0;
                float p[3] = {0, 0, 0}, evt; if (d1) memcpy(p, g + d1 + 0x14, 12);
                memcpy(&evt, g + 0x01DB0EC0u, 4);
                fprintf(fsk_log, "%c %u %u %llu %.3f %u %u %u %.3f %.3f %.3f %.3f %u %u", ev ? 'E' : 'S', sa2v_frameskip_frames, ran,
                        (unsigned long long)dt, fsk_acc, rd32(g + 0x0174B040u), rd32(g + 0x0174B03Cu),
                        rd32(g + 0x0174B038u), evt, p[0], p[1], p[2], rd32(g + 0x01A283FCu), g_frames_presented());
                {   /* research (de26fmvsync): CRI vsync count [0x17523AC], movie player [[0x1A557B8]+8] frames got +0x13C, frame info +0x70 */
                    const uint32_t mgr = rd32(g + 0x01A557B8u), ply = mgr ? rd32(g + mgr + 8) : 0;
                    fprintf(fsk_log, "  | %llu %u %u", (unsigned long long)now, rd32(g + 0x017523ACu), ply ? rd32(g + ply + 0x13C) : 0);
                    for (int i = 0; i < 8; i++) fprintf(fsk_log, " %x", ply ? rd32(g + ply + 0x70 + 4 * i) : 0);
                    fputc('\n', fsk_log);
                }
            }
#endif
            fsk_last_us = now;
#if !defined(__arm__)
            {   /* host: SA2V_FMVSYNC_LOG=1, one FMVSYNC line per second of real time (event frames only) */
                static uint64_t fmv_next; static int fmv_on = -1;
                if (fmv_on < 0) fmv_on = getenv("SA2V_FMVSYNC_LOG") && atoi(getenv("SA2V_FMVSYNC_LOG"));
                if (fmv_on && ev && sa2v_fmvsync && now >= fmv_next) {
                    char line[400]; sa2v_fmvsync_line(line, sizeof line);
                    fprintf(stderr, "%s | presents %u wall %.2f\n", line, g_frames_presented(), now / 1e6);
                    fmv_next = now + 1000000u;
                }
            }
            /* research: SA2V_FRAMESKIP_SCRIPT_STAGE=T moves the input-script clock (presents + extra, test_glue) to T s
             * at the first stage frame, so scripted presses land at the same stage time in every run and mode */
            static int script_set; const char *st = getenv("SA2V_FRAMESKIP_SCRIPT_STAGE");
            if (st && !ev && !script_set) {
                script_set = 1;
                const uint32_t want = (uint32_t)(atof(st) * 60.0), pres = g_frames_presented();
                if (want > pres) sa2v_frameskip_extra = want - pres;
            }
            /* research: SA2V_FRAMESKIP_SIM_DRAW_US=n sleeps n us per drawn stage/event frame (a slow renderer, like
             * the Vita's), so auto mode can be checked on the Mac. Event frames count only while the event plays. */
            static long sim = -1; if (sim < 0) sim = getenv("SA2V_FRAMESKIP_SIM_DRAW_US") ? atol(getenv("SA2V_FRAMESKIP_SIM_DRAW_US")) : 0;
            if (sim > 0 && (!ev || rd32(g + 0x01A283FCu) == 3)) {
                struct timespec ts = {sim / 1000000, (sim % 1000000) * 1000}; nanosleep(&ts, NULL);
            }
#endif
        } else if (!ev) {
            sa2v_frameskip_logic_us += now - fsk_tick_us;   /* one whole tick (tick k-1 start -> tick k start) */
            pace_tick_cost(&sa2v_pace_st, (double)(now - fsk_tick_us));
            sa2v_frameskip_logic_n++;
        }
        fsk_tick_us = now;
        if (!ev && sa2v_mech_pose_fix && sa2v_frameskip_mode != 0 && sa2v_frameskip_mode != 1) { mech_pose_tick(g, rd32(g + FSK_TICK)); mp_armed = 1; }
#ifdef SA2V_TICKPROF
        if (!ev && sa2v_tickprof) sa2v_tp_tick_begin(rd32(g + FSK_TICK));   /* tick k of this stage frame starts here */
#endif
#if !defined(__arm__)
        if (fsk_log && !ev && getenv("SA2V_FRAMESKIP_LOG_TICKS")) {   /* research: camera state at every tick start */
            const uint32_t cam = rd32(g + 0x01DD92B0u);
            float cp[3] = {0, 0, 0}; if (cam) memcpy(cp, g + cam + 0x14, 12);
            fprintf(fsk_log, "T %u %u camrot %d %d %d campos %.3f %.3f %.3f\n", rd32(g + 0x0174B03Cu), rd32(g + FSK_TICK),
                    cam ? (int)rd32(g + cam + 0x8) : 0, cam ? (int)rd32(g + cam + 0xC) : 0, cam ? (int)rd32(g + cam + 0x10) : 0,
                    cp[0], cp[1], cp[2]);
        }
#endif
#if defined(SA2V_HAVE_FSK_77E780)
        if (!ev && sa2v_snd_tick_log) snd_pool_probe(g, rd32(g + FSK_TICK) == 0);
        if (!ev && sa2v_snd_tick && sa2v_frameskip_mode != 0 && sa2v_frameskip_mode != 1 && rd32(g + FSK_TICK) != 0) {
            /* tick 2..N: the game's sound update first, as before every tick of the original game (see sa2v_snd_tick above) */
            sa2v_snd_tick_runs++;
            gc_call(state, 0x00438750u, NULL, 0, NULL);
        }
        if (!ev && pt_frame && rd32(g + FSK_TICK) != 0) {
            /* tick 2..N: poll the pad again (0x77E780 through the table = the wrapper above), one sample per tick */
            const uint32_t t = rd32(g + FSK_TICK);
            pt_left = t + 1u < pt_n ? pt_n - 1u - t : 0u;
            pt_rerun = 1; gc_call(state, 0x0077E780u, NULL, 0, NULL); pt_rerun = 0;
        }
#endif
        if (!ev && fsk_multi && rd32(g + FSK_TICK) != 0) {
            /* ticks 2..N: this frame's edges were already delivered by tick 1 (the pads are only polled again at
             * the next presented frame); hold them back for this copy, then restore the raw structs */
            uint32_t keep[4][2]; int any = 0;
            for (int i = 0; i < 4; i++) {
                u8 *e = g + FSK_PADS_RAW + (uint32_t)i * FSK_PAD_SIZE + FSK_PAD_EDGE;
                keep[i][0] = rd32(e); keep[i][1] = rd32(e + 4);
                any |= (keep[i][0] | keep[i][1]) != 0;
                wr32(e, 0); wr32(e + 4, 0);
            }
            sa2v_frameskip_edges_held += any;
            void *r = fsk_441ba0(state, pc, memory);
            for (int i = 0; i < 4; i++) {
                u8 *e = g + FSK_PADS_RAW + (uint32_t)i * FSK_PAD_SIZE + FSK_PAD_EDGE;
                wr32(e, keep[i][0]); wr32(e + 4, keep[i][1]);
            }
#if !defined(__arm__)
            if (fsk_log && getenv("SA2V_FRAMESKIP_LOG_TICKS")) fsk_log_tick(g, 1);
#endif
            return r;
        }
    }
    void *r = fsk_441ba0(state, pc, memory);
#if !defined(__arm__)
    if ((ret == FSK_RET_A || ret == FSK_RET_B) && fsk_log && getenv("SA2V_FRAMESKIP_LOG_TICKS")) fsk_log_tick(g, 0);
#endif
    return r;
}

/* ---- laser_trace (TEST ONLY, run.cfg laser_trace=N, default 0; Jast 2026-11-17: "Gamma's laser lags behind him and clips through his laser
 * pointer; other mechs too when moving"). The lock-on beam display 0x7593B0 and the muzzle display 0x759260 copy the gun point CharObj2 +0x230
 * at draw time (0x75945C / 0x75927B, VERIFIED); the walker display's node callback writes it. In the PC order the walker display runs first
 * in the frame, so the beam cannot lag; this logs N lines (LSRTRACE: FrameCount, tick, which display, body position, gun point) so a Vita
 * capture shows the real order and how far the point is from the body when the beam is drawn. ---- */
/* Issue N (Jast pt118: the red beam still lags on every mech). Host evidence 2026-11-19 (Mission Street as Tails, frameskip 2, B held;
 * build/hudhide/lsr2.log, host-only wrap of the line-buffer push 0x44B770): the red lock-on beam is NOT the 0x7593B0 sprite but a trail of
 * up to six short-lived segment tasks (main 0x75D9F0 in task list 2, created per tick by 0x75DCAD; display 0x75DD40 pushes its two points
 * +4 / +10h and colour +1Ch into line buffer type 2, drawn by 0x44B310 / 0x77FF90 as an UP line list, colours ff00000a .. ff030312). Each
 * segment starts at the walker's muzzle node CharObj2 +0x254 (not +0x230, which is the body centre + 11.65 y) as stored when it was spawned.
 * Measured: the newest segment is 0.8..1.0 units behind the current +0x254 at a body step of 1.6..2.1 per drawn frame (2 ticks), i.e. one
 * tick behind, which is the PC's own one-tick lag (spawned in a main from the node written by the previous display). No extra frameskip lag
 * on the host. laser_trace=N (TEST ONLY) now logs N FRAMES: every segment display (start, end, colour) and the walker display, each with the
 * muzzle node +0x254, the body and the frame's tick, so a Vita capture shows whether the Vita adds a lag the host does not have. */
int sa2v_laser_trace;
extern void sa2v_gfxdiag_log_line(const char *line) __attribute__((weak));
static void laser_trace_line(u8 *g, const char *who, const float *seg, uint32_t col) {
    static uint32_t last_fc = ~0u;
    const uint32_t fc = rd32(g + 0x0174B03Cu);
    if (fc != last_fc) { last_fc = fc; if (--sa2v_laser_trace < 0) { sa2v_laser_trace = 0; return; } }
    const uint32_t co2 = rd32(g + 0x01DE9600u), d1 = rd32(g + 0x01DEA6C0u);
    if (!co2 || !d1) return;
    float gp[3], bp[3]; memcpy(gp, g + co2 + 0x254u, 12); memcpy(bp, g + d1 + 0x14u, 12);
    char m[256];
    if (seg) snprintf(m, sizeof m, "LSRTRACE f=%u tick=%u %s col %08x start %.2f %.2f %.2f end %.2f %.2f %.2f muzzle %.2f %.2f %.2f body %.2f %.2f %.2f", fc,
                      rd32(g + FSK_TICK), who, col, (double)seg[0], (double)seg[1], (double)seg[2], (double)seg[3], (double)seg[4], (double)seg[5],
                      (double)gp[0], (double)gp[1], (double)gp[2], (double)bp[0], (double)bp[1], (double)bp[2]);
    else snprintf(m, sizeof m, "LSRTRACE f=%u tick=%u %s muzzle %.2f %.2f %.2f body %.2f %.2f %.2f", fc, rd32(g + FSK_TICK), who,
                  (double)gp[0], (double)gp[1], (double)gp[2], (double)bp[0], (double)bp[1], (double)bp[2]);
    if (sa2v_gfxdiag_log_line) sa2v_gfxdiag_log_line(m); else puts(m);
}
void sa2v_laser_trace_note(u8 *g, const char *who) {
    if (sa2v_laser_trace <= 0) return;
    laser_trace_line(g, who, NULL, 0);
}
#if defined(__arm__)
void *__real_sub_7593b0(void *state, uint32_t pc, void *memory);
void *__real_sub_759260(void *state, uint32_t pc, void *memory);
void *__wrap_sub_7593b0(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_laser_trace > 0, 0)) sa2v_laser_trace_note((u8 *)memory, "lockon-display");
    return __real_sub_7593b0(state, pc, memory);
}
void *__wrap_sub_759260(void *state, uint32_t pc, void *memory) {
    if (__builtin_expect(sa2v_laser_trace > 0, 0)) sa2v_laser_trace_note((u8 *)memory, "muzzle-display");
    return __real_sub_759260(state, pc, memory);
}
void *__real_sub_75dd40(void *state, uint32_t pc, void *memory);
void *__wrap_sub_75dd40(void *state, uint32_t pc, void *memory) {   /* the red beam's segment display (issue N): task [esp+4], data [task+40h] */
    if (__builtin_expect(sa2v_laser_trace > 0, 0)) {
        u8 *g = (u8 *)memory; const uint32_t sp = rd32((u8 *)state + VITA_ESP), task = rd32(g + sp + 4u), data = task ? rd32(g + task + 0x40u) : 0;
        if (data) { float seg[6]; memcpy(seg, g + data + 4u, 24); laser_trace_line(g, "segment", seg, rd32(g + data + 0x1Cu)); }
    }
    return __real_sub_75dd40(state, pc, memory);
}
#endif
