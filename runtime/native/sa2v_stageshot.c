/* sa2v_stageshot.c: frame-exact capture of a stage entry / mini-event (test aid, see sa2v_stageshot.h for the run.cfg keys).
 *
 * Why (Jast, rel67): "right before Big Foot's title card it flashes as if the Scourge issue is still present, with a weird camera
 * shot. It just flashes it. Hard to screenshot." The story-route Big Foot starts in a HUD mini-event (the skins code swaps the
 * worn costume -> stock model at its start and back at its end, sa2v_skins_frame), then the boss intro with its caption plays.
 * This module arms the existing GXM burst dump (sa2v_gxm_shot_burst, one BMP per Present, the Present waits for the writer so
 * no frame is skipped) at a precise trigger and logs one STAGESHOT line per presented frame of the window, so the flash frame's
 * image can be matched to the game state and to the model / texlist player 0 had bound for it.
 *
 * Timing: sa2v_stageshot_frame runs at the start of each game frame (GameModeHandler wrapper, before the game's logic and
 * display; the mini-event swap runs in the same hook just after it); sa2v_stageshot_present runs at the Present of that frame,
 * after its display, so a line describes the state the frame was drawn with. Frames presented without a GameModeHandler call
 * (the loading loop 0x428470) are presents too and are counted. The host harness has no GXM: its lines come from the next
 * frame hook (state at the end of the previous frame) with rec = the recording's frame index (tools/census/render_frame.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_stageshot.h"

/* guest reads (little-endian guest, unaligned-safe; no guestcall dependency so the unit test links without the glue) */
static uint32_t gc_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t gc_rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

int sa2v_stageshot_n, sa2v_stageshot_skip, sa2v_stageshot_on, sa2v_stageshot_level = -1, sa2v_stageshot_log;
/* anomaly capture (shot_anom*, sa2v_stageshot.h): save the frames of the log window that differ sharply from the previous drawn frame */
int sa2v_stageshot_anom, sa2v_stageshot_anom_max = 40, sa2v_stageshot_anom_pct = 25, sa2v_stageshot_anom_cam = 15, sa2v_stageshot_anom_min = 100;

#define SS_GAMEMODE   0x0174B040u   /* u32 GameMode: 4 stage init, 5 in stage */
#define SS_FRAMECOUNT 0x0174B03Cu   /* u32 FrameCount */
#define SS_MINIEVENT  0x0174AFF9u   /* u8: HUD mini-event running (set by the mini loader at 0x457272) */
#define SS_LEVEL      0x01934B70u   /* s16 CurrentLevel */
#define SS_GAMESTATE  0x01934BE0u   /* s16 GameState */
#define SS_MAIN_CO1   0x01DEA6C0u   /* EntityData1 *MainCharObj1[8]: +0x14 position */
#define SS_MAIN_CO2   0x01DE9600u   /* CharObj2Base *MainCharObj2[8]: +1 CharID, +3 CharID2 */
#define SS_CHAR_MODELS 0x01DE9620u  /* ModelIndex CharacterModels[532]: 8 bytes, +4 NJS_OBJECT * */
#define SS_CAM_POS    0x01DCFF0Cu   /* camera 0 position (3 floats) */
#define SS_CAM_TGT    0x01DCFF30u   /* camera 0 target */
#define SS_ANIM_CUR   0x178u        /* CharObj2 +0x178 s16 current animation, +0x198 AnimationInfo table (16-byte rows, +2 ModelNum) */
#define SS_ANIM_TABLE 0x198u
#define SS_GUEST_LO   0x00400000u
#define SS_GUEST_HI   0x0A000000u

/* skins (weak: the unit test links without them) */
const char *sa2v_skins_active_name(int ch) __attribute__((weak));
const char *sa2v_skins_model_open_id(const char *key) __attribute__((weak));
int sa2v_skins_redirects_off(void) __attribute__((weak));
int sa2v_skins_mini_restore_pending(void) __attribute__((weak));
#if !defined(__arm__)
unsigned g_frames_presented(void) __attribute__((weak));   /* host harness (prof_glue.c): Presents so far */
int sa2v_present_hold(void) __attribute__((weak));         /* sa2v_skins.c: the GXM Present's frame-hold predicate (host: asked from the frame hook) */
#endif
/* LONGTRI (sa2v_d3d9.c, run.cfg shot_longtri): draws flagged at FrameCount fc or fc - 1 (the line's FrameCount is read at the
 * Present; with the GXM thread it can be one ahead). Weak: absent in the unit test. */
