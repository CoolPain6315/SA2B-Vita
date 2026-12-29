/* Optional OBJECT-pass callback attribution: WHICH task main callbacks (ObjectMaster MainSub, task+0x10) spend the
 * object pass, how many calls per frame, and how far each task's entity is from the player. Sibling of
 * sa2v_cpu_display.c (display slots) and of Codex's sa2v_cpu_callbacks.c (1/64 sampled top-level mains + phases).
 *
 * Diagnostic build only: Vita CMake -DSA2V_CPU_OBJECT_PROFILE=ON (exclusive with the other two: all three define
 * __wrap___remill_function_call and the sa2v_cpu_callbacks_start/dump hooks main.c calls); host
 * tools/profile/build_objprof.sh (the object-loop lifted objects 0x46F8C0 / 0x470CC0 get their reference to
 * __remill_function_call renamed to __remill_obj_call_prof, so only indirect calls made BY those loops reach this file).
 *
 * What is timed (VERIFIED by disassembly, tools/binan/dis.py): RunObjectIndex 0x46F8C0 walks list [0x1A5A254 + 4*idx]
 * (idx = its argument, in EBP) and does `mov eax,[esi+10h]; push esi; call eax` with return address 0x46F8E6, then
 * for tasks with a child list (+0xC) calls the child walker 0x470CC0, whose indirect call returns to 0x470CE2 (it
 * recurses for grandchildren). The wrapper reads the task from [ESP+4] (the pushed ESI); any other return address is
 * forwarded untouched. Guest registers/stack/return value are never modified: the real dispatcher runs the callback.
 *
 * Per (callback, origin): calls, sampled inclusive wall us (host every call, Vita 1/N), max us, the list index, and
 * the distance from player 0 (EntityData1 at *0x1DEA6C0, +0x14) to the task's Data1 position (+0x14): far1k / far2k5
 * count calls with the entity > 1000 / > 2500 units away (shares of ALL calls; "pos" = share of calls whose task had a
 * Data1 position, the distance average is over those); far1k_est = the sampled time of the far1k calls, scaled like est. "origin" names the OBJECT: the first MainSub seen for that
 * task pointer, reset whenever the target is a LoadSub of the stage's object list (count int16 at 0x109EE90, entries
 * of 16 bytes {flags, dist^2, LoadSub, name} at *0x109EE94): SET objects are created with MainSub = LoadSub and
 * usually switch to their real main on the first call, so origin = LoadSub -> the list's name. A task slot reused
 * by a code-created object keeps a stale origin until its own first main runs: such pairs show as minor rows.
 * Frames are counted when the top-level list index restarts (idx < previous idx); the Vita also prints the
 * cpu_sections root count (6 lists per frame in City Escape) as a cross-check.
 * Host: report every SA2V_OBJ_EVERY frames (default 300) after SA2V_OBJ_FROM (60); SA2V_OBJ_SAMPLE=N times 1/N.
 * Vita: run.cfg object_sample=N (default 8), report in the shutdown CPUOBJ lines (needs cpu_sections=1 for the pass). */
#include "sa2v_cpu_sections.h"
#include "sa2v_plat.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__arm__)
#define OBJ_ESP VITA_ESP
#define OBJ_EBP VITA_EBP
#define OBJ_HOST 0
void *__real___remill_function_call(void *, uint32_t, void *);
#define REAL_CALL __real___remill_function_call
#define WRAP_CALL __wrap___remill_function_call
#else
#define OBJ_ESP HOST_ESP
#define OBJ_EBP HOST_EBP
#define OBJ_HOST 1
void *__remill_function_call(void *, uint32_t, void *);
#define REAL_CALL __remill_function_call
#define WRAP_CALL __remill_obj_call_prof
#endif

enum { NSLOT = 1024, NOMAP = 4096, NLOAD = 512, NLIST = 8, RET_TOP = 0x46F8E6u, RET_CHILD = 0x470CE2u };
#define OBJ_FAR1 1000.0f
#define OBJ_FAR2 2500.0f
typedef struct {
    uint32_t target, origin, child, list, calls, samples, us, max_us, far1, far2, npos, far_us, far_samples;
    double dist_sum;
} obj_stat;
static obj_stat stats[NSLOT];
static struct { uint32_t task, origin; } omap[NOMAP];
static uint32_t loadsubs[NLOAD], loadsub_list; static unsigned nload;
static unsigned active, depth, nested, overflow, frames, last_idx = ~0u, sample_mask = OBJ_HOST ? 0u : 7u;
static uint32_t list_calls[NLIST], list_us[NLIST], list_samples[NLIST];
static uint32_t rng = 0x9E3779B9u;
static const uint8_t *gmem;   /* guest memory base, kept from the last wrapped call for the report's names */
#if OBJ_HOST
static unsigned root_calls, root_us, root_idx_calls[NLIST];
/* callee split (host build_objprof.sh, generated sub_X -> sa2v_objprof_split -> osp_X): inclusive time of each direct
 * callee per running callback, outermost callee only (so a callback's children add up; the rest is its own code). */
