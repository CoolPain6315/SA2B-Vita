/* Shadow setting and graphics diagnostics that need a guest-function wrapper (docs/GFX_PERF_LOG.md, C0 and "shadows").
 *
 * run.cfg shadows=2|1|0 (host env SA2V_SHADOWS):
 *   2 = full (default, the original game).
 *   1 = reduced: the player's shadow (P1/P2) is always drawn; any other task's shadow display (disp_shad: its 512x512 mask
 *       render-target scene, the mask draws and its entry in the shadow list) runs only when the task is within
 *       shadow_dist units of player 1 (default 200; Render Fix culls car shadows beyond 700 units; the board and Omochao
 *       stay within 200, City Escape cars spread over 100-700+, measured with shadow_prof=1) and while fewer than
 *       shadow_max shadows are registered this frame (default 0 = no cap). Tasks without a task work (no position) keep
 *       their shadow. A culled object simply has no shadow this frame, exactly as if its disp_shad were empty: the stage
 *       shaders only sample the registered masks.
 *   0 = off: guest 0x0046FBC0 (TaskDisplayShadows in SA2 Render Fix's naming) returns at once, exactly like Render Fix's
 *       "no shadows" option (WriteRetn(0x0046FBC0)). run.cfg no_shadows=1 (the C0 diagnostic name) is the same as shadows=0.
 * shadow_prof=1 (host SA2V_SHADOW_PROF=1): every 300 drawn frames one SHADOWS line with the inclusive time of 0x46FBC0,
 *   of its task walk, and per disp_shad function: calls, ms and shadows registered per frame (host: thread CPU time;
 *   Vita: wall time of the main thread).
 *
 * How (VERIFIED by disassembly of the Steam exe, tools/binan/dis.py): 0x46FBC0 sets the shadow-pass state, sets the shadow
 * list count ShadowMapCount (i16 0x01A5A3EC) to 0, then calls 0x46FB00 (usercall EAX = task list 0..5, called only from
 * 0x46FE52) for the 6 task lists btp[] at 0x01A5A254. 0x46FB00/0x46FB50 walk each circular task list and its children:
 * next = [tp], pExecute [0x01A5A274] = disp_shad [tp+0x2C], call disp_shad(tp) (cdecl), pExecute = 0, recurse into the
 * children [tp+0xC]. The disp_shad functions render their own mask (0x6BD1E0 begin / 0x6BD450 end, or the player's own
 * path in 0x71E520) and register it with 0x495D20 (ShadowMapCount++ , entry 32 bytes at 0x019ED3F8, max 64).
 * sub_46fb00 below is a native replacement of that walk with the same reads, writes and call order (the translated
 * 0x46FB50 is then no longer reached). Task work twp = [tp+0x34], position twp+0x14 (as the car's 0x5E2930 reads it);
 * player 1/2 task work = MainCharObj1 [0x01DEA6C0] / [0x01DEA6C4].
 *
 * Link: the translated 0x46FBC0 is renamed nsh_46fbc0 (same length: the host build patches the Mach-O string table, the Vita build
 * uses arm-vita-eabi-objcopy --redefine-sym sub_46fbc0=nsh_46fbc0). Calling convention: plain cdecl `ret` with no arguments
 * (lifted body: ESP += 4 at the return, build/x87sem/lift/boot_46fbc0.sa2v.ll.gz), so returning early only pops the return address.
 * sub_46fb00 is a whole native (it replaces the translated object; no renamed copy needed).
 *
 * shadows=0 keeps two things from the real pass (2026-10-27, graphics helper; disassembly of 0x46FBC0, build/lift/text.dis):
 * - Its state resets. Besides the walk, 0x46FBC0 leaves the frame's later displays (task lists 1..5) with the constant
 *   material reset (0x25EFFD0..DC = [0x8AF004]), SetOpaqueDraw (0x42C030), SetShaderType(1) (0x41B1F0), the full-screen
 *   viewport (vtbl +0x74), and the fog / 0x26702E0 / 0x1A557D8 values it sets around the walk. Render Fix can skip the call
 *   only because its own TaskDisplayAll calls ResetConstantMaterial instead ("normally handled in the task 'disp_shad' exec
 *   function", rfg_taskdisp.c); we copied only its WriteRetn. Mini-events (flag byte 0x174AFF9: 1 from miniEventExec_Load
 *   0x457272 to its destructor 0x457A8E; boss intros with the HUD up) leave such state behind, so with the pass skipped
 *   the characters drawn after it inherit it. While that flag is set (sa2v_shadow_events=1) the real 0x46FBC0 runs with an
 *   empty walk: same resets, no masks, ShadowMapCount 0. sa2v_shadow_events=2 = every shadow during mini-events
 *   (fallback if 1 is not enough), 0 = the old skip.
 * - Gameplay shadows (sa2v_shadow_essential=1): King Boom Boo's underground shadow is his own disp_shad 0x6133C0 (state
 *   byte [[tp+0x40]+0x10]+1 == 2: 256 mask via 0x612F80/0x613390, registered with 0x495D20), the only way to find him.
 *   Shadows off skipped it and reduced mode culled it beyond shadow_dist. Now: kept in reduced mode whatever the distance
 *   or cap; with shadows off, the real pass runs with a walk that calls only these functions, but only while such a task
 *   exists (a native scan of the task lists every SH_SCAN_EVERY passes, no guest calls). */
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"
#include "sa2v_relax.h"
#include "sa2v_nshadow.h"

