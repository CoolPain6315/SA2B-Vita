/* LOADPROF counters (see native/sa2v_menu.c): weak DEFINITIONS in every user, so any subset of files links (tests) and the linker keeps one. */
#ifndef SA2V_LOADPROF_H
#define SA2V_LOADPROF_H
#include <stdint.h>
__attribute__((weak)) volatile int sa2v_loadprof_on;
__attribute__((weak)) uint64_t sa2v_loadprof_read_us, sa2v_loadprof_d3dx_us;
__attribute__((weak)) uint32_t sa2v_loadprof_read_n, sa2v_loadprof_read_bytes, sa2v_loadprof_d3dx_n, sa2v_loadprof_d3dx_bytes;
#endif
