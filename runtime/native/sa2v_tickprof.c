/* sa2v_tickprof.c: exact per-tick timers of the Chao garden's logic tick and its display pass (run.cfg tickprof=1; diagnostic build only,
 * cmake -DSA2V_TICKPROF=ON; branch chao-tick, 2026-11-06). Needs run.cfg frametrace=N (window length in s, frame boundary hook).
 *
 * Why: build 14 (all Chao natives on) runs a garden tick in ~10 ms although the pose is only 2.4 ms and a bare tick (diag_nodisp) is 7.6 ms; the
 * display pass is ~38 ms. Sampling profiles (CPUCALL 1/64, DSAMP) could not say what the rest of the tick is, or whether the first tick after a
 * display pass is slower (cold caches). Every timer here is EXACT (every call, no sampling), inclusive wall clock, one clock read per edge:
 *   - the tick loop of the stage function 0x43CE20 / 0x43CC20, tick by tick: tick k starts at the 0x441BA0 wrapper (sa2v_frameskip.c) and ends
 *     at the next tick's start or at the display pass; k = 0 is the first tick after the previous frame's display pass, k >= 1 the catch-up ticks.
 *     Per tick: pad (0x441BA0), object pass 0x46F8C0 (and per list 0..5), collision 0x486190 / 0x48BE80, the stage-level callees, the residual.
 *   - the object-pass callbacks (indirect calls from 0x46F8E6): Chao_Main 0x54FE20, player 0x717840, camera 0x4EB8E0, all others; children
 *     (0x470CE2); a table of every callback target (calls, ms) per window.
 *   - inside Chao_Main: before the pose call, the pose 0x56CCF0 (+ its callees and the 0x56FC20 walker), after the pose, and every direct callee
 *     (0x53CAC0 0x53DC40 0x7938D0 0x53CB70 0x53A3E0 0x796780 0x53DF00 0x47E750 0x47E6C0 0x540FD0) with their callees one level down, and a table
 *     of the indirect calls made inside Chao_Main (the AI / behaviour callbacks).
 *   - the display pass (root, callbacks by target: table), the frame gaps (previous stage return -> stage entry = Present, BeginScene, input,
 *     sound; stage entry -> first tick; display end -> stage return) and a per-frame record of the last 12 frames (ticks, ms per tick, Chao_Main ms
 *     per tick, object-pass ms per tick, display ms, gap ms).
 * Cost of the profiler itself: every clock read is a syscall (sceKernelGetProcessTimeWide); the window header prints its measured cost, the number
 * of reads per tick and the resulting overhead estimate, so the figures can be judged. Nothing in the game, the pacing or the renderer is changed.
 * Output: TICKPROF lines (key=value), printed by the tick thread through sa2v_frametrace_drain.
 *   TICKPROF win ...        one per window: frames, ticks, ticks per frame histogram, mean tick ms by tick index k0..k5+, overhead estimate
 *   TICKPROF row ID k0..k5  per timer id: all = ms per tick over every tick, n = calls per tick, k0..k5 = ms per tick of that index (- = none),
 *                           fr = ms per FRAME for calls outside a tick, frn = calls per frame
 *   TICKPROF cb <class> 0x<target> calls / ms per tick (obj, child, chaoind) or per frame (disp), top 10 per window
 *   TICKPROF frame ...      the last 12 frames of the window
 * Only the game thread (the guest register file seen at the stage function) is timed. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_tickprof.h"
#include "sa2v_plat.h"
#include "sa2v_guestcall.h"

int sa2v_tickprof;   /* run.cfg tickprof: 1 = on */

enum {
#define X(n, l) n,
#define XW(n, l, va, sc) n,
#include "sa2v_tickprof_ids.def"
#undef X
#undef XW
    NID };
static const char *const id_name[NID] = {
#define X(n, l) #n,
#define XW(n, l, va, sc) #n,
#include "sa2v_tickprof_ids.def"
#undef X
#undef XW
};
static const char *const id_label[NID] = {
#define X(n, l) l,
#define XW(n, l, va, sc) l,
#include "sa2v_tickprof_ids.def"
#undef X
#undef XW
};

#define NK 6        /* tick buckets 0..4 and 5+ ; bucket NK = outside any tick (frame level) */
#define FRAME_B NK
static uint64_t acc_us[NK + 1][NID];
static uint32_t acc_n[NK + 1][NID];
static uint32_t tk_n[NK], tk_ticks_hist[9];
static uint64_t tk_us[NK];
static uint32_t frames_win;