#if defined(__arm__)
/* stderr is not included in ux0:data/sa2v/log.txt on the Vita. Keep the
 * diagnostic summaries in the regular bounded runtime log instead. */
extern void sa2v_gfxdiag_log_line(const char *line);
#endif

static void sh_log(const char *fmt, ...) {
    char line[580];
    va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
#if defined(__arm__)
    sa2v_gfxdiag_log_line(line);
#else
    fprintf(stderr, "%s\n", line);
#endif
}

#if defined(__arm__)
uint64_t sa2v_plat_mono_us(void);
static inline uint64_t sh_now_ns(void) { return sa2v_plat_mono_us() * 1000u; }
#else
#  include <time.h>
static inline uint64_t sh_now_ns(void) { return clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID); }
#endif

typedef uint8_t u8;
#define SH_BTP          0x01A5A254u   /* task list heads btp[0..5] */
#define SH_PEXECUTE     0x01A5A274u   /* pExecute: the task function running now */
#define SH_COUNT        0x01A5A3ECu   /* ShadowMapCount (i16): shadows registered this frame */
#define SH_PLAYER1      0x01DEA6C0u   /* MainCharObj1[0], [1]: player task work */
#define SH_PLAYER2      0x01DEA6C4u
#define SH_GUEST_LO     0x00010000u
#define SH_GUEST_HI     0x0C000000u
#define SH_MINIEVENT    0x0174AFF9u   /* u8: 1 while a mini-event runs (0x457272 sets, 0x457A8E clears) */
#define SH_LEVEL        0x01934B70u   /* i16 CurrentLevel */
#define SH_FRAME        0x0174B03Cu   /* u32 stage frame counter */
#define SH_MODE         0x0174B040u   /* u32 GameMode */
#define SH_SCAN_EVERY   16u           /* shadows=0: passes between scans for an essential shadow task */

int sa2v_shadows = 2;   /* user default: full (2026-10-27; was off 24th); main.c applies options.cfg / run.cfg */                  /* run.cfg shadows= (main.c) / SA2V_SHADOWS (host) */
int sa2v_shadow_fcull = 1;             /* exact camera-frustum cull for off-screen non-player shadow casters (R=130); run.cfg shadow_fcull=0|1 */
float sa2v_shadow_dist = 200.0f;       /* run.cfg shadow_dist= (reduced mode) */
int sa2v_shadow_cars = 0;              /* Jast 12-09: default 0 = City Escape traffic cars (caster 0x5E2930, level 13) cast no shadow; run.cfg shadow_cars=1 restores */
int sa2v_shadow_max = 2;               /* Wave 52: default 2 non-player secondary RTs (players & essential bosses always drawn; locks Mad Space Spot 2 & keeps RT overhead <=2/frame) */
int sa2v_shadow_prof;                  /* run.cfg shadow_prof= */
int sa2v_shadow_trace = 0;             /* Wave 17: reset to 0 (was left on after manual trace) */
int sa2v_no_shadows;                   /* run.cfg no_shadows= (C0 diagnostic name of shadows=0) */
uint32_t sa2v_no_shadows_skipped;      /* 0x46FBC0 calls skipped (for the log) */
uint32_t sa2v_shadows_culled;          /* disp_shad calls skipped by the reduced mode */
int sa2v_shadow_events = 1;            /* shadows=0 during mini-events: 0 skip, 1 pass with no shadows (state only), 2 all shadows */
int sa2v_shadow_essential = 1;         /* gameplay shadows (King Boom Boo) drawn whatever the shadow setting */
uint32_t sa2v_shadow_state_passes;     /* shadows=0 passes run for the state resets / essential shadows (for the log) */

/* disp_shad functions whose shadow is a gameplay cue, not decoration (see the header) */
static const uint32_t sh_essential_fn[] = { 0x006133C0u /* King Boom Boo, underground */ };
static inline int sh_essential(uint32_t fn) {
    if (!sa2v_shadow_essential) return 0;
    for (unsigned i = 0; i < sizeof sh_essential_fn / sizeof sh_essential_fn[0]; i++) if (sh_essential_fn[i] == fn) return 1;
    return 0;
}
/* the walk while shadows=0 runs the real pass: 0 = normal, 1 = essential disp_shad only, 2 = none */
static int sh_filter;
static uint32_t sh_trace_lines, sh_trace_calls, sh_trace_kbb, sh_trace_kbb_detail;
static uint32_t sh_trace_last_frame = ~0u;
static int sh_trace_level = -1, sh_trace_event = -1;

