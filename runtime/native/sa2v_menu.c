/* sa2v_menu.c: in-game menu layer drawn with the game's own 2D routines (see sa2v_menu.h).
 *
 * VERIFIED by disassembly (Steam sonic2app.exe, 2026-10-24, tools/binan/dis.py):
 *   Display_stageMapTexture 0x675C90 (ECX = flags, EAX = float[3] position, cdecl TexID, float scale): builds an
 *     NJS_SPRITE on its stack {p.x, p.y, (p.z unused), sx = sy = scale, ang 0, tlist = StageMap_Texlist 0xC68B68,
 *     tanim = StageMapAnims 0xC68C50} and calls the sprite routine 0x66EF40 with EAX = anim index, EBX = sprite,
 *     cdecl (float z, int flags).
 *   0x66EF40: with flags & 0x20 copies the sprite (8 dwords) AND the chosen NJS_TEXANIM (5 dwords) into the sprite
 *     queue 0x1A3DA68 (0x58-byte entries, count 0x1A3DA64), together with the current colour [0x25EFFD0..DC] (a, r, g,
 *     b) and [0x25F0268] / [0x25F02D4]; the queue is drawn later depth-sorted. So the sprite and texanim may live in
 *     scratch memory; only the texlist must stay loaded until the frame is drawn.
 *   StageMapAnims (NJS_TEXANIM = 10 x int16): 0..7 the stage-select character icons (0 Eggman, 1 Knuckles, 2 '?',
 *     3 Rouge, 4 Shadow, 5 Sonic, 6 Tails, 7 Chao; 59x59, uv 8..244 of 128x128 textures), 90 the selection frame,
 *     91..93 panels; colours: the mission panel uses 0.5 (float [0x165DFD4]) for its box and 1.0 for sprites.
 *   Sound 0x437260 (ESI = id, cdecl 0, 0, 0): 0x8000 move, 0x8001 ok, 0x8009 back, 0x800A refused (as the stage-select
 *     input handler 0x672760 uses them). Guide voice 0x798500 (EAX = id; 0x672760 plays 3 on entering the stage list).
 *   LoadCharTextures 0x44C510 (ECX = name): reads PRS/<name>.pak (or .prs), allocates a texlist with the PAK's count
 *     and loads it; FreeTexList 0x77F9F0 (cdecl tl) + FreeMemory 0x77DF80 free it (as sa2v_skins.c does). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "sa2v_guestcall.h"
#include "sa2v_menu.h"
extern void (*sa2v_d3d9_diag_log)(const char *) __attribute__((weak));
char sa2v_skinmenu_msg[200] __attribute__((weak));   /* the app log line (strong definition in sa2v_skinmenu.c; weak here so host tests link) */

#define MN_INPUT_DOWN   0x01DEFAB0u
#define MN_COLOR        0x025EFFD0u   /* alpha, red, green, blue strengths (floats) */
#define FN_SPRITE       0x0066EF40u
#define FN_SPRITE_NOW   0x0077D0B0u   /* njDrawSprite2D: EAX = anim index, cdecl (NJS_SPRITE *, float pri, attr) */
#define FN_STAGEMAP_TEX 0x00675C90u
#define FN_SOUND        0x00437260u
#define FN_VOICE        0x00798500u
#define FN_LOAD_TEX     0x0044C510u
#define FN_FREE_TEX     0x0077F9F0u
#define FN_FREE_MEM     0x0077DF80u
#define MN_FREE_PATH    0x0090093Cu   /* a source path string of the game (.rdata), only used by FreeMemory's bookkeeping */

static inline uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline void wrf(uint8_t *p, float f) { gc_wr32(p, fbits(f)); }

uint32_t sa2v_menu_input_down(const uint8_t *g) { return GM32(g, MN_INPUT_DOWN); }

void sa2v_menu_color(uint8_t *g, float a, float r, float gr, float b) {
    wrf(g + MN_COLOR, a); wrf(g + MN_COLOR + 4, r); wrf(g + MN_COLOR + 8, gr); wrf(g + MN_COLOR + 12, b);
}