static void *main_state;                   /* the game thread's register file (the stage function's) */
static int in_stage, cur_k = -1, first_tick_seen, in_chao, in_pose, in_colla;
static uint32_t depth_obj, depth_coll, depth_disp, cb_depth, ind_depth, dcb_depth;
static uint64_t t_tick0, t_stage_in, t_stage_out, t_disp1, t_chao0, t_pose0, t_pose1;
static uint32_t reads, reads_win0;
static uint32_t fr_ticks, tick_obj_us, tick_chao_us;

/* per-frame record ring */
#define NREC 12
typedef struct { uint8_t n; uint32_t tick[8], chao[8], obj[8], disp, gap, post; } frec;
static frec rec[NREC], cur_rec;
static unsigned rec_n;

/* callback tables */
enum { DC_OBJ, DC_CHILD, DC_CHAOIND, DC_DISP, NDC };
static const char *const dc_name[NDC] = {"obj", "child", "chaoind", "disp"};
typedef struct { uint32_t key, calls, us; } dyn;
#define NDYN 256u
static dyn dtab[NDYN];
static uint32_t dyn_lost;

static inline uint64_t now(void) { reads++; return sa2v_plat_mono_us(); }
static inline uint32_t rd32(const void *p) { return gc_rd32(p); }

static inline void acc(unsigned id, uint64_t dt) {
    const unsigned b = cur_k < 0 ? FRAME_B : (unsigned)cur_k;
    acc_us[b][id] += dt; acc_n[b][id]++;
    if (b != FRAME_B) {
        if (id == ID_OBJ) tick_obj_us += (uint32_t)dt;
        else if (id == ID_CB_CHAO) tick_chao_us += (uint32_t)dt;
    }
}
static void dyn_add(unsigned cls, uint32_t target, uint32_t us) {
    const uint32_t key = (target & 0x0FFFFFFFu) | (cls << 28) | 0x80000000u;
    uint32_t h = (key * 2654435761u) >> 24;
    for (unsigned k = 0; k < NDYN; k++) {
        dyn *d = &dtab[(h + k) & (NDYN - 1)];
        if (d->key == key || !d->key) { d->key = key; d->calls++; d->us += us; return; }
    }
    dyn_lost++;
}

static void end_tick(uint64_t t) {
    if (cur_k < 0) return;
    const uint32_t dur = (uint32_t)(t - t_tick0);
    tk_n[cur_k]++; tk_us[cur_k] += dur;
    if (fr_ticks >= 1 && fr_ticks <= 8) {
        cur_rec.tick[fr_ticks - 1] = dur; cur_rec.chao[fr_ticks - 1] = tick_chao_us; cur_rec.obj[fr_ticks - 1] = tick_obj_us;
    }
    cur_k = -1;
}

/* ---- hooks ---- */
void sa2v_tp_tick_begin(uint32_t k) {
    if (!in_stage) return;
    const uint64_t t = now();
    if (cur_k >= 0) end_tick(t);
    if (!first_tick_seen) { first_tick_seen = 1; acc(ID_F_PRE, t - t_stage_in); }
    cur_k = k >= NK ? NK - 1 : (int)k;
    t_tick0 = t; fr_ticks++; tick_obj_us = tick_chao_us = 0;
}
void sa2v_tp_pad_done(void) {
    if (!in_stage || cur_k < 0) return;
    acc(ID_PAD, now() - t_tick0);
}

static void *stage_call(sa2v_tp_fn fn, void *s, uint32_t pc, void *g) {
    main_state = s;
    const uint64_t t0 = now();
    if (t_stage_out) acc(ID_F_GAP, t0 - t_stage_out);
    cur_rec.gap = t_stage_out ? (uint32_t)(t0 - t_stage_out) : 0u;
    t_stage_in = t0; first_tick_seen = 0; in_stage = 1; t_disp1 = 0;
    void *r = fn(s, pc, g);
    const uint64_t t1 = now();
    if (cur_k >= 0) end_tick(t1);
    in_stage = 0;
    if (t_disp1) { acc(ID_F_POST, t1 - t_disp1); cur_rec.post = (uint32_t)(t1 - t_disp1); }
    acc(ID_STAGE, t1 - t0);
    t_stage_out = t1;
    return r;
}

