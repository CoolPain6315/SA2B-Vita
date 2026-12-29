#ifndef SA2V_TICKPROF_H
#define SA2V_TICKPROF_H
/* Tick profiler hooks (sa2v_tickprof.c, run.cfg tickprof=1; diagnostic build only: cmake -DSA2V_TICKPROF=ON).
 * All hooks are called only when the cfg key is on (callers test sa2v_tickprof first); the game state is never modified. */
#include <stdint.h>
extern int sa2v_tickprof;
typedef void *(*sa2v_tp_fn)(void *, uint32_t, void *);
/* sections (enum order of sa2v_cpu_sections.c): 0 stage, 1 objects, 2 collision A, 3 collision B, 4 display */
void *sa2v_tp_sect(unsigned section, sa2v_tp_fn fn, void *s, uint32_t pc, void *g);
void sa2v_tp_tick_begin(uint32_t tick_index);   /* sa2v_frameskip.c: a logic tick starts (0x441BA0 from the stage loop) */
void sa2v_tp_pad_done(void);                    /* sa2v_frameskip.c: 0x441BA0 returned */
void *sa2v_tp_walk(sa2v_tp_fn fn, void *s, uint32_t pc, void *g);   /* sa2v_chaodcache.c: the 0x56FC20 wrapper */
void sa2v_tp_frame_end(uint64_t now_us, int window_s);              /* sa2v_frametrace.c: Present exit */
int sa2v_tp_drain(void (*sink)(const char *line));                  /* sa2v_frametrace.c: drain on the tick thread */
#endif
