/* test_stageshot.c: trigger / window logic and the STAGESHOT line of native/sa2v_stageshot.c on a fake guest memory (make test-stageshot). */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "sa2v_stageshot.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *G;
static void w32(uint32_t va, uint32_t v) { memcpy(G + va, &v, 4); }
static void w16(uint32_t va, uint16_t v) { memcpy(G + va, &v, 2); }
static void wf(uint32_t va, float f) { memcpy(G + va, &f, 4); }
static char last[1024]; static int nlines, nshots_logged;
static void cap(const char *l) { snprintf(last, sizeof last, "%s", l); nlines++; if (strstr(l, "burst_")) nshots_logged++; }
unsigned g_frames_presented(void) { return 0; }   /* host hook of prof_glue.c (weak in the module) */
/* skins stand-ins (weak references in the module; Mach-O needs a definition) */
const char *sa2v_skins_active_name(int ch) { return ch == 0 ? "245267-scourge" : ""; }
const char *sa2v_skins_model_open_id(const char *key) { return strstr(key, "sonicmdl") ? "Sux0:data/sa2v/skins/Sonic/245267-scourge/gd_PC/sonicmdl.prs" : ""; }
int sa2v_skins_redirects_off(void) { return 0; }
int sa2v_skins_mini_restore_pending(void) { return 0; }
int sa2v_present_hold(void) { return 0; }
/* LONGTRI stand-in (sa2v_d3d9.c sa2v_longtri_near): flagged draws at FrameCount fc / fc - 1 */
static uint32_t lt_fc = 0xFFFFFFF0u; static unsigned lt_n;
unsigned sa2v_longtri_near(uint32_t fc) { return (fc == lt_fc || fc == lt_fc + 1u) ? lt_n : 0u; }

/* one game frame: frame hook (start) then Present (end); returns the Present's "save" answer */
static int frame(int mode, int mini, int bb) {
    w32(0x0174B040u, (uint32_t)mode); G[0x0174AFF9u] = (uint8_t)mini;
    sa2v_stageshot_frame(G, cap);
    return sa2v_stageshot_present(100, 1000, 20000, 60000, (uint32_t)bb, 3, 0, 7);
}
static void reset_cfg(int n, int skip, int on, int level, int log) {
    sa2v_stageshot_n = n; sa2v_stageshot_skip = skip; sa2v_stageshot_on = on; sa2v_stageshot_level = level; sa2v_stageshot_log = log;
}

