/* sa2v_chaoprize_game.c: game hooks of the Chao prizes. Only linked when CMake's SA2V_CHAOPRIZE is ON.
 * Offsets and calls: docs/features/CHAO_PRIZES_RE.md (VERIFIED from the unpacked exe unless said otherwise).
 *  - sub_535f00 (a Chao gets an item's stat points; EAX Chao, DX item, [esp+4] kind): Chaos Drive Power rewrites the four
 *    drive rows before the original reads them; Lucky Chaos Drives re-creates the eaten drive next to the Chao.
 *  - sub_48eef0 (Chaos Drive exec, [esp+4] = object): Magnetic Chaos Drives pulls a lying drive toward the player.
 *  - sa2v_chaoprize_frame (called from sa2v_mods_frame): hands pending prize drives to the player. */
#include <stdint.h>
#include <string.h>
#include "sa2v_bootpause.h"
#include "sa2v_guestcall.h"
#include "sa2v_options.h"
#include "sa2v_chaoprize.h"
#include "sa2v_prizeui.h"
#include "sa2v_stamp_snd.h"
#include "sa2v_menu.h"
#include "sa2v_notifysnd.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* 960x544 virtual UI coordinates -> SA2 640x480 menu sprite space */
#define CP_MENU_K   (480.0f / 544.0f)
#define CP_MENU_X0  ((640.0f - 960.0f * CP_MENU_K) * 0.5f)
typedef struct { float x, y, sx, sy; sa2v_texanim a; } cp_mapped;
static int cp_map_sprite(const pz_sprite *s, int dx, int dy, const pz_region *r, int pw_w, int ph_h, cp_mapped *o) {
    if (!s || !r || !o || pw_w <= 0 || ph_h <= 0 || !r->w || !r->h || s->w <= 0 || s->h <= 0) return 0;
    if (r->x + r->w > pw_w || r->y + r->h > ph_h) return 0;
    pz_region rc;
    if (s->cl | s->ct | s->cr | s->cb) {
        const int x0 = r->x + (r->w * s->cl + 128) / 256, x1 = r->x + r->w - (r->w * s->cr + 128) / 256;
        const int y0 = r->y + (r->h * s->ct + 128) / 256, y1 = r->y + r->h - (r->h * s->cb + 128) / 256;
        if (x1 <= x0 || y1 <= y0) return 0;
        rc.page = r->page; rc.x = (uint16_t)x0; rc.y = (uint16_t)y0; rc.w = (uint16_t)(x1 - x0); rc.h = (uint16_t)(y1 - y0);
        r = &rc;
    }
    const int u1 = (int)((long)r->x * 256 / pw_w), v1 = (int)((long)r->y * 256 / ph_h);
    const int u2 = (int)(((long)(r->x + r->w) * 256 + pw_w - 1) / pw_w), v2 = (int)(((long)(r->y + r->h) * 256 + ph_h - 1) / ph_h);
    const float tx0 = (float)u1 * (float)pw_w / 256.0f, ty0 = (float)v1 * (float)ph_h / 256.0f;
    const float tw = (float)(u2 - u1) * (float)pw_w / 256.0f, th = (float)(v2 - v1) * (float)ph_h / 256.0f;
    const float kx = (float)s->w / (float)r->w, ky = (float)s->h / (float)r->h;
    const float x0 = (float)(s->x + dx) - ((float)r->x - tx0) * kx, y0 = (float)(s->y + dy) - ((float)r->y - ty0) * ky;
    const int iw = (int)lroundf(tw), ih = (int)lroundf(th);
    if (iw <= 0 || ih <= 0) return 0;
    o->x = x0 * CP_MENU_K + CP_MENU_X0;
    o->y = y0 * CP_MENU_K;
    o->sx = tw * kx * CP_MENU_K / (float)iw;
    o->sy = th * ky * CP_MENU_K / (float)ih;
    o->a.sx = (int16_t)iw; o->a.sy = (int16_t)ih; o->a.cx = 0; o->a.cy = 0;
    o->a.u1 = (int16_t)u1; o->a.v1 = (int16_t)v1; o->a.u2 = (int16_t)u2; o->a.v2 = (int16_t)v2;
    o->a.texid = (int16_t)r->page; o->a.attr = 0;
    return 1;
}
#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
#else
#  include <time.h>
#endif

void sa2v_chaoprize_queue_text(void *state, uint8_t *g, const pz_sprite *dl, int n, float z0);
static void popup_arm(int karate, int won, const sa2v_prize_t *p, const char *unlock, int portrait);
static void popup_release(int kind);
static uint64_t cp_now_ms(void);
static int cp_race_state = -1;   /* the race master's state as the last call of its wrap saw it (popup dismissal) */
static void popup_poll_karate(void);
extern int sa2v_chaoprize_debug;
extern void sa2v_gxm_request_shot(const char *path);
static void cp_log(const char *l);
static void ask_unlock(int kind, int a, int b, int c, char *name, unsigned cap, int *portrait) {
    (void)kind; (void)a; (void)b; (void)c;
    if (name && cap) name[0] = 0;
    if (portrait) *portrait = -1;
}
extern int  sa2v_audio_vita_oneshot(const int16_t *pcm, uint32_t frames, uint32_t rate, float vol) __attribute__((weak));
extern void sa2v_audio_vita_oneshot_poll(void) __attribute__((weak));
extern void sa2v_audio_vita_oneshot_stop(void) __attribute__((weak));
static void progress_event(int kind, int a, int b, int c, int won) { (void)kind; (void)a; (void)b; (void)c; (void)won; }

/* ---- test aids (run.cfg chaoprize_test=N / chaoprize_preview_test=K; host env SA2V_CHAOPRIZE_TEST / SA2V_CHAOPRIZE_PREVIEW_TEST) */
int sa2v_chaoprize_test_n;
int sa2v_chaoprize_preview_test;

#define CP_MAIN_CHAR_OBJ  0x01DEA6C0u   /* MainCharObj1[p] = [0x1DEA6C0 + 4p] = the player's CharObj1 itself: pos at [obj+0x14] (NOT an ObjectMaster; sa2v_camnat.c's lift of 0x4F0537 reads it that way) */
#define CP_FN_DRIVE_SPAWN 0x00545600u   /* cdecl (colour, &pos, &vel, slot) */
#define CP_FN_DRIVE_SLOT  0x0052F9E0u   /* ECX = 2: free save slot for a drive, 0 = none */
#define CP_SPAWN_EVERY    8u            /* frames between direct spawns in a garden (the game's own fly-out uses 16) */

static uint32_t cp_rd32(const uint8_t *g, uint32_t va) { return gc_rd32(g + va); }
static int cp_pos_of(const uint8_t *g, uint32_t obj, float out[3]) {   /* pos of an object: [[obj+0x34]+0x14] */
    if (!obj) return 0;
    const uint32_t twp = cp_rd32(g, obj + 0x34);
    if (!twp) return 0;
    memcpy(out, g + twp + 0x14, 12);
    return 1;
}

/* Create a Chaos Drive of game colour c at pos with velocity vel. Uses the scratch area under ESP like gc_put_string. */
static int cp_spawn_drive(void *state, uint8_t *g, int colour, const float pos[3], const float vel[3]) {
    const uint32_t slot = gc_call_ecx(state, CP_FN_DRIVE_SLOT, 2);
    if (!slot) return 0;
    const uint32_t b = (gc_rd32((uint8_t *)state + GC_ESP) - 0x130u) & ~0xFu;
    memcpy(g + b, pos, 12); memcpy(g + b + 16, vel, 12);
    const uint32_t args[4] = { (uint32_t)colour, b, b + 16, slot };
    gc_call(state, CP_FN_DRIVE_SPAWN, NULL, 4, args);
    return 1;
}

void *__real_sub_535f00(void *state, uint32_t pc, void *memory);

__attribute__((used, retain))
void *__wrap_sub_535f00(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    sa2v_chaoprize_drive_strong = 0;
    sa2v_chaoprize_drive_power(g, sa2v_opt.chao_drive_power);
    if (sa2v_opt.chao_drive_lucky) {
        const uint8_t *s = (const uint8_t *)state;
        const uint32_t esp = gc_rd32(s + GC_ESP), kind = gc_rd32(g + esp + 4);
        const uint32_t dx = gc_rd32(s + GC_EDX) & 0xFFFFu;
        if (kind == 2 && dx >= SA2V_DRIVE_ID0 && dx < SA2V_DRIVE_ID0 + 4 && sa2v_chaoprize_lucky_roll()) {
            float pos[3]; const float vel[3] = { 0, 0, 0 };
            if (cp_pos_of(g, gc_rd32(s + GC_EAX), pos)) cp_spawn_drive(state, g, (int)dx - SA2V_DRIVE_ID0, pos, vel);
        }
    }
    return __real_sub_535f00(state, pc, memory);
}

