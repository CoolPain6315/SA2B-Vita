/* sa2v_nrq.h: native render queue programme (branch native-rq, 2026-11-21; docs/NATIVE_RQ.md).
 *
 * rq_const (run.cfg rq_const=N, live A/B 0/1 via ab_live; bits):
 *   1  site memos: 0x4241E0 (per-light constants) and 0x41F4E0 (ambient colour) remember "the front end's constant blocks hold
 *      my data" as (inputs, per-block write generations of the front end); a hit skips the uploads without comparing them
 *   2  dl_obj matrix memo: a flush whose model matrix (and precision bit) equals the previous flush's, with the three register
 *      blocks untouched since (generations), skips the transposes / inverse / three uploads
 *   4  verify (never with a speed A/B): a memo hit runs the old path anyway and counts a MISMATCH (bad) when the old path
 *      changed a front-end constant register, so the memo's claim "nothing to upload" was wrong
 * rq_up (bit 1: the vertex/index data of an UP draw is copied once, see docs/NATIVE_RQ.md)
 * rq_stat=1: per-call-site counters (RQCONST lines, STOP line).
 * All switches are globals read on the game thread; a live switch only changes which path the next call takes (the memos are
 * invalidated when rq_const changes: sa2v_rq_epoch). */
#ifndef SA2V_NRQ_H
#define SA2V_NRQ_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern int sa2v_rq_const, sa2v_rq_up, sa2v_rq_stat;
extern uint32_t sa2v_rq_epoch;            /* bumped when rq_const / rq_up change (memos tagged with the epoch they were made in) */
#define RQC_SITES  1
#define RQC_DLO    2
#define RQC_VERIFY 4

/* ---- per-call-site counters of constant uploads (rq_stat): site key = the guest return address the upload was issued for */
typedef struct { uint32_t key, kind, calls, regs, skip, pass, repeat, memo_hit, memo_miss, memo_bad; } sa2v_rq_site;
sa2v_rq_site *sa2v_rq_site_at(uint32_t key, uint32_t kind);   /* NULL when the table is full */
/* generic counters: see sa2v_rq_n[] names in sa2v_nrq.c */
enum { RQN_CS_CALLS, RQN_CS_SAME, RQN_M4_HIT, RQN_M4_MISS, RQN_M4_BAD, RQN_MA_HIT, RQN_MA_MISS, RQN_MA_BAD,
       RQN_DL_CALLS, RQN_DL_HIT, RQN_DL_MISS, RQN_DL_BAD, RQN_DL_SKIP, RQN_DL_NOOP, RQN_DL_SAMEM,
       RQN_UP_CALLS, RQN_UP_ONCE, RQN_UP_COPY2, RQN_UP_BYTES, RQN_UP_BYTES2, RQN_UP_BAD,
       RQN_COUNT };
extern uint32_t sa2v_rq_n[RQN_COUNT];
#define RQ_N(i) (sa2v_rq_n[i]++)
void sa2v_nrq_set(int const_bits, int up_bits);              /* run.cfg / ab_live entry: bumps the epoch when anything changed */
void sa2v_nrq_dump(void (*out)(const char *));
#ifdef __cplusplus
}
#endif
#endif