unsigned sa2v_longtri_near(uint32_t fc) __attribute__((weak));
unsigned sa2v_stageshot_longtri(uint32_t fc) { return sa2v_longtri_near ? sa2v_longtri_near(fc) : 0u; }

static void (*ss_log)(const char *line);
static const uint8_t *ss_g;
static int ss_active, ss_fired, ss_have_present;   /* ss_have_present: a Present hook runs (GXM): the host-only step in the frame hook stays off */
static int ss_prev_in, ss_prev_mini, ss_prev_mode = -1, ss_end_prev;
static unsigned ss_rel, ss_skip_left, ss_shots_left, ss_log_left, ss_saved;
static unsigned ss_anom_left, ss_anom_seen, ss_anom_saved;
static sa2v_stageshot_snap ss_prev;   /* the previous DRAWN frame of the window (anomaly reference) */

static void lg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void lg(const char *fmt, ...) {
    if (!ss_log) return;
    char b[960]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    ss_log(b);
}

int sa2v_stageshot_parse_on(const char *v) {
    if (!v) return -1;
    if (!strncmp(v, "load", 4)) return SA2V_SS_ON_LOAD;
    if (!strncmp(v, "init", 4)) return SA2V_SS_ON_INIT;
    if (!strncmp(v, "mini", 4)) return SA2V_SS_ON_MINI;
    if (!strncmp(v, "restore", 7)) return SA2V_SS_ON_RESTORE;
    if (!strncmp(v, "end", 3)) return SA2V_SS_ON_END;
    if (v[0] >= '0' && v[0] <= '4' && (v[1] == 0 || v[1] == '\n' || v[1] == '\r' || v[1] == ' ')) return v[0] - '0';
    return -1;
}
int sa2v_stageshot_active(void) { return ss_active; }
void sa2v_stageshot_reset(void) { ss_active = ss_fired = 0; ss_prev_in = ss_prev_mini = 0; ss_prev_mode = -1; ss_end_prev = 0; ss_prev.valid = 0; }   /* tests / a second capture */

static int ss_ptr_ok(uint32_t p, uint32_t len) { return p >= SS_GUEST_LO && p < SS_GUEST_HI - len; }
static float ss_f(const uint8_t *g, uint32_t va) { float f; uint32_t u = gc_rd32(g + va); memcpy(&f, &u, 4); return f; }

/* node summary of an NJS_OBJECT tree (+4 NJS_CNK_MODEL *, +0x2C child, +0x30 sibling; chunk model +0 vlist, +0x14 radius):
 * nodes / chunk models / models with a vertex list / of those with radius != 0 (the cull-radius fix sets the vertex writers' radius
 * to 0.0, tools/skins/fix_cull_radius.py) and an FNV-1a hash of every model's radius bits (identifies the file: fixed vs unfixed vs stock) */
typedef struct { unsigned nodes, models, vlist, cullable; uint32_t rhash; } ss_tree;
static ss_tree ss_walk(const uint8_t *g, uint32_t root) {
    ss_tree t = { 0, 0, 0, 0, 2166136261u };
    uint32_t st[64]; unsigned sp = 0;
    if (ss_ptr_ok(root, 0x34)) st[sp++] = root;
    while (sp && t.nodes < 1024u) {
        const uint32_t o = st[--sp];
        t.nodes++;
        const uint32_t m = gc_rd32(g + o + 4u), ch = gc_rd32(g + o + 0x2Cu), sib = gc_rd32(g + o + 0x30u);
        if (ss_ptr_ok(m, 0x18)) {
            t.models++;
            const uint32_t r = gc_rd32(g + m + 0x14u);
            for (int k = 0; k < 4; k++) { t.rhash ^= (r >> (8 * k)) & 0xFFu; t.rhash *= 16777619u; }
            if (gc_rd32(g + m)) { t.vlist++; if (r != 0u) t.cullable++; }
        }
        if (ss_ptr_ok(sib, 0x34) && sp < 64u) st[sp++] = sib;
        if (ss_ptr_ok(ch, 0x34) && sp < 64u) st[sp++] = ch;
    }
    return t;
}