void *__real_sub_48eef0(void *state, uint32_t pc, void *memory);

__attribute__((used, retain))
void *__wrap_sub_48eef0(void *state, uint32_t pc, void *memory) {
    if (sa2v_opt.chao_drive_magnet) {
        uint8_t *g = (uint8_t *)memory;
        const uint32_t obj = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4);
        const uint32_t twp = obj ? cp_rd32(g, obj + 0x34) : 0;
        float target[3];
        if (twp && twp < 0x10000000u - 0x20u && g[twp] == 0 && sa2v_chaoprize_player_pos(g, target)) {   /* mode 0 = lying around */
            float pos[3]; memcpy(pos, g + twp + 0x14, 12);
            if (sa2v_chaoprize_magnet_step(pos, target)) memcpy(g + twp + 0x14, pos, 12);
        }
    }
    return __real_sub_48eef0(state, pc, memory);
}

/* ---- Race result: wrap sub_52bfa0 (race master exec, [esp+4] = object, work = [obj+0x40], state dword at work+0).
 * State 6 is the result handler and runs once, then sets state 7 (RE doc pass 2). The player's Chao is [0x1DCFAF0]; the finish
 * order is the array of Chao objects at 0x19F6418 (index 0 = winner). */
#define CP_RACE_CAT    0x01A0FBD3u
#define CP_RACE_COURSE 0x01A0FBD4u
#define CP_RACE_LEVEL  0x01A0FBD5u
#define CP_RACE_ORDER  0x019F6418u
#define CP_RACE_PLAYER 0x01DCFAF0u
void *__real_sub_52bfa0(void *state, uint32_t pc, void *memory);

static int cp_flags(int on, int lose_ok) { return (on ? SA2V_PRIZE_F_ON : 0) | (lose_ok ? SA2V_PRIZE_F_LOSE : 0); }

__attribute__((used, retain))
void *__wrap_sub_52bfa0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    static uint32_t awarded_obj;   /* race master instance already handled (cleared when its state falls below 6) */
    const uint32_t obj = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4);
    const uint32_t work = obj ? cp_rd32(g, obj + 0x40) : 0;
    const uint32_t st = work ? cp_rd32(g, work) : 0;
    if (st < 6 && awarded_obj == obj) awarded_obj = 0;
    memory = __real_sub_52bfa0(state, pc, memory);
    {   /* race master states: 6 result (award), 7-8 reward bookkeeping, 9 CONGRATULATIONS wait, 0xA emblem / medal task, 0xB final fade, 0xC leave (disassembly of 0x52BFA0's table) */
        static uint32_t last_st = ~0u;
        const uint32_t st2 = work ? cp_rd32(g, work) : 0;
        static uint64_t t9;
        if (st2 != last_st) {
            if (st2 == 9) t9 = cp_now_ms();
            if (sa2v_chaoprize_debug) { char m[100]; snprintf(m, sizeof m, "CHAOPRIZE race master state %u -> %u", (unsigned)last_st, (unsigned)st2); cp_log(m); }
            last_st = st2;
        }
        cp_race_state = (int)st2;
        /* state 9 (the CONGRATULATIONS / TRY AGAIN wait, ~16.6 s in the hand test) starts BEFORE the text shows: release about 9 s into it
         * (Jast's shots: released at the start it had expired when the text appeared); a shorter state releases at 0xA at the latest */
        if ((st2 == 9 && cp_now_ms() - t9 >= 9000u) || st2 >= 0xA) popup_release(0);
    }
    if (st == 6 && awarded_obj != obj) {
        const uint32_t player = cp_rd32(g, CP_RACE_PLAYER);
        int place = 99;
        for (int i = 0; i < 8; i++) if (cp_rd32(g, CP_RACE_ORDER + 4u * (unsigned)i) == player) { place = i; break; }
        awarded_obj = obj;
        char un[40]; int pt = -1;
        ask_unlock(0, g[CP_RACE_CAT], g[CP_RACE_COURSE], g[CP_RACE_LEVEL], un, sizeof un, &pt);   /* before the event: afterwards it is unlocked */
        progress_event(0, g[CP_RACE_CAT], g[CP_RACE_COURSE], g[CP_RACE_LEVEL], place == 0);   /* progression sees every race, prizes on or off */
        if (sa2v_chaoprize_award_race(g, cp_flags(sa2v_opt.chao_race_prize, sa2v_opt.chao_lose_prize), g[CP_RACE_CAT], g[CP_RACE_COURSE], g[CP_RACE_LEVEL], place, NULL, 0))
            popup_arm(0, place == 0, &sa2v_chaoprize_last.prize, place == 0 ? un : NULL, pt);
    }
    return memory;
}

/* ---- Karate: wrap sub_542da0 (exec, [esp+4] = object, twp = [obj+0x34], state byte twp+0). W = [0x1A5D148]:
 * +5 mode (0 = tournament), +6 tournament 0..3, +7 round, +0xB round result (0 won, 1 lost, 2 draw). */
#define CP_KARATE_W 0x01A5D148u
static uint32_t cp_tick;   /* frames seen by sa2v_chaoprize_frame */
static unsigned area_settled; static int area_prev = -1;   /* frames the area id has been the same */
static uint32_t disp_stamp, disp_calls;   /* the last tick / count of calls of sa2v_chaoprize_display */
static struct { int state; uint32_t stamp; } ms = { -1, 0 };   /* the race entrance manager's (sub_533100) state byte, same idea */
static struct { int state; uint32_t stamp; uint64_t t5; } ks = { -1, 0, 0 };   /* last karate state byte seen by the wrap and the frame tick it was seen in */

/* ---- race entrance manager (exec 0x533100, [esp+4] = object, state byte at [obj+0x34]+0): records the state it ends the frame in. */
void *__real_sub_533100(void *state, uint32_t pc, void *memory);
__attribute__((used, retain))
void *__wrap_sub_533100(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    const uint32_t obj = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4);
    memory = __real_sub_533100(state, pc, memory);
    const uint32_t twp = obj ? cp_rd32(g, obj + 0x34) : 0;
    if (twp) { ms.state = g[twp]; ms.stamp = cp_tick; }
    return memory;
}

void *__real_sub_542da0(void *state, uint32_t pc, void *memory);

__attribute__((used, retain))
void *__wrap_sub_542da0(void *state, uint32_t pc, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    static int lost_paid;   /* the consolation prize of this tournament run was given (cleared at the tournament select, state 5) */
    const uint32_t obj = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4);
    const uint32_t twp = obj ? cp_rd32(g, obj + 0x34) : 0;
    const int before = twp ? g[twp] : -1;
    memory = __real_sub_542da0(state, pc, memory);
    if (twp) {
        const int after = g[twp];
        if (after != ks.state && sa2v_chaoprize_debug) { char m[100]; snprintf(m, sizeof m, "CHAOPRIZE karate state %d -> %d", ks.state, after); cp_log(m); }
        popup_poll_karate();   /* shows about 5 s after the champion state 14 (or the lost-round award) */
        if (after == 5 && ks.state != 5) ks.t5 = cp_now_ms();   /* the tournament select was entered: its menu slides in for a moment */
        ks.state = after; ks.stamp = cp_tick;
        const uint32_t w = cp_rd32(g, CP_KARATE_W);
        if (after == 5) lost_paid = 0;
        if (w && after != before && g[w + 5] == 0) {   /* tournament mode, a state was just entered */
            const int fl = cp_flags(sa2v_opt.chao_karate_prize, sa2v_opt.chao_lose_prize), tour = g[w + 6], round = g[w + 7];
            char un[40]; int pt = -1;
            if (after == 12 && g[w + 0xB] == 0) { progress_event(1, tour, round, 0, 1); sa2v_chaoprize_award_karate(g, fl, 0, tour, NULL, 0); }
            else if (after == 12 && g[w + 0xB] == 1 && !lost_paid) {
                lost_paid = 1; progress_event(1, tour, round, 0, 0);
                if (sa2v_chaoprize_award_karate(g, fl, 2, tour, NULL, 0)) popup_arm(1, 0, &sa2v_chaoprize_last.prize, NULL, -1);
            }
            else if (after == 14) {
                ask_unlock(1, tour, -1, 0, un, sizeof un, &pt);
                progress_event(1, tour, -1, 0, 1);
                if (sa2v_chaoprize_award_karate(g, fl, 1, tour, NULL, 0)) popup_arm(1, 1, &sa2v_chaoprize_last.prize, un, pt);
                else if (un[0]) { sa2v_prize_t z; memset(&z, 0, sizeof z); popup_arm(1, 1, &z, un, pt); }
            }
        }
    }
    return memory;
}