enum { NSPLIT = 4096 };
static uint32_t cur_cb, split_depth;
static struct { uint32_t cb, va, calls; uint64_t us; } splits[NSPLIT];
static unsigned split_overflow;
void *sa2v_objprof_split(uint32_t va, void *(*fn)(void *, uint32_t, void *), void *s, uint32_t pc, void *g) {
    if (!cur_cb || split_depth) return fn(s, pc, g);
    split_depth = 1;
    const uint64_t t0 = sa2v_plat_mono_us();
    void *r = fn(s, pc, g);
    const uint64_t dt = sa2v_plat_mono_us() - t0;
    split_depth = 0;
    const unsigned h = ((cur_cb * 31u) ^ va) * 2654435761u >> 20;
    for (unsigned k = 0; k < NSPLIT; k++) {
        unsigned i = (h + k) & (NSPLIT - 1);
        if (splits[i].cb == cur_cb && splits[i].va == va) { splits[i].calls++; splits[i].us += dt; return r; }
        if (!splits[i].cb) { splits[i].cb = cur_cb; splits[i].va = va; splits[i].calls = 1; splits[i].us = dt; return r; }
    }
    split_overflow++;
    return r;
}
#else
static unsigned calls0, us0;
#endif

static uint32_t read32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static float readf(const void *p) { float v; memcpy(&v, p, 4); return v; }

/* the stage's object list: LoadSub set for origin resets, names for the report */
static void loadsubs_refresh(const uint8_t *g) {
    const uint32_t list = read32(g + 0x109EE94u);
    if (list == loadsub_list) return;
    loadsub_list = list; nload = 0;
    const unsigned n = read32(g + 0x109EE90u) & 0xFFFFu;
    if (!list || list < 0x401000u || list > 0x10000000u) return;
    for (unsigned i = 0; i < n && nload < NLOAD; i++) {
        const uint32_t ls = read32(g + list + i * 16u + 8u);
        unsigned k; for (k = 0; k < nload && loadsubs[k] != ls; k++) {}
        if (k == nload && ls) loadsubs[nload++] = ls;
    }
}
static int is_loadsub(uint32_t va) { for (unsigned k = 0; k < nload; k++) if (loadsubs[k] == va) return 1; return 0; }
static const char *origin_name(const uint8_t *g, uint32_t origin, char *buf, size_t cap) {
    const uint32_t list = read32(g + 0x109EE94u); const unsigned n = read32(g + 0x109EE90u) & 0xFFFFu;
    buf[0] = '-'; buf[1] = 0;
    if (!list || list < 0x401000u || list > 0x10000000u) return buf;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *e = g + list + i * 16u;
        if (read32(e + 8) != origin) continue;
        const uint32_t np = read32(e + 12); if (np < 0x401000u || np > 0x10000000u) return buf;
        size_t j = 0; for (; j + 1 < cap && j < 14; j++) { const char c = (char)g[np + j]; if (!c) break; buf[j] = (c > ' ' && c < 127) ? c : '_'; }
        while (j && buf[j - 1] == '_') j--;   /* the list pads names with spaces ("RING   ") */
        buf[j] = 0; if (!j) { buf[0] = '-'; buf[1] = 0; }
        return buf;
    }
    return buf;
}
static uint32_t origin_of(uint32_t task, uint32_t target) {
    const unsigned h = (task * 2654435761u) >> 20;
    for (unsigned k = 0; k < NOMAP; k++) {
        unsigned i = (h + k) & (NOMAP - 1);
        if (omap[i].task == task) { if (is_loadsub(target)) omap[i].origin = target; return omap[i].origin; }
        if (!omap[i].task) { omap[i].task = task; omap[i].origin = target; return target; }
    }
    return target;   /* map full (never in practice: 4096 slots vs a few hundred live tasks) */
}