/* scratch guest memory: the free gap between the current ESP and gc_call's scratch stack (see gc_put_string) */
static uint32_t scratch(void *state) { return (gc_rd32((uint8_t *)state + GC_ESP) - 0x130u) & ~0xFu; }

/* 0x66EF40 copies all 8 dwords of NJS_SPRITE (incl. +0x14 ang) and unmasked flags into the 88-byte queue entry,
 * and 0x66F010 passes entry and entry+0x38 directly to njDrawSprite2D 0x77D0B0 (VERIFIED by ARM disassembly 2026-12-16). */
void sa2v_menu_sprite_ang(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                          float sx, float sy, uint32_t flags, int32_t ang) {
    if (!texlist || !a) return;
    const uint32_t spr = scratch(state), anim = spr + 0x30u;
    uint8_t *p = g + spr;
    wrf(p + 0x00, x); wrf(p + 0x04, y); wrf(p + 0x08, z);
    wrf(p + 0x0C, sx); wrf(p + 0x10, sy);
    gc_wr32(p + 0x14, (uint32_t)ang); gc_wr32(p + 0x18, texlist); gc_wr32(p + 0x1C, anim);
    memcpy(g + anim, a, sizeof *a);
    gc_regs r = { GC_SET_EAX | GC_SET_EBX, 0, 0, 0, spr };
    const uint32_t args[2] = { fbits(z), flags | (ang ? 1u : 0u) };
    gc_call(state, FN_SPRITE, &r, 2, args);
}
void sa2v_menu_sprite(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                      float sx, float sy, uint32_t flags) {
    sa2v_menu_sprite_ang(state, g, texlist, a, x, y, z, sx, sy, flags, 0);
}

__attribute__((weak)) int sa2v_native_ui_drawing = 0;

/* 0x77D0B0 (VERIFIED by disassembly 2026-10-24: EAX = anim index -> EDI; [esp+4] sprite, [esp+8] pri, [esp+0xC] attr;
 * it sets the texture from sprite->tlist itself; attr & 2 = colour from [0x25EFFD0..DC]; attr & 0x20 = alpha blend, as
 * the Skin Selector mod's njDrawSprite2D(sp, n, pri, 32)). 0x66EF40 without flag 0x20 tail-calls it the same way. */
static void mn_sprite_now(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                          float sx, float sy, uint32_t attr, uint32_t ang) {
    if (!texlist || !a) return;
    const uint32_t spr = scratch(state), anim = spr + 0x30u;
    uint8_t *p = g + spr;
    wrf(p + 0x00, x); wrf(p + 0x04, y); wrf(p + 0x08, z);
    wrf(p + 0x0C, sx); wrf(p + 0x10, sy);
    gc_wr32(p + 0x14, ang); gc_wr32(p + 0x18, texlist); gc_wr32(p + 0x1C, anim);
    memcpy(g + anim, a, sizeof *a);
    gc_regs r = { GC_SET_EAX, 0 };
    const uint32_t args[3] = { spr, fbits(z), attr };
    /* Jast 2026-12-22 item 8 (reward toast band & CD vanished with Hide HUD on): our native immediate sprites draw in
     * the HUD Z-band (-1.0) and must never be swallowed by a pending 3D DL object or hidden/shifted by sa2v_hud_adjust_state. */
    sa2v_native_ui_drawing++;
    gc_call(state, FN_SPRITE_NOW, &r, 3, args);
    sa2v_native_ui_drawing--;
}
void sa2v_menu_sprite_now(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                          float sx, float sy, uint32_t attr) {
    mn_sprite_now(state, g, texlist, a, x, y, z, sx, sy, attr, 0);
}
/* rotated by `ang` (BAMS, 0x10000 = a full turn) about the sprite's own (x, y): 0x77D0B0 (VERIFIED by disassembly, 0x77D357 / 0x77D39F) takes the rotating branch when
 * attr bit 0 is set and reads the angle from NJS_SPRITE +0x14; which way a positive angle turns is a HYPOTHESIS (Vita) */
