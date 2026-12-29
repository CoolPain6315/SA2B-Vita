/* sa2v_cutsweep.c: TEST-ONLY story cutscene sweep (run.cfg cut_sweep=hero|dark|last|all). Default off: nothing here runs and the
 * normal game is unchanged (sa2v_cutsweep_mode < 0).
 *
 * Plays every entry of the story sequences (Hero, Dark, Last) in one boot, logs one CUTSWEEP line per scene and keeps per-scene
 * statistics (fps, 1 % low, worst frame, frames > 50 ms, texture-error counters, movies started). Saves are skipped for the whole
 * run (the boot_story machinery of sa2v_bootstage.c, which this file drives: it starts the first story through the menus, exactly
 * as boot_story=hero|dark|last, then steers the story runner itself).
 *
 * Mechanism (VERIFIED by disassembly of the Steam sonic2app.exe, 2026-11-16):
 *   GameModeHandler 0x434160 mode 0xC (arm 0x4349C1) calls the story runner 0x4586A0: story mode byte [0x1DEB320] (1 Hero, 2 Dark,
 *   3 Last; the Last story continues into the contiguous tables of modes 4.. so its table 0x173A580 runs on to entry 22), step byte
 *   [0x1DEB31E]; a table of 12-byte entries per mode, handled by 0x4589D0: byte0 0 = event list (int16 ids at +4 +6 +8 +10 ->
 *   [0x1DEB060..6C], GameMode 7, next mode 0xC), 1 = stage (byte1 character, byte2 level; GameMode 4, or 6 for levels 0x22..0x26),
 *   2 = ENDING (GameMode 0xF: "ENDING" staff roll, then 0xC), 3 = end of the story (GameMode 2). The game runs that arm once per
 *   scene, so GameMode == 0xC with the pending step in [0x1DEB31E] is the "begin" of a scene (logged and flushed BEFORE it starts:
 *   the scene that crashed is the last begin without an end).
 *   A stage ends when GameState [0x1934BE0] == 16 (Ingame) sees int16 [0x1A558A4] == 1 (0x43AAF8: 0x43C4D0, 0x43C340 and, for story
 *   mode, step++ with [0x1DEB321] = 1, then the results). cut_stage_secs of live play first; then the clear is forced by that write.
 *   Mini events (me%04d.prs, byte [0x174AFF9] == 1) are the table 0x173A808 (level, character, event) and are started at the stage's
 *   LoadFinished (GameState 7 arm 0x43AA82 calls 0x4588F0), i.e. at the START of those stages (Big Foot, Sonic vs Shadow ...), not at
 *   their end: they play on their own at stage entry and are logged as their own "mini" lines. HYPOTHESIS: there is no generic
 *   boss-defeat flag; the sweep ends every stage with the forced clear (the game's own clear path 0x43AB74..).
 *
 * run.cfg (host env in brackets):  cut_sweep=hero|dark|last|all [SA2V_CUT_SWEEP]   cut_from=N [SA2V_CUT_FROM] start entry of the first story
 *   cut_stage_secs=S [SA2V_CUT_STAGE_SECS] (default 12; 0 = force the clear at once)  cut_event_skip_secs=E [SA2V_CUT_EVENT_SKIP] (default 0 =
 *   natural end; E > 0 = START after E s)  cut_ending_secs=N [SA2V_CUT_ENDING_SECS] (default 30: START after N s in the ENDING staff roll, 0 = natural)
 *   cut_shot=1 [SA2V_CUT_SHOT] (default 1: a screenshot 3 s after each movie start, ux0:data/sa2v/cs_<story>_<step>_<n>.bmp).
 * Output: the app log (CUTSWEEP lines) and ux0:data/sa2v/cutsweep.txt (host: cutsweep.txt, SA2V_CUT_OUT), each line flushed at once.
 * The run needs a long `seconds=` in run.cfg (the sweep ends itself: "CUTSWEEP done", like skin_cycle). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>

#define SKC_CAP 16384u
typedef struct { uint32_t n; uint64_t sum_us; uint32_t iv[SKC_CAP]; } skc_seg;
typedef struct { uint32_t frames; double fps, mean_ms, p99_ms, low1_fps; } skc_stats;
static inline void skc_seg_reset(skc_seg *s) { s->n = 0; s->sum_us = 0; }
static inline void skc_seg_add(skc_seg *s, uint32_t iv_us) { if (s->n < SKC_CAP) s->iv[s->n] = iv_us; s->n++; s->sum_us += iv_us; }
static inline int skc_u32cmp(const void *x, const void *y) { const uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }
static inline skc_stats skc_seg_stats(skc_seg *s) {
    skc_stats r; memset(&r, 0, sizeof r);
    const uint32_t k = s->n < SKC_CAP ? s->n : SKC_CAP;
    r.frames = s->n;
    if (!s->n || !s->sum_us) return r;
    r.fps = 1e6 * s->n / (double)s->sum_us; r.mean_ms = s->sum_us / 1000.0 / s->n;
    qsort(s->iv, k, sizeof s->iv[0], skc_u32cmp);
    uint32_t i = (uint32_t)(0.99 * k + 0.999999); if (i < 1) i = 1; if (i > k) i = k;
    r.p99_ms = s->iv[i - 1] / 1000.0;
    const uint32_t m = (k + 99u) / 100u; uint64_t sum = 0;
    for (uint32_t j = k - m; j < k; j++) sum += s->iv[j];
    r.low1_fps = sum ? 1e6 * m / (double)sum : 0.0;
    return r;
}

#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
#endif

typedef uint32_t __attribute__((may_alias, aligned(1))) cs_u32;
typedef uint16_t __attribute__((may_alias, aligned(1))) cs_u16;
static inline uint32_t rd32(const uint8_t *g, uint32_t va) { return *(const cs_u32 *)(g + va); }
static inline uint32_t rd16(const uint8_t *g, uint32_t va) { return *(const cs_u16 *)(g + va); }
static inline void wr16(uint8_t *g, uint32_t va, uint32_t v) { *(cs_u16 *)(g + va) = (uint16_t)v; }
static inline void wr32(uint8_t *g, uint32_t va, uint32_t v) { *(cs_u32 *)(g + va) = v; }

#define A_GAMEMODE   0x0174B040u
#define A_NEXTMODE   0x0174B044u
#define A_FRAMECOUNT 0x0174B03Cu
#define A_GAMESTATE  0x01934BE0u   /* int16 */
#define A_LEVEL      0x01934B70u   /* int16 */
#define A_CHAR       0x01934B80u
#define A_EXIT       0x01A558A4u   /* int16 ExitState */
#define A_MINI       0x0174AFF9u   /* u8 */
#define A_PLAYER     0x01DEA6C0u
#define A_SMODE      0x01DEB320u   /* u8 */
#define A_SSTEP      0x01DEB31Eu   /* u8 */
#define A_SLAST      0x01DEB31Fu   /* u8 */
#define A_SFLAG      0x01DEB321u   /* u8 */
#define A_MISSION    0x0174AFE3u   /* u8 */
#define A_EVIDS      0x01DEB060u   /* 4 x int32 */