void *nsh_46fbc0(void *state, uint32_t pc, void *memory);   /* the translated original (renamed) */

static inline int sh_ok(uint32_t a) { return a >= SH_GUEST_LO && a < SH_GUEST_HI; }
static inline float rdf(const u8 *p) { float f; memcpy(&f, p, 4); return f; }

/* ---- shadow_prof statistics ---- */
#define SH_NFN 48
static struct { uint32_t fn; uint32_t calls, culled, masks; uint64_t ns; } sh_fn[SH_NFN];
static uint64_t sh_total_ns, sh_walk_ns; static uint32_t sh_frames, sh_masks, sh_dbin[5];
static int sh_slot(uint32_t fn) {
    for (int i = 0; i < SH_NFN; i++) {
        if (sh_fn[i].fn == fn) return i;
        if (!sh_fn[i].fn) { sh_fn[i].fn = fn; return i; }
    }
    return SH_NFN - 1;
}
static void sh_report(void) {
    const double nf = (double)sh_frames;
    char line[2048]; int k = snprintf(line, sizeof line, "SHADOWS mode %d dist %.0f max %d: %u frames, 0x46FBC0 %.3f ms/frame "
        "(task walk %.3f), shadows registered %.2f/frame, culled %.2f/frame |", sa2v_shadows, (double)sa2v_shadow_dist,
        sa2v_shadow_max, sh_frames, sh_total_ns / nf / 1e6, sh_walk_ns / nf / 1e6, sh_masks / nf, sa2v_shadows_culled / nf);
    for (int n = 0; n < 16; n++) {   /* the 16 most expensive disp_shad functions */
        int b = -1;
        for (int i = 0; i < SH_NFN; i++) if (sh_fn[i].fn && sh_fn[i].calls != ~0u && (b < 0 || sh_fn[i].ns > sh_fn[b].ns)) b = i;
        if (b < 0) break;
        if (k < (int)sizeof line - 100)
            k += snprintf(line + k, sizeof line - (size_t)k, " %06x: %.2f calls %.3f ms %.2f reg (culled %.2f) |", sh_fn[b].fn,
                          sh_fn[b].calls / nf, sh_fn[b].ns / nf / 1e6, sh_fn[b].masks / nf, sh_fn[b].culled / nf);
        sh_fn[b].calls = ~0u;   /* printed */
    }
    if (k < (int)sizeof line - 120)
        k += snprintf(line + k, sizeof line - (size_t)k, " non-player shadows by distance to player 1 (per frame): <100 %.2f, <200 %.2f, "
                      "<400 %.2f, <700 %.2f, more %.2f", sh_dbin[0] / nf, sh_dbin[1] / nf, sh_dbin[2] / nf, sh_dbin[3] / nf, sh_dbin[4] / nf);
    sh_log("%s", line);
    memset(sh_fn, 0, sizeof sh_fn); memset(sh_dbin, 0, sizeof sh_dbin); sh_total_ns = sh_walk_ns = 0; sh_frames = sh_masks = 0; sa2v_shadows_culled = 0;
}

/* squared distance of a task to player 1, or -1 for a task whose shadow is always kept (a player's, or no position) */
static float sh_dist2(const u8 *g, uint32_t tp) {
    const uint32_t twp = gc_rd32(g + tp + 0x34);
    if (!sh_ok(twp)) return -1.0f;                                /* no task work: keep */
    const uint32_t p1 = gc_rd32(g + SH_PLAYER1), p2 = gc_rd32(g + SH_PLAYER2);
    if (twp == p1 || twp == p2 || !sh_ok(p1)) return -1.0f;       /* the players' shadows always */
    const float dx = rdf(g + twp + 0x14) - rdf(g + p1 + 0x14), dy = rdf(g + twp + 0x18) - rdf(g + p1 + 0x18),
                dz = rdf(g + twp + 0x1C) - rdf(g + p1 + 0x1C);
    const float d2 = dx * dx + dy * dy + dz * dz;
    return d2 == d2 ? d2 : 3.0e38f;                               /* NaN position: far */
}
/* reduced mode: does this task's disp_shad run? */
static int sh_keep(const u8 *g, uint32_t tp, float d2) {
    if (d2 < 0.0f || sh_essential(gc_rd32(g + tp + 0x2C))) return 1;
    if (sa2v_shadow_max > 0 && (int16_t)gc_rd16(g + SH_COUNT) >= sa2v_shadow_max) return 0;
    return d2 <= sa2v_shadow_dist * sa2v_shadow_dist;
}
/* shadow_prof: distances of the non-player shadows (all modes), bins < 100, 200, 400, 700, more */
static void sh_dist_count(float d2) {
    if (d2 < 0.0f) return;
    sh_dbin[d2 < 100.f * 100.f ? 0 : d2 < 200.f * 200.f ? 1 : d2 < 400.f * 400.f ? 2 : d2 < 700.f * 700.f ? 3 : 4]++;
}