void *sa2v_tp_sect(unsigned section, sa2v_tp_fn fn, void *s, uint32_t pc, void *g) {
    if (section == 0) return stage_call(fn, s, pc, g);
    if (s != main_state || !in_stage) return fn(s, pc, g);
    uint32_t *depth = section == 1 ? &depth_obj : section == 4 ? &depth_disp : &depth_coll;
    if ((*depth)++) { void *r = fn(s, pc, g); --*depth; return r; }
    unsigned list = 0;
    uint64_t t0;
    if (section == 1) { list = rd32((uint8_t *)g + rd32((uint8_t *)s + GC_ESP) + 4u); if (list > 5u) list = 5u; }
    t0 = now();
    if (section == 2) in_colla = 1;
    if (section == 4) end_tick(t0);   /* the display pass ends the last tick of the frame */
    void *r = fn(s, pc, g);
    const uint64_t t1 = now();
    if (section == 2) in_colla = 0;
    --*depth;
    const uint64_t dt = t1 - t0;
    if (section == 1) { acc(ID_OBJ, dt); acc(ID_OBJL0 + list, dt); }
    else if (section == 2) acc(ID_COLA, dt);
    else if (section == 3) acc(ID_COLB, dt);
    else { acc(ID_DISP, dt); t_disp1 = t1; cur_rec.disp += (uint32_t)dt; }
    return r;
}

/* the 0x56FC20 walker wrapper (sa2v_chaodcache.c) */
void *sa2v_tp_walk(sa2v_tp_fn fn, void *s, uint32_t pc, void *g) {
    if (s != main_state || !in_chao) return fn(s, pc, g);
    const uint64_t t0 = now();
    void *r = fn(s, pc, g);
    acc(ID_P_WALK, now() - t0);
    return r;
}

/* ---- direct wrappers (ld --wrap=sub_<va>, list in sa2v_tickprof_ids.def) ---- */
#define TPG_S (in_stage && !depth_obj && !depth_coll && !depth_disp)
#define TPG_C (in_chao)
#define TPG_P (in_pose)
#define TPG_A (in_colla)
#define TPG_a (in_colla)
#define TPW(n, va, gate) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (__builtin_expect(!sa2v_tickprof, 0) || s != main_state || !(gate)) return __real_sub_##va(s, pc, g); \
        const uint64_t t0 = now(); void *r = __real_sub_##va(s, pc, g); acc(n, now() - t0); return r; \
    }
#define TPW_S(n, va) TPW(n, va, TPG_S)
#define TPW_C(n, va) TPW(n, va, TPG_C)
#define TPW_P(n, va) TPW(n, va, TPG_P)
#define TPW_K(n, va)
#define TPW_A(n, va) TPW(n, va, TPG_A)
#define TPW_a(n, va) \
    void *__real_sub_##va(void *, uint32_t, void *); \
    void *__wrap_sub_##va(void *s, uint32_t pc, void *g) { \
        if (__builtin_expect(sa2v_tickprof, 0) && s == main_state && in_colla) acc_n[cur_k < 0 ? FRAME_B : (unsigned)cur_k][n]++; \
        return __real_sub_##va(s, pc, g); \
    }
#define XW(n, l, va, sc) TPW_##sc(n, va)
#define X(n, l)
#include "sa2v_tickprof_ids.def"
#undef X
#undef XW

/* the pose root 0x56CCF0: Chao_Main's before / after split needs its entry and exit stamps, and its callees are scope P */
void *__real_sub_56ccf0(void *, uint32_t, void *);
void *__wrap_sub_56ccf0(void *s, uint32_t pc, void *g) {
    if (__builtin_expect(!sa2v_tickprof, 0) || s != main_state || !in_chao) return __real_sub_56ccf0(s, pc, g);
    const uint64_t t0 = now();
    if (!t_pose0) t_pose0 = t0;
    in_pose = 1;
    void *r = __real_sub_56ccf0(s, pc, g);
    in_pose = 0;
    t_pose1 = now();
    acc(ID_CM_56CCF0, t_pose1 - t0);
    return r;
}

