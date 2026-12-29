#define _XOPEN_SOURCE 600
#define _DARWIN_C_SOURCE 1
/* census.c: HOST-ONLY harness for coll_job (branch colljob, 2026-11-15; tools/dljob/census.c's recipe). Built by tools/colljob/build_host.sh,
 * run by tools/colljob/run.sh. Wraps the object pass 0x46F8C0 (the coll_job J_OBJ join at list >= 1, as sa2v_cpu_sections.c does on the Vita)
 * and the display passes 0x4704B0 / 0x470840 (J_DISP when coll_job_disp=1). At the entry of list 1 (depth 0), AFTER the join, it prints
 *   CJH fc <frame counter> regions <hash of 0x1945000-0x1947000 and 0x1DE4000-0x1DEA000> near <the four near lists> [full <hash of the guest
 *   window 0x400000..0xA000000 without the main stack / TEB pages>]
 * every SA2V_CJ_HASHEVERY-th tick (default 1; the full hash every SA2V_CJ_FULL-th tick, default 0 = never). tools/colljob/cmp.py compares two runs. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa2v_guestcall.h"

void *cjx_46f8c0(void *, uint32_t, void *);
void *cjx_4704b0(void *, uint32_t, void *);
void *cjx_470840(void *, uint32_t, void *);
extern volatile uint32_t sa2v_cj_ticket;
extern int sa2v_cj_disp, sa2v_cj_phase;
void sa2v_cj_join(void *state, void *memory, int why);
void sa2v_cj_list_entry(void *state, void *memory);
void sa2v_colljob_dump(void (*out)(const char *));

static int init_done, hash_every = 1, full_every, ticks;
static int objdepth;
static void line(const char *l) { fprintf(stderr, "%s\n", l); }
void (*sa2v_reach_dump_p)(void);   /* set by tools/colljob/reach.sh's wrappers */
static void report(void) { sa2v_colljob_dump(line); if (sa2v_reach_dump_p) sa2v_reach_dump_p(); }
/* SA2V_CJ_DETSCHED=1 (host): the main guest thread yields the baton only at its blocking imports and once per tick at the first task list
 * entry (the other guest threads keep their 4 ms time slices): the host's timer no longer decides where in main's code the other threads
 * run, so two runs of different coll_job modes see the other threads' writes at the same main-thread points (2026-11-15) */
