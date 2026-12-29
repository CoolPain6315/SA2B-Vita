/* sa2v_files_rt.h: per-read timing of ReadFile (diagnostic, run.cfg read_timing=MS, default 0 = off; sa2v_files.c) */
#ifndef SA2V_FILES_RT_H
#define SA2V_FILES_RT_H
#include <stdint.h>
#define SA2V_RT_CALLERS 12u
#define SA2V_RT_SLOW 8u
typedef struct { uint32_t caller, n; uint64_t bytes, us, read_us, max_us; uint8_t last_slot; } sa2v_read_timing_caller;
typedef struct { uint32_t caller, bytes, read_us, total_us, at_ms; uint8_t slot; } sa2v_read_timing_slow;
typedef struct {
    uint32_t n, other_n; uint64_t other_us;          /* every timed read / reads of callers past the table */
    sa2v_read_timing_caller c[SA2V_RT_CALLERS];      /* total_us = until the baton is back; read_us = the backend read alone */
    sa2v_read_timing_slow slow[SA2V_RT_SLOW]; uint32_t slow_n;   /* ring of the reads >= read_timing ms */
} sa2v_read_timing;
extern int sa2v_read_timing_ms;
extern sa2v_read_timing sa2v_read_timing_st;
#endif