/* 1/N sampling of the timed calls; N rounds down to a power of two (the mask). 0 or 1 = every call. */
void sa2v_cpu_object_sample(unsigned n) { unsigned m = 1; while (n && m * 2u <= n) m *= 2u; sample_mask = n ? m - 1u : 0u; }
#if !OBJ_HOST
/* Vita: run.cfg `object_sample=N` is read here at the prof_from reset (main.c parses display_sample= for the display
 * profiler only). Also accepted: `display_sample=` (main.c's weak call reaches the alias below). */
#include <psp2/io/fcntl.h>
static void read_run_cfg(void) {
    static char b[4096];
    const SceUID fd = sceIoOpen("ux0:data/sa2v/run.cfg", SCE_O_RDONLY, 0);
    if (fd < 0) return;
    const int n = sceIoRead(fd, b, sizeof b - 1); sceIoClose(fd);
    if (n <= 0) return;
    b[n] = 0;
    for (const char *l = b; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL)
        if (!strncmp(l, "object_sample=", 14)) sa2v_cpu_object_sample((unsigned)atoi(l + 14));
}
void sa2v_cpu_display_sample(unsigned n) { sa2v_cpu_object_sample(n); }
#endif
void sa2v_cpu_callbacks_start(void) {   /* the hook main.c calls at the prof_from reset (same name as the other profilers') */
    if (__atomic_load_n(&active, __ATOMIC_RELAXED)) return;
#if !OBJ_HOST
    read_run_cfg();
    sa2v_cpu_objects_snapshot(&calls0, &us0);
#endif
    __atomic_store_n(&active, 1u, __ATOMIC_RELEASE);
}

void *WRAP_CALL(void *s, uint32_t target, void *g) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return REAL_CALL(s, target, g);
    const uint32_t esp = read32((uint8_t *)s + OBJ_ESP);
    const uint32_t ret = read32((uint8_t *)g + esp);
    if (ret != RET_TOP && ret != RET_CHILD) return REAL_CALL(s, target, g);
    if (depth++) {   /* a main that runs another task's main itself: counted inside its outer one */
        __atomic_fetch_add(&nested, 1u, __ATOMIC_RELAXED);
        void *r = REAL_CALL(s, target, g);
        --depth;
        return r;
    }
    const uint32_t task = read32((uint8_t *)g + esp + 4u);
    const uint32_t child = ret == RET_CHILD;
    uint32_t idx = NLIST;
    if (!child) {
        idx = read32((uint8_t *)s + OBJ_EBP);
        if (idx >= NLIST) idx = NLIST;
        if (idx < last_idx) frames++;
        last_idx = idx;
    }
    gmem = (const uint8_t *)g;
    loadsubs_refresh((const uint8_t *)g);
    const uint32_t origin = origin_of(task, target);
    obj_stat *p = NULL;
    const unsigned hash = ((target ^ (origin * 8u) ^ child) * 2654435761u) >> 22;
    for (unsigned k = 0; k < NSLOT; k++) {
        obj_stat *q = &stats[(hash + k) & (NSLOT - 1)];
        const uint32_t key = __atomic_load_n(&q->target, __ATOMIC_RELAXED);
        if ((key == target && q->origin == origin && q->child == child) || !key) {
            if (!key) { q->origin = origin; q->child = child; q->list = idx; __atomic_store_n(&q->target, target, __ATOMIC_RELAXED); }
            p = q; break;
        }
    }
    if (!p) { __atomic_fetch_add(&overflow, 1u, __ATOMIC_RELAXED); void *r = REAL_CALL(s, target, g); --depth; return r; }
    __atomic_fetch_add(&p->calls, 1u, __ATOMIC_RELAXED);
    if (idx < NLIST) list_calls[idx]++;
    int far = 0;
    {   /* distance player -> this task's entity (both optional) */
        const uint32_t player = read32((uint8_t *)g + 0x1DEA6C0u), ent = read32((uint8_t *)g + task + 0x34u);
        if (player && ent && ent != player) {
            const float dx = readf((uint8_t *)g + ent + 0x14u) - readf((uint8_t *)g + player + 0x14u);
            const float dy = readf((uint8_t *)g + ent + 0x18u) - readf((uint8_t *)g + player + 0x18u);
            const float dz = readf((uint8_t *)g + ent + 0x1Cu) - readf((uint8_t *)g + player + 0x1Cu);
            const float dist = sqrtf(dx * dx + dy * dy + dz * dz);
            if (dist == dist && dist < 1e7f) { p->npos++; p->dist_sum += dist; if (dist > OBJ_FAR1) { p->far1++; far = 1; } if (dist > OBJ_FAR2) p->far2++; }
        }
    }
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    const int sampled = !(rng & sample_mask);
    const uint64_t t0 = sampled ? sa2v_plat_mono_us() : 0;