void sa2v_menu_sprite_now_ang(void *state, uint8_t *g, uint32_t texlist, const sa2v_texanim *a, float x, float y, float z,
                              float sx, float sy, uint32_t attr, int32_t ang) {
    mn_sprite_now(state, g, texlist, a, x, y, z, sx, sy, attr | 1u, (uint32_t)ang);
}

uint32_t sa2v_menu_stagemap_tl;
void sa2v_menu_stagemap(void *state, uint8_t *g, int anim, float x, float y, float z, float scale, uint32_t flags) {
    if (sa2v_menu_stagemap_tl && anim >= 0 && anim < 104) {      /* the picker's private StageMap copy (cw_private_tl): same anim table, own texlist */
        /* Exactly the game's 0x675C90 with our list in place of 0xC68B68: a local NJS_SPRITE { pos, scale, scale, 0, tlist, tanim = the STATIC
         * table 0xC68C50 }, EAX = the anim index, EBX = the sprite, (pri, flags) on the stack, through 0x66EF40. The earlier version copied the
         * one anim record to stack scratch and passed index 0: 0x66EF40 queues alpha sprites and reads tanim at the flush, long after that
         * scratch was reused (crash dump 2026-11-12, cr1-menu-w3-1: data abort in the texture set under 0x670830 -> 0x77D0B0, texaddr garbage). */
        const uint32_t spr = scratch(state);
        uint8_t *p = g + spr;
        wrf(p + 0x00, x); wrf(p + 0x04, y); wrf(p + 0x08, z);
        wrf(p + 0x0C, scale); wrf(p + 0x10, scale);
        gc_wr32(p + 0x14, 0); gc_wr32(p + 0x18, sa2v_menu_stagemap_tl); gc_wr32(p + 0x1C, 0x00C68C50u);
        gc_regs r = { GC_SET_EAX | GC_SET_EBX, (uint32_t)anim, 0, 0, spr };
        const uint32_t args[2] = { fbits(z), flags };
        gc_call(state, FN_SPRITE, &r, 2, args);
        return;
    }
    const uint32_t pos = scratch(state);
    wrf(g + pos, x); wrf(g + pos + 4, y); wrf(g + pos + 8, z);
    gc_regs r = { GC_SET_EAX | GC_SET_ECX, pos, flags };
    const uint32_t args[2] = { (uint32_t)anim, fbits(scale) };
    gc_call(state, FN_STAGEMAP_TEX, &r, 2, args);
}

int sa2v_menu_sound_rc(void *state, int id) {
    gc_regs r = { GC_SET_ESI, 0, 0, 0, 0, (uint32_t)id };
    const uint32_t args[3] = { 0, 0, 0 };
    return (int8_t)gc_call(state, FN_SOUND, &r, 3, args);      /* AL = the sound-queue slot, -1 = refused / no free slot */
}
void sa2v_menu_sound(void *state, int id) { (void)sa2v_menu_sound_rc(state, id); }
void sa2v_menu_voice(void *state, int id) { gc_call_eax(state, FN_VOICE, (uint32_t)id); }

/* Native UI preloads must not repaint the previous stage-title snapshot while
 * waiting. Track the calling guest state, so unrelated loader threads retain
 * their original loading screen. Nested UI calls share a reference count. */
