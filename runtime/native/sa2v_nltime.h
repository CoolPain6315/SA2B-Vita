/* sa2v_nltime.h: the land timer split (branch native-land, 2026-11-23; docs/NATIVE_LAND.md section 9). run.cfg nl_time=N (host env
 * SA2V_NL_TIME): one frame in N is timed (all its land passes) section by section; 0 = off (every hook is one predictable load + branch).
 * Sections (ns, summed over the sampled passes; nested sections are inclusive):
 *   NLT_PASS   the land walk (0x47C2E0 LandManager walk, 0x492970 land table display): cull, per-entry matrix push/translate/rotate,
 *              lights 0x495EB0/0x496160, the 0x42B5A0 matrix chain and everything below
 *   NLT_MODEL  0x42BED0 (GC model draw) of a land model: everything below the matrix chain
 *   NLT_STATE  per mesh set: the state list (native land_nat3 list or the 0x42BDB0 walk) incl. its front-end setter calls
 *   NLT_DRAW   per mesh set: display-list node lookup + element draws (incl. NLT_FEDRAW)
 *   NLT_CMATH / NLT_CCONST  inside NLT_CHAIN with nl_chain >= 1 (sa2v_landfold.c): the chain's math (incl. memo) / its three constant uploads
 *   NLT_FEDRAW per draw: stream / declaration / DrawPrimitive into the front end, incl. the backend record (delta encode + queue)
 * Derived: walk own = PASS - MODEL; model own (mode early-outs, declaration rebuild, 42BE10) = MODEL - STATE - DRAW; lookup = DRAW - FEDRAW.
 * The timer cost is calibrated at the first sampled pass (NLT_CAL: ns per begin/end pair) and the report subtracts count x cost.
 * Report: NLT line at exit (Vita) / with the host's NLPROF windows. */
#ifndef SA2V_NLTIME_H
#define SA2V_NLTIME_H
#include <stdint.h>
enum { NLT_PASS, NLT_MODEL, NLT_STATE, NLT_DRAW, NLT_FEDRAW, NLT_XFORM, NLT_LIGHT, NLT_CHAIN, NLT_FOG, NLT_ST8, NLT_ST10, NLT_ST259, NLT_STX, NLT_CMATH, NLT_CCONST, NLT_N };   /* ST*: land_nat3 state handlers by type (8 texture, 10 matrices, 2/5/9 lights / ambient / constants, 0/1/4/6/7 rest) */   /* XFORM..FOG: inside the native walk (nl_walk >= 1) */
extern int sa2v_nl_time;            /* run.cfg nl_time= (sample period in land passes) */
extern int sa2v_nlt_on;             /* 1 while a sampled land pass runs */
extern uint64_t sa2v_nlt_sum[NLT_N], sa2v_nlt_cnt[NLT_N];
uint64_t sa2v_nlt_now(void);        /* ns */
void sa2v_nlt_pass_begin(uint32_t fc);   /* start of every land pass; fc = [0x1A5578C] (one frame in N is sampled, all its land passes) */
void sa2v_nlt_pass_end(void);
int sa2v_nlt_line(char *b, int n);
#define NLT_T0() const uint64_t nlt_t0_ = __builtin_expect(sa2v_nlt_on, 0) ? sa2v_nlt_now() : 0
#define NLT_T1(k) do { if (__builtin_expect(nlt_t0_ != 0, 0)) { sa2v_nlt_sum[k] += sa2v_nlt_now() - nlt_t0_; sa2v_nlt_cnt[k]++; } } while (0)
#endif
