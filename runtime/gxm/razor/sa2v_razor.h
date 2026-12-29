/* Sony Razor GPU recorder, C entry points for the GXM backend (test builds only: cmake -DSA2V_RAZOR=ON; default OFF).
 * razor.cpp / razor.h are copied unchanged from psp2-tooling razor/recorder (see README.md beside this file).
 * run.cfg razor=<options> (razor.h lists them), e.g. razor=live=ux0:data/sa2v/gpu.rzlv,group=1,start=1800,frames=120
 * With no razor= line the hooks do nothing. Recorder status lines go to ux0:data/sa2v/razor.log. */
#ifndef SA2V_RAZOR_H
#define SA2V_RAZOR_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
extern char sa2v_razor_opts[512];   /* run.cfg razor= (main.c read_cfg) */
void sa2v_razor_init(void);         /* before sceGxmInitialize */
void sa2v_razor_frame(void);        /* after each sceGxmPadHeartbeat */
void sa2v_razor_stop(void);         /* after the last sceGxmFinish (device_destroy) */
void sa2v_razor_register(void *base, size_t bytes);   /* every sceGxmMapMemory buffer (snapshots) */
void sa2v_razor_unregister(void *base);
#ifdef __cplusplus
}
#endif
#endif
