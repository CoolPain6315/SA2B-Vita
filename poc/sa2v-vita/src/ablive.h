/* ablive.h: in-boot A/B ("live A/B", docs/LIVE_AB.md). One boot, one level load, then the app alternates variant A and
 * variant B of a few runtime switches every ab_live_seg seconds and logs one BENCH seg line per segment plus BENCH ablive
 * summary lines (B - A per segment pair, 95 % confidence interval). Platform-free (host unit test: tests/test_ablive.c);
 * main.c feeds it one call per presented frame and registers the switches that can change safely at a frame boundary.
 *
 * run.cfg keys (all optional except ab_live):
 *   ab_live=KEY=A/B[,KEY2=A2/B2...]   the switches and their two values (integers, strtol base 0)
 *   ab_live_seg=25        segment length, s          ab_live_from=30    first segment start, s after app start
 *   ab_live_n=8           segments (pairs = n / 2)    ab_live_settle_ms=3000  excluded after each switch
 *   ab_live_order=abba    abba (pair p runs A,B for even p, B,A for odd p: cancels linear drift) or abab
 *   ab_live_exit=1        end the run (watchdog exit) after the last segment; 0 = keep running on variant A
 *   ab_live_autostop=0    1 = also end once pairs >= ab_live_min_pairs and the cpu interval excludes 0 (optional stopping:
 *                         a little more false-positive risk than the fixed n; docs/LIVE_AB.md)
 *   ab_live_min_pairs=3
 * Zero cost when ab_live is unset: sa2v_abl_on stays 0 and main.c tests it once per Present. */
#ifndef SA2V_ABLIVE_H
#define SA2V_ABLIVE_H
#include <stdint.h>

/* a live switch: apply `value` (dry = 1: only check that it could). Returns 0 done, 1 not now (retry at the next frame
 * boundary; dry never returns 1), < 0 refused with *why set to a static reason. Called on the presenting (game) thread,
 * right after Present returned: no draw call of the game is in progress. */
typedef int (*sa2v_abl_fn)(void *ctx, int value, int dry, const char **why);

#define SA2V_ABL_MAX_SW 24
#define SA2V_ABL_MAX_REG 256   /* registered live switches (64 until shnext 2026-11-16: main.c registers 73, so the 65th+ (ce40_memo, coll_memo, coll_tri, cri_own ...) were REFUSED "registry full"; was 16 in rc25: the 17th+ registrations, obj_draw, rand_nat,
                                  particle_nat, gxm_plock, sqrt_pe, cri_own, were dropped silently and REFUSED) */
#define SA2V_ABL_MAX_SEG 64
#define SA2V_ABL_SEG_FRAMES 4096u   /* kept frames per segment (25 s at 60 fps = 1,500) */

extern int sa2v_abl_on;   /* 1 while live A/B is configured and accepted (read by main.c per Present) */

int  sa2v_abl_cfg(const char *line);                  /* a run.cfg line: 1 = an ab_live key (consumed), 0 = not ours */
int  sa2v_abl_has(const char *key);                   /* 1 when ab_live names this key (before init: e.g. start a worker) */
int  sa2v_abl_value(const char *key, int variant);    /* the configured value of key for variant 0 = A / 1 = B (0 if absent) */
void sa2v_abl_register(const char *key, sa2v_abl_fn fn, void *ctx);   /* before sa2v_abl_init */
/* validate (every key registered, both values pass a dry apply, audio keys refused); logs the plan or the refusal.
 * Returns 1 = live A/B on, 0 = off (unset or refused: the run goes on as a normal run). */
int  sa2v_abl_init(void (*sink)(const char *));
/* one presented frame: t_us = time since app start (BENCH clock), iv_us = frame interval, wait_us = GXM/GPU wait part.
 * Returns 1 once the run should end (ab_live_exit / autostop), else 0. */
int  sa2v_abl_frame(uint64_t t_us, uint32_t iv_us, uint32_t wait_us);
void sa2v_abl_finish(void);                           /* at exit: the summary of the completed pairs if not printed yet */
void sa2v_abl_reset(void);                            /* host tests only: defaults, nothing configured or registered */

/* ---- statistics (exported for the host test) */
typedef struct {
    uint32_t frames, kept;
    double fps, mean, p50, p95, p99, low1, cpu_mean, cpu_p50, cpu_p95, wait_mean;   /* ms, low1 / fps in fps */
} sa2v_abl_seg_stats;
/* iv / wt: kept frame intervals and waits in us (n of them); sum_iv_us / frames: every frame of the segment */
void   sa2v_abl_seg_compute(const uint32_t *iv, const uint32_t *wt, uint32_t n, uint32_t frames, uint64_t sum_iv_us,
                            uint32_t *scratch, sa2v_abl_seg_stats *o);
double sa2v_abl_t95(unsigned df);                     /* two-sided 95 % Student t critical value */
/* mean, sample sd and the 95 % interval of d[0..n) (n >= 2; n < 2: sd = 0, lo = hi = mean) */
void   sa2v_abl_ci(const double *d, unsigned n, double *mean, double *sd, double *lo, double *hi);
#endif