static void *mn_load_owner[8];
static unsigned mn_load_count[8];
/* LOADPROF: where the time of a menu texture load goes (card read / D3DX texture creation / the rest), one always-on line per load */
#include "../imports/sa2v_loadprof.h"
#if defined(__arm__)
#  include <psp2/kernel/processmgr.h>
static uint64_t mn_now_us(void) { return sceKernelGetProcessTimeWide(); }
#else
#  include <time.h>
static uint64_t mn_now_us(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u; }
#endif
static uint64_t mn_lp_t0; static int mn_lp_depth;
static void mn_lp_begin(void) {
    if (mn_lp_depth++) return;
    sa2v_loadprof_read_us = sa2v_loadprof_d3dx_us = 0; sa2v_loadprof_read_n = sa2v_loadprof_read_bytes = sa2v_loadprof_d3dx_n = sa2v_loadprof_d3dx_bytes = 0;
    mn_lp_t0 = mn_now_us(); sa2v_loadprof_on = 1;
}
static void mn_lp_end(const char *name) {
    if (--mn_lp_depth) return;
    sa2v_loadprof_on = 0;
    if (!&sa2v_d3d9_diag_log || !sa2v_d3d9_diag_log) return;
    const double tot = (double)(mn_now_us() - mn_lp_t0) / 1000.0, rd = (double)sa2v_loadprof_read_us / 1000.0, dx = (double)sa2v_loadprof_d3dx_us / 1000.0;
    char l[220];
    snprintf(l, sizeof l, "LOADPROF %s: total %.1f ms | card read %.1f ms (%u ReadFile, %.2f MB, %.1f MB/s) | D3DX create %.1f ms (%u textures, %.2f MB) | rest %.1f ms",
             name, tot, rd, sa2v_loadprof_read_n, (double)sa2v_loadprof_read_bytes / 1048576.0, rd > 0 ? (double)sa2v_loadprof_read_bytes / 1048576.0 / (rd / 1000.0) : 0.0,
             dx, sa2v_loadprof_d3dx_n, (double)sa2v_loadprof_d3dx_bytes / 1048576.0, tot - rd - dx);
    sa2v_d3d9_diag_log(l);
}
uint32_t sa2v_menu_load_texlist(void *state, uint8_t *g, const char *name) {
    unsigned slot = 8;
    for (unsigned i = 0; i < 8; ++i) if (mn_load_owner[i] == state && mn_load_count[i]) { slot = i; break; }
    if (slot == 8) for (unsigned i = 0; i < 8; ++i) if (!mn_load_count[i]) { slot = i; break; }
    if (slot < 8) { mn_load_owner[slot] = state; ++mn_load_count[slot]; }
    mn_lp_begin();
    const uint32_t result = gc_call_ecx(state, FN_LOAD_TEX, gc_put_string(state, g, name));
    mn_lp_end(name);
    if (slot < 8 && !--mn_load_count[slot]) mn_load_owner[slot] = NULL;
    /* Not the black-flash proof: the quiet wait (428470 with [0x93BC5B] = 0) renders and Presents NOTHING, so a native load cannot add a blank
     * frame itself (per the disassembly notes in sa2v_loadwait.c; not re-disassembled here). This only names the pak for the on-screen message
     * path of sa2v_mods.c; the black-flash evidence is the BLANKHOLD log line (sa2v_blankhold.c: Presents counted per load transition). */
    if (!sa2v_skinmenu_msg[0])
        snprintf(sa2v_skinmenu_msg, sizeof sa2v_skinmenu_msg, "MENULOAD %s done at FrameCount %u mode %u menu %u",
                 name, (unsigned)gc_rd32(g + 0x01A5578Cu), (unsigned)gc_rd32(g + 0x0174B040u), (unsigned)gc_rd32(g + 0x01D7BB10u));
    return result;
}
void *__real_sub_428740(void *state, uint32_t pc, void *memory);
void sa2v_blankhold_set_memory(const void *memory) __attribute__((weak));   /* native/sa2v_blankhold.c */
void sa2v_blankhold_stage_enter(void) __attribute__((weak));
void sa2v_blankhold_stage_leave(void) __attribute__((weak));
void *sub_428470(void *state, uint32_t pc, void *memory);
/* pt1205j shd_stage: called at each real stage-load loop entry (1) / exit (0) with CurrentLevel and GameMode; main.c sets it to
 * sa2v_gxm_shd_stage_hook with run.cfg shd_stage=1 (NULL = nothing) */