int sa2v_stageshot_describe(const void *memory, char *out, unsigned cap) {
    const uint8_t *g = (const uint8_t *)memory;
    if (!g || !out || cap < 2u) return 0;
    const uint32_t mode = gc_rd32(g + SS_GAMEMODE), fc = gc_rd32(g + SS_FRAMECOUNT);
    const int level = (int16_t)gc_rd16(g + SS_LEVEL), state = (int16_t)gc_rd16(g + SS_GAMESTATE), mini = g[SS_MINIEVENT];
    const uint32_t co1 = gc_rd32(g + SS_MAIN_CO1), co2 = gc_rd32(g + SS_MAIN_CO2);
    float p[3] = { 0, 0, 0 };
    if (ss_ptr_ok(co1, 0x20)) for (int k = 0; k < 3; k++) p[k] = ss_f(g, co1 + 0x14u + 4u * (uint32_t)k);
    int n = snprintf(out, cap, "fc=%u lvl=%d mode=%u state=%d mini=%d restore_pending=%d redir=%s p0=(%.1f,%.1f,%.1f) cam=(%.1f,%.1f,%.1f) tgt=(%.1f,%.1f,%.1f)",
                     fc, level, mode, state, mini, sa2v_skins_mini_restore_pending ? sa2v_skins_mini_restore_pending() : -1, sa2v_skins_redirects_off ? (sa2v_skins_redirects_off() ? "off" : "on") : "?",
                     p[0], p[1], p[2], ss_f(g, SS_CAM_POS), ss_f(g, SS_CAM_POS + 4u), ss_f(g, SS_CAM_POS + 8u),
                     ss_f(g, SS_CAM_TGT), ss_f(g, SS_CAM_TGT + 4u), ss_f(g, SS_CAM_TGT + 8u));
    if (n < 0 || (unsigned)n >= cap) return (int)cap - 1;
    if (!ss_ptr_ok(co2, 0x400)) return n + snprintf(out + n, cap - (unsigned)n, " p0=none");
    const int charid = g[co2 + 1u], ch2 = g[co2 + 3u];
    const uint32_t body = gc_rd32(g + SS_CHAR_MODELS + 4u);    /* CharacterModels[0]: Sonic's body */
    const int16_t cur = (int16_t)gc_rd16(g + co2 + SS_ANIM_CUR);
    const uint32_t tab = gc_rd32(g + co2 + SS_ANIM_TABLE);
    unsigned mnum = 0xFFFFu; uint32_t aobj = 0;
    if (ss_ptr_ok(tab, 16u * 300u) && cur >= 0 && cur < 300) {
        mnum = gc_rd16(g + tab + 16u * (uint32_t)cur + 2u);
        if (mnum < 532u) aobj = gc_rd32(g + SS_CHAR_MODELS + 8u * mnum + 4u);
    }
    const ss_tree tb = ss_walk(g, body), ta = aobj && aobj != body ? ss_walk(g, aobj) : tb;
    /* body texlist: Sonic / Shadow +0x394, hunters +0x3F0, mechs +0x448 (sa2v_skins.c sk_player_texlist) */
    const uint32_t tlo = charid <= 1 ? 0x394u : (charid == 3 || charid == 4) ? 0x3F0u : (charid == 5 || charid == 6) ? 0x448u : 0u;
    const uint32_t tl = tlo ? gc_rd32(g + co2 + tlo) : 0u;
    uint32_t tn = 0, tex0 = 0, gbix0 = 0xFFFFFFFFu;
    if (ss_ptr_ok(tl, 8)) {
        const uint32_t arr = gc_rd32(g + tl); tn = gc_rd32(g + tl + 4u);
        if (ss_ptr_ok(arr, 12)) { tex0 = gc_rd32(g + arr + 8u); if (ss_ptr_ok(tex0, 4)) gbix0 = gc_rd32(g + tex0); }
    }
    const char *served = sa2v_skins_model_open_id && charid <= 1 ? sa2v_skins_model_open_id(charid == 0 ? "resource/gd_pc/sonicmdl.prs" : "resource/gd_pc/teriosmdl.prs") : NULL;
    const char *skin = sa2v_skins_active_name ? sa2v_skins_active_name(ch2) : NULL;
    /* served: the last open of the model file, "S<path>" a skin's, "U<path>" a UI pack's, "G" the game's own (sa2v_skins.c sk_note_model_open);
     * a light swap back from the resident cache opens nothing, so this keeps the previous open: the body's rhash is the identity that counts */
    char sv[56];
    if (served && served[0]) { const size_t l = strlen(served + 1); snprintf(sv, sizeof sv, "%c:%s", served[0], l > 44u ? served + 1 + l - 44u : served + 1); served = sv; }
    const size_t sl = served ? strlen(served) : 0;
    n += snprintf(out + n, cap - (unsigned)n,
                  " char=%d/%d anim=%d mnum=%u body=0x%08x[%u/%u/%u/%u r%08x] aobj=0x%08x[%u/%u/%u/%u r%08x] tl=0x%08x n=%u tex0=0x%08x gbix0=%08x served=%s skin=%s",
                  charid, ch2, cur, mnum, body, tb.nodes, tb.models, tb.vlist, tb.cullable, tb.rhash,
                  aobj, ta.nodes, ta.models, ta.vlist, ta.cullable, ta.rhash, tl, tn, tex0, gbix0,
                  !served ? "?" : !served[0] ? "none" : sl > 48u ? served + sl - 48u : served, skin && skin[0] ? skin : "stock");
    return n < (int)cap ? n : (int)cap - 1;
}