#if OBJ_HOST
    cur_cb = target;
#endif
    void *r = REAL_CALL(s, target, g);
#if OBJ_HOST
    cur_cb = 0;
#endif
    if (sampled) {
        const uint32_t dt = (uint32_t)(sa2v_plat_mono_us() - t0);
        __atomic_fetch_add(&p->samples, 1u, __ATOMIC_RELAXED);
        __atomic_fetch_add(&p->us, dt, __ATOMIC_RELAXED);
        if (dt > p->max_us) p->max_us = dt;
        if (far) { p->far_us += dt; p->far_samples++; }
        if (idx < NLIST) { list_us[idx] += dt; list_samples[idx]++; }
    }
    --depth;
    return r;
}

/* Report: totals, per-list split, then the top entries by estimated inclusive time and the long tail.
 * Static scratch (the Vita watchdog stack is 16 KB). */
void sa2v_cpu_callbacks_dump(void (*sink)(const char *)) {
    if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE)) return;
    static obj_stat snap[NSLOT];
    static uint64_t est[NSLOT];
    uint64_t total_est = 0, child_est = 0; unsigned total_calls = 0, child_calls = 0, total_samples = 0, n = 0;
    for (unsigned i = 0; i < NSLOT; i++) {
        snap[i] = stats[i];
        est[i] = snap[i].samples ? (uint64_t)snap[i].us * snap[i].calls / snap[i].samples : 0;
        if (snap[i].target) { n++; total_calls += snap[i].calls; total_samples += snap[i].samples; total_est += est[i]; if (snap[i].child) { child_calls += snap[i].calls; child_est += est[i]; } }
    }
    unsigned roots, pass_us;
#if OBJ_HOST
    roots = root_calls; pass_us = root_us;
#else
    { unsigned c, u; sa2v_cpu_objects_snapshot(&c, &u); roots = c - calls0; pass_us = u - us0; }
#endif
    const double nf = frames ? (double)frames : 1.0;
    char line[360], name[16];
    const uint8_t *g = gmem;
    snprintf(line, sizeof line, "CPUOBJ object frames %u (list restarts) roots %u (%.1f lists/frame) pass %u us (%.2f ms/frame%s); callbacks %u entries calls %u (%.1f/frame, %.1f child) samples %u (1/%u) est %llu us (%.2f ms/frame = %.0f%% of the pass; child %.2f ms/frame); nested %u overflow %u loadsubs %u",
             frames, roots, roots / nf, pass_us, pass_us / nf / 1000.0, OBJ_HOST ? ", host root wrapper" : ", cpu_sections", n, total_calls, total_calls / nf, child_calls / nf,
             total_samples, sample_mask + 1u, (unsigned long long)total_est, total_est / nf / 1000.0, pass_us ? 100.0 * (double)total_est / pass_us : 0.0,
             child_est / nf / 1000.0, nested, overflow, nload);
    sink(line);
    {
        int o = snprintf(line, sizeof line, "CPUOBJ per list (idx: calls/frame est ms/frame):");
        for (unsigned i = 0; i < NLIST && o < (int)sizeof line - 40; i++)
            o += snprintf(line + o, sizeof line - (size_t)o, " %u: %.1f %.3f", i, list_calls[i] / nf, list_samples[i] ? (double)list_us[i] * list_calls[i] / list_samples[i] / nf / 1000.0 : 0.0);
        sink(line);
    }
    uint64_t shown_est = 0; unsigned shown_calls = 0, shown = 0;
    for (unsigned rank = 0; rank < 64; rank++) {
        unsigned best = NSLOT;
        for (unsigned i = 0; i < NSLOT; i++) if (snap[i].target && (best == NSLOT || est[i] > est[best])) best = i;
        if (best == NSLOT) break;
        obj_stat *p = &snap[best];
        if (g) origin_name(g, p->origin, name, sizeof name); else { name[0] = '?'; name[1] = 0; }
        snprintf(line, sizeof line, "CPUOBJ %2u %#08x %s origin %#08x %-14s list %u est %7.3f ms/frame %5.1f%% calls %7.2f/frame %8.1f us/call max %6u dist avg %6.0f far1k %5.1f%% far2k5 %5.1f%% pos %5.1f%% far1k_est %.3f ms/frame",
                 rank + 1, p->target, p->child ? "child" : "main ", p->origin, name, p->list, est[best] / nf / 1000.0,
                 pass_us ? 100.0 * (double)est[best] / pass_us : 0.0, p->calls / nf, p->samples ? (double)p->us / p->samples : 0.0, p->max_us,
                 p->npos ? p->dist_sum / p->npos : 0.0, p->calls ? 100.0 * p->far1 / p->calls : 0.0, p->calls ? 100.0 * p->far2 / p->calls : 0.0,
                 p->calls ? 100.0 * p->npos / p->calls : 0.0, p->samples ? (double)p->far_us * p->calls / p->samples / nf / 1000.0 : 0.0);
        sink(line); shown_est += est[best]; shown_calls += p->calls; shown++; p->target = 0;
    }
    snprintf(line, sizeof line, "CPUOBJ long tail: %u more entries est %.3f ms/frame (%.1f%% of the pass) calls %.1f/frame",
             n - shown, (total_est - shown_est) / nf / 1000.0, pass_us ? 100.0 * (double)(total_est - shown_est) / pass_us : 0.0, (total_calls - shown_calls) / nf);
    sink(line);