/* relax_shadow_blob: run a disp_shad; a player's caster (sa2v_relax_blob_family) runs in blob mode (sa2v_relax_blob.c) */
static inline void sh_callfn(void *state, u8 *g, uint32_t fn, uint32_t tp) {
    if (__builtin_expect(sa2v_relax_shadow_blob, 0)) {
        const int fam = sa2v_relax_blob_family(fn);
        if (fam) {
            if (sa2v_relax_blob_enter(state, g, fam)) { gc_call1(state, fn, tp); sa2v_relax_blob_leave(); return; }
        } else {
            const uint32_t twp = gc_rd32(g + tp + 0x34);
            if (twp && (twp == gc_rd32(g + SH_PLAYER1) || twp == gc_rd32(g + SH_PLAYER1 + 4u))) sa2v_relax_blob_unknown(fn);
        }
    }
    gc_call1(state, fn, tp);
}

static int sh_ne;   /* ne_shadow: this pass collects casters for decals instead of running their mask scenes */
#if !defined(__arm__)
static FILE *nsh_dump;   /* host diag SA2V_NSH_DUMP=file: per frame the player's task work (0x80) and CharObj2 (0x400) at its disp_shad */
static void nsh_dump_player(const u8 *g, uint32_t tp) {
    if (!nsh_dump) { const char *e = getenv("SA2V_NSH_DUMP"); if (!e) return; nsh_dump = fopen(e, "wb"); if (!nsh_dump) return; }
    const uint32_t twp = gc_rd32(g + tp + 0x34), co2 = gc_rd32(g + tp + 0x40);
    if (!sh_ok(twp) || !sh_ok(co2) || twp != gc_rd32(g + SH_PLAYER1)) return;
    const uint32_t fr = gc_rd32(g + SH_FRAME);
    fwrite(&fr, 4, 1, nsh_dump); fwrite(g + twp, 1, 0x80, nsh_dump); fwrite(g + co2, 1, 0x400, nsh_dump); fflush(nsh_dump);
}
#else
#define nsh_dump_player(g, tp) ((void)0)
#endif
/* Performance profile (Jast 2026-11-27, playtest 26: "just don't draw it in the performance mode at all for the player"): the player's own shadow
 * caster (its task work is MainCharObj1[0], and [1] in a 2-player game) and the player's board (0x5EBFC0) are left out of the walk, so no mask scene
 * is drawn for them; every other shadow is drawn as usual. Same safe form as ne_shadow (the real pass and its state resets still run). Set per pass
 * in sub_46fbc0: gameplay only (a player exists, no mini-event). Essential shadows (King Boom Boo) are never left out. */