/* the values the anomaly test compares between consecutive drawn frames (counts are filled in by the caller) */
void sa2v_stageshot_snap_read(const void *memory, sa2v_stageshot_snap *s) {
    const uint8_t *g = (const uint8_t *)memory;
    memset(s, 0, sizeof *s);
    if (!g) return;
    s->valid = 1;
    s->mode = (int)gc_rd32(g + SS_GAMEMODE); s->state = (int16_t)gc_rd16(g + SS_GAMESTATE); s->mini = g[SS_MINIEVENT];
    for (int k = 0; k < 3; k++) { s->cam[k] = ss_f(g, SS_CAM_POS + 4u * (uint32_t)k); s->tgt[k] = ss_f(g, SS_CAM_TGT + 4u * (uint32_t)k); }
    const uint32_t co1 = gc_rd32(g + SS_MAIN_CO1), co2 = gc_rd32(g + SS_MAIN_CO2);
    if (ss_ptr_ok(co1, 0x20)) for (int k = 0; k < 3; k++) s->p0[k] = ss_f(g, co1 + 0x14u + 4u * (uint32_t)k);
    s->body = s->aobj = gc_rd32(g + SS_CHAR_MODELS + 4u);
    if (ss_ptr_ok(co2, 0x400)) {
        const int16_t cur = (int16_t)gc_rd16(g + co2 + SS_ANIM_CUR);
        const uint32_t tab = gc_rd32(g + co2 + SS_ANIM_TABLE);
        if (ss_ptr_ok(tab, 16u * 300u) && cur >= 0 && cur < 300) {
            const unsigned mnum = gc_rd16(g + tab + 16u * (uint32_t)cur + 2u);
            if (mnum < 532u) s->aobj = gc_rd32(g + SS_CHAR_MODELS + 8u * mnum + 4u);
        }
    }
}
static float ss_dist(const float *a, const float *b) {
    float d = 0; for (int k = 0; k < 3; k++) { const float x = a[k] - b[k]; d += x * x; }
    return d != d ? 1e6f : d > 1e12f ? 1e6f : __builtin_sqrtf(d);   /* NaN / huge (garbage camera) counts as a jump */
}
/* relative change of a count in percent (signed; from 0: +100 per unit), clamped */
static int ss_pct(uint32_t prev, uint32_t cur) {
    const double p = prev ? (double)prev : 1.0, d = ((double)cur - (double)prev) * 100.0 / p;
    return d > 99999.0 ? 99999 : d < -99999.0 ? -99999 : (int)d;
}
int sa2v_stageshot_anomaly(const sa2v_stageshot_snap *p, const sa2v_stageshot_snap *c, char *out, unsigned cap) {
    unsigned n = 0;
    if (!out || cap < 2u) return 0;
    out[0] = 0;
    if (!p->valid || !c->valid) return 0;
#define SS_ADD(...) do { if (n + 1u < cap) { int w_ = snprintf(out + n, cap - n, "%s", n ? "," : ""); if (w_ > 0) n += (unsigned)w_; } \
                         if (n + 1u < cap) { int w_ = snprintf(out + n, cap - n, __VA_ARGS__); if (w_ > 0) n += (unsigned)w_; } \
                         if (n >= cap) n = cap - 1u; } while (0)
    if (c->have_counts && p->have_counts) {
        const uint32_t dm = c->draws > p->draws ? c->draws : p->draws;
        const int pct = sa2v_stageshot_anom_pct > 0 ? sa2v_stageshot_anom_pct : 25;
        if (dm >= (uint32_t)(sa2v_stageshot_anom_min > 0 ? sa2v_stageshot_anom_min : 0)) {
            const int dd = ss_pct(p->draws, c->draws), dt = ss_pct(p->tris, c->tris), dv = ss_pct(p->verts, c->verts);
            if (dd >= pct || dd <= -pct) SS_ADD("draws%+d%%", dd);
            if (dt >= pct || dt <= -pct) SS_ADD("tris%+d%%", dt);
            if (dv >= pct || dv <= -pct) SS_ADD("verts%+d%%", dv);
        }
    }
    const float lim = (float)(sa2v_stageshot_anom_cam > 0 ? sa2v_stageshot_anom_cam : 15);
    const float dc = ss_dist(p->cam, c->cam), dg = ss_dist(p->tgt, c->tgt), dp = ss_dist(p->p0, c->p0);
    if (dc > lim) SS_ADD("cam%.1f", (double)dc);
    if (dg > lim) SS_ADD("tgt%.1f", (double)dg);
    if (dp > lim) SS_ADD("p0%.1f", (double)dp);
    if (p->mode != c->mode) SS_ADD("mode%d>%d", p->mode, c->mode);
    if (p->state != c->state) SS_ADD("state%d>%d", p->state, c->state);
    if (p->mini != c->mini) SS_ADD("mini%d>%d", p->mini, c->mini);
    if (p->body != c->body) SS_ADD("body");
    if (p->aobj != c->aobj) SS_ADD("aobj");