static void *det_main; static volatile int det_req;
int sa2v_cj_preempt_skip(void *state);   /* sa2v_colljob.c: the job worker's state */
static int det_filter(void *st) {
    if (sa2v_cj_preempt_skip(st)) return 1;
    if (st != det_main) return 0;
    if (det_req) { det_req = 0; return 0; }
    return 1;
}
static void init(void) {
    init_done = 1;
    const char *e = getenv("SA2V_CJ_HASHEVERY"); if (e) hash_every = atoi(e);
    e = getenv("SA2V_CJ_FULL"); if (e) full_every = atoi(e);
    atexit(report);
}
static uint64_t fnv(uint64_t h, const uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
static uint64_t fnv8(uint64_t h, const uint8_t *p, uint32_t n) { const uint64_t *w = (const uint64_t *)p; for (uint32_t i = 0; i < n / 8; i++) h = (h ^ w[i]) * 1099511628211ull; return h; }
/* pages left out of the full-memory hash: the main thread's guest stack, and the pages two coll_job=0 runs of the same boot family differ in
 * (VERIFIED 2026-11-15, Death Chamber dumps at 0x44DC80 fc 1 and page hashes at fc 300 (SA2V_CJ_PAGEH): the security cookie page 0x917000, the timer / frame-time pages, the other
 * guest threads' stacks 0x27B0000..0x28C0000, the audio / streaming heap buffers 0x4160000..0x4220000 and 0x4BA0000..0x4C00000, 0x2C43000-4) */
static int noise_page(uint32_t a) {
    if (a >= 0x02980000u && a < 0x02B00000u) return 1;
    if (a == 0x917000u || a == 0x1751000u || a == 0x1752000u || a == 0x1769000u || a == 0x1AFE000u || a == 0x1AFF000u || a == 0x1C0A000u) return 1;
    if (a == 0x1B0F000u || a == 0x1B10000u || a == 0x1B14000u) return 1;   /* sound state (audio thread) */
    if (a >= 0x027B0000u && a < 0x028C0000u) return 1;
    if (a >= 0x02C43000u && a < 0x02C45000u) return 1;
    if (a >= 0x04160000u && a < 0x04220000u) return 1;
    if (a >= 0x04BA0000u && a < 0x04C00000u) return 1;
    return 0;
}
static void hash_line(const uint8_t *g) {
    uint64_t h = 1469598103934665603ull;
    h = fnv(h, g + 0x1945000u, 0x2000); h = fnv(h, g + 0x1DE4000u, 0x6000);
    char full[48] = "";
    if (full_every && ticks % full_every == 0) {
        uint64_t f = 1469598103934665603ull;
        for (uint32_t a = 0x400000u; a < 0x0A000000u; a += 4096) { if (noise_page(a)) continue; f = fnv8(f, g + a, 4096); }
        snprintf(full, sizeof full, " full %016llx", (unsigned long long)f);
    }
    if (ticks % 300 == 0) report();
    {   /* SA2V_CJ_PAGEH=fc: one 64-bit hash per guest page 0x400000..0xA000000 at that frame counter to SA2V_CJ_DUMPF (noise studies) */
        static int ph = -2; if (ph == -2) { const char *e = getenv("SA2V_CJ_PAGEH"); ph = e ? atoi(e) : -1; }
        static int pe = -2; static uint32_t plast; if (pe == -2) { const char *e = getenv("SA2V_CJ_PAGEHEVERY"); pe = e ? atoi(e) : 0; }
        const uint32_t fcn = gc_rd32(g + 0x0174B03Cu);
        if (pe > 0 && fcn > 0 && fcn % (uint32_t)pe == 0 && fcn != plast) {   /* SA2V_CJ_PAGEHEVERY=k: append fc + page hashes every k-th frame counter */
            plast = fcn; const char *e = getenv("SA2V_CJ_DUMPF"); FILE *f = fopen(e ? e : "cjpageh.bin", "ab");
            if (f) { fwrite(&fcn, 4, 1, f); for (uint32_t a = 0x400000u; a < 0x0A000000u; a += 4096) { const uint64_t h = fnv8(1469598103934665603ull, g + a, 4096); fwrite(&h, 8, 1, f); } fclose(f); }
        }
        if (ph > 0 && (int)gc_rd32(g + 0x0174B03Cu) == ph) { const char *e = getenv("SA2V_CJ_DUMPF"); FILE *f = fopen(e ? e : "cjpageh.bin", "wb");
            if (f) { for (uint32_t a = 0x400000u; a < 0x0A000000u; a += 4096) { const uint64_t h = fnv8(1469598103934665603ull, g + a, 4096); fwrite(&h, 8, 1, f); } fclose(f); } ph = -1; }
    }
    {   /* SA2V_CJ_DUMPN=n: the two hashed regions at tick n to SA2V_CJ_DUMPF (default cjdump.bin) */
        static int dn = -2, df = -1; if (dn == -2) { const char *e = getenv("SA2V_CJ_DUMPN"); dn = e ? atoi(e) : -1; e = getenv("SA2V_CJ_DUMPFC"); df = e ? atoi(e) : -1; }
        if (dn == ticks || (df > 0 && (int)gc_rd32(g + 0x0174B03Cu) == df)) { const char *e = getenv("SA2V_CJ_DUMPF"); FILE *f = fopen(e ? e : "cjdump.bin", "wb"); if (f) { const char *rg = getenv("SA2V_CJ_DUMPRANGE"); unsigned rlo = 0, rhi = 0;   /* lo,hi (hex): only that range */
                if (rg && sscanf(rg, "%x,%x", &rlo, &rhi) == 2 && rhi > rlo) fwrite(g + rlo, 1, rhi - rlo, f); else
                if (getenv("SA2V_CJ_DUMPALL")) fwrite(g + 0x400000u, 1, 0x0A000000u - 0x400000u, f); else { fwrite(g + 0x1945000u, 1, 0x2000, f); fwrite(g + 0x1DE4000u, 1, 0x6000, f); } fclose(f); } }
    }
    /* SA2V_DRAW_HASH=2 (glue recorder): the draw-stream hash since the previous CJH line (every draw, resource update, UP vertex / index bytes;
     * branch dlnext 2026-11-16, as tools/pdraw/census.c): " draw <hash>" (cmp.py compares it) */
    static int dh = -1; if (dh < 0) dh = getenv("SA2V_DRAW_HASH") != NULL;
    char dr[32] = ""; if (dh) { extern uint64_t sa2v_rec_hash; snprintf(dr, sizeof dr, " draw %016llx", (unsigned long long)sa2v_rec_hash); sa2v_rec_hash = 1469598103934665603ull; }
    fprintf(stderr, "CJH n %d fc %u regions %016llx%s%s\n", ticks, gc_rd32(g + 0x0174B03Cu), (unsigned long long)h, full, dr);
}
void *sub_46f8c0(void *state, uint32_t pc, void *memory) {
    if (!init_done) init();
    const uint8_t *g = (const uint8_t *)memory;
    const uint32_t L = gc_rd32(g + gc_rd32((uint8_t *)state + GC_ESP) + 4u);
    { static int ds = -1; if (ds < 0) { const char *e = getenv("SA2V_CJ_DETSCHED"); ds = e ? atoi(e) : 0; if (ds) { extern int (*volatile sa2v_preempt_filter)(void *); det_main = state; sa2v_preempt_filter = det_filter; } }
      if (ds && objdepth == 0 && L == 0 && state == det_main) { extern void sa2v_glue_preempt_request(void); det_req = 1; sa2v_glue_preempt_request(); } }
    if (sa2v_cj_ticket) sa2v_cj_list_entry(state, memory);   /* (list filter: sa2v_colljob.c sa2v_cj_join_list, SA2V_CJ_JOINLIST) */
    if (objdepth == 0 && L == 1 && hash_every > 0 && (ticks++ % hash_every) == 0) hash_line(g);
    const int ph = sa2v_cj_phase; if (objdepth == 0) sa2v_cj_phase = 10 + (int)L;
    objdepth++;
    void *r = cjx_46f8c0(state, pc, memory);
    objdepth--;
    sa2v_cj_phase = objdepth == 0 ? 100 + (int)L : ph;   /* 100 + L: after list L returned */
    return r;
}
static void *disp(void *(*fn)(void *, uint32_t, void *), void *state, uint32_t pc, void *memory) {
    if (!init_done) init();
    {   /* native-pipe host test (docs/NATIVE_PIPE.md): SA2V_PIPE_DISPSKIP=N skips both display passes unless frame counter % N == 0, so
         * N-1 of N ticks have no display between the post and the next tick, as on the Vita at ~3 ticks per drawn frame (same in A and B) */
        static int dsk = -1; if (dsk < 0) { const char *e = getenv("SA2V_PIPE_DISPSKIP"); dsk = e ? atoi(e) : 0; }
        if (dsk > 1 && gc_rd32((uint8_t *)memory + 0x0174B03Cu) % (uint32_t)dsk) {
            uint8_t *st = (uint8_t *)state; gc_wr32(st + GC_ESP, gc_rd32(st + GC_ESP) + 4u);   /* the callee's ret */
            return memory;
        }
    }
    if (sa2v_cj_ticket && sa2v_cj_disp) sa2v_cj_join(state, memory, 1);
    const int ph = sa2v_cj_phase; sa2v_cj_phase = fn == cjx_4704b0 ? 1 : 2;
    void *r = fn(state, pc, memory);
    sa2v_cj_phase = ph == 1 || ph == 2 ? ph : 3;   /* 3: after a display pass */
    return r;
}
void *sub_4704b0(void *state, uint32_t pc, void *memory) { return disp(cjx_4704b0, state, pc, memory); }
void *sub_470840(void *state, uint32_t pc, void *memory) { return disp(cjx_470840, state, pc, memory); }

/* 0x48BE80 (the second collision pass, right after the posting call) and 0x44DC80 (the frame counter): phase markers 4 / 5 and, with
 * SA2V_CJ_JOINAT=1 / 2 (host diagnostic), a join at their entry */
void *cjx_48be80(void *, uint32_t, void *);
void *cjx_44dc80(void *, uint32_t, void *);
static int joinat(void) { static int j = -1; if (j < 0) { const char *e = getenv("SA2V_CJ_JOINAT"); j = e ? atoi(e) : 0; } return j; }
/* SA2V_CJ_COMMUTE=1 (host diagnostic, with coll_job=1): at 0x48BE80's entry with a pass pending, run pass;0x48BE80 and 0x48BE80;pass from the
 * same memory and print the words whose results differ (CJCOMM lines; pages other threads write are not excluded: read them with care) */
#define CM_LO 0x00400000u
#define CM_HI 0x0A000000u
static uint8_t *cm_s0, *cm_x;
static int cm_nopreempt(void *st) { (void)st; return 1; }   /* no other guest thread runs during the test */
static void cm_run(void *state, void *memory) {
    uint8_t *g = (uint8_t *)memory, *s = (uint8_t *)state;
    const uint32_t NP = (CM_HI - CM_LO) >> 12;
    static uint8_t st0[4096], stx[4096];
    if (!cm_s0) { cm_s0 = malloc(CM_HI - CM_LO); cm_x = malloc(CM_HI - CM_LO); }
    const uint32_t fc = gc_rd32(g + 0x0174B03Cu);
    extern int (*volatile sa2v_preempt_filter)(void *); int (*pf)(void *) = sa2v_preempt_filter; sa2v_preempt_filter = cm_nopreempt;
    memcpy(cm_s0, g + CM_LO, CM_HI - CM_LO); memcpy(st0, s, 4096);
    sa2v_cj_join(state, memory, 4);            /* order 1: the pass (late run of the aborted job), then 0x48BE80 */
    cjx_48be80(state, 0x48be80u, memory);
    memcpy(cm_x, g + CM_LO, CM_HI - CM_LO); memcpy(stx, s, 4096);
    memcpy(g + CM_LO, cm_s0, CM_HI - CM_LO); memcpy(s, st0, 4096);
    {   /* order 2: 0x48BE80 (from the same registers: its own entry state), then the pass from the posting registers */
        cjx_48be80(state, 0x48be80u, memory);
        uint8_t st1[4096]; memcpy(st1, s, 4096); memcpy(s, st0, 4096);
        extern void sa2v_cj_rerun(void *, void *); sa2v_cj_rerun(state, memory);
        memcpy(s, st1, 4096);
    }
    unsigned nd = 0;
    for (uint32_t p = 0; p < NP; p++) {
        const uint32_t a = CM_LO + (p << 12);
        if (a >= 0x02980000u && a < 0x02B00000u) continue;
        const uint8_t *x = cm_x + (a - CM_LO), *y = g + a, *o = cm_s0 + (a - CM_LO);
        if (!memcmp(x, y, 4096)) continue;
        for (uint32_t k = 0; k < 4096; k += 4) if (memcmp(x + k, y + k, 4) && nd++ < 400)
            fprintf(stderr, "CJCOMM fc %u %08x before %08x pass-first %08x 48be80-first %08x\n", fc, a + k, gc_rd32(o + k), gc_rd32(x + k), gc_rd32(y + k));
    }
    fprintf(stderr, "CJCOMM fc %u words differ %u\n", fc, nd);
    memcpy(g + CM_LO, cm_x, CM_HI - CM_LO); memcpy(s, stx, 4096);   /* continue with the original order */
    sa2v_preempt_filter = pf;
}
void *sub_48be80(void *state, uint32_t pc, void *memory) {
    { static int cm = -1; if (cm < 0) { const char *e = getenv("SA2V_CJ_COMMUTE"); cm = e ? atoi(e) : 0; }
      if (cm && sa2v_cj_ticket) { cm_run(state, memory); return memory; } }
    if (sa2v_cj_ticket && joinat() == 1) sa2v_cj_join(state, memory, 4);
    extern uint32_t sa2v_sc_48be80_pre(const void *); extern void sa2v_sc_48be80_post(const void *, uint32_t);   /* sensor_cache (sa2v_sensorc.c) */
    const uint32_t sc0 = sa2v_sc_48be80_pre(memory);
    const int ph = sa2v_cj_phase; sa2v_cj_phase = 4; void *r = cjx_48be80(state, pc, memory); sa2v_cj_phase = ph;
    sa2v_sc_48be80_post(memory, sc0); return r;
}
void *sub_44dc80(void *state, uint32_t pc, void *memory) {
    { static int df = -2; if (df == -2) { const char *e = getenv("SA2V_CJ_DUMP44"); df = e ? atoi(e) : -1; }   /* full window at 0x44DC80's entry, frame counter df */
      if (df >= 0 && (int)gc_rd32((uint8_t *)memory + 0x0174B03Cu) == df) { const char *e = getenv("SA2V_CJ_DUMPF"); FILE *f = fopen(e ? e : "cjdump44.bin", "wb"); if (f) { fwrite((uint8_t *)memory + 0x400000u, 1, 0x0A000000u - 0x400000u, f); fclose(f); } df = -1; } }
    if (sa2v_cj_ticket && joinat() == 2) sa2v_cj_join(state, memory, 4);
    const int ph = sa2v_cj_phase; sa2v_cj_phase = 5; void *r = cjx_44dc80(state, pc, memory); sa2v_cj_phase = ph; return r;
}