/* ---- PRIZE window (prize preview). Pieces: sa2v_prize.pak/.reg baked by tools/chaoprize/make_prize_pak.py, loaded once into a game
 * texlist (LoadCharTextures through a VFS redirect, like the shop pak); missing files = nothing is drawn. The window is composed
 * from the pieces (sa2v_prizeui.c) and drawn with njDrawSprite2D (sa2v_menu_sprite_now) every frame the screen is up; the sprite
 * list is rebuilt only when the highlighted entry changes. */
#define CP_AREA_KARATE   0xBu
#define CP_ENT_ACTIVE    0x01A5CC20u   /* entrance menu manager work: non-zero while a race select screen runs */
#define CP_KARATE_MAIN   0x01A5D14Cu
#define CP_PRIZE_NAME    "sa2v_prize"
#define CP_KARATE_MENU_MS 1200u  /* the karate tournament menu's slide-in, plus a margin: 700 ms was still slightly too early (Jast 2026-11-05), 1200 ms by his report, not measured */
#define CP_PRIZE_Z       (-0.2f)   /* in front of the game's own 2D (the SONIC TEAM logo drew over -3.0; larger = nearer, HYPOTHESIS: checked on the Vita) */
static struct {
    uint32_t tl; int tried;
    pz_regions reg;
    uint32_t key; int have; pz_sprite dl[PZ_MAX_DRAW]; int n;     /* cached window of the current entry */
    pz_view view; char unlock[40]; int anim;                         /* the entry's view while an unlock row shows: re-laid out every drawn frame (the portrait's sparkle moves) */
    int cat_cursor; uint32_t cat_stamp;                              /* race category screen: cursor + frame it was drawn */
    int load_area, load_mode, seen_area, seen_mode; uint32_t tex[PZ_MAX_PAGES]; int ntex;   /* what the texlist belongs to */
    int test_done; uint32_t show; uint64_t vis_t0; uint32_t vis_prev;   /* the select window's fade-in start / last tick it was prepared */   /* show: the frame tick the preview window was asked for */
} pw;

static const char *prize_root(void) {
#if defined(__arm__)
    return "ux0:data/sa2v/mods/ui/prize";
#else
    const char *e = getenv("SA2V_PRIZE_ROOT");
    return e && *e ? e : "build/prizeui";
#endif
}
static uint8_t *cp_slurp(const char *path, unsigned long *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    uint8_t *b = NULL; unsigned long len = 0;
    if (fseek(f, 0, SEEK_END) == 0) { long l = ftell(f); if (l > 0 && l < (1l << 20)) len = (unsigned long)l; }
    if (len && fseek(f, 0, SEEK_SET) == 0 && (b = malloc(len)) && fread(b, 1, len, f) != len) { free(b); b = NULL; }
    fclose(f); *n = len; return b;
}
static void cp_log(const char *l) { if (sa2v_chaoprize_log) sa2v_chaoprize_log(l); }
/* ---- texture lifetime. ROOT CAUSE of the garbage blocks (hand test 3, shots 164654 / 164818): the texlist was loaded once and cached in pw.tl,
 * but the game releases / reuses its texture slots when an area or a level (the race course, the karate arena) loads, so later draws
 * sampled other textures. Same rule as sa2v_skinmenu.c's stage-owned texlists: the list belongs to one area + game mode. We remember
 * both and the texture handle words of the list; the first frame any of them differs the list is dropped (freed only while its handles
 * are still intact, i.e. the game did not release it) and the next draw loads it again. A failed load is retried only after the next
 * area / mode change, so it can never reload every frame. */
static int tex_snapshot(const uint8_t *g, uint32_t tl, uint32_t out[PZ_MAX_PAGES]) {   /* NJS_TEXLIST {NJS_TEXNAME *textures; nb}, NJS_TEXNAME 12 bytes: texaddr at +8 */
    const uint32_t tp = cp_rd32(g, tl), nb = cp_rd32(g, tl + 4);
    if (!tp || tp >= 0x10000000u || nb < 1 || nb > PZ_MAX_PAGES) return 0;
    for (uint32_t i = 0; i < nb; i++) out[i] = cp_rd32(g, tp + 12u * i + 8u);
    return (int)nb;
}
static void prize_track(void *state, uint8_t *g) {   /* every frame, cheap */
    const int area = (int)cp_rd32(g, SA2V_GUEST_AREA), mode = (int)cp_rd32(g, 0x0174B040u);
    if (area != pw.seen_area || mode != pw.seen_mode) { pw.seen_area = area; pw.seen_mode = mode; pw.tried = 0; }
    if (!pw.tl) return;
    const char *why = NULL;
    uint32_t cur[PZ_MAX_PAGES]; int intact = 0;
    const int n = tex_snapshot(g, pw.tl, cur);
    if (n == pw.ntex && n > 0) { intact = 1; for (int i = 0; i < n; i++) if (cur[i] != pw.tex[i] || !cur[i]) intact = 0; }
    if (area != pw.load_area) why = "area changed";
    else if (mode != pw.load_mode) why = "game mode changed";
    else if (pw.ntex > 0 && !intact) why = "texture handles changed";
    if (!why) return;
    char m[160]; snprintf(m, sizeof m, "CHAOPRIZE texlist %08x dropped: %s (area %d->%d mode %d->%d, handles %s)", (unsigned)pw.tl, why, pw.load_area, area, pw.load_mode, mode, intact ? "intact: freed" : "gone: not freed");
    cp_log(m);
    if (intact) sa2v_menu_free_texlist(state, g, pw.tl);
    pw.tl = 0; pw.ntex = 0;
}
static int prize_load(void *state, uint8_t *g) {
    if (pw.tl) return 1;
    if (pw.tried) return 0;
    pw.tried = 1;
    char pak[300], rp[300], m[340];
    snprintf(pak, sizeof pak, "%s/%s.pak", prize_root(), CP_PRIZE_NAME); snprintf(rp, sizeof rp, "%s/%s.reg", prize_root(), CP_PRIZE_NAME);
    unsigned long n = 0; uint8_t *b = cp_slurp(rp, &n);
    const int ok = pz_parse_reg(b, n, &pw.reg); free(b);
    FILE *f = ok ? fopen(pak, "rb") : NULL;
    if (!f) { snprintf(m, sizeof m, "CHAOPRIZE preview: no usable %s (%s): prize window off", ok ? pak : rp, ok ? "pak missing" : "reg missing or wrong"); cp_log(m); return 0; }
    long pak_kb = 0; if (fseek(f, 0, SEEK_END) == 0) pak_kb = ftell(f) / 1024;
    fclose(f);
    sa2v_menu_pak_redirect(CP_PRIZE_NAME, pak);
    pw.tl = sa2v_menu_load_texlist(state, g, CP_PRIZE_NAME);
    pw.load_area = (int)cp_rd32(g, SA2V_GUEST_AREA); pw.load_mode = (int)cp_rd32(g, 0x0174B040u);
    pw.ntex = pw.tl ? tex_snapshot(g, pw.tl, pw.tex) : 0;
    if (pw.tl && pw.ntex != pw.reg.npages) {   /* not our pak (the game fell through to a missing .PRS: the count is whatever was on its stack): never draw from it */
        snprintf(m, sizeof m, "CHAOPRIZE preview: texlist %08x has %u textures, the pak has %d: not used", (unsigned)pw.tl, (unsigned)cp_rd32(g, pw.tl + 4), pw.reg.npages); cp_log(m);
        pw.tl = 0; pw.ntex = 0; return 0;
    }
    snprintf(m, sizeof m, "CHAOPRIZE preview: %s texlist %08x (area %d mode %d, %d texture handles)", pw.tl ? "loaded" : "LoadCharTextures failed", (unsigned)pw.tl, pw.load_area, pw.load_mode, pw.ntex); cp_log(m);
    return pw.tl != 0;
}