int sa2v_player_shadow_off;
int sa2v_object_shadow_off;   /* Performance profile (pt28 U10): in gameplay the pass draws only the essential shadows, like shadows=0 */
static int sh_player_off_pass;
static int sh_player_caster(const u8 *g, uint32_t tp, uint32_t fn) {
    if (fn == 0x005EBFC0u) return 1;
    const uint32_t twp = gc_rd32(g + tp + 0x34);
    return sh_ok(twp) && (twp == gc_rd32(g + SH_PLAYER1) || (g[0x0174AFDEu] && twp == gc_rd32(g + SH_PLAYER2)));
}
/* Exact camera-frustum cull for non-player, non-essential shadow casters (R = 130 units covers caster + full shadow drop) */
static float sh_cam_m[12], sh_fp[8];
static int sh_cam_ok;
static void sh_cam_capture(const u8 *g) {
    sh_cam_ok = 0;
    if (!sa2v_shadow_fcull || gc_rd32(g + SH_MODE) != 5u || g[SH_MINIEVENT] || !sh_ok(gc_rd32(g + SH_PLAYER1))) return;
    if (!(gc_rd32(g + 0x025F02D8u) & 0x100u)) return;
    const uint32_t mp = gc_rd32(g + 0x01A557FCu);
    if (!sh_ok(mp) || (mp & 3u)) return;
    memcpy(sh_cam_m, g + mp, 48);
    /* Validate camera view matrix has near-unit orthogonal rotation rows */
    for (int r = 0; r < 3; r++) {
        const float *p = sh_cam_m + 4 * r;
        const float l2 = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
        if (!(l2 > 0.5f && l2 < 2.0f)) return;
    }
    sh_fp[0] = rdf(g + 0x02670560u); sh_fp[1] = rdf(g + 0x02670564u);
    sh_fp[2] = rdf(g + 0x02670568u); sh_fp[3] = rdf(g + 0x0267056Cu);
    sh_fp[4] = rdf(g + 0x02670570u); sh_fp[5] = rdf(g + 0x02670574u);
    sh_fp[6] = rdf(g + 0x02670300u); sh_fp[7] = rdf(g + 0x02670304u);
    if (!(sh_fp[1] > 0.0f && sh_fp[0] > sh_fp[1] && sh_fp[6] != 0.0f && sh_fp[7] != 0.0f)) return;
    sh_cam_ok = 1;
}
static uint32_t sh_walk_p1, sh_walk_p2;
static inline int sh_frustum_culled_twp(const u8 *g, uint32_t twp, float R, float body_r, float min_frac) {
    if (!sh_cam_ok || !sh_ok(twp)) return 0;
    const float px = rdf(g + twp + 0x14u), py = rdf(g + twp + 0x18u), pz = rdf(g + twp + 0x1Cu);
    if (!(px > -1e7f && px < 1e7f && py > -1e7f && py < 1e7f && pz > -1e7f && pz < 1e7f)) return 0;
    const float *m = sh_cam_m;
    const float vz = m[8] * px + m[9] * py + m[10] * pz + m[11];
    const float d = R - vz;
    if (sh_fp[1] > d) return 1;
    if (-vz - R > sh_fp[0]) return 1;
    /* Wave 26: scale-invariant projected screen-height sub-pixel cull for distant non-player casters (fixes 0x6C0CE0 no-far-cull bug) */
    const float depth = -vz;
    if (min_frac > 0.0f && depth > R) {
        const float fy = sh_fp[7] < 0.0f ? -sh_fp[7] : sh_fp[7];
        const float vh = sh_fp[4] > sh_fp[5] ? (sh_fp[4] - sh_fp[5]) : (sh_fp[5] - sh_fp[4]);
        if (vh > 0.0f && 2.0f * body_r * fy < min_frac * vh * depth) return 1;
    }
    const float vx = m[0] * px + m[1] * py + m[2] * pz + m[3];
    if (sh_fp[6] * (vx - R) > sh_fp[2] * d) return 1;
    if (sh_fp[3] * d > sh_fp[6] * (vx + R)) return 1;
    const float vy = m[4] * px + m[5] * py + m[6] * pz + m[7];
    if (sh_fp[7] * (vy + R) > sh_fp[4] * d) return 1;
    if (sh_fp[5] * d > sh_fp[7] * (vy - R)) return 1;
    return 0;
}
static inline void sh_walk_one(void *state, u8 *g, uint32_t tp, uint32_t p1, uint32_t p2) {
        const uint32_t fn = gc_rd32(g + tp + 0x2C);
        if (__builtin_expect(fn != 0u, 0)) {
            nsh_dump_player(g, tp);
            if (__builtin_expect(sa2v_shadow_trace, 0)) {
                ++sh_trace_calls;
                if (fn == 0x006133C0u) ++sh_trace_kbb;
            }
            gc_wr32(g + SH_PEXECUTE, fn);
            const int is_ess = sh_essential(fn);
            const uint32_t twp = gc_rd32(g + tp + 0x34);
            const int is_pl = (fn == 0x005EBFC0u) || (sh_ok(twp) && (twp == p1 || (p2 && twp == p2)));
            if (sh_filter && (sh_filter == 2 || !is_ess)) {
                /* shadows=0 state pass: this shadow is not drawn */
            } else if (__builtin_expect(sh_player_off_pass, 0) && !is_ess && is_pl) {
                static unsigned said;
                if (said < 4u) { said++; sh_log("SHADOWS player shadow not drawn (Performance profile): caster 0x%06x task %08x", (unsigned)fn, (unsigned)tp); }
            } else if (fn == 0x005E2930u && !sa2v_shadow_cars && (gc_rd32(g + 0x01934B70u) & 0xFFFFu) == 13u) {
                sa2v_shadows_culled++;
            } else if (__builtin_expect(sh_ne, 0) && !is_ess && sa2v_ne_shadow_collect(g, tp, fn)) {
                /* ne_shadow */
            } else {
                const float d2 = (sa2v_shadows == 1 || sa2v_shadow_prof) ? sh_dist2(g, tp) : -1.0f;
                if (__builtin_expect(sa2v_shadow_prof, 0)) sh_dist_count(d2);
                const int cap2 = (sa2v_shadows == 2 && sa2v_shadow_max > 0 && !is_ess && !is_pl && (int16_t)gc_rd16(g + SH_COUNT) >= sa2v_shadow_max);
                const float sh_rad = (fn == 0x006C0CE0u) ? 28.0f : (fn == 0x006DCBE0u ? 130.0f : 95.0f);
                const float sh_body = (fn == 0x006C0CE0u) ? 6.0f : (fn == 0x006DCBE0u ? 45.0f : 22.0f);
                const float sh_minf = (fn == 0x006C0CE0u) ? 0.015f : (fn == 0x006DCBE0u ? 0.008f : 0.010f);
                const int fculled = (sa2v_shadows == 2 && sh_cam_ok && !is_ess && !is_pl && sh_frustum_culled_twp(g, twp, sh_rad, sh_body, sh_minf));
                if ((sa2v_shadows == 1 && !sh_keep(g, tp, d2)) || cap2 || fculled) {
                    sa2v_shadows_culled++;
                    if (__builtin_expect(sa2v_shadow_prof, 0)) sh_fn[sh_slot(fn)].culled++;
                } else if (__builtin_expect(sa2v_shadow_prof, 0)) {
                    const int16_t c0 = (int16_t)gc_rd16(g + SH_COUNT);
                    const uint64_t t0 = sh_now_ns();
                    sh_callfn(state, g, fn, tp);
                    const uint64_t t1 = sh_now_ns();
                    const int i = sh_slot(fn);
                    sh_fn[i].calls++; sh_fn[i].ns += t1 - t0; sh_fn[i].masks += (uint32_t)((int16_t)gc_rd16(g + SH_COUNT) - c0);
                } else if (__builtin_expect(sa2v_shadow_trace && fn == 0x006133C0u, 0)) {
                    const int16_t masks_before = (int16_t)gc_rd16(g + SH_COUNT);
                    int phase = -1;
                    if (sh_trace_kbb_detail < 16u && sh_ok(tp + 0x40u)) {
                        const uint32_t work = gc_rd32(g + tp + 0x40u);
                        if (sh_ok(work + 0x10u)) {
                            const uint32_t state_ptr = gc_rd32(g + work + 0x10u);
                            if (sh_ok(state_ptr + 1u)) phase = g[state_ptr + 1u];
                        }
                    }
                    sh_callfn(state, g, fn, tp);
                    if (sh_trace_kbb_detail < 16u) {
                        const int16_t masks_after = (int16_t)gc_rd16(g + SH_COUNT);
                        sh_log("KBBTRACE level %d frame %u task %08x phase %d mask_count %d->%d",
                               (int16_t)gc_rd16(g + SH_LEVEL), gc_rd32(g + SH_FRAME), tp,
                               phase, masks_before, masks_after);
                        ++sh_trace_kbb_detail;
                    }
                } else {
                    sh_callfn(state, g, fn, tp);
                }
            }
            gc_wr32(g + SH_PEXECUTE, 0);
        }
}
static void sh_walk(void *state, u8 *g, uint32_t tp) {
    const uint32_t base = tp;
    const uint32_t p1 = sh_walk_p1, p2 = sh_walk_p2;
    do {
        const uint32_t next = gc_rd32(g + tp);
        __builtin_prefetch(g + next, 0, 0);
        sh_walk_one(state, g, tp, p1, p2);
        const uint32_t child = gc_rd32(g + tp + 0xC);
        if (__builtin_expect(child != 0u, 0)) sh_walk(state, g, child);
        tp = next;
    } while (tp != base);
}