void (*sa2v_menu_stage_load_hook)(int enter, int level, uint32_t mode);
void *__wrap_sub_428740(void *state, uint32_t pc, void *memory) {
    int native_ui = 0;
    for (unsigned i = 0; i < 8; ++i) if (mn_load_count[i] && mn_load_owner[i] == state) native_ui = 1;
    uint8_t *g = memory;
    int mission_hold = 0;
    /* At title hold tick65, 4724C0 creates the mission-text window through
     * 428B90. Its resource wait must not replace the live title with the
     * snapshot captured partway through tick64's task display. Keep normal
     * GameState2 stage loading and every other original wait unchanged. */
    if (!native_ui && GM32(g, 0x0174B040u) == 5u && gc_rd16(g + 0x01934BE0u) == 1u && GM32(g, 0x01A5A284u)) {
        const uint32_t sp = gc_rd32((uint8_t *)state + GC_ESP);
        if (sp <= 0x0A000000u - 12u)
            mission_hold = GM32(g, sp) == 0x00428C86u && GM32(g, sp + 4u) == 0x00428A60u;
    }
    if (!native_ui && !mission_hold) {              /* a real stage load: sa2v_blankhold.c holds nothing while it runs */
        if (&sa2v_blankhold_stage_enter) { sa2v_blankhold_set_memory(memory); sa2v_blankhold_stage_enter(); }
        if (sa2v_menu_stage_load_hook) sa2v_menu_stage_load_hook(1, (int16_t)gc_rd16(g + 0x01934B70u), GM32(g, 0x0174B040u));
        void *r = __real_sub_428740(state, pc, memory);
        if (sa2v_menu_stage_load_hook) sa2v_menu_stage_load_hook(0, (int16_t)gc_rd16(g + 0x01934B70u), GM32(g, 0x0174B040u));
        if (&sa2v_blankhold_stage_leave) sa2v_blankhold_stage_leave();
        return r;
    }
    const uint8_t old = g[0x0093BC5Bu];
    g[0x0093BC5Bu] = 0;
    /* Same cdecl(fn,arg), worker, done polling and destructor. Existing native
     * 427EE0 keeps its scheduler sleep; only stale snapshot drawing is omitted. */
    void *result = sub_428470(state, 0x00428470u, memory);
    g[0x0093BC5Bu] = old;
    return result;
}

void sa2v_menu_load_static_texlist(void *state, uint8_t *g, const char *name, uint32_t texlist_obj) {
    unsigned slot = 8;
    for (unsigned i = 0; i < 8; ++i) if (mn_load_owner[i] == state && mn_load_count[i]) { slot = i; break; }
    if (slot == 8) for (unsigned i = 0; i < 8; ++i) if (!mn_load_count[i]) { slot = i; break; }
    if (slot < 8) { mn_load_owner[slot] = state; ++mn_load_count[slot]; }
    gc_regs r = { GC_SET_ECX | GC_SET_EDX, 0, gc_put_string(state, g, name), texlist_obj };
    mn_lp_begin();
    gc_call(state, 0x0044C350u, &r, 0, NULL);
    mn_lp_end(name);
    if (slot < 8 && !--mn_load_count[slot]) mn_load_owner[slot] = NULL;
}
void sa2v_menu_free_static_texlist(void *state, uint32_t texlist_obj) { gc_call1(state, FN_FREE_TEX, texlist_obj); }

void sa2v_menu_free_texlist(void *state, uint8_t *g, uint32_t tl) {
    (void)g;
    if (!tl) return;
    gc_call1(state, FN_FREE_TEX, tl);
    gc_regs r = { GC_SET_EAX | GC_SET_ECX | GC_SET_EDX, tl, 1, MN_FREE_PATH };
    gc_call(state, FN_FREE_MEM, &r, 0, NULL);
}

/* ------------------------------------------------------------------ PAK redirect (chained) */
extern int (*sa2v_vfs_redirect)(const char *rel, char *host, size_t cap);
static int (*mn_prev_redirect)(const char *rel, char *host, size_t cap);
/* One entry per pak NAME (bosssel, prize, extralevels, lightdash, csel, skinmenu, shop, previews...). Was 8: the Chao head pak made 9, so whichever
 * pak registered last was silently dropped and the game looked for it in its own folder (hand test 8: sa2v_prize.pak, 'VFS stat' misses, then a
 * texlist with a garbage count that drew other textures as the Chao World ring total and the prize windows). */
static struct { char key[48]; char host[256]; char dir[8]; } mn_pak[32];   /* dir: the folder the game opens it from ("prs", or "soc" for the title mural) */
static unsigned mn_pak_n;