#define B_A     0x1000u
#define B_START 0x0010u

/* ---- settings (main.c run.cfg / host env) ---- */
int sa2v_cutsweep_mode = -1;              /* -1 off; 0 hero, 1 dark, 2 last, 3 all */
int sa2v_cutsweep_from;                   /* cut_from */
int sa2v_cutsweep_stage_secs = 12;        /* cut_stage_secs */
int sa2v_cutsweep_event_skip_secs;        /* cut_event_skip_secs (0 = natural) */
int sa2v_cutsweep_ending_secs = 30;       /* cut_ending_secs (0 = natural) */
int sa2v_cutsweep_shot = 1;               /* cut_shot */
volatile int sa2v_cutsweep_done;          /* main.c ends the run (as skin_cycle) once set */
extern void (*sa2v_cutsweep_log)(const char *line);   /* defined in sa2v_bootstage.c: the app log (sa2v_mods.c sets it); NULL = stderr (host) */
extern volatile uint16_t sa2v_cutsweep_buttons;   /* defined in sa2v_bootstage.c: OR-ed into the pad by sa2v_bootstage_pad */

/* texture-error counters: the strong definitions are in sa2v_gfx_gxm.c (TEXFALLBACK draws, "pool exhausted") and sa2v_d3dx.c (TEXNOPIX) */
__attribute__((weak)) unsigned sa2v_cs_texfb;
__attribute__((weak)) unsigned sa2v_cs_poolx;
extern unsigned sa2v_cs_texnopix;