/* the window for one entry: kind 0 = a race (cat/course/level as the game's globals), 1 = karate tournament `a` */
static int prize_view(int kind, int a, int b, int c, pz_view *v) {
    memset(v, 0, sizeof *v); v->portrait = -1;
    int unlock_kind = kind, ua = a, ub = b, uc = c;
    if (kind == 1) { if (!sa2v_chaoprize_karate(a, &v->win)) return 0; v->karate = 1; ub = -1; uc = 0; }
    else {
        int tc, tco, tl;
        if (!sa2v_chaoprize_map_race(a, b, c, &tc, &tco, &tl) || !sa2v_chaoprize_lookup(tc, tco, tl, &v->win)) return 0;
    }
    if (sa2v_opt.chao_lose_prize) { v->has_lose = 1; sa2v_chaoprize_consolation(&v->win, &v->lose); }
    (void)unlock_kind; (void)ua; (void)ub; (void)uc;
    return 1;
}

static void prize_draw(void *state, uint8_t *g, int kind, int a, int b, int c) {
    if (!sa2v_opt.chao_prize_preview || !prize_load(state, g)) return;
    const uint32_t key = (uint32_t)(kind + 1) << 28 ^ (uint32_t)(a & 0xFF) << 20 ^ (uint32_t)(b & 0xFF) << 12 ^ (uint32_t)(c & 0xFF) << 4
                         ^ (uint32_t)sa2v_opt.chao_lose_prize;
    if (!pw.have || pw.key != key) {   /* entry changed: rebuild the window (and log which entry it shows) */
        pz_view v; pw.have = 1; pw.key = key; pw.n = 0;
        pw.anim = 0;
        if (prize_view(kind, a, b, c, &v)) {
            if (v.unlock) { snprintf(pw.unlock, sizeof pw.unlock, "%s", v.unlock); v.unlock = pw.unlock; pw.view = v; pw.anim = 1; }   /* the name may live in the caller's buffer: keep a copy */
            pw.n = pz_layout(&pw.reg, &v, pw.dl, PZ_MAX_DRAW, NULL, NULL, NULL, NULL);
            char m[120]; snprintf(m, sizeof m, "CHAOPRIZE preview kind=%d a=%d b=%d c=%d -> %d sprites%s", kind, a, b, c, pw.n, v.unlock ? " +unlock" : ""); cp_log(m);
        }
    }
    if (cp_tick - pw.vis_prev > 2u) pw.vis_t0 = cp_now_ms();   /* it was not on screen a moment ago: fade it in */
    pw.vis_prev = cp_tick;
    pw.show = cp_tick;   /* drawn by draw_frame_lists (after the game's display pass, or here when no display hook runs) */
}

/* ---- (round 6) the race category screen is NOT hooked: sub_555190 is a per-item draw (5 calls a frame), it rebuilt the window 5x a frame
 * and overlapped the Chao Race menu. */

/* ---- debug aid: run.cfg chaoprize_debug=1 (env SA2V_CHAOPRIZE_DEBUG): one line per second with the gate candidates */
int sa2v_chaoprize_debug;
static uint64_t cp_now_ms(void) {
#if defined(__arm__)
    return sceKernelGetProcessTimeWide() / 1000u;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}
static int race_master_state(const uint8_t *g) {   /* race master object saved in [0x1A5AF18], work = [obj+0x40], state dword at work+0; -1 = none */
    const uint32_t o = cp_rd32(g, 0x01A5AF18u), w = o ? cp_rd32(g, o + 0x40) : 0;
    return w && w < 0x10000000u ? (int)cp_rd32(g, w) : -1;
}
static void prize_debug(uint8_t *g) {
    static uint64_t last;
    const uint64_t t = cp_now_ms();
    if (t - last < 1000u) return;
    last = t;
    const uint32_t w = cp_rd32(g, CP_KARATE_W), kobj = cp_rd32(g, CP_KARATE_MAIN);
    char m[300];
    snprintf(m, sizeof m, "CHAOPRIZE dbg area=%d mode=%d ent=%08x race=%d/%d/%d W=%08x kobj=%08x wcur=%d wtour=%d wmode=%d | karate wrap: state=%d age=%u | mgr=%d age=%u rm=%d | disp calls=%u age=%u",
             (int)cp_rd32(g, SA2V_GUEST_AREA), (int)cp_rd32(g, 0x0174B040u), (unsigned)cp_rd32(g, CP_ENT_ACTIVE), g[CP_RACE_CAT], g[CP_RACE_COURSE], g[CP_RACE_LEVEL],
             (unsigned)w, (unsigned)kobj, w ? (int8_t)g[w + 0xA] : -99, w ? g[w + 6] : -1, w ? g[w + 5] : -1, ks.state, cp_tick - ks.stamp, ms.state, cp_tick - ms.stamp, race_master_state(g), (unsigned)disp_calls, (unsigned)(cp_tick - disp_stamp));
    cp_log(m);
}

/* the screen that is up this frame (called from the frame hook). Karate: the wrap of sub_542da0 records the state it saw this frame
 * (ks.*), so no area / object-pointer guess is involved. Races: the entrance manager's global [0x1A5CC20] is non-zero while a race
 * select screen runs; the globals hold the highlighted entry. */
static void prize_frame(void *state, uint8_t *g) {
    if (!sa2v_opt.chao_prize_preview) return;
    /* Wave 51: preload sa2v_prize under the black entry fade in Race Entrance (area 5) and Karate (area 10),
     * matching hud_frame()'s safe fade-preload so menu selection never hits a 175-199 ms synchronous SD card load spike! */
    if (!pw.tl && !pw.tried && !sa2v_chaoprize_preview_test) {
        const int mode = (int)cp_rd32(g, 0x0174B040u);
        const int lvl  = (int)(cp_rd32(g, 0x01934B70u) & 0xFFFFu);
        const int area = (int)cp_rd32(g, SA2V_GUEST_AREA);
        const unsigned fade = g[0x0171CDA3u];
        if (mode == 5 && lvl == 90 && (area == 5 || area == 10) &&
            area_settled >= PZ_PRELOAD_MIN_FRAMES && area_settled < PZ_PRELOAD_MAX_FRAMES &&
            fade >= PZ_PRELOAD_FADE_MIN) {
            char m[160]; snprintf(m, sizeof m, "CHAOPRIZE menu pack preload under the fade: area %d, %u frames after arrival, fade alpha %u", area, area_settled, fade);
            cp_log(m);
            (void)prize_load(state, g);
        }
    }
    if (sa2v_chaoprize_preview_test) {   /* test aid: a fixed entry once menus are settled (mode 14, CurrentMenu >= 1; never on boot frame 0) */
        int k = sa2v_chaoprize_preview_test;
        if (k > 10) k -= 10;                                   /* 11..13: also inside a stage (game mode 5), the Chao World draw diagnostic */
        else {
            static unsigned pt_wait;
            if ((int)cp_rd32(g, 0x0174B040u) != 14 || cp_rd32(g, 0x01D7BB10u) < 1u) { pt_wait = 0; return; }
            if (++pt_wait < 15u) return;
        }
        if (k == 1) prize_draw(state, g, 0, 0, 2, 2);          /* Beginner, Mushroom Forest, level 3 */
        else if (k == 2) prize_draw(state, g, 1, 2, 0, 0);     /* karate Expert */
        else if (k == 3) prize_draw(state, g, 1, 3, 0, 0);     /* karate Super (unlock row when progression provides one) */
        else if (k == 4 || k == 5) {                           /* test aid: Chao results card YOU WON! (4 = no unlock, 5 = with Chaos unlock + A Slam + stamp sound) */
            static int fired;
            if (!fired) {
                fired = 1;
                sa2v_prize_t p; memset(&p, 0, sizeof p); p.drives[3] = 1; p.drives[2] = 2; p.rings = 300;
                popup_arm(0, 1, &p, k == 5 ? "Chaos" : NULL, k == 5 ? 0 : -1);
                popup_release(0);
            }
        }
        return;
    }
    const uint32_t w = cp_rd32(g, CP_KARATE_W);
    if (ks.state == 5 && cp_tick - ks.stamp <= 2 && w) {
        if (cp_now_ms() - ks.t5 < CP_KARATE_MENU_MS) return;   /* wait until the game's own menu has slid in (it was covered by the window) */
        const int8_t cur = (int8_t)g[w + 0xA];
        if (cur >= 0 && cur <= 3) prize_draw(state, g, 1, cur, 0, 0);
        return;
    }
    /* manager states: 5..0xF = the category screen and its confirm, 0x10..0x13 = the course / level screens (disassembly of 0x533100, HYPOTHESIS: the\n     * mapping is checked with the dbg line `mgr=`), so nothing is shown while only a category is highlighted */
    if (cp_rd32(g, CP_ENT_ACTIVE) && ms.state >= 0x10 && ms.state <= 0x13 && cp_tick - ms.stamp <= 2 && g[CP_RACE_CAT] <= 4) prize_draw(state, g, 0, g[CP_RACE_CAT], g[CP_RACE_COURSE], g[CP_RACE_LEVEL]);
}

