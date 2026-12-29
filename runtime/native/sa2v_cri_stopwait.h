/* sa2v_cri_stopwait.h: CRI ADX stop-and-wait loop 0x7CDBB0 natively, with a yield per unfinished pass (sa2v_cri_stopwait.c) */
#ifndef SA2V_CRI_STOPWAIT_H
#define SA2V_CRI_STOPWAIT_H
#include <stdint.h>

extern int sa2v_cri_stopwait_mode;        /* 0 = the game's spin, N > 0 = host sleep N us per unfinished pass (default 100),
                                           * -M = scheduler Sleep(M ms) per unfinished pass */
extern unsigned sa2v_cri_stopwait_spin;   /* passes without a yield first (default 0) */
typedef struct {
    uint32_t calls, calls_main;           /* every call / those of the guest main thread */
    uint32_t waited, over_50ms;           /* calls that made at least one pass / that waited >= 50 ms */
    uint64_t passes, yields, wait_us;     /* totals over the calls that waited */
    uint64_t max_passes, max_wait_us;
    uint32_t last_handle, last_passes; uint64_t last_wait_us;
} sa2v_cri_stopwait_st;
void sa2v_cri_stopwait_stats(sa2v_cri_stopwait_st *out);
/* final-menuret r2: one line per stop that waited >= 20 ms, at the moment it ends (the CRISTOP summary line only says it happened
 * since the last watchdog tick); NULL = none. Set by the Vita app (main.c). */
extern void (*sa2v_cri_stopwait_log)(const char *line);
/* final-menuret r3: after this many us of one CRI wait (0x7CDBB0, 0x7CDD00, 0x7C4230), each unfinished pass blocks 1 ms in the guest
 * scheduler (the baton goes to the guest thread finishing the read). run.cfg cri_wait_block= (default 2000; 0 = the r2 policy) */
extern unsigned sa2v_cri_wait_block_us;
extern volatile const int32_t *sa2v_cri_wait_io_busy;   /* main.c: &sa2v_game_io_busy (the wait line counts passes with game I/O in flight) */
#endif