int sa2v_cutsweep_parse(const char *v) {
    if (!v) return -1;
    if (!strncmp(v, "hero", 4)) return 0;
    if (!strncmp(v, "dark", 4)) return 1;
    if (!strncmp(v, "last", 4)) return 2;
    if (!strncmp(v, "all", 3)) return 3;
    return -1;
}

static uint64_t cs_us(void) {
#if defined(__arm__)
    return sceKernelGetProcessTimeWide();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)(ts.tv_nsec / 1000);
#endif
}

/* story tables (guest addresses): 12-byte entries */
static const uint32_t cs_table[3] = { 0x0173A148u, 0x0173A370u, 0x0173A580u };
static const char *const cs_story_name[3] = { "hero", "dark", "last" };

/* ---- output: app log + cutsweep.txt, flushed per line ---- */
static void cs_out(const char *fmt, ...) {
    char b[600]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (sa2v_cutsweep_log) sa2v_cutsweep_log(b); else fprintf(stderr, "%s\n", b);
#if defined(__arm__)
    FILE *f = fopen("ux0:data/sa2v/cutsweep.txt", "a");
#else
    const char *p = getenv("SA2V_CUT_OUT"); FILE *f = fopen(p ? p : "cutsweep.txt", "a");
#endif
    if (f) { fputs(b, f); fputc('\n', f); fflush(f); fclose(f); }
}

/* ---- per-scene accumulators ---- */
typedef struct {
    uint32_t n, over50; uint32_t worst_us; uint64_t sum_us;
    skc_seg seg;
} cs_acc;
static void cs_acc_reset(cs_acc *a) { memset(a, 0, offsetof(cs_acc, seg)); skc_seg_reset(&a->seg); }
static void cs_acc_add(cs_acc *a, uint32_t iv) {
    a->n++; a->sum_us += iv; if (iv > 50000u) a->over50++; if (iv > a->worst_us) a->worst_us = iv; skc_seg_add(&a->seg, iv);
}

typedef struct { char name[40]; int native; } cs_movie;
#define CS_MAXMOV 6

static struct {
    int story;                 /* 0..2 current story */
    int order[3], nstory, istory;   /* the stories this run plays */
    int started;               /* the first begin was seen */
    int in_scene;              /* a scene is open (begin logged) */
    unsigned step, type, level, character, ev[4];
    char what[96];
    uint64_t t_begin, t_live, t_clear, t_event;   /* begin, stage live / event playing, forced clear, first event frame */
    unsigned f_begin;
    int live, cleared, forced_logged, mini_prev, mini_open;
    uint64_t mini_t0; cs_acc mini; uint32_t mini_c0[3];
    cs_acc acc;
    uint32_t c0[3];            /* counter baselines at begin */
    cs_movie mov[CS_MAXMOV]; unsigned nmov;
    int shot_pending; uint64_t shot_t; unsigned shot_n; char shot_name[64];
    unsigned scenes, problems;
    uint64_t t0, last_hook_us; int game_mode_prev;
    uint64_t press_frame;
    int fin;
    int go; unsigned go_step;   /* manual advance pending: the next hook call starts entry go_step as if the runner had reached it (so its begin line is logged) */
} S;

static void cs_counters(uint32_t *c) { c[0] = sa2v_cs_texfb; c[1] = sa2v_cs_texnopix; c[2] = sa2v_cs_poolx; }

void sa2v_cutsweep_present(uint32_t iv_us) {   /* main.c bench_present, once per presented frame */
    if (sa2v_cutsweep_mode < 0 || !S.in_scene) return;
    cs_acc_add(&S.acc, iv_us);
    if (S.mini_open) cs_acc_add(&S.mini, iv_us);
}

