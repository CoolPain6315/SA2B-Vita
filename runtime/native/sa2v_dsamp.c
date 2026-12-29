/* sa2v_dsamp.c: DSAMP table and report (diagnostic build only; see main.c dsamp=1, sa2v_cpu_display.c, sa2v_dispcount.c).
 * The sampler thread calls sa2v_dsamp_record() for every main-thread sample taken while the display pass runs; the report prints
 * the phase, display-callback-root and function tables as ms per drawn frame. Everything big is static: the report runs on the
 * watchdog thread (16 KB stack) and an earlier version kept a 32 KB array on the stack (data abort at function entry, 2026-11-05).
 * No Vita headers: tools/dsamp_test.c runs it on the host, including on a 16 KB thread stack. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sa2v_dsamp.h"

#define DS_N 8192u
#define DS_ROOTS 65u
#define DS_PH 16u
#define FN_MAX 1024u   /* distinct functions in the report (more are dropped from the ranking and counted in `dropped`) */
static struct { uint32_t fn; uint8_t ph, root, tag; uint32_t n; } tab[DS_N];   /* tag: the sampler's thread tag (0x80 = an own thread was in guest code too: the function may be either thread's) */
static volatile uint32_t total, lost;
/* report scratch */
static uint32_t pn[DS_PH], rn[DS_ROOTS], fn_n[FN_MAX], fn_v[FN_MAX], fo[FN_MAX], ord[DS_ROOTS], vv[FN_MAX], nn[FN_MAX];

void sa2v_dsamp_record(uint32_t fn, unsigned ph, uint32_t root, unsigned tag) {
    if (ph >= DS_PH) return;
    if (root >= DS_ROOTS) root = DS_ROOTS - 1u;
    tag &= 0xFFu;
    unsigned h = ((fn * 2654435761u) ^ (ph * 40503u) ^ (root * 9973u) ^ (tag * 7919u)) & (DS_N - 1u), k;
    for (k = 0; k < 64u; k++, h = (h + 1u) & (DS_N - 1u)) {
        if (tab[h].n) { if (tab[h].fn == fn && tab[h].ph == ph && tab[h].root == (uint8_t)root && tab[h].tag == tag) { tab[h].n++; break; } }
        else { tab[h].fn = fn; tab[h].ph = (uint8_t)ph; tab[h].root = (uint8_t)root; tab[h].tag = (uint8_t)tag; tab[h].n = 1; break; }
    }
    if (k == 64u) lost++;
    total++;
}
uint32_t sa2v_dsamp_total(void) { return total; }

static const char *com_name(uint32_t fn) {
    switch (fn) { case 0x216d30: return "COM DrawPrimitiveUP"; case 0x216b90: return "COM SetRenderState"; case 0x216de0: return "COM SetVertexShaderConstantF";
                  case 0x216ed0: return "COM SetPixelShaderConstantF"; case 0x216e40: return "COM SetStreamSource"; case 0x216c10: return "COM SetTexture/Sampler?";
                  case 0x2169a0: return "COM CreateVertexBuffer"; case 0x200790: return "kernel32 HeapAlloc (import slot 121)"; case 0x2007a0: return "kernel32 HeapFree (import slot 122)"; default: return ""; }
}