static int mn_redirect(const char *rel, char *host, size_t cap) {
    /* rel ends in prs/<name>.pak (any case, either slash) */
    const char *b = rel + strlen(rel);
    while (b > rel && b[-1] != '/' && b[-1] != '\\') b--;
    for (unsigned i = 0; i < mn_pak_n; i++) {
        const char *k = mn_pak[i].key, *s = b;
        while (*k && *s && tolower((unsigned char)*s) == *k) k++, s++;
        const size_t dn = strlen(mn_pak[i].dir);
        if (!*k && !*s && mn_pak[i].host[0] && (size_t)(b - rel) >= dn + 1 && strlen(mn_pak[i].host) < cap) {
            const char *d = b - dn - 1;
            size_t j = 0;
            while (j < dn && tolower((unsigned char)d[j]) == mn_pak[i].dir[j]) j++;
            if (j == dn) {
                strcpy(host, mn_pak[i].host);
                return 1;
            }
        }
    }
    return mn_prev_redirect ? mn_prev_redirect(rel, host, cap) : 0;
}

void sa2v_menu_pak_redirect(const char *name, const char *host_path) { sa2v_menu_pak_redirect_dir(name, host_path, "prs"); }
/* the same table for a pak the game opens from another folder (dir lower case, e.g. "soc"); an empty host_path switches the entry off.
 * 2026-12-21: sa2v_title_mural.c used its own chain link; this function re-heads the chain on every call, so the two links pointed at each
 * other (mn -> tm -> mn) and the first open that matched neither (storyMain.pak, right after the title load) never returned: the w88..w88e
 * title freezes. Modules that register paks after boot must use this table, never a link of their own. */
void sa2v_menu_pak_redirect_dir(const char *name, const char *host_path, const char *dir) {
    char key[sizeof mn_pak[0].key];
    unsigned i = 0;
    for (; name[i] && i + 5 < sizeof key; i++) key[i] = (char)tolower((unsigned char)name[i]);
    memcpy(key + i, ".pak", 5);
    unsigned e = 0;
    while (e < mn_pak_n && strcmp(mn_pak[e].key, key)) e++;      /* the same name again: new target */
    if (e == mn_pak_n) {
        if (mn_pak_n >= sizeof mn_pak / sizeof mn_pak[0]) {
            if (&sa2v_d3d9_diag_log && sa2v_d3d9_diag_log) {
                char m[96]; snprintf(m, sizeof m, "MENU pak redirect table full: %s not redirected", name); sa2v_d3d9_diag_log(m);
            }
            return;
        }
        mn_pak_n++;
    }
    memcpy(mn_pak[e].key, key, sizeof key);
    snprintf(mn_pak[e].host, sizeof mn_pak[0].host, "%s", host_path);
    snprintf(mn_pak[e].dir, sizeof mn_pak[0].dir, "%s", dir);
    if (sa2v_vfs_redirect != mn_redirect) { mn_prev_redirect = sa2v_vfs_redirect; sa2v_vfs_redirect = mn_redirect; }
}