/* movie hook (sa2v_movienative.c, every movie start the native hook sees): name, 1 = native player / 0 = guest Sofdec */
static int cs_named_hook;   /* 1 once sa2v_movienative.c reports starts itself: the poll fallback below stays quiet */
void sa2v_cutsweep_movie(const char *name, int native, uint32_t caller) {
    if (name[0] != '?') cs_named_hook = 1;
    if (sa2v_cutsweep_mode < 0 || !S.in_scene) return;
    if (S.nmov < CS_MAXMOV) { snprintf(S.mov[S.nmov].name, sizeof S.mov[0].name, "%s", name); S.mov[S.nmov].native = native; S.nmov++; }
    cs_out("CUTSWEEP movie story %s step %u: %s %s (caller %08x)", cs_story_name[S.story], S.step, name, native ? "native" : "guest", caller);
    if (sa2v_cutsweep_shot && !S.shot_pending) {
        S.shot_pending = 1; S.shot_t = cs_us() + 3000000u;
        snprintf(S.shot_name, sizeof S.shot_name, "%s_%u_%u", cs_story_name[S.story], S.step, S.shot_n++);
    }
}

/* GameMode values that run a stage: 5 (normal), 6 (levels 0x22..0x26 start), 10 (0xA: the Last story's Biolizard stage ran in it on the host) */
static int cs_stage_mode(uint32_t m) { return m == 5 || m == 6 || m == 10; }
static const char *cs_tname(unsigned t) { return t == 0 ? "event" : t == 1 ? "stage" : t == 2 ? "ending" : t == 3 ? "end" : "?"; }

static void cs_scene_end(const uint8_t *g, const char *why) {
    if (!S.in_scene) return;
    const uint64_t now = cs_us();
    uint32_t c1[3]; cs_counters(c1);
    const skc_stats st = skc_seg_stats(&S.acc.seg);
    char mv[220]; mv[0] = 0;
    for (unsigned i = 0; i < S.nmov; i++) { size_t l = strlen(mv); snprintf(mv + l, sizeof mv - l, "%s%s:%s", i ? "," : "", S.mov[i].name, S.mov[i].native ? "native" : "guest"); }
    const unsigned dfb = c1[0] - S.c0[0], dnp = c1[1] - S.c0[1], dpx = c1[2] - S.c0[2];
    if (dfb || dnp || dpx) S.problems++;
    cs_out("CUTSWEEP end story %s step %u %s %s t %.1f s frames %u fps %.2f low1 %.2f worst_ms %.1f over50 %u texfb %u texnopix %u poolx %u movies %s end_by %s",
           cs_story_name[S.story], S.step, cs_tname(S.type), S.what, (double)(now - S.t_begin) / 1e6, S.acc.n, st.fps, st.low1_fps,
           S.acc.worst_us / 1000.0, S.acc.over50, dfb, dnp, dpx, S.nmov ? mv : "-", why);
    (void)g;
    S.in_scene = 0; S.scenes++;
}

static void cs_describe(const uint8_t *g, uint32_t entry_va) {
    S.type = g[entry_va]; S.level = 0; S.character = 0; memset(S.ev, 0, sizeof S.ev);
    if (S.type == 0) {
        for (int i = 0; i < 4; i++) { const int16_t v = (int16_t)rd16(g, entry_va + 4u + 2u * (unsigned)i); S.ev[i] = (unsigned)(int)v; }
        snprintf(S.what, sizeof S.what, "events %d,%d,%d,%d", (int)S.ev[0], (int)S.ev[1], (int)S.ev[2], (int)S.ev[3]);
    } else if (S.type == 1) {
        S.character = g[entry_va + 1]; S.level = g[entry_va + 2];
        snprintf(S.what, sizeof S.what, "level %u char %u", S.level, S.character);
    } else snprintf(S.what, sizeof S.what, "-");
}

static void cs_begin(const uint8_t *g, unsigned step) {
    cs_scene_end(g, "next-scene");
    S.step = step; cs_describe(g, cs_table[S.story] + 12u * step);
    cs_acc_reset(&S.acc); cs_acc_reset(&S.mini); cs_counters(S.c0);
    S.nmov = 0; S.live = S.cleared = S.forced_logged = S.mini_prev = S.mini_open = 0; S.t_live = S.t_clear = S.t_event = 0;
    S.t_begin = cs_us(); S.f_begin = rd32(g, A_FRAMECOUNT); S.in_scene = 1; S.shot_pending = 0;
    cs_out("CUTSWEEP begin story %s step %u %s %s (t %.1f s)", cs_story_name[S.story], step, cs_tname(S.type), S.what, (double)(S.t_begin - S.t0) / 1e6);
}