#undef SS_ADD
    return out[0] != 0;
}

static void ss_arm(const char *why) {
    const int n = sa2v_stageshot_n < 0 ? 0 : sa2v_stageshot_n > SA2V_STAGESHOT_MAX_SHOTS ? SA2V_STAGESHOT_MAX_SHOTS : sa2v_stageshot_n;
    const int k = sa2v_stageshot_skip < 0 ? 0 : sa2v_stageshot_skip > 36000 ? 36000 : sa2v_stageshot_skip;
    int m = sa2v_stageshot_log > 0 ? sa2v_stageshot_log : 0;
    if (m < k + n) m = k + n;
    if (m > SA2V_STAGESHOT_MAX_LOG) m = SA2V_STAGESHOT_MAX_LOG;
    const int am = !sa2v_stageshot_anom || sa2v_stageshot_anom_max < 0 ? 0 : sa2v_stageshot_anom_max > SA2V_STAGESHOT_MAX_SHOTS ? SA2V_STAGESHOT_MAX_SHOTS : sa2v_stageshot_anom_max;
    ss_active = 1; ss_fired = 1; ss_rel = 0; ss_saved = 0;
    ss_skip_left = (unsigned)k; ss_shots_left = (unsigned)n; ss_log_left = (unsigned)m;
    ss_anom_left = (unsigned)am; ss_anom_seen = ss_anom_saved = 0; ss_prev.valid = 0;
    lg("STAGESHOT armed at %s: %d frame(s) saved from frame +%d, %d frame(s) logged", why, n, k, m);
    if (sa2v_stageshot_anom)
        lg("STAGESHOT anomaly capture: up to %d frame(s) saved where draws / tris / verts change >= %d %% (frames with >= %d draws), camera / target / "
           "player 0 move > %d units, or GameMode / GameState / mini-event byte / player 0's body or animation model change vs the previous drawn frame",
           am, sa2v_stageshot_anom_pct, sa2v_stageshot_anom_min, sa2v_stageshot_anom_cam);
}

