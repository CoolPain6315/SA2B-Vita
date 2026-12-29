/* sa2v_rv2.h: RENDERER V2 (docs/RENDERER_V2.md on master; branch ov26-rv2, 2026-11-27). run.cfg rv2=0/1/2, default 0 = today's path, host env SA2V_RV2.
 *
 *   rv2=0  off: no code of this module runs on the draw path (one load + branch at the 0x42D500 hook).
 *   rv2=1  serve: a flagged static chunk model that NCE serves is drawn from its COOKED sections: the hook sits at the leaf picture function 0x42D500 only
 *          (the node walks, display callbacks and their game-state writes stay as they are); anything the cook cannot prove falls back to the stock path for that call.
 *   rv2=2  observer + wrong-word classes (Stage 1a, counts only).
 *   rv2=3  Stage 1 SERVE (sa2v_nce.c "RV2 serve", docs/RV2_STAGE1.md): sealed cooked entries replace the walker 0x42CAD0 + leaves; strips drawn as instance items (GXM thread).
 *   rv2=6  Stage 2: as 3, decided before the matrix block, which runs natively (sa2v_dlobj.c), and a sealed model's per-use NCE probe is skipped.
 *   rv2=4  Stage 1 VERIFY (+ Stage 2: the native matrix block and the skipped probes are checked): prediction made, stock walker runs, slots + guest words compared (RV2S verify counts).  rv2=5: as 3 with inline static draws (no items).
 *
 * Counters (the RV2 line, printed with the NCE lines at the stop, and every 4096 calls on the host): models cooked, draws served, fallbacks by reason, cook time.
 * An RV2 line with "served 0" means the key was on but nothing engaged (the Vita run's engagement proof, docs/RENDERER_V2.md s.6 Stage 1).
 */
#ifndef SA2V_RV2_H
#define SA2V_RV2_H
#include <stdint.h>
#include <stddef.h>

extern int sa2v_rv2_mode;               /* run.cfg rv2= / ab_live rv2 */

enum { RV2_FB_NOT_COOKED = 0, RV2_FB_INELIGIBLE, RV2_FB_KEY, RV2_FB_REFUSED, RV2_FB_VERIFY, RV2_FB_OTHER, RV2_FB_N };
typedef struct sa2v_rv2_stats {
    uint32_t calls;                      /* flagged 0x42D500 calls the hook looked at (rv2 != 0) */
    uint32_t models_cooked;              /* models with a complete cooked section set */
    uint32_t sections_cooked;
    uint32_t served;                     /* calls drawn from cooked sections (all their strips) */
    uint32_t served_draws;               /* section draws made by those calls */
    uint32_t fallback[RV2_FB_N];         /* calls drawn by the stock path, by reason */
    uint32_t verify_ok, verify_bad;      /* rv2=2 */
    uint64_t cook_us;                    /* time spent cooking (Vita: sceKernelGetProcessTimeWide) */
    uint32_t dyn_copies;                 /* data-written models drawn through the dynamic stream (Stage 2) */
} sa2v_rv2_stats;
extern sa2v_rv2_stats sa2v_rv2_st;

void sa2v_rv2_dump(void (*sink)(const char *));   /* RV2 line (sa2v_nce_dump calls it) */
/* Stage 1 serve (sa2v_nce.c "RV2 serve"; rv2=3 serve with instance items, 4 verify, 5 serve with inline static draws) */
int  sa2v_rv2_begin(uint8_t *g, uint32_t model);   /* the walker site of a served flagged 0x42D500 call: 0 not engaged, 1 served, 2 stock + cook, 3 stock + verify */
void sa2v_rv2_end(uint8_t *g, int tok);
void sa2v_rv2_cap(void);                           /* a strip draw of the stock walker while sa2v_rv2_capon */
extern int sa2v_rv2_capon, sa2v_rv2_acc_on;
void sa2v_rv2_sync_reset(void);                    /* the front end may no longer hold the last served image (Present, mode switch) */
void sa2v_rv2_serve_line(char *b, size_t n, int part);   /* RV2S (part 0) / RV2T (1) / RV2U (2) lines */
int  sa2v_rv2_draw_pending(uint8_t *g);              /* rv2=6: the serve decided before the matrix block */
extern uint32_t sa2v_rv2_mx[4], sa2v_rv2_pn[4];
int  sa2v_rv2_set(int v);                          /* 0 / 1 / 2, live-switchable (ab_live) */
#if !defined(__arm__) && !defined(__vita__)
extern int sa2v_rv2_ecen, sa2v_rv2_mut; extern volatile int sa2v_rv2_phase;   /* HOST: the E-read census (SA2V_RV2_ECEN=1; docs/RENDERER_V2.md s.3.3 Q1) */
void sa2v_rv2_enter(uint8_t *g); void sa2v_rv2_leave(void); void sa2v_rv2_ecen_report(void);
#define RV2_ENTER(g) do { if (__builtin_expect(sa2v_rv2_ecen | sa2v_rv2_mut, 0)) sa2v_rv2_enter(g); } while (0)
#define RV2_LEAVE() do { if (__builtin_expect(sa2v_rv2_ecen, 0)) sa2v_rv2_leave(); } while (0)
#else
#define RV2_ENTER(g) ((void)0)
#define RV2_LEAVE() ((void)0)
#endif
#endif