/* ---- draw any sprite list of the PAK (window, popup, HUD) */
static void draw_list_xy(void *state, uint8_t *g, const pz_sprite *dl, int n, int dx, int dy, int alpha256, int zoff) {
    uint32_t saved[4];
    for (int i = 0; i < 4; i++) saved[i] = GM32(g, 0x025EFFD0u + 4u * (uint32_t)i);
    for (int i = 0; i < n; i++) {
        const pz_sprite *p = &dl[i];
        const pz_region *q = &pw.reg.spr[p->spr];
        cp_mapped m;
        if (!cp_map_sprite(p, dx, dy, q, pw.reg.pw[q->page], pw.reg.ph[q->page], &m)) continue;
        const uint32_t col = p->argb;
        sa2v_menu_color(g, (float)(col >> 24) / 255.0f * (float)alpha256 / 256.0f, (float)(col >> 16 & 255) / 255.0f, (float)(col >> 8 & 255) / 255.0f, (float)(col & 255) / 255.0f);
        sa2v_menu_sprite_now(state, g, pw.tl, &m.a, m.x, m.y, CP_PRIZE_Z + 0.0005f * (float)(i + zoff), m.sx, m.sy, SA2V_SPR_ALPHA | SA2V_SPR_COLOR);
    }
    for (int i = 0; i < 4; i++) gc_wr32(g + 0x025EFFD0u + 4u * (uint32_t)i, saved[i]);
}
static void draw_list_z(void *state, uint8_t *g, const pz_sprite *dl, int n, int dy, int alpha256, int zoff) { draw_list_xy(state, g, dl, n, 0, dy, alpha256, zoff); }
static void draw_list(void *state, uint8_t *g, const pz_sprite *dl, int n, int dy, int alpha256) { draw_list_xy(state, g, dl, n, 0, dy, alpha256, 0); }
/* the mission REWARD popup of the stage results (sa2v_rewardpop_game.c): a list of the prize pack drawn immediately, z index offset by zoff so the
 * shop-pack portrait can sit between its back and front layers */
void sa2v_chaoprize_draw_now(void *state, void *memory, const pz_sprite *dl, int n, int dy, int alpha256, int zoff) {
    if (pw.tl) draw_list_xy(state, (uint8_t *)memory, dl, n, 0, dy, alpha256, zoff);
}
void sa2v_chaoprize_draw_now_xy(void *state, void *memory, const pz_sprite *dl, int n, int dx, int dy, int alpha256, int zoff) {
    if (pw.tl) draw_list_xy(state, (uint8_t *)memory, dl, n, dx, dy, alpha256, zoff);
}
/* ---- first-use warm-up (Jast playtest 2026-11-13: a short stutter the first time any notification shows, never again until a restart).
 * CAUSE (HYPOTHESIS from code reading: runtime/gxm get_fprog / get_vprog create a GXM program per (vertex shader, pixel shader, blend key, vertex
 * layout) on the first draw that needs it, and sceGxmShaderPatcherCreate*Program is a few ms; the Vita has no log of the stutter frame): our
 * popups / toasts / cards are the first draws in a session that use the colour-modulated alpha sprite state, so they pay for it on a visible frame.
 * FIX: once per residency of the pack (and once per stage / Chao World entry, because the pack is reloaded then), the same draw state is exercised
 * with every piece kind at 1/255 alpha (invisible, not culled: alpha 1 passes the sprite path, unlike 0), BEFORE a notification can need it:
 *  - immediate path (njDrawSprite2D via sa2v_menu_sprite_now: results / select popups, reward popup, ring HUD): sa2v_chaoprize_warm(.., 0), from
 *    draw_frame_lists on the first frame the pack is resident and a live draw pass exists;
 *  - queued path (the menus' sprite queue: Stage Select Rewards card, toasts): sa2v_chaoprize_warm(.., 1), from the main-menu overlay hook. */
#define CP_WARM_ALPHA 1u
int sa2v_chaoprize_warm(void *state, void *memory, int queued) {
    uint8_t *g = (uint8_t *)memory;
    if (!pw.tl) return 0;
    static pz_sprite dl[PZ_MAX_DRAW];
    pz_view v; memset(&v, 0, sizeof v); v.popup = 1; v.won = 1; v.karate = 1; v.portrait = 3; v.unlock = "Dark Chao Walker"; v.has_lose = 1; v.show_total = 1; v.total = 1234;
    v.win.drives[0] = 1; v.win.drives[1] = 2; v.win.drives[2] = 3; v.win.drives[3] = 4; v.win.rings = 100; v.lose = v.win;
    int n = pz_layout(&pw.reg, &v, dl, PZ_MAX_DRAW - 8, NULL, NULL, NULL, NULL);
    n += pz_hud_layout(&pw.reg, 1234, 0, dl + n, PZ_MAX_DRAW - n);
    n = pz_warm_extra(&pw.reg, dl, n, PZ_MAX_DRAW);   /* the rw4 window / shine pieces (page 2) */
    /* Wave 37: keep 1 tiny 4x4 sprite per distinct texture page (warms GXM shader patcher + every page without dumping 111 full-sized sprites into frame 1!) */
    uint32_t seen_pg = 0u;
    int m = 0;
    for (int i = 0; i < n; i++) {
        const unsigned pg = pw.reg.spr[dl[i].spr].page;
        if (pg < 32u) {
            if (seen_pg & (1u << pg)) continue;
            seen_pg |= (1u << pg);
        }
        dl[m] = dl[i];
        dl[m].x = 0; dl[m].y = 0; dl[m].w = 4; dl[m].h = 4;
        dl[m].argb = (dl[m].argb & 0x00FFFFFFu) | (CP_WARM_ALPHA << 24);
        m++;
    }
    const uint64_t t0 = cp_now_ms();
    if (queued) sa2v_chaoprize_queue_text(state, g, dl, m, -5.0f); else draw_list_z(state, g, dl, m, 0, 256, 0);
    char msg[128]; snprintf(msg, sizeof msg, "RESIDENT prize pack warm-drawn (%s path): %d/%d sprites at 1/255 alpha, %u ms", queued ? "queued" : "immediate", m, n, (unsigned)(cp_now_ms() - t0));
    cp_log(msg);
    return m;
}
/* free the prize pack while its handles are still intact (called just before a texture bank reset by the mission popup) and allow one new load */
void sa2v_chaoprize_text_release(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (pw.tl) {
        uint32_t cur[PZ_MAX_PAGES]; int intact = 0;
        const int n = tex_snapshot(g, pw.tl, cur);
        if (n == pw.ntex && n > 0) { intact = 1; for (int i = 0; i < n; i++) if (cur[i] != pw.tex[i] || !cur[i]) intact = 0; }
        if (intact) sa2v_menu_free_texlist(state, g, pw.tl);
        char m[120]; snprintf(m, sizeof m, "RESIDENT prize text pack released before a bank reset (handles %s)", intact ? "intact: freed" : "gone: not freed"); cp_log(m);
    }
    pw.tl = 0; pw.ntex = 0; pw.tried = 0; pw.have = 0;
}


/* ---- text pack for other screens (the Stage Select reward window, sa2v_rewardui_game.c): the prize pack's glyph regions, loaded on first use
 * (same loader and lifetime rules as the prize window: dropped on an area / mode change by prize_track), and a queued draw of a glyph list. */
const pz_regions *sa2v_chaoprize_text_pack(void *state, uint8_t *g) { return prize_load(state, g) ? &pw.reg : NULL; }
/* UI asset rule (docs/UI_ASSET_RULES.md): the pack is loaded at a safe moment (Stage Select sub 1, sa2v_mainmenu_resident_ensure), never on the
 * first draw. text_ready: 1 = resident and usable; text_settled: 1 = loaded OR this area/mode's one load attempt already failed (draw without it). */