/* one presented frame of the window: 1 = save it */
static int ss_step(uint32_t gfx_frame, int have_counts, uint32_t draws, uint32_t tris, uint32_t verts, uint32_t bb, uint32_t scenes, int held, unsigned burst_next) {
    if (!ss_active) return 0;
    int want = 0;
    if (ss_skip_left) ss_skip_left--;
    else if (ss_shots_left) {
        if (bb || !have_counts) { want = 1; ss_shots_left--; ss_saved++; }
    }
    /* anomaly capture (shot_anom): a drawn frame (every host frame) vs the previous drawn one, inside the log window */
    char anom[160]; anom[0] = 0;
    const unsigned lt = ss_g ? sa2v_stageshot_longtri(gc_rd32(ss_g + SS_FRAMECOUNT)) : 0u;
    if (sa2v_stageshot_anom && ss_log_left && (bb || !have_counts) && ss_g) {
        sa2v_stageshot_snap cur; sa2v_stageshot_snap_read(ss_g, &cur);
        cur.have_counts = have_counts; cur.draws = draws; cur.tris = tris; cur.verts = verts;
        int a = sa2v_stageshot_anomaly(&ss_prev, &cur, anom, sizeof anom);
        if (lt) { const size_t l = strlen(anom); snprintf(anom + l, sizeof anom - l, "%slongtri%u", l ? "," : "", lt); a = 1; }   /* a stretched sprite quad */
        if (a) {
            ss_anom_seen++;
            if (!want && ss_anom_left) { want = 1; ss_anom_left--; ss_anom_saved++; ss_saved++; }
        }
        ss_prev = cur;
    }
    if (ss_log_left) {
        char st[640]; st[0] = 0;
        if (ss_g) sa2v_stageshot_describe(ss_g, st, sizeof st);
        char shot[24]; snprintf(shot, sizeof shot, want ? "burst_%02u.bmp" : "-", burst_next);
        char an[192]; an[0] = 0;
        if (anom[0]) snprintf(an, sizeof an, " ANOM[%s]", anom);
        else if (lt) snprintf(an, sizeof an, " longtri=%u", lt);
        if (have_counts)
            lg("STAGESHOT +%u %s gfx=%u draws=%u tris=%u verts=%u scenes=%u/%u%s%s %s", ss_rel, shot, gfx_frame, draws, tris, verts, bb, scenes,
               !bb ? " (no back-buffer drawing: nothing displayed)" : held ? " HELD (drawn, not displayed)" : "", an, st);
        else
            lg("STAGESHOT +%u rec=%u%s%s %s", ss_rel, gfx_frame, held ? " HELD (host: the Vita would not display it)" : "", an, st);
        ss_log_left--;
    }
    ss_rel++;
    if (!ss_log_left && !ss_shots_left) {
        ss_active = 0;
        if (sa2v_stageshot_anom) lg("STAGESHOT done: %u frame(s) saved, %u logged; anomalies %u (%u saved, cap %d)", ss_saved, ss_rel, ss_anom_seen, ss_anom_saved, sa2v_stageshot_anom_max);
        else lg("STAGESHOT done: %u frame(s) saved, %u logged", ss_saved, ss_rel);
    }
    return want;
}

/* trigger 'end': the first frame PRESENTED after the mini-event byte cleared = the frame the mini-event ended in (its destructor clears the byte
 * during the object pass, so this frame was drawn before any frame hook could react: the camera-reset frame, sa2v_skins.c sa2v_present_hold) */
static int ss_end_check(void) {
    const uint8_t *g = ss_g;
    if (!g || ss_fired || sa2v_stageshot_on != SA2V_SS_ON_END) return 0;
    const int level = (int16_t)gc_rd16(g + SS_LEVEL), in = gc_rd32(g + SS_GAMEMODE) == 5u && gc_rd32(g + SS_MAIN_CO2) != 0u;
    const int mini = in && g[SS_MINIEVENT] != 0, fire = in && !mini && ss_end_prev && (sa2v_stageshot_level < 0 || level == sa2v_stageshot_level);
    ss_end_prev = mini;
    if (fire) { char b[112]; snprintf(b, sizeof b, "the mini-event end (the first frame drawn after it, before the costume restore), level %d", level); ss_arm(b); }
    return fire;
}
int sa2v_stageshot_present(uint32_t gfx_frame, uint32_t draws, uint32_t tris, uint32_t verts, uint32_t bb_scenes, uint32_t scenes, int held, unsigned burst_next) {
    ss_have_present = 1;
    if (sa2v_stageshot_on == SA2V_SS_ON_END) ss_end_check();
    return ss_step(gfx_frame, 1, draws, tris, verts, bb_scenes, scenes, held, burst_next);
}