/* ---- indirect calls ---- */
void *__real___remill_function_call(void *, uint32_t, void *);
static unsigned disp_class(uint32_t ret) {
    if ((ret - 0x46F920u < 0x46FB00u - 0x46F920u) || (ret - 0x470010u < 0x4704B0u - 0x470010u) || ret == 0x0047111Au) return 1;
    if (ret == 0x00493C22u || ret == 0x00493C48u || ret == 0x00493CB3u || ret == 0x00493A6Cu) return 2;
    return 0;
}
void *__wrap___remill_function_call(void *s, uint32_t target, void *g) {
    if (__builtin_expect(!sa2v_tickprof, 0) || s != main_state || !in_stage) return __real___remill_function_call(s, target, g);
    const uint32_t caller = rd32((uint8_t *)g + rd32((uint8_t *)s + GC_ESP));
    if (depth_obj && !cb_depth && (caller == 0x46F8E6u || caller == 0x470CE2u)) {
        const int child = caller == 0x470CE2u;
        cb_depth++;
        const int chao = target == 0x54FE20u;
        const uint64_t t0 = now();
        if (chao) { in_chao = 1; in_pose = 0; t_chao0 = t0; t_pose0 = t_pose1 = 0; }
        void *r = __real___remill_function_call(s, target, g);
        const uint64_t t1 = now();
        cb_depth--;
        const uint64_t dt = t1 - t0;
        acc(child ? ID_CB_CHILD : chao ? ID_CB_CHAO : target == 0x717840u ? ID_CB_PLAY : target == 0x4EB8E0u ? ID_CB_CAM : ID_CB_OTH, dt);
        dyn_add(child ? DC_CHILD : DC_OBJ, target, (uint32_t)dt);
        if (chao) {
            in_chao = 0;
            if (t_pose0) { acc(ID_CM_BEFORE, t_pose0 - t_chao0); acc(ID_CM_AFTER, t1 - t_pose1); }
        }
        return r;
    }
    if (in_chao && !ind_depth) {
        ind_depth++;
        const uint64_t t0 = now();
        void *r = __real___remill_function_call(s, target, g);
        const uint64_t dt = now() - t0;
        ind_depth--;
        acc(ID_C_INDIR, dt); dyn_add(DC_CHAOIND, target, (uint32_t)dt);
        return r;
    }
    if (depth_disp && !dcb_depth && disp_class(caller)) {
        dcb_depth++;
        const uint64_t t0 = now();
        void *r = __real___remill_function_call(s, target, g);
        const uint64_t dt = now() - t0;
        dcb_depth--;
        acc(ID_DCB, dt); dyn_add(DC_DISP, target, (uint32_t)dt);
        return r;
    }
    return __real___remill_function_call(s, target, g);
}

/* ---- window report ---- */
#define SLOTS 3
#define SLOT_BYTES 30000
static char slot[SLOTS][SLOT_BYTES];
static volatile uint32_t slot_head, slot_tail;
static uint32_t slots_lost;
static uint64_t win_t0;
static double clock_ns;

static void calibrate(void) {
    const uint64_t a = sa2v_plat_mono_us();
    volatile uint64_t sink = 0;
    for (int i = 0; i < 2000; i++) sink += sa2v_plat_mono_us();
    const uint64_t b = sa2v_plat_mono_us();
    (void)sink;
    clock_ns = (double)(b - a) * 1000.0 / 2001.0;
}

