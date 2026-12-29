/* sa2v_stageshot.h: frame-exact capture of a stage entry / mini-event (test aid; sa2v_stageshot.c).
 *
 * run.cfg (Vita) / env (host):
 *   shot_burst_stage=N   save N consecutive presented frames (1..60) as ux0:data/sa2v/burst_NN.bmp (1.5 MB each, ~1 s stall per frame)
 *   shot_burst_skip=K    start K presented frames after the trigger frame (0 = the trigger frame itself)
 *   shot_burst_on=W      trigger: load (default: first GameMode-5 frame with player 0), init (first GameMode-4 frame),
 *                        mini (the frame the HUD mini-event byte turns on = the stock-model swap), restore (the frame after it turns off = the skin
 *                        restore), end (the first frame PRESENTED after it turned off = the frame the mini-event ended in, drawn before the restore:
 *                        the camera-reset frame, see sa2v_skins.c sa2v_present_hold)
 *   shot_burst_level=L   only in level L (default -1 = any; Big Foot = 60)
 *   shot_burst_log=M     log M frames from the trigger (default K + N; at most 3600) with no image beyond the N saved ones
 *   shot_anom=1          anomaly capture (rel71 Big Foot flash hunt): inside the log window, also save each DRAWN frame that differs sharply
 *                        from the previous drawn frame (the line gets ANOM[reasons]; reasons: draws/tris/verts change >= shot_anom_pct %
 *                        when either frame has >= shot_anom_min draws, camera / target / player 0 jump > shot_anom_cam units (NaN counts),
 *                        GameMode / GameState / mini-event byte / player 0's body (CharacterModels[0]) or animation model pointer change).
 *                        Sparse saves keep the game's timing (each BMP stalls ~1 s; the frames around it are not saved).
 *   shot_anom_max=40     at most this many anomaly frames saved (<= 60; the consecutive shot_burst_stage frames are separate)
 *   shot_anom_pct=25     count threshold in percent;  shot_anom_min=100  draw-count floor for the count test;  shot_anom_cam=15  units
 *   shot_longtri=N       (sa2v_d3d9.c, independent of the window) log up to N in-stage draws whose sprite quad is long and thin on screen
 *                        and in the world (a stretched sprite / a trail ribbon to a stale point): "LONGTRI fc F ..." lines with callers,
 *                        state, vertices, screen corners. Keys shot_longtri_px (120) / _aspect (10) / _world (1) / _verts (0 = quads) /
 *                        _blend (1) / _2d (0) / _frame (8 per frame), see sa2v_d3d9.c. A STAGESHOT line of the same FrameCount (or the
 *                        next: the Present can read it one ahead) gets "longtri=K", and with shot_anom=1 the reason "longtriK" (saved).
 * One STAGESHOT line per logged frame: frame index from the trigger, the burst file saved for it, GXM frame, FrameCount, level / GameMode /
 * GameState / mini-event byte, draws / triangles / vertices / scenes of that frame, player 0 and camera position, player 0's bound model
 * (CharacterModels[0] and the current animation's model) with a node summary, body texlist, served sonicmdl file and active skin. */
#pragma once
#include <stdint.h>

#define SA2V_STAGESHOT_MAX_SHOTS 60
#define SA2V_STAGESHOT_MAX_LOG   3600

enum { SA2V_SS_ON_LOAD = 0, SA2V_SS_ON_INIT = 1, SA2V_SS_ON_MINI = 2, SA2V_SS_ON_RESTORE = 3, SA2V_SS_ON_END = 4 };

extern int sa2v_stageshot_n;       /* shot_burst_stage */
extern int sa2v_stageshot_skip;    /* shot_burst_skip */
extern int sa2v_stageshot_on;      /* shot_burst_on (SA2V_SS_ON_*) */
extern int sa2v_stageshot_level;   /* shot_burst_level (-1 any) */
extern int sa2v_stageshot_log;     /* shot_burst_log (0 = skip + n) */
extern int sa2v_stageshot_anom, sa2v_stageshot_anom_max, sa2v_stageshot_anom_pct, sa2v_stageshot_anom_cam, sa2v_stageshot_anom_min;   /* shot_anom* */

/* one drawn frame as the anomaly test sees it (sa2v_stageshot_snap_read fills the guest part; the caller the counts) */
typedef struct {
    int valid, have_counts;
    uint32_t draws, tris, verts;
    float cam[3], tgt[3], p0[3];
    int mode, state, mini;
    uint32_t body, aobj;
} sa2v_stageshot_snap;
void sa2v_stageshot_snap_read(const void *memory, sa2v_stageshot_snap *s);
/* 1 when c differs sharply from p (reasons written to out, comma-separated; "" = none); p invalid = no reference = 0 */
int  sa2v_stageshot_anomaly(const sa2v_stageshot_snap *p, const sa2v_stageshot_snap *c, char *out, unsigned cap);

int  sa2v_stageshot_parse_on(const char *v);   /* "load" / "init" / "mini" / "restore" / "end" or a digit 0..4; -1 unknown */
/* once per game frame (sa2v_mods_frame, every GameMode): trigger detection. log = the app log (one line per call). */
void sa2v_stageshot_frame(const void *memory, void (*log)(const char *line));
/* at every Present (GXM backend, before the screenshot hook): returns 1 when this frame is to be saved */
int  sa2v_stageshot_present(uint32_t gfx_frame, uint32_t draws, uint32_t tris, uint32_t verts, uint32_t bb_scenes, uint32_t scenes, int held, unsigned burst_next);
/* the STAGESHOT line of the current guest state (exposed for the host test) */
int  sa2v_stageshot_describe(const void *memory, char *out, unsigned cap);
int  sa2v_stageshot_active(void);   /* 1 while a window runs */
unsigned sa2v_stageshot_longtri(uint32_t fc);   /* LONGTRI draws flagged at FrameCount fc or fc - 1 (0 without the D3D9 front end) */
void sa2v_stageshot_reset(void);   /* forget the trigger (tests; a second capture) */