/* ------------------------------------------------------------------ the row picker */
int sa2v_menu_handle(void *state, sa2v_menu *m, uint32_t down) {
    if (!m->open || m->n <= 0) return SA2V_MENU_NONE;
    if (down & SA2V_IN_BACK) { sa2v_menu_sound(state, 0x8009); return SA2V_MENU_CANCEL; }
    if (down & SA2V_IN_OK) {
        if (m->item[m->sel].locked) { sa2v_menu_sound(state, 0x800A); return SA2V_MENU_REFUSED; }
        sa2v_menu_sound(state, 0x8001);
        return SA2V_MENU_CONFIRM;
    }
    int next = m->sel;
    if (m->grid_cols == 6 && m->n == 10) {    /* Chao World: six stock icons above four extras */
        if (down & SA2V_IN_LEFT) next = m->sel < 6 ? (m->sel ? m->sel - 1 : 5) : (m->sel > 6 ? m->sel - 1 : 9);
        else if (down & SA2V_IN_RIGHT) next = m->sel < 6 ? (m->sel < 5 ? m->sel + 1 : 0) : (m->sel < 9 ? m->sel + 1 : 6);
        else if (down & SA2V_IN_UP) { if (m->sel >= 6) next = m->sel - 5; }
        else if (down & SA2V_IN_DOWN) { if (m->sel > 0 && m->sel < 5) next = m->sel + 5; }
    } else if (m->grid_cols == 5 && m->n == 10) {   /* Chao World, new look (layout A): Hero row above Dark row, left / right wrap in the row */
        const int r = m->sel / 5, c = m->sel % 5;
        if (down & SA2V_IN_LEFT) next = r * 5 + (c + 4) % 5;
        else if (down & SA2V_IN_RIGHT) next = r * 5 + (c + 1) % 5;
        else if (down & (SA2V_IN_UP | SA2V_IN_DOWN)) next = (1 - r) * 5 + c;
    } else {
        int d = 0;
        if (down & (SA2V_IN_LEFT | SA2V_IN_UP)) d = -1;
        else if (down & (SA2V_IN_RIGHT | SA2V_IN_DOWN)) d = 1;
        if (d) next = (m->sel + d + m->n) % m->n;
    }
    if (next == m->sel) return SA2V_MENU_NONE;
    m->sel = next;
    sa2v_menu_sound(state, 0x8000);
    return SA2V_MENU_MOVED;
}

/* Prefer the baked neutral-grey mark when the selector PAK has it. Older packs keep the stock animation fallback. */
static void item_lock_question(void *state, uint8_t *g, const sa2v_menu *m, float x, float y, float z, float scale) {
    if (m->texlist && m->lock_tex > 0) {
        /* u1..v2 are NJS_TEXANIM 0..255 units: 63 showed only the tile's top-left quarter (an "L" of frame and black, Jast 2026-11-13) */
        const sa2v_texanim a = { 64, 64, 32, 32, 0, 0, 255, 255, (int16_t)(m->lock_tex - 1), 0 };
        sa2v_menu_sprite(state, g, m->texlist, &a, x, y, z, scale, scale, SA2V_SPR_BOX);
        return;
    }
    uint8_t color[16]; memcpy(color, g + MN_COLOR, sizeof color);
    sa2v_menu_color(g, 1.0f, 0.52f, 0.52f, 0.52f);
    sa2v_menu_stagemap(state, g, m->lock_anim, x, y, z, scale, SA2V_SPR_BOX);
    memcpy(g + MN_COLOR, color, sizeof color);
}

/* an item's picture: the lock icon, its own texture, or its StageMapAnims icon */
static void item_image(void *state, uint8_t *g, const sa2v_menu *m, const sa2v_menu_item *it, float x, float y, float z, float sc) {
    if (it->locked && it->grey1 > 0 && m->texlist) {
        /* the locked look (Jast 2026-11-06, as the reward UI): the character's icon in greyscale behind a small tile holding the game's own
         * '?' icon, on a soft dark shadow */
        sa2v_texanim a = m->own; a.texid = (int16_t)(it->grey1 - 1);
        sa2v_menu_sprite(state, g, m->texlist, &a, x, y, z, sc, sc, SA2V_SPR_BOX);
        if (0 && m->shadow1 > 0) {   /* M3 (Jast 2026-11-08): no drop shadow behind the '?' tile; the greyscale icon alone */
            const sa2v_texanim sh = { 64, 64, 32, 32, 0, 0, 255, 255, (int16_t)(m->shadow1 - 1), 0 };
            sa2v_menu_sprite(state, g, m->texlist, &sh, x, y + 1.0f * sc, z + 0.1f, sc * 0.78f, sc * 0.78f, SA2V_SPR_BOX);
        }
        /* The custom 64 px mark has transparent padding inherited from StageMap. Keep the same readable proportion in
         * the grid and the large selected preview; the previous 0.52 grid multiplier made the lock look undersized. */
        item_lock_question(state, g, m, x, y, z + 0.2f, sc * 0.664f);   /* tile 64 px = 0.72 of the 59 px portrait, the reward UI's proportion */
    } else if (it->locked) item_lock_question(state, g, m, x, y, z, sc * (m->lock_tex > 0 ? 0.68f : 0.52f));
    else if (it->tex >= 0 && m->texlist) {
        sa2v_texanim a = m->own; a.texid = it->tex;
        sa2v_menu_sprite(state, g, m->texlist, &a, x, y, z, sc, sc, SA2V_SPR_BOX);
    } else sa2v_menu_stagemap(state, g, it->game_anim >= 0 ? it->game_anim : m->lock_anim, x, y, z, sc, SA2V_SPR_BOX);
}