static void flush_window(uint64_t t) {
    if (!clock_ns) calibrate();
    uint32_t ticks = 0; for (int k = 0; k < NK; k++) ticks += tk_n[k];
    const double secs = (double)(t - win_t0) / 1e6;
    const double nt = ticks ? (double)ticks : 1.0, nf = frames_win ? (double)frames_win : 1.0;
    char *b = slot[slot_head % SLOTS]; int o = 0;
    const int cap = SLOT_BYTES;
#define P(...) do { if (o < cap - 1) o += snprintf(b + o, (size_t)(cap - o), __VA_ARGS__); } while (0)
    const double rd = (double)(reads - reads_win0);
    P("TICKPROF win t=%.1f frames=%u ticks=%u ticks/s=%.1f ticks/frame=%.2f | tick ms by index k0..k5+:", secs, frames_win, ticks, secs > 0 ? ticks / secs : 0.0, ticks / nf);
    for (int k = 0; k < NK; k++) { if (tk_n[k]) P(" k%d=%.3f(n=%u)", k, tk_us[k] / 1000.0 / tk_n[k], tk_n[k]); else P(" k%d=-", k); }
    { uint64_t all = 0; for (int k = 0; k < NK; k++) all += tk_us[k]; P(" all=%.3f", all / 1000.0 / nt); }
    P(" | ticks-per-frame hist 0..8+:"); for (int i = 0; i < 9; i++) P(" %u", tk_ticks_hist[i]);
    P(" | clock %.0f ns/read, %.1f reads/tick (%.1f/frame), overhead estimate %.3f ms/tick (upper bound, whole window / ticks), dyn lost %u, windows lost %u\n",
      clock_ns, rd / nt, rd / nf, rd * clock_ns / 1e6 / nt, dyn_lost, slots_lost);
    for (unsigned i = 0; i < NID; i++) {
        uint64_t all_us = 0; uint32_t all_n = 0;
        for (int k = 0; k < NK; k++) { all_us += acc_us[k][i]; all_n += acc_n[k][i]; }
        const uint32_t fn = acc_n[FRAME_B][i];
        if (!all_n && !fn) continue;
        P("TICKPROF row %s all=%.3f n=%.2f", id_name[i], all_us / 1000.0 / nt, all_n / nt);
        for (int k = 0; k < NK; k++) { if (tk_n[k] && acc_n[k][i]) P(" k%d=%.3f", k, acc_us[k][i] / 1000.0 / tk_n[k]); else P(" k%d=-", k); }
        P(" fr=%.3f frn=%.2f | %s\n", acc_us[FRAME_B][i] / 1000.0 / nf, fn / nf, id_label[i]);
    }
    for (unsigned c = 0; c < NDC; c++) {
        uint8_t shown[NDYN]; memset(shown, 0, sizeof shown);
        const double den = c == DC_DISP ? nf : nt;
        for (unsigned rank = 0; rank < 10; rank++) {
            unsigned best = NDYN; uint32_t best_us = 0;
            for (unsigned i = 0; i < NDYN; i++)
                if (dtab[i].key && (dtab[i].key >> 28 & 7u) == c && !shown[i] && dtab[i].calls && (best == NDYN || dtab[i].us > best_us)) { best = i; best_us = dtab[i].us; }
            if (best == NDYN) break;
            shown[best] = 1;
            P("TICKPROF cb %s 0x%x calls=%.2f ms=%.3f per %s\n", dc_name[c], dtab[best].key & 0x0FFFFFFFu, dtab[best].calls / den, dtab[best].us / 1000.0 / den, c == DC_DISP ? "frame" : "tick");
        }
    }
    {   const unsigned k = rec_n < NREC ? rec_n : NREC;
        for (unsigned i = 0; i < k; i++) {
            const frec *f = &rec[(rec_n - k + i) % NREC];
            P("TICKPROF frame n=%u gap=%.2f post=%.2f disp=%.2f | per tick ms tick/chao_main/object_pass:", f->n, f->gap / 1000.0, f->post / 1000.0, f->disp / 1000.0);
            for (unsigned j = 0; j < f->n && j < 8; j++) P(" %.2f/%.2f/%.2f", f->tick[j] / 1000.0, f->chao[j] / 1000.0, f->obj[j] / 1000.0);
            P("\n");
        }
    }
#undef P
    __sync_synchronize();
    if (slot_head - slot_tail < SLOTS) slot_head++; else slots_lost++;
    memset(acc_us, 0, sizeof acc_us); memset(acc_n, 0, sizeof acc_n);
    memset(tk_n, 0, sizeof tk_n); memset(tk_us, 0, sizeof tk_us); memset(tk_ticks_hist, 0, sizeof tk_ticks_hist);
    memset(dtab, 0, sizeof dtab);
    frames_win = 0; reads_win0 = reads; win_t0 = t;
}

void sa2v_tp_frame_end(uint64_t t, int window_s) {
    if (!win_t0) { win_t0 = t; reads_win0 = reads; }
    if (!main_state) return;
    frames_win++;
    tk_ticks_hist[fr_ticks > 8 ? 8 : fr_ticks]++;
    cur_rec.n = (uint8_t)(fr_ticks > 8 ? 8 : fr_ticks);
    rec[rec_n % NREC] = cur_rec; rec_n++;
    memset(&cur_rec, 0, sizeof cur_rec);
    fr_ticks = 0;
    if (t - win_t0 >= (uint64_t)(window_s < 1 ? 1 : window_s) * 1000000u) flush_window(t);
}

int sa2v_tp_drain(void (*sink)(const char *line)) {
    static char tmp[SLOT_BYTES];
    int lines = 0;
    while (slot_tail != slot_head) {
        memcpy(tmp, slot[slot_tail % SLOTS], sizeof tmp); tmp[sizeof tmp - 1] = 0;
        __sync_synchronize(); slot_tail++;
        for (char *p = tmp; *p;) { char *e = strchr(p, '\n'); if (e) *e = 0; sink(p); lines++; if (!e) break; p = e + 1; }
    }
    return lines;
}