/* One compact line on a stage / mini-event transition, plus one every 300 game frames.
 * This identifies whether the game is registering and drawing masks while the user
 * checks flicker and King Boom Boo. It deliberately adds no callback timers. */
static void sh_trace_report(const u8 *g) {
    if (!sa2v_shadow_trace || !sh_ok(SH_LEVEL) || !sh_ok(SH_FRAME) || !sh_ok(SH_MODE)) return;
    const uint32_t frame = gc_rd32(g + SH_FRAME);
    if (frame == sh_trace_last_frame) return;
    sh_trace_last_frame = frame;
    const int level = (int16_t)gc_rd16(g + SH_LEVEL);
    const int event = g[SH_MINIEVENT] != 0;
    const int changed = level != sh_trace_level || event != sh_trace_event;
    if (changed || frame % 300u == 0u) {
        if (sh_trace_lines < 240u) {
            sh_log("SHADOWTRACE level %d frame %u mode %u mini %d masks %d callbacks %u king_boom_boo %u",
                    level, frame, gc_rd32(g + SH_MODE), event, (int16_t)gc_rd16(g + SH_COUNT),
                    sh_trace_calls, sh_trace_kbb);
            ++sh_trace_lines;
        }
    }
    sh_trace_level = level;
    sh_trace_event = event;
    sh_trace_calls = sh_trace_kbb = 0;
}

/* 0x46FB00: walk task list EAX (0..5) calling each task's disp_shad (native, see the header) */
static int sh_reuse_skipwalk;   /* relax_shadow_reuse: this pass reuses last pass's masks: the walk (every disp_shad) is skipped */
extern int sa2v_ne_sh_get(uint32_t list, uint32_t head, const uint32_t **out_tasks, uint32_t *out_n) __attribute__((weak));
void *sub_46fb00(void *state, uint32_t pc, void *memory) {
    (void)pc;
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(sh_reuse_skipwalk, 0)) { gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u); return memory; }
    const uint32_t list = gc_rd32(s + GC_EAX);
    const uint32_t head = gc_rd32(g + SH_BTP + list * 4u);
    if (head) {
        sh_walk_p1 = gc_rd32(g + SH_PLAYER1);
        sh_walk_p2 = g[0x0174AFDEu] ? gc_rd32(g + SH_PLAYER2) : 0u;
        const uint64_t t0 = sa2v_shadow_prof ? sh_now_ns() : 0;
        const uint32_t *ct = NULL; uint32_t cn = 0u;
        if (&sa2v_ne_sh_get && __builtin_expect(sa2v_ne_sh_get(list, head, &ct, &cn), 1)) {
            const uint32_t p1 = sh_walk_p1, p2 = sh_walk_p2;
            for (uint32_t i = 0u; i < cn; i++) sh_walk_one(state, g, ct[i], p1, p2);
        } else {
            sh_walk(state, g, head);
        }
        if (sa2v_shadow_prof) sh_walk_ns += sh_now_ns() - t0;
    }
    gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);   /* ret (callers do not read EAX) */
    return memory;
}