void sa2v_menu_draw(void *state, uint8_t *g, const sa2v_menu *m) {
    if (!m->open) return;
    uint8_t color[16]; memcpy(color, g + MN_COLOR, sizeof color);
    if (m->box_anim >= 0) {
        sa2v_menu_color(g, 0.5f, 0.5f, 0.5f, 0.5f);           /* as the game's mission panel box */
        if (m->box_sy > 0.0f && m->box_sy != 1.0f && m->box_anim < 104) {
            /* StageMapAnims are copied by the sprite queue, so a locally scaled panel is safe until flush. */
            /* StageMap_Texlist is the NJS_TEXLIST object at this guest address, not a pointer variable.
             * Passing its first dword (the texture-name array) as a texlist crashes inside sprite draw. */
            const uint32_t texlist = 0x00C68B68u;
            const sa2v_texanim *anims = (const sa2v_texanim *)(g + 0x00C68C50u);
            sa2v_menu_sprite(state, g, texlist, &anims[m->box_anim], m->x, m->y + m->box_y_offset,
                             m->z, 1.0f, m->box_sy, SA2V_SPR_BOX);
        } else {
            sa2v_menu_stagemap(state, g, m->box_anim, m->x, m->y, m->z, 1.0f, SA2V_SPR_BOX);
        }
    }
    sa2v_menu_color(g, 1, 1, 1, 1);
    /* the queue draws these sprites centred on their position (host render 2026-10-24): the row is centred on
     * (x + row_x, y + row_y) */
    const float x0 = m->x + m->row_x - m->step * (float)(m->n - 1) * 0.5f, y0 = m->y + m->row_y;
    for (int i = 0; i < m->n; i++) {
        float x = x0 + m->step * (float)i, y = y0;
        if (m->grid_cols > 0) {
            const int row = i / m->grid_cols, col = i % m->grid_cols;
            const int count = m->n - row * m->grid_cols < m->grid_cols ? m->n - row * m->grid_cols : m->grid_cols;
            x = m->x + m->row_x - m->step * (float)(count - 1) * 0.5f + m->step * (float)col;
            y = y0 + m->grid_step_y * (float)row;
        }
        const float z = m->z + 5.0f;
        item_image(state, g, m, &m->item[i], x, y, z, m->scale);
        if (i == m->sel && m->cursor_anim >= 0)
            sa2v_menu_stagemap(state, g, m->cursor_anim, x, y, z + 10.0f, m->scale, SA2V_SPR_QUEUE);
    }
    if (m->preview_scale > 0 && m->sel >= 0 && m->sel < m->n)     /* the chosen item, large */
        item_image(state, g, m, &m->item[m->sel], m->x + m->preview_x, m->y + m->preview_y, m->z + 5.0f, m->preview_scale);
    if (m->name_tex >= 0 && m->texlist && m->sel >= 0 && m->sel < m->n && !m->item[m->sel].locked && m->item[m->sel].name_row >= 0) {
        sa2v_texanim a = m->name; a.texid = m->name_tex;
        const int dv = (m->item[m->sel].name_row * m->name_pitch * 255) / 256;     /* uv units are 0..255 */
        a.v1 = (int16_t)(a.v1 + dv); a.v2 = (int16_t)(a.v2 + dv);
        sa2v_menu_sprite(state, g, m->texlist, &a, m->x + m->name_x, m->y + m->name_y, m->z + 5.0f, 1.0f, 1.0f, SA2V_SPR_BOX);
    }
    memcpy(g + MN_COLOR, color, sizeof color);
}
