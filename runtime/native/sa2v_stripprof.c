/* see sa2v_stripprof.h. Ids: 0 shadow-strip native call total (per call), 1 strip start (0x41BCF0 + memmoves), 2 vertex loop, 3 trailing memmove,
 * 4 strip total (sampled strips); 8-12 0x42D500 main branch: total, pre, vertex pass 0x42D190, matrix block, polygon pass 0x42CAD0 (+post in 13);
 * 16-21 the same for the shadow branch (vertex pass = 0x42D270, polygon = 0x42CF30 + 0x41C070). n = samples. */
#include <stdint.h>
#include <stdio.h>
#define SA2V_STRIPPROF 1
#include "sa2v_stripprof.h"
uint64_t sa2v_sp_us[128], sa2v_sp_n[128];
uint32_t sa2v_sp_frames0, sa2v_sp_frames_now;   /* chao-dwalk: presented frames at the profile reset (prof_from) and at the dump */
void sa2v_sp_reset(uint32_t frames) { for (int i = 0; i < 128; i++) { sa2v_sp_us[i] = 0; sa2v_sp_n[i] = 0; } sa2v_sp_frames0 = frames; }
uint32_t sa2v_sp_ctr;
int sa2v_sp_on;
void sa2v_stripprof_dump(void (*sink)(const char *)) {
    uint64_t a = sa2v_plat_mono_us(), b = a;
    for (int i = 0; i < 1000; i++) b = sa2v_plat_mono_us();
    const double T = (double)(b - a) / 1000.0;
    char l[560];
    snprintf(l, sizeof l, "STRIPPROF timer %.3f us/read (subtracted once per section)", T); sink(l);
    static const char *const nm[64] = { "42E370 call (whole)", "  strip start 41BCF0+memmove (sampled strips)", "  vertex loop (sampled strips)", "  trailing memmove (sampled strips)", "  strip total (sampled)",
        0, 0, 0, "42D500 MAIN total", "  pre (41C740, matrix push)", "  vertex pass 42D190", "  matrix block 426BA0/BF0/424350", "  polygon pass 42CAD0", "  post",
        0, 0, "42D500 SHADOW total", "  pre", "  vertex pass 42D270", "  matrix block", "  polygon 42CF30+41C070", "  post", 0, 0,
        "42CAD0 chunk iterations: bits/flags (<8)", "42CAD0 chunk iterations: texture id (<0x10)", "42CAD0 chunk iterations: material/blend (<0x40)", "42CAD0 chunk iterations: strips/other (>=0x40)",
        "hook 0x42E1E0 total (chunkpkt)", "  hook: compact build (until draw)", "  hook: 0x41C620 call (flush -> 41C070)", "0x41C070 submit, main branch", "0x41C070 submit, shadow branch", 0, 0, 0, 0, 0, 0, 0,
        "leaf 0x424480 (matrix, 42CAD0)", "leaf 0x56E4D0", "leaf 0x56E470", "leaf 0x42F2B0", "leaf 0x42F0B0", "leaf 0x42F3C0", "leaf 0x42E750", "leaf 0x42E910",
        "leaf 0x41FCA0", "leaf 0x41FC30", "leaf 0x42C660", "leaf 0x42C4D0", "leaf 0x42C5B0", "leaf 0x42C3F0 (material)", "leaf 0x42C730 (material)", "leaf 0x42CA20",
        "call 0x42E1E0 (hook incl. its work)", "other gcall in 42CAD0 (incl. nested list)",
        "cpk_build2 cache lookup (memcmp), every call", "cpk_build2 HIT: gather", "cpk_build2 HIT: total", "cpk_build2 MISS: build_full", "cpk_build2 MISS: arena save", 0 };
    for (int i = 0; i < 64; i++) {
        if (!nm[i] || !sa2v_sp_n[i]) continue;
        const double n = (double)sa2v_sp_n[i];
        /* reads inside the span: 1 for a section, 3 for strip total (4), 5 for a 42D500 total (8, 16), 1 + 4 per sampled strip for the 42E370 call (0) */
        double us = (double)sa2v_sp_us[i] - n * T * (i == 4 ? 3 : (i == 8 || i == 16) ? 5 : 1);
        if (i == 0) us -= 4.0 * T * (double)sa2v_sp_n[4];
        snprintf(l, sizeof l, "STRIPPROF %-48s samples %9llu  %7.3f us each (corrected)  total %9.1f ms (raw %9.1f)", nm[i], (unsigned long long)sa2v_sp_n[i],
                 us / n, us / 1000.0, (double)sa2v_sp_us[i] / 1000.0);
        sink(l);
    }
    /* chao-dwalk: Chao strip drawers 0x5A57C0 / 0x5A5DE0 / 0x5A5530 (sa2v_chaomesh.c, ids 64 + 8 * drawer: 0 setup per call, 1 state, 2 cull COM, 3 vertex write,
     * 4 draw, 5 DrawPrimitiveUP COM, 6 SetStreamSource COM). Reads inside a span (each costs T): state 1 + 2 per cull miss, draw 1 + 3, others 1. */
    {
        double fr = (double)(sa2v_sp_frames_now - sa2v_sp_frames0); if (fr < 1.0) fr = 1.0;
        static const char *const dn[3] = { "5A57C0 (pos+normal+uv)", "5A5DE0 (pos+normal, alt)", "5A5530 (pos+colour+uv)" };
        double totS = 0, totSt = 0, totC = 0, totV = 0, totD = 0, totDP = 0, totSS = 0, totN = 0;
        for (int k = 0; k < 3; k++) {
            const int b = 64 + 8 * k;
            const double ncall = (double)sa2v_sp_n[b], ns = (double)sa2v_sp_n[b + 3];
            if (!ns) continue;
            const double setup = (double)sa2v_sp_us[b] - ncall * T;
            const double nmiss = (double)sa2v_sp_n[b + 2], cullc = (double)sa2v_sp_us[b + 2] - nmiss * T;
            const double state = (double)sa2v_sp_us[b + 1] - ns * T - 2.0 * nmiss * T - cullc * 0.0;
            const double vert = (double)sa2v_sp_us[b + 3] - ns * T;
            const double ndp = (double)sa2v_sp_n[b + 5], draw = (double)sa2v_sp_us[b + 4] - (double)sa2v_sp_n[b + 4] * T - 3.0 * ndp * T;
            const double dp = (double)sa2v_sp_us[b + 5] - ndp * T, ss = (double)sa2v_sp_us[b + 6] - (double)sa2v_sp_n[b + 6] * T;
            snprintf(l, sizeof l, "DWPROF %s: calls/frame %.1f strips/frame %.1f | ms/frame: setup %.3f state %.3f (cull COM %.3f, %.0f%% miss) vertex-write %.3f draw %.3f (DrawPrimitiveUP %.3f, SetStreamSource %.3f, other %.3f) sum %.3f",
                     dn[k], ncall / fr, ns / fr, setup / 1000.0 / fr, state / 1000.0 / fr, cullc / 1000.0 / fr, 100.0 * nmiss / ns, vert / 1000.0 / fr, draw / 1000.0 / fr,
                     dp / 1000.0 / fr, ss / 1000.0 / fr, (draw - dp - ss) / 1000.0 / fr, (setup + state + vert + draw) / 1000.0 / fr);
            sink(l);
            snprintf(l, sizeof l, "DWPROF %s: us per strip: state %.2f vertex-write %.2f draw %.2f (DrawPrimitiveUP %.2f, SetStreamSource %.2f, other %.2f); setup %.2f us per call",
                     dn[k], state / ns, vert / ns, draw / ns, ndp ? dp / ndp : 0.0, ndp ? ss / ndp : 0.0, ndp ? (draw - dp - ss) / ndp : 0.0, ncall ? setup / ncall : 0.0);
            sink(l);
            totS += setup; totSt += state; totC += cullc; totV += vert; totD += draw; totDP += dp; totSS += ss; totN += ns;
        }
        if (totN) {
            snprintf(l, sizeof l, "DWPROF all drawers over %.0f frames (timer %.3f us): strips/frame %.1f | ms/frame setup %.3f state %.3f (cull COM %.3f) vertex-write %.3f draw %.3f (DrawPrimitiveUP %.3f, SetStreamSource %.3f, other %.3f) sum %.3f",
                     fr, T, totN / fr, totS / 1000.0 / fr, totSt / 1000.0 / fr, totC / 1000.0 / fr, totV / 1000.0 / fr, totD / 1000.0 / fr, totDP / 1000.0 / fr, totSS / 1000.0 / fr, (totD - totDP - totSS) / 1000.0 / fr,
                     (totS + totSt + totV + totD) / 1000.0 / fr);
            sink(l);
        }
    }
}