#if OBJ_HOST
    {   /* callee split: per split callback, its callees by inclusive time (>= 1 % of the pass shown) */
        static uint8_t used[NSPLIT];
        memset(used, 0, sizeof used);
        uint64_t sum = 0;
        for (unsigned i = 0; i < NSPLIT; i++) sum += splits[i].us;
        snprintf(line, sizeof line, "CPUOBJ split: callees timed %.3f ms/frame (%.1f%% of the pass), overflow %u", sum / nf / 1000.0, pass_us ? 100.0 * (double)sum / pass_us : 0.0, split_overflow);
        sink(line);
        for (unsigned rank = 0; rank < 60; rank++) {
            unsigned best = NSPLIT;
            for (unsigned i = 0; i < NSPLIT; i++) if (splits[i].cb && !used[i] && (best == NSPLIT || splits[i].us > splits[best].us)) best = i;
            if (best == NSPLIT || (pass_us && 100.0 * (double)splits[best].us / pass_us < 0.3)) break;
            used[best] = 1;
            snprintf(line, sizeof line, "CPUOBJ split %#08x <- callback %#08x est %7.3f ms/frame %5.1f%% calls %7.2f/frame %8.2f us/call",
                     splits[best].va, splits[best].cb, splits[best].us / nf / 1000.0, pass_us ? 100.0 * (double)splits[best].us / pass_us : 0.0,
                     splits[best].calls / nf, (double)splits[best].us / splits[best].calls);
            sink(line);
        }
    }
#endif
}

#if OBJ_HOST
/* Host object root (lifted copy renamed opf_46f8c0): count root calls per list index and the inclusive pass time;
 * report periodically. */
void *opf_46f8c0(void *, uint32_t, void *);
static void host_sink(const char *l) { fprintf(stderr, "%s\n", l); }
void *sub_46f8c0(void *s, uint32_t pc, void *g) {
    static unsigned seen, from = ~0u, every;
    if (from == ~0u) { from = getenv("SA2V_OBJ_FROM") ? (unsigned)atoi(getenv("SA2V_OBJ_FROM")) : 60u; every = getenv("SA2V_OBJ_EVERY") ? (unsigned)atoi(getenv("SA2V_OBJ_EVERY")) : 300u; if (getenv("SA2V_OBJ_SAMPLE")) sa2v_cpu_object_sample((unsigned)atoi(getenv("SA2V_OBJ_SAMPLE"))); }
    const uint32_t esp = read32((uint8_t *)s + OBJ_ESP);
    const uint32_t idx = read32((uint8_t *)g + esp + 4u);
    if (idx == 0 && ++seen == from) sa2v_cpu_callbacks_start();
    if (!active) return opf_46f8c0(s, pc, g);
    const uint64_t t0 = sa2v_plat_mono_us();
    void *r = opf_46f8c0(s, pc, g);
    root_us += (unsigned)(sa2v_plat_mono_us() - t0); root_calls++;
    if (idx < NLIST) root_idx_calls[idx]++;
    if (every && idx == 0 && root_idx_calls[0] % every == 0) {
        char line[200]; int o = snprintf(line, sizeof line, "CPUOBJ report after %u list-0 roots since frame %u (HOST, inclusive wall, cumulative); root calls per list:", root_idx_calls[0], from);
        for (unsigned i = 0; i < NLIST; i++) o += snprintf(line + o, sizeof line - (size_t)o, " %u", root_idx_calls[i]);
        host_sink(line);
        sa2v_cpu_callbacks_dump(host_sink);
    }
    return r;
}
#endif