int main(void) {
    G = calloc(1, 0x0A000000u);
    if (!G) { printf("no memory\n"); return 1; }
    unsetenv("SA2V_SHOT_BURST_STAGE"); unsetenv("SA2V_SHOT_BURST_SKIP"); unsetenv("SA2V_SHOT_BURST_ON"); unsetenv("SA2V_SHOT_BURST_LEVEL"); unsetenv("SA2V_SHOT_BURST_LOG");
    /* parse */
    CHECK(sa2v_stageshot_parse_on("load") == SA2V_SS_ON_LOAD && sa2v_stageshot_parse_on("init") == SA2V_SS_ON_INIT, "parse load/init");
    CHECK(sa2v_stageshot_parse_on("mini\n") == SA2V_SS_ON_MINI && sa2v_stageshot_parse_on("restore") == SA2V_SS_ON_RESTORE, "parse mini/restore");
    CHECK(sa2v_stageshot_parse_on("3") == 3 && sa2v_stageshot_parse_on("x") == -1 && sa2v_stageshot_parse_on("9") == -1, "parse digits");

    /* guest: level 60, player 0 with a 3-node body (node 1 has a vertex list and radius 0 = never culled, node 2 vertex list radius 2.5) */
    w16(0x01934B70u, 60); w16(0x01934BE0u, 16);
    const uint32_t co1 = 0x05000000u, co2 = 0x05001000u, o0 = 0x05002000u, o1 = 0x05002100u, o2 = 0x05002200u, m1 = 0x05003000u, m2 = 0x05003100u;
    w32(0x01DEA6C0u, co1); wf(co1 + 0x14u, -90.0f); wf(co1 + 0x18u, -1.0f);
    w32(0x01DE9600u, co2); G[co2 + 1] = 0; G[co2 + 3] = 0;
    w32(0x01DE9620u + 4u, o0);
    w32(o0 + 0x2Cu, o1); w32(o1 + 0x30u, o2);
    w32(o1 + 4u, m1); w32(m1, 0x05004000u); wf(m1 + 0x14u, 0.0f);
    w32(o2 + 4u, m2); w32(m2, 0x05004100u); wf(m2 + 0x14u, 2.5f);
    wf(0x01DCFF0Cu, 19.6f); wf(0x01DCFF10u, 38.0f); wf(0x01DCFF14u, -70.4f);

    char d[700];
    sa2v_stageshot_describe(G, d, sizeof d);
    CHECK(strstr(d, "lvl=60") && strstr(d, "state=16") && strstr(d, "p0=(-90.0,-1.0,0.0)") && strstr(d, "cam=(19.6,38.0,-70.4)"), "describe state: %s", d);
    CHECK(strstr(d, "body=0x05002000[3/2/2/1 r") != NULL, "describe tree (3 nodes, 2 models, 2 vertex lists, 1 cullable): %s", d);
    CHECK(strstr(d, "served=S:") && strstr(d, "245267-scourge/gd_PC/sonicmdl.prs") && strstr(d, "skin=245267-scourge") && strstr(d, "redir=on"), "describe skin: %s", d);

    /* off: nothing logged, nothing saved */
    reset_cfg(0, 0, SA2V_SS_ON_LOAD, -1, 0); nlines = 0;
    w32(0x01DE9600u, 0); frame(4, 0, 1); w32(0x01DE9600u, co2);
    CHECK(frame(5, 0, 1) == 0 && nlines == 0, "off");

    /* trigger 'restore' with skip 2, 3 shots, log 8; level filter 60 */
    reset_cfg(3, 2, SA2V_SS_ON_RESTORE, 60, 8); nlines = 0; nshots_logged = 0;
    int saved = 0, order[16], k = 0;
    CHECK(frame(5, 1, 1) == 0, "mini frame: not yet");             /* mini on: no trigger for 'restore' */
    for (int i = 0; i < 12; i++) { const int s = frame(5, 0, 1); order[k++] = s; saved += s; }
    CHECK(saved == 3 && !order[0] && !order[1] && order[2] && order[3] && order[4] && !order[5], "restore: frames +2..+4 saved (%d %d %d %d %d %d)", order[0], order[1], order[2], order[3], order[4], order[5]);
    CHECK(nshots_logged == 3, "3 lines name a burst file (%d)", nshots_logged);
    CHECK(strstr(last, "STAGESHOT done: 3 frame(s) saved, 8 logged") != NULL, "done line: %s", last);
    CHECK(!sa2v_stageshot_active(), "window closed");
    nlines = 0; frame(5, 1, 1); frame(5, 0, 1);
    CHECK(nlines == 0, "fires once per run (%d)", nlines);
    CHECK(sa2v_stageshot_parse_on("end") == SA2V_SS_ON_END && sa2v_stageshot_parse_on("4") == SA2V_SS_ON_END, "parse end");

    /* trigger 'end' (Present side): the byte clears during a frame's logic (after the frame hook saw it set): that frame is +0 and is saved */
    sa2v_stageshot_reset();
    reset_cfg(2, 0, SA2V_SS_ON_END, 60, 4); nlines = 0; nshots_logged = 0;
    CHECK(frame(5, 1, 1) == 0, "end: mini running");
    w32(0x0174B040u, 5); G[0x0174AFF9u] = 1; sa2v_stageshot_frame(G, cap);          /* frame hook: still set */
    G[0x0174AFF9u] = 0;                                                               /* the destructor clears it in the object pass */
    const int s0 = sa2v_stageshot_present(200, 900, 1, 1, 1, 2, 1, 0);
    CHECK(s0 == 1 && strstr(last, "STAGESHOT +0 burst_00.bmp") && strstr(last, "HELD"), "end: the ending frame is +0, saved, marked held: %s", last);
    CHECK(frame(5, 0, 1) == 1 && frame(5, 0, 1) == 0 && frame(5, 0, 1) == 0 && !sa2v_stageshot_active(), "end: +1 saved, window of 4 closes");

    /* anomaly test (pure): counts, camera, NaN, state, model pointer; thresholds */
    {
        sa2v_stageshot_snap a, b; char r[160];
        sa2v_stageshot_snap_read(G, &a); a.have_counts = 1; a.draws = 450; a.tris = 40000; a.verts = 60000;
        b = a;
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 0 && r[0] == 0, "identical frames: no anomaly (%s)", r);
        sa2v_stageshot_snap inv = a; inv.valid = 0;
        CHECK(sa2v_stageshot_anomaly(&inv, &b, r, sizeof r) == 0, "no reference: no anomaly");
        b.draws = 500; b.tris = 44000; b.cam[0] += 3.0f;   /* +11 %, +10 %, a 3-unit pan step: normal */
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 0, "small changes: no anomaly (%s)", r);
        b.tris = 9000;                                      /* -77 % triangles (the rel67 reset frame: 40710 -> 9185) */
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 1 && !strcmp(r, "tris-77%"), "triangle drop: %s", r);
        b = a; b.cam[0] = a.cam[0] - 19.6f; b.cam[1] = 14.9f; b.cam[2] = -39.9f;   /* camera cut (intro -> default camera) */
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 1 && !strncmp(r, "cam", 3), "camera cut: %s", r);
        b = a; { const uint32_t nan = 0x7FC00000u; memcpy(&b.tgt[1], &nan, 4); }
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 1 && !strcmp(r, "tgt1000000.0"), "NaN target counts as a jump: %s", r);
        b = a; b.state = 7; b.mini = 0; b.aobj = 0x05999999u; b.p0[1] += 40.0f;
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 1 && strstr(r, "p0") && strstr(r, "state16>7") && strstr(r, "mini0>0") == NULL && strstr(r, "aobj") && !strstr(r, "body"),
              "state / animation model / player jump: %s", r);
        b = a; b.draws = 40; b.tris = 400; a.draws = 60;    /* loading frames under the draw floor: counts ignored */
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 0, "below shot_anom_min: no count anomaly (%s)", r);
        a.draws = 450; b = a; b.have_counts = 0; b.draws = 0;   /* host lines (no counts): only state / camera tests */
        CHECK(sa2v_stageshot_anomaly(&a, &b, r, sizeof r) == 0, "host frame without counts: no count anomaly (%s)", r);
        char tiny[6]; b = a; b.state = 1; b.mini = 1; b.body = 1;
        CHECK(sa2v_stageshot_anomaly(&a, &b, tiny, sizeof tiny) == 1 && strlen(tiny) < sizeof tiny, "small buffer truncates safely (%s)", tiny);
    }

    /* anomaly window: trigger 'load', no consecutive shots, log 12, cap 2: frames with a camera cut / count jump are saved, the rest not */
    {
        sa2v_stageshot_reset();
        reset_cfg(0, 0, SA2V_SS_ON_LOAD, 60, 12); sa2v_stageshot_anom = 1; sa2v_stageshot_anom_max = 2; nlines = 0; nshots_logged = 0;
        wf(0x01DCFF0Cu, 19.6f);
        w32(0x01DE9600u, 0); frame(4, 0, 1); w32(0x01DE9600u, co2);
        int s[12]; int k2 = 0;
        s[k2++] = frame(5, 0, 1);                              /* +0: trigger frame, no reference */
        s[k2++] = frame(5, 0, 1);                              /* +1: same */
        wf(0x01DCFF0Cu, 60.0f); s[k2++] = frame(5, 0, 1);       /* +2: camera cut 40 units: saved */
        CHECK(strstr(last, "ANOM[cam40.4]") && strstr(last, " burst_07.bmp "), "anomaly line names the cut and the file: %s", last);
        s[k2++] = frame(5, 0, 1);                              /* +3: steady */
        CHECK(strstr(last, "ANOM") == NULL && strstr(last, "STAGESHOT +3 - "), "steady frame: no ANOM: %s", last);
        s[k2++] = frame(5, 0, 0);                              /* +4: no back-buffer drawing: not compared */
        wf(0x01DCFF0Cu, 19.6f); s[k2++] = frame(5, 0, 1);       /* +5: cut back: saved (cap reached) */
        wf(0x01DCFF0Cu, 60.0f); s[k2++] = frame(5, 0, 1);       /* +6: cut again: over the cap, logged only */
        CHECK(strstr(last, "ANOM[cam40.4]") && strstr(last, "STAGESHOT +6 - "), "over the cap: logged, not saved: %s", last);
        for (int i = 0; i < 5; i++) s[k2++] = frame(5, 0, 1);
        CHECK(!s[0] && !s[1] && s[2] && !s[3] && !s[4] && s[5] && !s[6] && !s[7], "saved exactly +2 and +5 (%d %d %d %d %d %d %d)", s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
        CHECK(strstr(last, "STAGESHOT done: 2 frame(s) saved, 12 logged; anomalies 3 (2 saved, cap 2)") != NULL, "done line: %s", last);
        CHECK(!sa2v_stageshot_active(), "anomaly window closed");
        sa2v_stageshot_anom = 0; sa2v_stageshot_anom_max = 40;
    }

    /* LONGTRI: a flagged draw at the line's FrameCount: "longtri=K" without shot_anom; with it, reason "longtriK" and the frame is saved */
    {
        sa2v_stageshot_reset();
        reset_cfg(0, 0, SA2V_SS_ON_LOAD, 60, 6); nlines = 0; nshots_logged = 0;
        w32(0x0174B03Cu, 600u); lt_fc = 601u; lt_n = 1;
        w32(0x01DE9600u, 0); frame(4, 0, 1); w32(0x01DE9600u, co2);
        CHECK(frame(5, 0, 1) == 0 && strstr(last, "longtri=") == NULL, "no flagged draw at fc 600: %s", last);
        w32(0x0174B03Cu, 601u);
        CHECK(frame(5, 0, 1) == 0 && strstr(last, " longtri=1 ") != NULL, "fc 601: longtri=1 (logged, not saved without shot_anom): %s", last);
        w32(0x0174B03Cu, 602u);
        CHECK(frame(5, 0, 1) == 0 && strstr(last, " longtri=1 ") != NULL, "fc 602 (one ahead): longtri=1: %s", last);
        sa2v_stageshot_reset();
        reset_cfg(0, 0, SA2V_SS_ON_LOAD, 60, 6); sa2v_stageshot_anom = 1; nlines = 0;
        w32(0x0174B03Cu, 599u); w32(0x01DE9600u, 0); frame(4, 0, 1); w32(0x01DE9600u, co2);
        frame(5, 0, 1); frame(5, 0, 1);
        w32(0x0174B03Cu, 601u);
        CHECK(frame(5, 0, 1) == 1 && strstr(last, "ANOM[longtri1]") && strstr(last, "burst_07.bmp"), "shot_anom: longtri frame saved: %s", last);
        sa2v_stageshot_anom = 0; lt_n = 0;
    }
    return fails ? (printf("test_stageshot: %d of %d checks FAILED\n", fails, checks), 1) : (printf("test_stageshot: %d checks passed\n", checks), 0);
}