void sa2v_dsamp_report(const sa2v_dsamp_env *e, void (*sink)(const char *), const char *tag) {
    char line[960];
#define OUT(...) do { snprintf(line, sizeof line, __VA_ARGS__); sink(line); } while (0)
    const uint32_t tot = total;
    if (!tot) { OUT("DSAMP %s no samples in the display pass (needs prof_from and the SA2V_CPU_DISPLAY_PROFILE build)", tag); return; }
    const double frames = e->frames > 0.5 ? e->frames : 1.0, per = e->all_samples ? e->wall_us / e->all_samples : 1000.0, k = per / 1000.0 / frames;
    OUT("DSAMP %s window %.1f s, %.0f frames, %u main-thread samples in the display pass of %u (%.1f us each, %.2f ms/frame in the display pass), lost %u",
        tag, e->wall_us / 1e6, frames, tot, e->all_samples, per, tot * k, lost);
    unsigned nf = 0;
    memset(pn, 0, sizeof pn); memset(rn, 0, sizeof rn);
    for (unsigned i = 0; i < DS_N; i++) if (tab[i].n) {
        pn[tab[i].ph % DS_PH] += tab[i].n; rn[tab[i].root < DS_ROOTS ? tab[i].root : DS_ROOTS - 1u] += tab[i].n;
        const uint32_t key = (tab[i].fn & 0xFFFFFFu) | ((uint32_t)tab[i].tag << 24);
        unsigned j; for (j = 0; j < nf; j++) if (fn_v[j] == key) break;
        if (j == nf) { if (nf >= FN_MAX) continue; fn_v[nf] = key; fn_n[nf] = 0; nf++; }
        fn_n[j] += tab[i].n;
    }
    for (unsigned p = 0; p < DS_PH; p++) if (pn[p]) OUT("DSAMP phase %-44s %7.3f ms/frame %5.1f %%", e->phase_name ? e->phase_name(p) : "?", pn[p] * k, 100.0 * pn[p] / tot);
    unsigned no = 0;
    for (unsigned r = 0; r < DS_ROOTS; r++) if (rn[r]) ord[no++] = r;
    for (unsigned a = 0; a < no; a++) for (unsigned b = a + 1; b < no; b++) if (rn[ord[b]] > rn[ord[a]]) { unsigned t = ord[a]; ord[a] = ord[b]; ord[b] = t; }
    for (unsigned a = 0; a < no; a++) {
        const unsigned r = ord[a]; uint32_t tg = 0, mn = 0; const char *sl = "-";
        if (r && e->root_info) { if (!e->root_info(r, &tg, &sl, &mn)) { tg = 0; mn = 0; sl = "?"; } }
        OUT("DSAMP root %2u callback %#08x %-8s main %#08x : %7.3f ms/frame %5.1f %%%s", r, tg, sl, mn, rn[r] * k, 100.0 * rn[r] / tot,
            r ? "" : "  (no callback in flight: shadows, list walk, queue flush, quads, fade)");
    }
    for (unsigned i = 0; i < nf; i++) fo[i] = i;
    for (unsigned a = 0; a < nf && a < 70; a++) for (unsigned b = a + 1; b < nf; b++) if (fn_n[fo[b]] > fn_n[fo[a]]) { unsigned t = fo[a]; fo[a] = fo[b]; fo[b] = t; }
    OUT("DSAMP %s functions in the display pass, exclusive time (guest function or runtime thunk), all roots and phases; calls = exact counts of the wrapped list (-1: not wrapped / not countable):", tag);
    for (unsigned a = 0; a < nf && a < 70; a++) {
        const uint32_t key = fn_v[fo[a]], fn = key & 0xFFFFFFu; const int ci = e->fn_index ? e->fn_index(fn) : -1;
        double calls = -1.0;
        if (ci >= 0 && e->phase_count) { double c = 0; for (unsigned p = 0; p < DS_PH; p++) c += e->phase_count(p, (unsigned)ci); calls = c / frames; }
        OUT("DSAMP fn %c%u %#08x %7.3f ms/frame %5.1f %% calls/frame %8.1f us/call %7.2f %s", (key >> 31) ? 'o' : 't', (key >> 24) & 0x3Fu, fn, fn_n[fo[a]] * k, 100.0 * fn_n[fo[a]] / tot, calls, calls > 0 ? fn_n[fo[a]] * k * 1000.0 / calls : 0.0, com_name(fn));
    }
    for (unsigned a = 0; a < no && a < 10; a++) {
        const unsigned r = ord[a]; uint32_t tg = 0, mn = 0; const char *sl = "-";
        if (r && e->root_info) { if (!e->root_info(r, &tg, &sl, &mn)) { tg = 0; mn = 0; sl = "?"; } }
        unsigned m = 0;
        for (unsigned i = 0; i < DS_N; i++) if (tab[i].n && (tab[i].root < DS_ROOTS ? tab[i].root : DS_ROOTS - 1u) == r) {
            const uint32_t key = (tab[i].fn & 0xFFFFFFu) | ((uint32_t)tab[i].tag << 24);
            unsigned j; for (j = 0; j < m; j++) if (vv[j] == key) break;
            if (j == m) { if (m >= FN_MAX) continue; vv[m] = key; nn[m] = 0; m++; }
            nn[j] += tab[i].n;
        }
        for (unsigned x = 0; x < m && x < 14; x++) for (unsigned y = x + 1; y < m; y++) if (nn[y] > nn[x]) { uint32_t t = nn[x]; nn[x] = nn[y]; nn[y] = t; t = vv[x]; vv[x] = vv[y]; vv[y] = t; }
        int o = snprintf(line, sizeof line, "DSAMP root %u (%#x %s main %#x) top functions ms/frame [calls/frame]:", r, tg, sl, mn);
        for (unsigned x = 0; x < m && x < 14 && o > 0 && o < (int)sizeof line - 60; x++) {
            const uint32_t fn = vv[x] & 0xFFFFFFu; const unsigned tg = vv[x] >> 24; const int ci = e->fn_index ? e->fn_index(fn) : -1;
            if (ci >= 0 && e->root_count) o += snprintf(line + o, sizeof line - (size_t)o, " %c%u:%#x %.3f [%.1f]", (tg & 0x80u) ? 'o' : 't', tg & 0x3Fu, fn, nn[x] * k, e->root_count(r, (unsigned)ci) / frames);
            else o += snprintf(line + o, sizeof line - (size_t)o, " %c%u:%#x %.3f [-]", (tg & 0x80u) ? 'o' : 't', tg & 0x3Fu, fn, nn[x] * k);
        }
        sink(line);
    }
    OUT("DSAMP %s end", tag);
#undef OUT
}
