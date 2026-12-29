/* Opt-in ARM PMU probe (run.cfg pmu=1..3, 0 = off, default). Counts six events on the thread that runs the display pass (the game's
 * main thread) and splits them into "disp" (display pass 0x4704B0 + 0x470840) and "rest" (the rest of the frame up to Present). */
#ifndef SA2V_PMU_H
#define SA2V_PMU_H
#include <stddef.h>
extern int sa2v_pmu;                 /* 0 = off */
extern unsigned sa2v_pmu_from_s;     /* log from this many seconds after app start (run.cfg pmu_from=, default prof_from) */
void sa2v_pmu_disp(int leave);       /* display pass boundary: 0 = entry, 1 = exit (nesting-safe) */
/* Frame boundary (entry of Present, game thread). now_s = seconds since app start. Returns >0 and fills buf when a 10 s line is due. */
int sa2v_pmu_frame(unsigned now_s, char *buf, size_t cap);
int sa2v_pmu_pending(void);          /* nonzero while an error message waits for the frame hook to log it */
#endif