/* shadows=0: does any task in the 6 lists (or their children) have an essential disp_shad? Same links as sh_walk. */
static int sh_find_essential(const u8 *g, uint32_t tp, int depth) {
    const uint32_t base = tp;
    unsigned n = 0;
    do {
        if (!sh_ok(tp) || ++n > 4096u) return 0;              /* broken list: give up (no shadow, as before) */
        if (sh_essential(gc_rd32(g + tp + 0x2C))) return 1;
        const uint32_t child = gc_rd32(g + tp + 0xC);
        if (child && depth < 8 && sh_find_essential(g, child, depth + 1)) return 1;
        tp = gc_rd32(g + tp);
    } while (tp != base);
    return 0;
}
static int sh_essential_present(const u8 *g) {
    static uint32_t calls; static int found;
    if (!sa2v_shadow_essential) return 0;
    if (calls++ % SH_SCAN_EVERY == 0) {
        found = 0;
        for (uint32_t l = 0; l < 6 && !found; l++) {
            const uint32_t head = gc_rd32(g + SH_BTP + l * 4u);
            if (head) found = sh_find_essential(g, head, 0);
        }
    }
    return found;
}

/* relax_shadow_reuse=N (docs/RELAX_OPTIONS.md): run the real pass (its state resets) but with an EMPTY walk on N-1 of N passes, then put the
 * last full pass's registry back (ShadowMapCount + the 32-byte entries 0x495D20 wrote at 0x019ED3F8, max 64): the receivers keep sampling
 * the masks (render targets) of the last full pass. Not used with an essential shadow (King Boom Boo), in mini-events, or when the stage /
 * player 1 changed since the snapshot. */