/* put the story runner on entry `pos` of story `st` the way 0x67E710 does (the story select's confirm), for the 2nd and 3rd story of "all" */
static void cs_start_story(uint8_t *g, int st, unsigned pos) {
    g[A_SSTEP] = (uint8_t)pos; g[A_SLAST] = pos > 0 ? (uint8_t)(pos - 1) : 0; g[A_SMODE] = (uint8_t)(st + 1); g[A_SFLAG] = 1; g[A_MISSION] = 0;
    wr32(g, A_GAMEMODE, 0xC); wr16(g, A_EXIT, 0);
}

static void cs_finish(const uint8_t *g, const char *why) {
    if (S.fin) return;
    cs_scene_end(g, why);
    S.fin = 1;
    cs_out("CUTSWEEP done (%s): %u scenes, %u with texture problems, %.0f s", why, S.scenes, S.problems, (double)(cs_us() - S.t0) / 1e6);
    sa2v_cutsweep_done = 1;
#if !defined(__arm__)
    exit(0);
#endif
}

/* story index + start entry the boot menu driver should use (sa2v_bootstage.c bst_init); -1 = the sweep is off */
int sa2v_cutsweep_boot(int *pos) {
#if !defined(__arm__)
    const char *v;
    if ((v = getenv("SA2V_CUT_SWEEP"))) sa2v_cutsweep_mode = sa2v_cutsweep_parse(v);
    if ((v = getenv("SA2V_CUT_FROM"))) sa2v_cutsweep_from = atoi(v);
    if ((v = getenv("SA2V_CUT_STAGE_SECS"))) sa2v_cutsweep_stage_secs = atoi(v);
    if ((v = getenv("SA2V_CUT_EVENT_SKIP"))) sa2v_cutsweep_event_skip_secs = atoi(v);
    if ((v = getenv("SA2V_CUT_ENDING_SECS"))) sa2v_cutsweep_ending_secs = atoi(v);
    if ((v = getenv("SA2V_CUT_SHOT"))) sa2v_cutsweep_shot = atoi(v);
#endif
    if (sa2v_cutsweep_mode < 0) return -1;
    if (sa2v_cutsweep_mode == 3) { S.nstory = 3; S.order[0] = 0; S.order[1] = 1; S.order[2] = 2; }
    else { S.nstory = 1; S.order[0] = sa2v_cutsweep_mode; }
    S.istory = 0; S.story = S.order[0];
    if (pos) *pos = sa2v_cutsweep_from;
    return S.order[0];
}

#if defined(__arm__)
extern void sa2v_gxm_request_shot(const char *path) __attribute__((weak));
/* movie fallback when sa2v_movienative.c does not call sa2v_cutsweep_movie itself: the exports of the native movie module (weak, Vita only):
 * sa2v_movie_last_native (set at each start: 1 native, 0 guest player) and sa2v_movie_native_active() (rising edge = a native start) */
extern int sa2v_movie_last_native __attribute__((weak));
extern int sa2v_movie_native_active(void) __attribute__((weak));
static void cs_movie_poll(void) {
    static int prev_active, prev_last = -9;
    if (cs_named_hook) return;
    const int act = (&sa2v_movie_native_active && sa2v_movie_native_active()) ? 1 : 0;
    const int last = &sa2v_movie_last_native ? sa2v_movie_last_native : -9;
    if (S.in_scene && ((act && !prev_active) || (last != prev_last && last != -9 && !(act && !prev_active)))) {
        if (!S.nmov || S.mov[S.nmov - 1].name[0] != '?') sa2v_cutsweep_movie("?(name not reported)", act ? 1 : last, 0);
    }
    prev_active = act; prev_last = last;
}
#else
static void cs_movie_poll(void) {}
#endif

