/* sa2v_skinjob.h: skin_job, the weighted-vertex loops 0x42ED60 (main pass, type 2Ch) and 0x42EF90 (shadow pass, positions only) split
 * between the main thread and the vertex worker (branch skin-job, 2026-11-16; run.cfg skin_job=0/1/2, default 0).
 *
 * What it is: a fork-join over ONE call's entries, not an asynchronous post. The weighted list is consumed at once by the strip
 * draw of the same 0x42D500 call (the slots it writes), so posting it early and joining later has nothing to overlap with (VERIFIED
 * by the vtx_big A/B on the Vita: main still waits the whole job, +0.23 %); splitting the entries between two cores shortens the
 * dependent chain itself. Main and the worker (core 1, the vtx_jobs worker, as an OP_AUX op) claim chunks of 64 entries from one
 * atomic cursor; main joins when every chunk is done, then derives the registers / frame cells from the LAST entry (read only).
 *
 * Exactness rules (S1-S5):
 *   S1 only the xform mode (flag at [E+4] set): then every entry's temporaries are a pure function of that entry, the matrix and
 *      the precision mode (the copy mode chains the temporaries from entry to entry: inline as before).
 *   S2 the entries' slot indices are STRICTLY INCREASING (checked per op; every op of Metal Rouge is, host census 57 k / 57 k): no
 *      two entries touch the same slot, so the order of the entries does not matter, the weighted adds of mode 1 / 2 happen once
 *      each on the slot's old value, and the result is bit for bit the sequential loop's.
 *   S3 the source range, the matrix and the slot range do not overlap (else inline); nothing else of main runs during the op (main
 *      does its share of the chunks, then waits): the matrix, the source and the guest memory are stable while the worker reads.
 *   S4 the kernels are verbatim copies of the natives' arithmetic (sa2v_native_ninja2.c sub_42ed60 / sa2v_shadownat.c sub_42ef90):
 *      same expressions in the same order, fp-contract off, PC24 / PC53 paths; the worker runs with main's FP control register.
 *   S5 the queue of vertex ops is empty when the op starts (the inline paths already waited; skin_job syncs again to be safe), and
 *      a late worker that wakes after the join finds the cursor exhausted (sequence number) and touches nothing.
 * skin_job=2 (verify): the natives run as before (the reference, in place), then the slots are restored to their old bytes, the
 * split path runs, and slots + outputs are compared (SKINJOB line: ok / bad); the reference result is left in place. */
#ifndef SA2V_SKINJOB_H
#define SA2V_SKINJOB_H
#include <stdint.h>
typedef struct { float t[6]; float w; uint32_t word; } sa2v_skj_out;   /* t[0..2] normal, t[3..5] position (kind 0) / t[0..2] position (kind 1); w; the last entry's (weight << 16 | index) */
extern int sa2v_skin_job;      /* run.cfg skin_job=: 0 off, 1 split, 2 verify */
extern int sa2v_skj_min;       /* run.cfg skin_job_min= (default 512): ops with fewer entries run inline */
#define SKJ_KIND_MAIN 0        /* 0x42ED60 */
#define SKJ_KIND_SHADOW 1      /* 0x42EF90 */
/* the call's eligibility test the natives do first (cheap): key on, xform mode, mode 0..2, enough entries */
#define SKJ_WANT(xform, mode, n) (sa2v_skin_job && (xform) && (mode) <= 2u && (int32_t)(n) >= sa2v_skj_min)
/* skin_job=1: do the whole op (slots written); 1 = done and *out filled, 0 = not applicable (nothing written, run the loop) */
int  sa2v_skj_run(int kind, uint8_t *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode, int p24, const uint8_t *m, sa2v_skj_out *out);
/* skin_job=2: before the native loop (1 = armed: the slots' old bytes are saved), after it (the native's last-entry values) */
int  sa2v_skj_vbegin(int kind, uint8_t *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode);
void sa2v_skj_vend(int kind, uint8_t *g, uint32_t src, int32_t n, uint32_t dstb, uint32_t mode, int p24, const uint8_t *m, const sa2v_skj_out *ref);
int  sa2v_skj_line(char *buf, int cap);                 /* the SKINJOB stats line; 0 when never used */
void sa2v_skj_dump(void (*sink)(const char *));
/* test hooks (tests/test_skinjob.c): replace the helper-thread post (return nonzero = posted) */
extern uint32_t (*sa2v_skj_post_hook)(void (*fn)(void *), void *arg);
extern int (*sa2v_skj_alive_hook)(void);
extern int (*sa2v_skj_done_hook)(uint32_t ticket);
#endif