int sa2v_chaoprize_text_ready(void) { return pw.tl != 0; }
uint32_t sa2v_chaoprize_text_texlist(void) { return pw.tl; }
const pz_regions *sa2v_chaoprize_text_pack_if_loaded(void) { return pw.tl ? &pw.reg : NULL; }   /* never loads: for draws (docs/UI_ASSET_RULES.md) */
int sa2v_chaoprize_text_settled(void) { return pw.tl != 0 || pw.tried; }
void sa2v_chaoprize_text_preload(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    if (pw.tl) return;
    prize_track(state, g);   /* drop a stale list / re-arm the one attempt first (the frame hook may not have run since the area / mode changed) */
    (void)prize_load(state, g);
    char m[120]; snprintf(m, sizeof m, "RESIDENT prize text pack: %s (preload at area %d mode %d)", pw.tl ? "ready" : "NOT loaded", (int)cp_rd32(g, SA2V_GUEST_AREA), (int)cp_rd32(g, 0x0174B040u));
    cp_log(m);
}
void sa2v_chaoprize_queue_text(void *state, uint8_t *g, const pz_sprite *dl, int n, float z0) {
    if (!pw.tl) return;
    uint32_t saved[4];
    for (int i = 0; i < 4; i++) saved[i] = GM32(g, 0x025EFFD0u + 4u * (uint32_t)i);
    for (int i = 0; i < n; i++) {
        const pz_sprite *p = &dl[i];
        const pz_region *q = &pw.reg.spr[p->spr];
        cp_mapped m;
        if (!cp_map_sprite(p, 0, 0, q, pw.reg.pw[q->page], pw.reg.ph[q->page], &m)) continue;
        const uint32_t col = p->argb;
        sa2v_menu_color(g, (float)(col >> 24) / 255.0f, (float)(col >> 16 & 255) / 255.0f, (float)(col >> 8 & 255) / 255.0f, (float)(col & 255) / 255.0f);
        sa2v_menu_sprite(state, g, pw.tl, &m.a, m.x, m.y, z0 + 0.002f * (float)i, m.sx, m.sy, SA2V_SPR_BOX);
    }
    for (int i = 0; i < 4; i++) gc_wr32(g + 0x025EFFD0u + 4u * (uint32_t)i, saved[i]);
}

/* ---- results popup: bottom right, slides in from the right (RS_SLIDE_MS), A Slam stamp + sound ONLY when unlock != NULL (Jast 2026-12-15 16:22) */
#define CP_POPUP_MS 6500u
static struct { int active; uint64_t until; int n; pz_sprite dl[PZ_MAX_DRAW]; pz_view view; int anim; int pending; int karate, won; sa2v_prize_t prize; char unlock[40]; int portrait;
               int held; uint64_t held_at; uint64_t shown_at, close_at; int closing, slide_w, dx; unsigned prev_ms; int snd_playing; } pu;
/* The prize is known when the result is awarded (race state 6 / karate state 12 or 14); the compact popup (bottom right, clear of the scene)
 * is held until the game's CONGRATULATIONS start: race master state 9, karate about 2 s after the award (state 14 = champion), or after
 * CP_HOLD_MAX_MS as a safety net. It then shows until Cross / START or 6 s. */
#define CP_HOLD_MAX_MS 90000u
static void popup_arm(int karate, int won, const sa2v_prize_t *p, const char *unlock, int portrait) {
    pu.held = 1; pu.held_at = cp_now_ms(); pu.karate = karate; pu.won = won; pu.prize = *p; pu.portrait = portrait;
    snprintf(pu.unlock, sizeof pu.unlock, "%s", unlock ? unlock : "");
    if (sa2v_chaoprize_debug) cp_log("CHAOPRIZE popup held until the congratulations are over");
}
static void popup_release(int kind) {
    if (pu.held && pu.karate == kind) { pu.held = 0; pu.pending = 1; }
}
static void popup_poll_karate(void) {
    if (pu.held && pu.karate && cp_now_ms() - pu.held_at >= 5000u) { pu.held = 0; pu.pending = 1; }
}
static void popup_frame(void *state, uint8_t *g) {
    if (pu.held && cp_now_ms() - pu.held_at > CP_HOLD_MAX_MS) { pu.held = 0; pu.pending = 1; cp_log("CHAOPRIZE popup: released by the safety timer"); }
    if (pu.pending) {   /* build now (the PAK may need loading) */
        pu.pending = 0;
        if (prize_load(state, g)) {
            pz_view v; memset(&v, 0, sizeof v); v.karate = pu.karate; v.win = pu.prize; v.popup = 1; v.won = pu.won; v.portrait = pu.portrait;
            v.unlock = pu.unlock[0] ? pu.unlock : NULL;
            int32_t total; memcpy(&total, g + SA2V_GUEST_TOTAL_RINGS, 4); v.show_total = 1; v.total = total < 0 ? 0 : total;
            int px, py, pw2, ph2;
            pu.n = pz_layout(&pw.reg, &v, pu.dl, PZ_MAX_DRAW, &px, &py, &pw2, &ph2);
            pu.view = v; pu.anim = v.unlock != NULL;   /* v.unlock points into pu.unlock: re-laid out every frame for A Slam stamp */
            pu.slide_w = pw2 > 0 ? pw2 : RS_CC_W; pu.closing = 0; pu.dx = rs_slide_dx(0u, pu.slide_w); pu.prev_ms = 0u;
            pu.active = pu.n > 0; pu.shown_at = cp_now_ms(); pu.until = pu.shown_at + CP_POPUP_MS;
            cp_log(pu.active ? (v.unlock ? "CHAOPRIZE popup shown (+unlock, A Slam armed)" : "CHAOPRIZE popup shown (no unlock, no stamp)") : "CHAOPRIZE popup: no layout");
            if (pu.active) {   /* emblem sound as the popup comes in, once per popup */
                const int rc = sa2v_notify_sound(state, g);
                char m[96]; snprintf(m, sizeof m, "CHAOPRIZE popup sound 0x8006 -> slot %d%s", rc, rc < 0 ? " (refused: cue not in the loaded bank)" : "");
                cp_log(m);
            }
        }
    }
    if (pu.snd_playing && &sa2v_audio_vita_oneshot_poll) sa2v_audio_vita_oneshot_poll();
    if (!pu.active) return;
    prize_load(state, g);   /* the texlist may have been dropped since the popup was armed */
    const uint64_t now = cp_now_ms();
    const unsigned el = (unsigned)(now - pu.shown_at);
    if (pu.view.unlock && rs_slam_sound_due(pu.prev_ms, el)) {
        const int rc = &sa2v_audio_vita_oneshot ? sa2v_audio_vita_oneshot(rs_stamp_pcm, RS_STAMP_FRAMES, RS_STAMP_RATE, 1.0f) : 0;
        if (rc) pu.snd_playing = 1;
        char m[96]; snprintf(m, sizeof m, "CHAOPRIZE popup stamp sound fired at %u ms (rc=%d)", el, rc);
        cp_log(m);
    }
    pu.prev_ms = el;
    if (!pu.closing && ((sa2v_menu_input_down(g) & SA2V_IN_OK) || now >= pu.until || (!pu.karate && cp_race_state >= 0xB))) { pu.closing = 1; pu.close_at = now; }
    if (pu.closing) {
        const int d = pz_toast_dy(pu.slide_w + 30, el, 1, (unsigned)(now - pu.close_at));
        if (d < 0) { pu.active = 0; pu.closing = 0; } else pu.dx = d;
    } else {
        pu.dx = rs_slide_dx(el, pu.slide_w);
    }
}

/* ---- Chao World HUD (option chao_hud): the Ring total, top left, in the gardens, Main Hall and Kindergarten hallway.
 * Area 6's hallway is provisionally identified by the roomprobe's central corridor samples; verify the bounds in game. */
#define HUD_SETTLE 60u
/* The HUD shows the Ring total in the game's ring box (widened to the digits). When TotalRings rises while the HUD is not on screen (a race or
 * karate prize) the old value stays until the HUD is visible again, then it counts up to the new one over HUD_COUNT_MS. */