#define SH_REG 0x019ED3F8u
static uint8_t sh_snap[64 * 32]; static int16_t sh_snap_n = -1; static int16_t sh_snap_level = -1; static uint32_t sh_snap_p1, sh_reuse_ctr;
uint32_t sa2v_relax_shadow_passes, sa2v_relax_shadow_reused;
static void *sh_reuse_pass(void *state, uint32_t pc, void *memory) {
    u8 *g = (u8 *)memory;
    const int16_t level = (int16_t)gc_rd16(g + SH_LEVEL); const uint32_t p1 = gc_rd32(g + SH_PLAYER1);
    sa2v_relax_shadow_passes++;
    const int ok = sh_snap_n >= 0 && level == sh_snap_level && p1 == sh_snap_p1 && sh_ok(p1) && !(sa2v_shadow_events && g[SH_MINIEVENT]) && !sh_essential_present(g);
    if (ok && (++sh_reuse_ctr % (uint32_t)sa2v_relax_shadow_reuse) != 0) {
        sh_reuse_skipwalk = 1;
        void *r = nsh_46fbc0(state, pc, memory);
        sh_reuse_skipwalk = 0;
        gc_wr16(g + SH_COUNT, (uint16_t)sh_snap_n);
        memcpy(g + SH_REG, sh_snap, (size_t)sh_snap_n * 32u);
        sa2v_relax_shadow_reused++;
        sh_trace_report(g);
        return r;
    }
    void *r = nsh_46fbc0(state, pc, memory);
    const int16_t n = (int16_t)gc_rd16(g + SH_COUNT);
    if (n >= 0 && n <= 64 && sh_ok(p1)) { memcpy(sh_snap, g + SH_REG, (size_t)n * 32u); sh_snap_n = n; sh_snap_level = level; sh_snap_p1 = p1; if (!ok) sh_reuse_ctr = 0; }
    else sh_snap_n = -1;
    sh_trace_report(g);
    return r;
}
void *sub_46fbc0(void *state, uint32_t pc, void *memory) {
    static int init;
    if (!init) {
        init = 1;
#if !defined(__arm__)
        const char *e;
        if ((e = getenv("SA2V_NO_SHADOWS"))) sa2v_no_shadows = atoi(e);
        if ((e = getenv("SA2V_SHADOWS"))) sa2v_shadows = atoi(e);
        if ((e = getenv("SA2V_SHADOW_DIST"))) sa2v_shadow_dist = (float)atof(e);
        if ((e = getenv("SA2V_SHADOW_MAX"))) sa2v_shadow_max = atoi(e);
        if ((e = getenv("SA2V_SHADOW_PROF"))) sa2v_shadow_prof = atoi(e);
        if ((e = getenv("SA2V_SHADOW_TRACE"))) sa2v_shadow_trace = atoi(e);
        if ((e = getenv("SA2V_SHADOW_EVENTS"))) sa2v_shadow_events = atoi(e);
        if ((e = getenv("SA2V_SHADOW_ESSENTIAL"))) sa2v_shadow_essential = atoi(e);
#endif
        if (sa2v_no_shadows) sa2v_shadows = 0;
        if (sa2v_shadows < 0 || sa2v_shadows > 2) sa2v_shadows = 2;
        sh_log("SHADOWS setting %d (2 full, 1 reduced, 0 off) dist %.0f max %d prof %d trace %d events %d essential %d",
                sa2v_shadows, (double)sa2v_shadow_dist, sa2v_shadow_max, sa2v_shadow_prof, sa2v_shadow_trace, sa2v_shadow_events, sa2v_shadow_essential);
    }
    sh_trace_calls = sh_trace_kbb = 0;
    sh_cam_capture((const u8 *)memory);
    sh_player_off_pass = sa2v_player_shadow_off && sh_ok(gc_rd32((const u8 *)memory + SH_PLAYER1)) &&
                         !(sa2v_shadow_events && ((const u8 *)memory)[SH_MINIEVENT]);
    sh_ne = sa2v_ne_shadow_pass_begin((const u8 *)memory, sa2v_shadows == 2 && sh_ok(gc_rd32((const u8 *)memory + SH_PLAYER1)) &&
                                      !(sa2v_shadow_events && ((const u8 *)memory)[SH_MINIEVENT]),
                                      sa2v_ne_shadow == 2 && sa2v_shadows == 2 ? sh_essential_present((const u8 *)memory) : 0);
    /* off = skip the shadow pass only while a player exists (gameplay): in events and menus (intro cutscene, stage
     * select) skipping it left wrong character textures (user, Vita 2026-10-24; shadows on fixed it) */
    if ((sa2v_shadows == 0 || (sa2v_object_shadow_off && !(sa2v_shadow_events && ((const u8 *)memory)[SH_MINIEVENT]))) &&
        sh_ok(gc_rd32((const u8 *)memory + SH_PLAYER1))) {   /* object_shadow_off: the same pass as shadows=0, gameplay only (events and menus keep their shadows) */
        u8 *s = (u8 *)state, *g = (u8 *)memory;
        const int minievent = sa2v_shadow_events && g[SH_MINIEVENT] != 0;
        if (minievent && sa2v_shadow_events == 2) return nsh_46fbc0(state, pc, memory);   /* every shadow */
        if (minievent || sh_essential_present(g)) {
            /* the real pass (its state resets, see the header) with only the essential shadows in the walk */
            static uint32_t logged;
            if (logged++ < 4) sh_log("SHADOWS off: state pass (mini-event %d, essential shadows %d)", minievent,
                                      sa2v_shadow_essential);
            sa2v_shadow_state_passes++;
            sh_filter = 1;
            void *r = nsh_46fbc0(state, pc, memory);
            sh_filter = 0;
            sh_trace_report(g);
            return r;
        }
        /* The real 0x46FBC0 zeroes ShadowMapCount before its walk; do the same when skipping it, so no stale count (from
         * a pass that ran before the player existed, or any registration outside the walk) keeps the stage's
         * shadow-receiving shaders (PS 98fa0c8c and friends, selected by this count = c155.x) sampling mask render
         * targets that are never rendered again (stale or uninitialised on the Vita: G2 band with shadows off, 24 Oct). */
        const int16_t stale = (int16_t)gc_rd16(g + SH_COUNT);
        if (stale) {
            static uint32_t warned;
            if (warned++ < 8) sh_log("SHADOWS off: ShadowMapCount was %d when the pass was skipped (reset to 0)", stale);
            gc_wr16(g + SH_COUNT, 0);
        }
        gc_wr32(s + GC_ESP, gc_rd32(s + GC_ESP) + 4u);   /* ret */
        sa2v_no_shadows_skipped++;
        sh_trace_report(g);
        return memory;
    }
    if (__builtin_expect(sa2v_relax_shadow_reuse > 1, 0) && sa2v_shadows == 2 && !sa2v_shadow_prof && !sh_ne) return sh_reuse_pass(state, pc, memory);
    if (!sa2v_shadow_prof) {
        void *r = nsh_46fbc0(state, pc, memory);
        if (__builtin_expect(sh_ne == 2, 0)) sa2v_ne_shadow_pass_end((u8 *)memory);
        sh_trace_report((const u8 *)memory);
        return r;
    }
    const uint64_t t0 = sh_now_ns();
    void *r = nsh_46fbc0(state, pc, memory);
    if (__builtin_expect(sh_ne == 2, 0)) sa2v_ne_shadow_pass_end((u8 *)memory);
    sh_trace_report((const u8 *)memory);
    sh_total_ns += sh_now_ns() - t0;
    sh_masks += (uint32_t)(int16_t)gc_rd16((const u8 *)memory + SH_COUNT);
    if (++sh_frames >= 300) sh_report();
    return r;
}