void sa2v_stageshot_frame(const void *memory, void (*log)(const char *line)) {
#if !defined(__arm__)
    static int env_read;   /* host: SA2V_SHOT_BURST_STAGE / _SKIP / _ON / _LEVEL / _LOG = the run.cfg keys */
    if (!env_read) {
        env_read = 1;
        const char *e;
        if ((e = getenv("SA2V_SHOT_BURST_STAGE"))) sa2v_stageshot_n = atoi(e);
        if ((e = getenv("SA2V_SHOT_BURST_SKIP"))) sa2v_stageshot_skip = atoi(e);
        if ((e = getenv("SA2V_SHOT_BURST_ON")) && sa2v_stageshot_parse_on(e) >= 0) sa2v_stageshot_on = sa2v_stageshot_parse_on(e);
        if ((e = getenv("SA2V_SHOT_BURST_LEVEL"))) sa2v_stageshot_level = atoi(e);
        if ((e = getenv("SA2V_SHOT_BURST_LOG"))) sa2v_stageshot_log = atoi(e);
        if ((e = getenv("SA2V_SHOT_ANOM"))) sa2v_stageshot_anom = atoi(e);
        if ((e = getenv("SA2V_SHOT_ANOM_MAX"))) sa2v_stageshot_anom_max = atoi(e);
        if ((e = getenv("SA2V_SHOT_ANOM_PCT"))) sa2v_stageshot_anom_pct = atoi(e);
        if ((e = getenv("SA2V_SHOT_ANOM_CAM"))) sa2v_stageshot_anom_cam = atoi(e);
        if ((e = getenv("SA2V_SHOT_ANOM_MIN"))) sa2v_stageshot_anom_min = atoi(e);
    }
#endif
    if (sa2v_stageshot_n <= 0 && sa2v_stageshot_log <= 0) return;
    const uint8_t *g = (const uint8_t *)memory;
    if (!g) return;
    ss_g = g; if (log) ss_log = log;
#if !defined(__arm__)
    /* host: no GXM Present hook; the frame that just presented is described here (its end state), rec = its recording index */
    if (!ss_have_present && sa2v_stageshot_on == SA2V_SS_ON_END) ss_end_check();   /* the frame that just presented ended the mini-event: it is +0 */
    if (!ss_have_present) {   /* host: the GXM Present's hold predicate (sa2v_skins.c) asked once per presented frame, as the Vita does */
        const int held = sa2v_present_hold ? sa2v_present_hold() > 0 : 0;
        if (ss_active) { const unsigned pr = g_frames_presented ? g_frames_presented() : 0u; ss_step(pr ? pr - 1u : 0u, 0, 0, 0, 0, 0, 0, held, 0); }
    }
#endif
    const int mode = (int)gc_rd32(g + SS_GAMEMODE), level = (int16_t)gc_rd16(g + SS_LEVEL), mini = g[SS_MINIEVENT] != 0;
    const int in = mode == 5 && gc_rd32(g + SS_MAIN_CO2) != 0u;
    const int lvl_ok = sa2v_stageshot_level < 0 || level == sa2v_stageshot_level;
    if (!ss_fired && lvl_ok) {
        const char *why = NULL;
        switch (sa2v_stageshot_on) {
        case SA2V_SS_ON_LOAD:    if (in && !ss_prev_in) why = "the first stage frame (GameMode 5, player 0 present)"; break;
        case SA2V_SS_ON_INIT:    if (mode == 4 && ss_prev_mode != 4) why = "the first GameMode-4 frame (stage init)"; break;
        case SA2V_SS_ON_MINI:    if (in && mini && !ss_prev_mini) why = "the mini-event start (stock-model swap frame)"; break;
        case SA2V_SS_ON_RESTORE: if (in && !mini && ss_prev_mini) why = "the mini-event end (skin restore frame)"; break;
        default: break;
        }
        if (why) {
            char b[96]; snprintf(b, sizeof b, "%s, level %d", why, level);
            ss_arm(b);
        }
    }
    ss_prev_in = in; ss_prev_mini = in && mini; ss_prev_mode = mode;
}