#define HUD_COUNT_MS 1200u
static struct { int init; int shown, target, from; uint64_t t0; int anim; int last_drawn; pz_sprite dl[PZ_MAX_DRAW]; int n; uint32_t show, fade_drawn; int entered; uint64_t t_in; int last_dy; int last_mode, last_area; } hud = { .last_mode = -1, .last_area = -1 };   /* entry timing resets on every Chao World area transition */
static int hud_last_kindergarten_gate = -1;
/* pure step of the counter: returns the value to show now (unit-tested through the layout only; trivial arithmetic) */
static int hud_count_value(int from, int to, uint64_t t0, uint64_t now) {
    if (now <= t0) return from;
    const uint64_t dt = now - t0;
    if (dt >= HUD_COUNT_MS) return to;
    return from + (int)((int64_t)(to - from) * (int64_t)dt / (int64_t)HUD_COUNT_MS);
}
static void hud_frame(void *state, uint8_t *g) {
    const int area = (int)cp_rd32(g, SA2V_GUEST_AREA);
    const int mode = (int)cp_rd32(g, 0x0174B040u);
#if defined(__arm__)
    /* run.cfg chaoprize_debug=3: identify the Kindergarten subroom without assuming area 6 is one room.
     * Sample only in Chao World and only every 120 ticks; the fixed data window around CurrentArea and the active
     * LandTable header are printed so a hallway / classroom / service-room visit can be compared from log.txt. */
    if (sa2v_chaoprize_debug >= 3 && mode == 5 && area == 6 && (cp_rd32(g, 0x01934B70u) & 0xFFFFu) == 90u && (cp_tick % 120u) == 0u) {
        char xyz[64] = "unavailable"; float pos[3];
        if (sa2v_chaoprize_player_pos(g, pos))
            snprintf(xyz, sizeof xyz, "%.1f,%.1f,%.1f", (double)pos[0], (double)pos[1], (double)pos[2]);
        char m[512]; int n = snprintf(m, sizeof m,
            "CHAOPRIZE roomprobe: area=%d xyz=%s next=%u prev=%u menu=%u/%u landflag=%u LT=",
            area, xyz, (unsigned)cp_rd32(g, 0x0134062Cu), (unsigned)cp_rd32(g, 0x013402ACu),
            (unsigned)cp_rd32(g, 0x01D7BB10u), (unsigned)cp_rd32(g, 0x01D7BB14u),
            (unsigned)cp_rd32(g, 0x01A5A2D8u));
        for (unsigned a = 0x01DDA3E0u; a < 0x01DDA400u && n > 0 && (size_t)n < sizeof m; a += 4)
            n += snprintf(m + n, sizeof m - (size_t)n, "%s%08x", a == 0x01DDA3E0u ? "" : ",", (unsigned)cp_rd32(g, a));
        if (n > 0 && (size_t)n < sizeof m)
            n += snprintf(m + n, sizeof m - (size_t)n, " globals=");
        for (unsigned a = 0x01340450u; a < 0x01340490u && n > 0 && (size_t)n < sizeof m; a += 4)
            n += snprintf(m + n, sizeof m - (size_t)n, "%s%08x", a == 0x01340450u ? "" : ",", (unsigned)cp_rd32(g, a));
        cp_log(m);
    }
#endif
    if (mode != hud.last_mode || area != hud.last_area) {
        if (mode != 5 || pz_hud_area_transition(hud.last_mode, hud.last_area, mode, area)) { hud.entered = 0; hud.n = 0; }
        hud.last_mode = mode; hud.last_area = area;
    }
    int visible = pz_hud_area_visible(area);
    if (area == 6) {
        float pos[3];
        const int have_pos = sa2v_chaoprize_player_pos(g, pos);
        float cam[3]; memcpy(cam, g + 0x01DCFF0Cu, sizeof cam);
        visible = have_pos && pz_hud_kindergarten_hall_cam(pos[0], pos[1], pos[2], cam);
#if defined(__arm__)
        /* Debug only: record exact transitions at the provisional corridor edge, not just a 2 s position sample. */
        if (sa2v_chaoprize_debug >= 3 && mode == 5 && (cp_rd32(g, 0x01934B70u) & 0xFFFFu) == 90u) {
            if (visible != hud_last_kindergarten_gate) {
                char m[160];
                if (have_pos) snprintf(m, sizeof m, "CHAOPRIZE hallway HUD boundary: visible=%d xyz=%.1f,%.1f,%.1f cam=%.1f,%.1f,%.1f", visible,
                                       (double)pos[0], (double)pos[1], (double)pos[2], (double)cam[0], (double)cam[1], (double)cam[2]);
                else snprintf(m, sizeof m, "CHAOPRIZE hallway HUD boundary: visible=%d xyz=unavailable", visible);
                cp_log(m);
                hud_last_kindergarten_gate = visible;
            }
        } else hud_last_kindergarten_gate = -1;
#endif
    } else hud_last_kindergarten_gate = -1;
    if (sa2v_opt.chao_hud && !pw.tl && !pw.tried && !pu.active) {   /* PT5b item 15: load the pack under the entry fade (pz_hud_preload_now), not on a drawn frame */
        const unsigned fade = g[0x0171CDA3u];   /* screen fade alpha (sa2v_fadefix.c FADE_ALPHA) */
        float sp[3] = { 0.0f, 0.0f, 0.0f }; const uint32_t sobj = cp_rd32(g, CP_MAIN_CHAR_OBJ);
        const int have_sp = sa2v_chaoprize_player_pos(g, sp);
        const uint32_t sstat = have_sp ? cp_rd32(g, sobj + 4u) : 0u;   /* CharObj1 Status word (+4): bit 0x2 = standing on object collision (the pad) */
        if (pz_hud_preload_now(mode, (int)(cp_rd32(g, 0x01934B70u) & 0xFFFFu), area, area_settled, sobj != 0, fade) &&
            !pz_hud_preload_wait_spawn(have_sp, sp[0], sp[1], sp[2], sstat, area_settled)) {   /* PT5c item 1: not while he still stands sunk at the lobby origin */
            char m[160]; snprintf(m, sizeof m, "CHAOPRIZE hud pack preload under the fade: area %d, %u frames after arrival, fade alpha %u, player y %.2f status %#x", area, area_settled, fade, (double)sp[1], (unsigned)sstat);
            cp_log(m);
            (void)prize_load(state, g);
        }
    }
    { extern int sa2v_hud_hidden __attribute__((weak)); if (&sa2v_hud_hidden && sa2v_hud_hidden) return; }   /* pause-list Triangle: HUD hidden */
    if (!sa2v_opt.chao_hud || !visible || pu.active) return;
    if (area_settled < HUD_SETTLE || !cp_rd32(g, CP_MAIN_CHAR_OBJ)) return;   /* an area change (lobby -> garden) flashed it: wait until it is stable */
    if (mode != 5 || !prize_load(state, g)) return;   /* in Chao World the game mode is 5 (the in-level loop) */
    int32_t rings; memcpy(&rings, g + SA2V_GUEST_TOTAL_RINGS, 4);
    if (rings < 0) rings = 0;
    const uint64_t now = cp_now_ms();
    if (!hud.init) { hud.init = 1; hud.shown = hud.target = rings; }
    else if (rings < hud.target) { hud.shown = hud.target = rings; hud.anim = 0; }   /* spent (Black Market): no count-down */
    else if (rings > hud.target) { hud.from = hud.shown; hud.target = rings; hud.t0 = now; hud.anim = 1; }   /* a prize: roll up from what was shown */
    if (hud.anim) { hud.shown = hud_count_value(hud.from, hud.target, hud.t0, now); if (hud.shown >= hud.target) hud.anim = 0; }
    if (!hud.entered) { hud.entered = 1; hud.t_in = now; hud.last_dy = -1; }
    /* entrance: slides down from above the top edge with the toast's curve (pz_toast_dy: 0.3 s ease-out cubic), then static */
    const int dy = now - hud.t_in >= PZ_TOAST_MS ? 0 : pz_toast_dy(16 + 40, (unsigned)(now - hud.t_in), 0, 0);
#if defined(__arm__)
    if (sa2v_chaoprize_debug >= 2) {   /* test aid (run.cfg chaoprize_debug=2): the entrance on camera + its dy trace in log.txt */
        static const unsigned st[4] = { 100, 300, 600, 2000 }; static int next_shot; static uint64_t seen_in;
        if (seen_in != hud.t_in) { seen_in = hud.t_in; next_shot = 0; }
        const unsigned el = (unsigned)(now - hud.t_in);
        if (el < 400) { char m[100]; snprintf(m, sizeof m, "CHAOPRIZE hud entrance: +%u ms dy %d", el, dy); cp_log(m); }
        if (next_shot < 4 && el >= st[next_shot]) { char sp[64]; snprintf(sp, sizeof sp, "ux0:data/sa2v/ring_%u.bmp", st[next_shot]); sa2v_gxm_request_shot(sp); next_shot++; }
    }
#endif
    if (!hud.n || hud.last_drawn != hud.shown || hud.last_dy != dy) { hud.last_drawn = hud.shown; hud.last_dy = dy; hud.n = pz_hud_layout(&pw.reg, hud.shown, dy, hud.dl, PZ_MAX_DRAW); }
    hud.show = cp_tick;
    static int hud_logged; if (!hud_logged) { hud_logged = 1; char m[100]; snprintf(m, sizeof m, "CHAOPRIZE hud: first draw list in area %d, %d sprites, rings %d", area, hud.n, hud.shown); cp_log(m); }
}