/* once per GameModeHandler call (sa2v_bootstage.c sub_434160, before the original); steers the sweep */
void sa2v_cutsweep_frame(void *state, void *memory) {
    (void)state;
    if (sa2v_cutsweep_mode < 0 || S.fin) return;
    uint8_t *g = (uint8_t *)memory;
    const uint64_t now = cs_us();
    if (!S.t0) {
        S.t0 = now; S.last_hook_us = now;
        cs_out("CUTSWEEP plan: stories %s%s%s from entry %d, stage %d s, event skip %d s, ending skip %d s, shots %d", cs_story_name[S.order[0]],
               S.nstory > 1 ? "+" : "", S.nstory > 1 ? "dark+last" : "", sa2v_cutsweep_from, sa2v_cutsweep_stage_secs,
               sa2v_cutsweep_event_skip_secs, sa2v_cutsweep_ending_secs, sa2v_cutsweep_shot);
    }
#if !defined(__arm__)
    if (S.in_scene) { cs_acc_add(&S.acc, (uint32_t)(now - S.last_hook_us)); if (S.mini_open) cs_acc_add(&S.mini, (uint32_t)(now - S.last_hook_us)); }   /* host: no Present wrapper */
#endif
    S.last_hook_us = now;
    sa2v_cutsweep_buttons = 0;
    cs_movie_poll();
    const uint32_t mode = rd32(g, A_GAMEMODE);
    const unsigned state_gs = rd16(g, A_GAMESTATE);
    const unsigned smode = g[A_SMODE];

#if defined(__arm__)
    if (S.shot_pending && now >= S.shot_t) {
        S.shot_pending = 0;
        if (sa2v_cutsweep_shot && &sa2v_gxm_request_shot) { char p[96]; snprintf(p, sizeof p, "ux0:data/sa2v/cs_%s.bmp", S.shot_name); sa2v_gxm_request_shot(p); }
    }
#endif

    /* ---- a scene begins: the story runner is about to process step [0x1DEB31E] ---- */
    if (S.go) { S.go = 0; g[A_SSTEP] = (uint8_t)S.go_step; g[A_SMODE] = (uint8_t)(S.story + 1); g[A_SFLAG] = 1; wr32(g, A_GAMEMODE, 0xC); wr16(g, A_EXIT, 0); }
    const uint32_t mode2 = rd32(g, A_GAMEMODE); const unsigned smode2 = g[A_SMODE];
    if (mode2 == 0xC && smode2 >= 1 && smode2 <= 3) {
        unsigned step = g[A_SSTEP];
        const uint8_t type = g[cs_table[S.story] + 12u * step];
        const int ended = type == 3 || type > 3 || step >= 60u;
        if (ended) {   /* the story's end entry (or the table's end): the next story, or the sweep is done */
            cs_scene_end(g, type == 3 ? "story-end" : "table-end");
            if (S.istory + 1 < S.nstory) {
                S.istory++; S.story = S.order[S.istory];
                cs_out("CUTSWEEP story %s done after step %u; starting story %s at entry 0", cs_story_name[S.order[S.istory - 1]], step, cs_story_name[S.story]);
                cs_start_story(g, S.story, 0);
                step = 0;
            } else { cs_finish(g, "all-stories-done"); return; }
        }
        cs_begin(g, step);
        S.started = 1;
    }
    if (!S.in_scene) return;

    /* ---- events / endings: START skip ---- */
    const unsigned elapsed = now > S.t_begin ? (unsigned)((now - S.t_begin) / 1000000u) : 0u;   /* (a scene begun in this very call has t_begin > now) */
    if (S.type == 0 || S.type == 2) {
        if (mode == 7 || mode == 0xF || mode == 0x10) {
            if (!S.t_event) S.t_event = now;
            const unsigned ev_s = (unsigned)((now - S.t_event) / 1000000u);
            const int skip = S.type == 2 ? sa2v_cutsweep_ending_secs : sa2v_cutsweep_event_skip_secs;
            if (skip > 0 && ev_s >= (unsigned)skip && ((++S.press_frame) % 24u) < 6u) sa2v_cutsweep_buttons = B_START;
        }
    }
    /* ---- stages ---- */
    if (S.type == 1) {
        const uint32_t player = rd32(g, A_PLAYER);
        const int mini = g[A_MINI] == 1 && cs_stage_mode(mode);
        if (mini && !S.mini_prev) {
            S.mini_open = 1; S.mini_t0 = now; cs_acc_reset(&S.mini); cs_counters(S.mini_c0);
            cs_out("CUTSWEEP mini begin story %s step %u %s (t %.1f s into the scene)", cs_story_name[S.story], S.step, S.what, (double)(now - S.t_begin) / 1e6);
        } else if (!mini && S.mini_prev) {
            uint32_t c1[3]; cs_counters(c1);
            const skc_stats ms = skc_seg_stats(&S.mini.seg);
            cs_out("CUTSWEEP mini end story %s step %u %s t %.1f s frames %u fps %.2f low1 %.2f worst_ms %.1f over50 %u texfb %u texnopix %u poolx %u",
                   cs_story_name[S.story], S.step, S.what, (double)(now - S.mini_t0) / 1e6, S.mini.n, ms.fps, ms.low1_fps, S.mini.worst_us / 1000.0, S.mini.over50,
                   c1[0] - S.mini_c0[0], c1[1] - S.mini_c0[1], c1[2] - S.mini_c0[2]);
            S.mini_open = 0;
        }
        S.mini_prev = mini;
        const int live = cs_stage_mode(mode) && state_gs == 16 && player && (sa2v_cutsweep_stage_secs <= 0 || !mini) && !S.cleared;
        if (live && !S.t_live) S.t_live = now;
        if (!live && !S.cleared) S.t_live = 0;   /* a pause / restart / mini event restarts the stage clock */
        if (live && sa2v_cutsweep_stage_secs >= 0 && now - S.t_live >= (uint64_t)sa2v_cutsweep_stage_secs * 1000000u) {
            wr16(g, A_EXIT, 1);          /* the stage-clear exit state (0x43AB6F): the game runs its own clear path */
            if (!S.cleared) { S.cleared = 1; S.t_clear = now; cs_out("CUTSWEEP clear forced story %s step %u %s after %.1f s of live play (GameState %u)", cs_story_name[S.story], S.step, S.what, (double)(now - S.t_live) / 1e6, state_gs); }
        } else if (S.cleared && state_gs == 16) wr16(g, A_EXIT, 1);
        if (S.cleared && mode != 7 && ((++S.press_frame) % 24u) < 6u) sa2v_cutsweep_buttons = B_A;   /* results screen */
        /* fallbacks: never went live, or the forced clear did not advance the story */
        if (S.cleared && now - S.t_clear > 45u * 1000000u) {   /* no new scene began 45 s after the forced clear */
            const int advanced = g[A_SSTEP] != S.step;
            cs_out("CUTSWEEP PROBLEM story %s step %u %s: no next scene 45 s after the forced clear (step byte %s, story byte %u, GameMode %u GameState %u): manual advance", cs_story_name[S.story], S.step, S.what,
                   advanced ? "already advanced" : "not advanced", smode, (unsigned)mode, state_gs);
            S.problems++; S.go = 1; S.go_step = S.step + 1u; S.t_clear = now;   /* the story byte may have been reset (host Last step 3: GameMode 0xE, byte 0) */
        } else if (!S.cleared && !S.t_live && !S.mini_prev && elapsed > 150u && mode != 0xC) {
            cs_out("CUTSWEEP PROBLEM story %s step %u %s: stage never went live in 150 s (GameMode %u GameState %u level %d): manual advance", cs_story_name[S.story], S.step, S.what, (unsigned)mode, state_gs, (int)(int16_t)rd16(g, A_LEVEL));
            S.problems++; S.go = 1; S.go_step = S.step + 1u;
        }
    } else if (elapsed > (S.type == 2 ? 900u : 600u) && mode != 0xC) {
        cs_out("CUTSWEEP PROBLEM story %s step %u %s: scene still running after %u s (GameMode %u): manual advance", cs_story_name[S.story], S.step, S.what, elapsed, (unsigned)mode);
        S.problems++; S.go = 1; S.go_step = S.step + 1u;
    }
    (void)A_NEXTMODE; (void)A_CHAR; (void)A_EVIDS;
    /* the story select was left but the runner never ran (menu driver ended early / title): the whole sweep is stuck */
    if (S.started == 0 && now - S.t0 > 240u * 1000000u) cs_finish(g, "story-never-started");
}
