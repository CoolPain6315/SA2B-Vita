/* fps-char DIAGNOSTIC (cmake -DSA2V_STRIP_PROF=ON, never shipped): in-native section timers for the shadow strip native
 * 0x42E370 (sa2v_shadownat.c; 1 strip in 8 sampled) and the chunk model draw 0x42D500 (sa2v_native_ninja2.c; every call,
 * split by [0x1A55798] shadow/main). Reads = sa2v_plat_mono_us (syscall, ~0.7 us): the cost of one read is calibrated at
 * the dump and subtracted once per section. Without the option every macro is empty. */
#ifndef SA2V_STRIPPROF_H
#define SA2V_STRIPPROF_H
#include <stdint.h>
#ifdef SA2V_STRIPPROF
uint64_t sa2v_plat_mono_us(void);
extern uint64_t sa2v_sp_us[128], sa2v_sp_n[128];
extern uint32_t sa2v_sp_ctr;
extern int sa2v_sp_on;   /* run.cfg strip_prof=1 (chao-diag: the timers cost nothing but one load + branch while 0) */
#define SPR_NOW() (sa2v_sp_on ? sa2v_plat_mono_us() : 0u)
#define SPR_ADD(i, dt) (sa2v_sp_on ? (void)(sa2v_sp_us[i] += (dt), sa2v_sp_n[i]++) : (void)0)
#else
#define SPR_NOW() 0u
#define SPR_ADD(i, dt) ((void)0)
#endif
#endif