/* ---- drawing. ROOT CAUSE of "nothing on screen in Chao World" (hand test 2, log chaoprize-handtest2-run): Chao World runs in game mode 5
 * (the in-level loop, every dbg line says mode=5), where the sprites that sa2v_menu_sprite_now (njDrawSprite2D) submits from the
 * per-frame hook (GameModeHandler time) are gone before the frame is presented: the stage frame draws its display pass after the
 * logic ticks (docs in sa2v_skinmenu.c: 0x43CE20 ticks, then 0x4704B0 / 0x470840, then 0x44E9C0). At the title the same call
 * landed in a live pass, which is why chaoprize_preview_test showed. So the lists are only PREPARED in the frame hook; they are
 * drawn from sa2v_chaoprize_display, called by the 0x44E9C0 wrapper (sa2v_skinmenu.c) after the task display pass, exactly like the
 * skin menu's pause list. When no display hook ran in the last two frames (title, menus: no stage loop) they are drawn in the frame hook. */
extern void sa2v_somersault_frame(void *state, void *memory) __attribute__((weak));
extern void sa2v_alight_frame(void *state, void *memory) __attribute__((weak));
extern void sa2v_homingret_frame(void *state, void *memory) __attribute__((weak));
static void draw_frame_lists(void *state, uint8_t *g) {
    static uint32_t warmed_tl;
    if (!pw.tl) { warmed_tl = 0; return; }
    if (warmed_tl != pw.tl && (cp_rd32(g, 0x0174B040u) != 5u || cp_tick - disp_stamp <= 2)) {
        warmed_tl = pw.tl;
        (void)sa2v_chaoprize_warm(state, g, 0);
    }
    if (hud.show == cp_tick && hud.n && hud.fade_drawn != cp_tick) draw_list(state, g, hud.dl, hud.n, 0, 256);
    if (pw.show == cp_tick && pw.n && pw.anim) { pw.view.tick = cp_tick; pw.n = pz_layout(&pw.reg, &pw.view, pw.dl, PZ_MAX_DRAW, NULL, NULL, NULL, NULL); }
    if (pu.active && pu.n && pu.anim) { pu.view.tick = cp_tick; pu.view.anim_ms = (unsigned)(cp_now_ms() - pu.shown_at); pu.n = pz_layout(&pw.reg, &pu.view, pu.dl, PZ_MAX_DRAW, NULL, NULL, NULL, NULL); }
    if (pw.show == cp_tick && pw.n) draw_list(state, g, pw.dl, pw.n, 0, pz_fade256((unsigned)(cp_now_ms() - pw.vis_t0)));
    if (pu.active && pu.n) draw_list_xy(state, g, pu.dl, pu.n, pu.dx, 0, 256, 0);
}
/* The game's screen fade (0x4785A0) is drawn between Delayed3 and Delayed4. Draw the ring HUD
 * immediately before that quad so the transition covers it instead of leaving it floating above black. */
void sa2v_chaoprize_fade_display(void *state, void *memory) {
    if (!pw.tl || hud.show != cp_tick || !hud.n || hud.fade_drawn == cp_tick) return;
    hud.fade_drawn = cp_tick;
    draw_list(state, (uint8_t *)memory, hud.dl, hud.n, 0, 256);
}
void sa2v_chaoprize_display(void *state, void *memory) {
    disp_stamp = cp_tick; disp_calls++;
    draw_frame_lists(state, (uint8_t *)memory);
}

/* ---- delivery in a garden: the game's own fly-out. Its loader 0x549490 takes no arguments (LoadObject prio 2, exec 0x5492B0, VERIFIED
 * by disassembly); the exec pops an entry of the player's carried list every 16 frames and throws it out of the player. We write the
 * pending drives into that list (block = 0x487260(ecx = 0), the player's group, exactly what the exec uses) and load a fresh fly-out
 * object, once the garden has settled and the list is empty (nothing in flight). */
#define CP_FN_CARRY_BLOCK 0x00487260u
#define CP_FN_FLYOUT_LOAD 0x00549490u
#define CP_SETTLE_FRAMES  60u

/* Once per frame (sa2v_mods_frame). */
void sa2v_chaoprize_frame(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory;
    cp_tick++;
#if !defined(__arm__)
    static int env_read;
    if (!env_read) { env_read = 1; const char *e = getenv("SA2V_CHAOPRIZE_TEST"); if (e && *e) sa2v_chaoprize_test_n = atoi(e); e = getenv("SA2V_CHAOPRIZE_PREVIEW_TEST"); if (e && *e) sa2v_chaoprize_preview_test = atoi(e); e = getenv("SA2V_CHAOPRIZE_DEBUG"); if (e && *e) sa2v_chaoprize_debug = atoi(e); }
#endif
    if (sa2v_chaoprize_debug) prize_debug(g);
    SA2V_BP_STEP("chaoprize.track", prize_track(state, g));
    static int garden_flushed;
    { const int a = (int)cp_rd32(g, SA2V_GUEST_AREA); if (a != area_prev) { area_prev = a; area_settled = 0; garden_flushed = 0; } else area_settled++; }
    SA2V_BP_STEP("chaoprize.prize", prize_frame(state, g));
    SA2V_BP_STEP("chaoprize.popup", popup_frame(state, g));
    if (sa2v_somersault_frame) SA2V_BP_STEP("chaoprize.somersault", sa2v_somersault_frame(state, g));
    if (sa2v_alight_frame) SA2V_BP_STEP("chaoprize.alight", sa2v_alight_frame(state, g));
    if (sa2v_homingret_frame) SA2V_BP_STEP("chaoprize.homingret", sa2v_homingret_frame(state, g));
    SA2V_BP_STEP("chaoprize.hud", hud_frame(state, g));
    if (cp_tick - disp_stamp > 2) SA2V_BP_STEP("chaoprize.draw_lists", draw_frame_lists(state, g));   /* no stage display pass (title / menus): draw here */
    const int area = (int)cp_rd32(g, SA2V_GUEST_AREA);
    const unsigned settled = area_settled;
    if (sa2v_chaoprize_test_n > 0 && !pw.test_done) {   /* test aid: once, the first frame in a garden: N drives of each colour and 500 rings */
        if (area >= 1 && area <= 3 && cp_rd32(g, CP_MAIN_CHAR_OBJ)) {
            pw.test_done = 1;
            for (int i = 0; i < 4; i++) sa2v_chaoprize_pending_add(i, (unsigned)sa2v_chaoprize_test_n);
            sa2v_chaoprize_add_rings(g, 500);
            char m[100]; snprintf(m, sizeof m, "CHAOPRIZE test: +%d drives of each colour, +500 rings", sa2v_chaoprize_test_n); cp_log(m);
        }
    }
    if (!sa2v_chaoprize_pending_total() && !sa2v_chaoprize_listed_total()) return;   /* the common case: nothing to do */
    const int plan = sa2v_chaoprize_plan(area, (int)cp_rd32(g, 0x0174B040u /* game mode, as MODS_GAME_MODE in sa2v_mods.c */));
    if (plan == SA2V_PRIZE_PLAN_LIST) {
        const uint32_t blk = gc_call_ecx(state, CP_FN_CARRY_BLOCK, 0);
        sa2v_chaoprize_flush_to(g, (blk && blk < 0x02000000u) ? blk : SA2V_CARRY_BASE0);
        return;
    }   /* before the garden: its entry flies the list out */
    if (plan != SA2V_PRIZE_PLAN_SPAWN) return;
    sa2v_chaoprize_listed_clear();
    if (garden_flushed || settled < CP_SETTLE_FRAMES || !cp_rd32(g, CP_MAIN_CHAR_OBJ) || !sa2v_chaoprize_pending_total()) return;
    const unsigned free_slots = sa2v_chaoprize_garden_free_slots(g);
    if (!free_slots) return;   /* garden category-2 save slots (max 10 animals+drives) are full: never spawn phantom unsaved drives */
    const uint32_t blk = gc_call_ecx(state, CP_FN_CARRY_BLOCK, 0);
    if (!blk || blk >= 0x02000000u) return;
    int32_t count; memcpy(&count, g + blk + SA2V_CARRY_COUNT, 4);
    if (count != 0) return;   /* a fly-out is still emptying the list */
    const unsigned moved = sa2v_chaoprize_flush_to_max(g, blk, free_slots);
    if (!moved) return;
    garden_flushed = 1;
    sa2v_chaoprize_listed_clear();
    gc_call(state, CP_FN_FLYOUT_LOAD, NULL, 0, NULL);
    char m[120]; snprintf(m, sizeof m, "CHAOPRIZE fly-out: %u drives written to block %08x (free slots %u, %u still pending), loader called", moved, (unsigned)blk, free_slots, sa2v_chaoprize_pending_total()); cp_log(m);
}
